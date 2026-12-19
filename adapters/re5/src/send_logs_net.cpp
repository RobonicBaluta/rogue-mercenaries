// Test builds' logs: packing and sending on a thread of their own (send_logs_net.h).
#include "send_logs_net.h"

#include <windows.h>

#include <winhttp.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <initializer_list>
#include <mutex>
#include <sstream>
#include <thread>

#include "log.h"
#include "online_identity.h"
#include "rm/common.h"
#include "rm/leaderboard.h"
#include "rm/zip.h"
#include "version.h"

namespace rmre5::sendlogs {

namespace {

namespace fs = std::filesystem;

struct Job {
    enum class Type { Pack, Upload, DropAutomatic } type = Type::Pack;
    PackRequest pack;
    bool automatic = false;
    nlohmann::json tests;
};

// Never destroyed: the thread may still run while the process exits.
struct Shared {
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<Job> jobs;
    std::vector<Event> events;
    int busy = 0;
    bool started = false;
    fs::path outbox;
    fs::path dll;
    std::atomic<bool> mayUpload{false};
};
Shared& S() {
    static Shared* s = new Shared();
    return *s;
}

void Push(Event e) {
    Shared& s = S();
    std::lock_guard lock(s.mutex);
    s.events.push_back(std::move(e));
}

bool ReadBytes(const fs::path& p, std::string& out, std::uint64_t limit) {
    std::error_code ec;
    const auto size = fs::file_size(p, ec);
    if (ec || size > limit) return false;
    std::ifstream in(p, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

// A file's first line (its first 64 bytes): a log's start time.
std::string ReadHead(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    char buf[64] = {};
    if (!in) return {};
    in.read(buf, sizeof(buf));
    return std::string(buf, static_cast<std::size_t>(in.gcount()));
}

bool WriteBytes(const fs::path& p, const std::string& data) {
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(out);
}

std::string Lower(std::string s) {
    for (char& c : s) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    return s;
}

std::vector<fs::path> Files(const fs::path& dir, std::initializer_list<const char*> extensions) {
    std::vector<fs::path> out;
    std::error_code ec;
    if (dir.empty() || !fs::is_directory(dir, ec)) return out;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const std::string ext = Lower(rm::PathText(it->path().extension()));
        if (std::any_of(extensions.begin(), extensions.end(), [&](const char* e) { return ext == e; })) out.push_back(it->path());
    }
    std::sort(out.begin(), out.end());
    return out;
}

// The DLL's own SHA-256, its first 16 hex digits (as the packages note it); once.
std::string DllHash() {
    static std::string hash;
    static bool tried = false;
    if (tried) return hash;
    tried = true;
    std::string bytes;
    if (!ReadBytes(S().dll, bytes, 64ull * 1024 * 1024)) return hash;
    const auto digest = online::HashCatalog(std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
    if (!digest) return hash;
    static constexpr char kHex[] = "0123456789ABCDEF";
    for (std::size_t i = 0; i < 8; ++i) {
        hash += kHex[(*digest)[i] >> 4];
        hash += kHex[(*digest)[i] & 15];
    }
    return hash;
}

std::int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

// The outbox's entries: names (no extension) of the ZIPs that have their meta beside them, oldest first.
std::vector<std::string> Entries() {
    std::vector<std::string> names;
    for (const fs::path& zip : Files(S().outbox, {".zip"})) {
        std::error_code ec;
        const fs::path meta = fs::path(zip).replace_extension(L".json");
        if (fs::is_regular_file(meta, ec)) names.push_back(rm::PathText(zip.stem()));
    }
    std::sort(names.begin(), names.end());
    return names;
}

void Remove(const std::string& entry) {
    std::error_code ec;
    fs::remove(S().outbox / (entry + ".zip"), ec);
    fs::remove(S().outbox / (entry + ".json"), ec);
}

Event DoPack(PackRequest& r) {
    Event e;
    if (r.startCheck) {
        std::string previous;
        ReadBytes(r.previousLog, previous, 256ull * 1024 * 1024);
        const LastExit exit = ReadPreviousLog(previous);
        if (exit.crashed) {
            r.meta.kind = kCrash;
            r.meta.ended = exit.why + (r.session ? "; in an online session: " + SessionWatch::ClosedOn(*r.session) : std::string());
        } else if (r.session) {
            r.meta.kind = kPrevious;
            r.meta.ended = SessionWatch::ClosedOn(*r.session);
        } else {
            e.what = Event::What::Nothing;
            e.why = exit.known ? "the previous start ended cleanly" : "no previous log";
            return e;
        }
        if (r.session) {
            r.meta.role = RoleOf(*r.session);    // a try's own role kept (online_try.h), else by `host`
            r.meta.partner = r.session->partner;
            r.meta.lobby = PairKey(*r.session);  // the lobby, else the first arena's epoch
            r.meta.arenas = static_cast<int>(r.session->arenas.size());
        }
    }
    e.kind = r.meta.kind;
    r.meta.dll = DllHash();
    std::error_code ec;
    fs::create_directories(S().outbox, ec);

    // What MAKE A BUG REPORT packs (rm::ExportDiagnostics), never leaderboard.json, each text with the user's name out.
    std::vector<Part> parts;
    std::vector<std::string> notes;
    const auto add = [&](const fs::path& p, const std::string& folder) {
        const std::string file = rm::PathText(p.filename());
        if (Forbidden(file)) {
            notes.push_back(folder + file + ": never sent");
            return;
        }
        std::string data;
        if (!ReadBytes(p, data, 64ull * 1024 * 1024)) {
            notes.push_back(folder + file + ": unreadable or over 64 MB");
            return;
        }
        for (const std::string& user : r.users) data = Scrub(data, user);
        parts.push_back(Part{folder + file, std::move(data)});
    };
    if (r.onlineOnly) {
        // A public build's (P1): this try's lines of this start's log, nothing else of the logs folder.
        std::string data;
        if (ReadBytes(r.logDir / L"adapter.log", data, 64ull * 1024 * 1024)) {
            data = CutLogWindow(data, r.logFrom, r.logTo);
            for (const std::string& user : r.users) data = Scrub(data, user);
            parts.push_back(Part{"logs/adapter.log", std::move(data)});
            notes.push_back("logs/adapter.log: only " + (r.logFrom.empty() ? std::string("its start") : r.logFrom) + " to " +
                            (r.logTo.empty() ? std::string("its end") : r.logTo) + " (a public build's online upload)");
        } else {
            notes.push_back("logs/adapter.log: unreadable or over 64 MB");
        }
    } else {
        for (const fs::path& p : Files(r.logDir, {".jsonl", ".log", ".txt"})) add(p, "logs/");
    }
    if (!r.onlineOnly && CarriesCrashDump(r.meta.kind)) {
        // The previous start's crash dump (crash.cpp), with the crash report or the button: binary, so the names are
        // overwritten in place (ScrubBytes), which only works for plain ASCII names.
        std::vector<std::string> dumps;
        for (const fs::path& p : Files(r.logDir, {".dmp"})) dumps.push_back(rm::PathText(p.filename()));
        const std::string pick = PickCrashDump(dumps, ReadHead(r.logDir / L"adapter.prev.log"), ReadHead(r.logDir / L"adapter.log"));
        std::string data;
        if (!pick.empty() && !ScrubbableNames(r.users)) {
            notes.push_back("logs/" + pick + ": left out (the Windows user name is not plain ASCII)");
        } else if (!pick.empty() && ReadBytes(r.logDir / pick, data, 32ull * 1024 * 1024)) {
            ScrubBytes(data, r.users, r.secrets);
            parts.push_back(Part{"logs/" + pick, std::move(data)});
        } else if (!pick.empty()) {
            notes.push_back("logs/" + pick + ": unreadable or over 32 MB");
        }
    }
    for (const fs::path& p : Files(r.configDir, {".json"})) add(p, "configs/");
    for (const fs::path& p : r.extra) {
        if (fs::is_regular_file(p, ec)) add(p, "extra/");
    }
    // The summary and the meta take some room of their own.
    constexpr std::uint64_t kRoom = 64 * 1024;
    for (std::string& note : FitToCap(parts, kCapBytes - kRoom)) notes.push_back(std::move(note));
    r.meta.at = IsoTime(NowMs() / 1000);
    const nlohmann::json meta = MetaJson(r.meta);
    std::string summary = std::string("Rogue Mercenaries logs (") + (r.onlineOnly ? "public build, online" : "test build") + ")\nmod_version: " + std::string(kModVersion) + "\nkind: " + r.meta.kind +
                          "\nended: " + r.meta.ended + "\n\n" + r.summary + "\n";
    if (!notes.empty()) {
        summary += "\nleft out or cut:\n";
        for (const std::string& n : notes) summary += "  " + n + "\n";
    }
    summary += "\nincluded files:\n";
    for (const Part& p : parts) summary += "  " + p.name + "\n";
    for (const std::string& user : r.users) summary = Scrub(summary, user);
    parts.insert(parts.begin(), Part{"meta.json", MetaText(meta)});
    parts.insert(parts.begin(), Part{"summary.txt", std::move(summary)});

    std::vector<rm::ZipEntry> entries;
    entries.reserve(parts.size());
    for (Part& p : parts) entries.push_back(rm::ZipEntry{std::move(p.name), std::move(p.data)});
    const std::string name = EntryName(NowMs(), r.meta.kind);
    const fs::path zip = S().outbox / (name + ".zip");
    const fs::path part = S().outbox / (name + ".zip.part");
    const rm::Status written = rm::WriteStoredZip(part, entries);
    if (!written.ok()) {
        fs::remove(part, ec);
        e.what = Event::What::PackFailed;
        e.why = written.message;
        return e;
    }
    fs::rename(part, zip, ec);
    if (ec || !WriteBytes(S().outbox / (name + ".json"), MetaText(meta))) {
        Remove(name);
        fs::remove(part, ec);
        e.what = Event::What::PackFailed;
        e.why = "the outbox could not be written";
        return e;
    }
    e.what = Event::What::Packed;
    e.entry = name;
    e.bytes = fs::file_size(zip, ec);
    e.why = notes.empty() ? std::string("nothing cut") : std::to_string(notes.size()) + " file(s) cut or left out (summary.txt lists them)";
    // At most five wait (the user's decision): the oldest goes.
    for (const std::string& old : Overflow(Entries())) {
        Remove(old);
        RM_LOGW("send logs: the outbox holds five already; the oldest (%s) is dropped", old.c_str());
    }
    return e;
}

// ---- WinHTTP (leaderboard_net.cpp's way: winhttp.dll found once on this thread) --------------------------------------------
struct WinHttp {
    bool ok = false;
    std::string why;
    decltype(&WinHttpOpen) Open = nullptr;
    decltype(&WinHttpConnect) Connect = nullptr;
    decltype(&WinHttpOpenRequest) OpenRequest = nullptr;
    decltype(&WinHttpSetTimeouts) SetTimeouts = nullptr;
    decltype(&WinHttpSetOption) SetOption = nullptr;
    decltype(&WinHttpSendRequest) SendRequest = nullptr;
    decltype(&WinHttpWriteData) WriteData = nullptr;
    decltype(&WinHttpReceiveResponse) ReceiveResponse = nullptr;
    decltype(&WinHttpQueryHeaders) QueryHeaders = nullptr;
    decltype(&WinHttpQueryDataAvailable) QueryDataAvailable = nullptr;
    decltype(&WinHttpReadData) ReadData = nullptr;
    decltype(&WinHttpCloseHandle) CloseHandle = nullptr;
    HINTERNET session = nullptr;
};

template <typename T>
bool Find(HMODULE dll, const char* name, T& out) {
    out = reinterpret_cast<T>(GetProcAddress(dll, name));
    return out != nullptr;
}

WinHttp LoadWinHttp() {
    WinHttp w;
    HMODULE dll = LoadLibraryW(L"winhttp.dll");
    if (!dll) {
        w.why = "winhttp.dll did not load (error " + std::to_string(GetLastError()) + ")";
        return w;
    }
    const bool found = Find(dll, "WinHttpOpen", w.Open) && Find(dll, "WinHttpConnect", w.Connect) &&
                       Find(dll, "WinHttpOpenRequest", w.OpenRequest) && Find(dll, "WinHttpSetTimeouts", w.SetTimeouts) &&
                       Find(dll, "WinHttpSetOption", w.SetOption) && Find(dll, "WinHttpSendRequest", w.SendRequest) &&
                       Find(dll, "WinHttpWriteData", w.WriteData) && Find(dll, "WinHttpReceiveResponse", w.ReceiveResponse) &&
                       Find(dll, "WinHttpQueryHeaders", w.QueryHeaders) && Find(dll, "WinHttpQueryDataAvailable", w.QueryDataAvailable) &&
                       Find(dll, "WinHttpReadData", w.ReadData) && Find(dll, "WinHttpCloseHandle", w.CloseHandle);
    if (!found) {
        w.why = "winhttp.dll lacks a function the mod uses";
        return w;
    }
    // A generic client name: nothing of the player's in it.
    const std::string agent = std::string("RogueMercenaries/") + kModVersion;
    const std::wstring wagent(agent.begin(), agent.end());
    w.session = w.Open(wagent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!w.session) {
        w.why = "WinHttpOpen failed (error " + std::to_string(GetLastError()) + ")";
        return w;
    }
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | 0x00002000 /* WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3 */;
    if (!w.SetOption(w.session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols))) {
        protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        w.SetOption(w.session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
    }
    w.SetTimeouts(w.session, 10000, 10000, 30000, 30000);  // resolve, connect, send (each piece), receive (ms)
    w.ok = true;
    return w;
}

std::wstring Wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }  // ASCII host, path and headers

struct Http {
    int status = 0;
    std::string body;
    std::string error;
    bool paused = false;
};

// One binary POST: the ZIP in pieces of 64 KB, stopping between them when the player leaves the menus.
Http PostZip(WinHttp& w, const std::string& zip, const std::string& meta) {
    Http h;
    if (!w.ok) {
        h.error = w.why;
        return h;
    }
    HINTERNET connection = w.Connect(w.session, Wide(rm::leaderboard::kHost).c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET request = connection ? w.OpenRequest(connection, L"POST", Wide(kUploadPath).c_str(), nullptr, WINHTTP_NO_REFERER,
                                                   WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                                   : nullptr;
    const std::wstring headers = L"Content-Type: application/zip\r\nAccept: application/json\r\napikey: " +
                                 Wide(rm::leaderboard::kPublishableKey) + L"\r\nx-rm-meta: " + Wide(meta) + L"\r\n";
    bool sent = request && w.SendRequest(request, headers.c_str(), static_cast<DWORD>(-1L), WINHTTP_NO_REQUEST_DATA, 0,
                                         static_cast<DWORD>(zip.size()), 0);
    constexpr std::size_t kPiece = 64 * 1024;
    for (std::size_t at = 0; sent && at < zip.size(); at += kPiece) {
        if (!S().mayUpload.load()) {
            h.paused = true;
            break;
        }
        DWORD written = 0;
        const DWORD n = static_cast<DWORD>(std::min(kPiece, zip.size() - at));
        sent = w.WriteData(request, zip.data() + at, n, &written) && written == n;
    }
    if (sent && !h.paused) sent = w.ReceiveResponse(request, nullptr) != FALSE;
    if (h.paused) {
        h.error = "a fight started";
    } else if (!sent) {
        h.error = std::string(!connection ? "no connection" : !request ? "no request" : "no answer") + " (error " +
                  std::to_string(GetLastError()) + ")";
    } else {
        DWORD status = 0, size = sizeof(status);
        w.QueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                       WINHTTP_NO_HEADER_INDEX);
        h.status = static_cast<int>(status);
        for (;;) {
            DWORD available = 0;
            if (!w.QueryDataAvailable(request, &available) || available == 0) break;
            std::string chunk(available, '\0');
            DWORD read = 0;
            if (!w.ReadData(request, chunk.data(), available, &read) || read == 0) break;
            h.body.append(chunk.data(), read);
            if (h.body.size() > 64 * 1024) break;  // the answer is a line of JSON
        }
    }
    if (request) w.CloseHandle(request);
    if (connection) w.CloseHandle(connection);
    return h;
}

void DoUpload(WinHttp& w, bool& loaded, bool automatic, const nlohmann::json& tests) {
    for (const std::string& entry : Entries()) {
        const std::string kind = EntryKind(entry);
        if (Automatic(kind) && !automatic) continue;
        if (!S().mayUpload.load()) {
            Push(Event{Event::What::Paused, kind, entry, {}, "away from the menus", 0, 0});
            return;
        }
        if (!loaded) {
            loaded = true;
            w = LoadWinHttp();
            if (!w.ok) RM_LOGW("send logs: %s; the logs stay in the outbox", w.why.c_str());
        }
        std::string zip, metaText;
        if (!ReadBytes(S().outbox / (entry + ".zip"), zip, kCapBytes + 1024 * 1024) || !ReadBytes(S().outbox / (entry + ".json"), metaText, 1024 * 1024)) {
            Remove(entry);
            Push(Event{Event::What::Dropped, kind, entry, {}, "its files could not be read", 0, 0});
            continue;
        }
        nlohmann::json meta = nlohmann::json::parse(metaText, nullptr, false);
        if (!meta.is_object()) meta = nlohmann::json::object();
        meta["tests"] = tests.is_array() ? tests : nlohmann::json::array();  // the marks as they are now
        const auto started = std::chrono::steady_clock::now();
        const Http h = PostZip(w, zip, Base64(MetaText(meta)));
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        if (h.paused) {
            Push(Event{Event::What::Paused, kind, entry, {}, h.error, zip.size(), seconds});
            return;
        }
        const Reply reply = ReadReply(h.status, h.body, h.error);
        switch (reply.answer) {
            case Answer::Sent:
                Remove(entry);
                Push(Event{Event::What::Sent, kind, entry, reply.code, reply.why, zip.size(), seconds});
                break;
            case Answer::Drop:
                Remove(entry);
                Push(Event{Event::What::Dropped, kind, entry, {}, reply.why, zip.size(), seconds});
                break;
            case Answer::NotToday:
                Push(Event{Event::What::NotToday, kind, entry, {}, reply.why, zip.size(), seconds});
                return;
            case Answer::Retry:
                Push(Event{Event::What::Failed, kind, entry, {}, reply.why, zip.size(), seconds});
                return;
        }
    }
}

void Worker() {
    WinHttp w;
    bool loaded = false;  // winhttp.dll: at the first upload, never at the game's start
    Shared& s = S();
    for (;;) {
        Job job;
        {
            std::unique_lock lock(s.mutex);
            s.wake.wait(lock, [&] { return !s.jobs.empty(); });
            job = std::move(s.jobs.front());
            s.jobs.pop_front();
            ++s.busy;
        }
        try {
            if (job.type == Job::Type::Pack) {
                Push(DoPack(job.pack));
            } else if (job.type == Job::Type::Upload) {
                DoUpload(w, loaded, job.automatic, job.tests);
            } else {
                std::uint64_t dropped = 0;
                for (const std::string& entry : Entries()) {
                    if (!Automatic(EntryKind(entry))) continue;
                    Remove(entry);
                    ++dropped;
                }
                Push(Event{Event::What::Cleared, {}, {}, {}, {}, dropped, 0});
            }
        } catch (const std::exception& e) {
            Push(Event{Event::What::PackFailed, {}, {}, {}, std::string("an exception: ") + e.what(), 0, 0});
        } catch (...) {
            Push(Event{Event::What::PackFailed, {}, {}, {}, "an unknown exception", 0, 0});
        }
        std::lock_guard lock(s.mutex);
        --s.busy;
    }
}

void Queue(Job job) {
    Shared& s = S();
    std::lock_guard lock(s.mutex);
    if (!s.started) {
        s.started = true;
        std::thread(Worker).detach();
    }
    s.jobs.push_back(std::move(job));
    s.wake.notify_one();
}

}  // namespace

void Configure(const std::filesystem::path& outbox, const std::filesystem::path& dll) {
    Shared& s = S();
    std::lock_guard lock(s.mutex);
    s.outbox = outbox;
    s.dll = dll;
}

void Pack(PackRequest request) {
    Job job;
    job.type = Job::Type::Pack;
    job.pack = std::move(request);
    Queue(std::move(job));
}

void Upload(bool automatic, nlohmann::json tests) {
    Job job;
    job.type = Job::Type::Upload;
    job.automatic = automatic;
    job.tests = std::move(tests);
    Queue(std::move(job));
}

void DropAutomatic() {
    Job job;
    job.type = Job::Type::DropAutomatic;
    Queue(std::move(job));
}

void SetMayUpload(bool menus) { S().mayUpload.store(menus); }

std::vector<Event> TakeEvents() {
    Shared& s = S();
    std::lock_guard lock(s.mutex);
    std::vector<Event> out;
    out.swap(s.events);
    return out;
}

int Pending() {
    Shared& s = S();
    std::lock_guard lock(s.mutex);
    return static_cast<int>(s.jobs.size()) + s.busy;
}

}  // namespace rmre5::sendlogs
