#include "engine.h"

#include <windows.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <wincrypt.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <nlohmann/json.hpp>

#include "net.h"
#include "rm/inflate.h"
#include "rm/launcher_sign.h"
#include "rm/leaderboard.h"
#include "rm/zip.h"
#include "send_logs.h"
#include "version.h"

namespace fs = std::filesystem;
using nlohmann::json;
namespace L = rm::launcher;

namespace rl {

// ---- small things ------------------------------------------------------------------------------------------------------

std::string Utf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring Wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

namespace {

struct HashState {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    HashState() {
        if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0) BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0);
    }
    ~HashState() {
        if (hash) BCryptDestroyHash(hash);
        if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    }
    void Add(const void* data, std::size_t size) {
        if (hash && size) BCryptHashData(hash, static_cast<PUCHAR>(const_cast<void*>(data)), static_cast<ULONG>(size), 0);
    }
    std::string Hex() {
        unsigned char out[32] = {};
        if (hash) BCryptFinishHash(hash, out, sizeof(out), 0);
        static const char* kHex = "0123456789abcdef";
        std::string s;
        for (unsigned char c : out) {
            s += kHex[c >> 4];
            s += kHex[c & 15];
        }
        return s;
    }
};

bool ReadFile(const fs::path& p, std::string& out, std::uint64_t limit = 512ull * 1024 * 1024) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    f.seekg(0, std::ios::end);
    const auto size = static_cast<std::uint64_t>(f.tellg());
    if (size > limit) return false;
    f.seekg(0);
    out.assign(static_cast<std::size_t>(size), '\0');
    f.read(out.data(), static_cast<std::streamsize>(size));
    return static_cast<bool>(f) || size == 0;
}

bool WriteFileAtomic(const fs::path& p, const std::string& data) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    const fs::path tmp = p.wstring() + L".rltmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f.write(data.data(), static_cast<std::streamsize>(data.size()));
        if (!f) return false;
    }
    if (!MoveFileExW(tmp.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

fs::path Rel(const std::wstring& root, const std::string& rel) {
    std::wstring w = Wide(rel);
    std::replace(w.begin(), w.end(), L'/', L'\\');
    return fs::path(root) / w;
}

std::string Stamp() {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &t);
    char text[32];
    std::strftime(text, sizeof(text), "%Y%m%d-%H%M%S", &tm);
    return text;
}

std::string Local(const std::string& iso) {
    // "2026-12-17T16:02:11Z" -> "17 Dec 16:02" (the player's own clock is close enough: it is the date that tells).
    if (iso.size() < 16) return iso;
    static const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    const int month = std::atoi(iso.substr(5, 2).c_str());
    if (month < 1 || month > 12) return iso;
    return std::to_string(std::atoi(iso.substr(8, 2).c_str())) + " " + kMonths[month - 1] + " " + iso.substr(11, 5);
}

std::wstring KnownFolder(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) out = p;
    CoTaskMemFree(p);
    return out;
}

std::wstring RegString(HKEY root, const wchar_t* key, const wchar_t* value) {
    wchar_t buf[1024] = {};
    DWORD size = sizeof(buf);
    if (RegGetValueW(root, key, value, RRF_RT_REG_SZ, nullptr, buf, &size) == ERROR_SUCCESS) return buf;
    return {};
}

std::vector<L::FileEntry> EntriesOf(const Pack& pack) {
    std::vector<L::FileEntry> out;
    for (const auto& f : pack.files) out.push_back(L::FileEntry{pack.folder + "/" + f.p, f.h, f.s, f.z});
    return out;
}

void Trim(std::vector<fs::path> dirs, std::size_t keep, const fs::path& spare = {}) {
    if (!spare.empty()) dirs.erase(std::remove(dirs.begin(), dirs.end(), spare), dirs.end());
    std::sort(dirs.begin(), dirs.end());
    std::error_code ec;
    while (dirs.size() > keep) {
        fs::remove_all(dirs.front(), ec);
        dirs.erase(dirs.begin());
    }
}

std::vector<fs::path> SubDirs(const fs::path& p) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(p, ec))
        if (e.is_directory()) out.push_back(e.path());
    return out;
}

}  // namespace

std::string Sha256(const void* data, std::size_t size) {
    HashState h;
    h.Add(data, size);
    return h.Hex();
}

std::optional<std::string> Sha256File(const std::wstring& path) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) return std::nullopt;
    HashState h;
    std::vector<char> buf(1 << 20);
    for (;;) {
        DWORD got = 0;
        if (!::ReadFile(f, buf.data(), static_cast<DWORD>(buf.size()), &got, nullptr)) {
            CloseHandle(f);
            return std::nullopt;
        }
        if (got == 0) break;
        h.Add(buf.data(), got);
    }
    CloseHandle(f);
    return h.Hex();
}

std::string NowIso() { return rmre5::sendlogs::IsoTime(static_cast<std::int64_t>(std::time(nullptr))); }

bool UnderWine() {
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    return ntdll && GetProcAddress(ntdll, "wine_get_version") != nullptr;
}

std::string Megabytes(std::uint64_t bytes) {
    char text[32];
    if (bytes < 1024 * 1024) std::snprintf(text, sizeof(text), "%llu KB", static_cast<unsigned long long>((bytes + 1023) / 1024));
    else std::snprintf(text, sizeof(text), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    return text;
}

const VersionInfo* Catalogue::Find(const std::string& v) const {
    for (const auto* list : {&pub, &tester})
        for (const auto& i : *list)
            if (i.version == v) return &i;
    return nullptr;
}

const VersionInfo* Catalogue::ByDll(const std::string& dll) const {
    if (dll.empty()) return nullptr;
    for (const auto* list : {&pub, &tester})
        for (const auto& i : *list)
            if (i.dll == dll) return &i;
    return nullptr;
}

// ---- settings and the account ------------------------------------------------------------------------------------------

Engine::Engine(std::wstring dir) : dataDir(std::move(dir)) {
    if (dataDir.empty()) dataDir = (fs::path(KnownFolder(FOLDERID_LocalAppData)) / L"RogueLauncher").wstring();
    std::error_code ec;
    fs::create_directories(dataDir, ec);
}

std::wstring Engine::ModDataDir() const { return (fs::path(dataDir).parent_path() / L"RogueMercenaries").wstring(); }

void Engine::LoadSettings() {
    std::string text;
    if (!ReadFile(fs::path(dataDir) / L"settings.json", text, 1 << 20)) return;
    const json j = json::parse(text, nullptr, false);
    if (!j.is_object()) return;
    settings.game = Wide(j.value("game", std::string()));
    settings.server = j.value("server", std::string());
    settings.channel = j.value("channel", std::string());
    settings.swSet = j.value("switches_set", false);
    settings.sw.unlocked = j.value("unlocked", false);
    settings.sw.plugin = j.value("plugin", false);
    settings.sw.fanMaps = j.value("fanmaps", false);
    settings.downloads = Wide(j.value("downloads", std::string()));
}

void Engine::SaveSettings() const {
    json j = {{"game", Utf8(settings.game)}, {"channel", settings.channel}, {"switches_set", settings.swSet},
              {"unlocked", settings.sw.unlocked}, {"plugin", settings.sw.plugin}, {"fanmaps", settings.sw.fanMaps}};
    if (!settings.server.empty()) j["server"] = settings.server;
    if (!settings.downloads.empty()) j["downloads"] = Utf8(settings.downloads);
    WriteFileAtomic(fs::path(dataDir) / L"settings.json", j.dump(2) + "\n");
}

std::string Engine::Server() const {
    std::string s = settings.server.empty() ? kServers[serverAt % std::size(kServers)] : settings.server;
    while (!s.empty() && s.back() == '/') s.pop_back();
    return s;
}

void Engine::LoadAccount() {
    std::string blob;
    if (!ReadFile(fs::path(dataDir) / L"account.bin", blob, 64 * 1024)) return;
    DATA_BLOB in{static_cast<DWORD>(blob.size()), reinterpret_cast<BYTE*>(blob.data())}, out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return;
    const std::string text(reinterpret_cast<char*>(out.pbData), out.cbData);
    LocalFree(out.pbData);
    const json j = json::parse(text, nullptr, false);
    if (!j.is_object()) return;
    token = j.value("token", std::string());
    name = j.value("name", std::string());
    if (token.size() != 64) token.clear();
}

void Engine::SaveAccount() const {
    const std::string text = json{{"token", token}, {"name", name}}.dump();
    DATA_BLOB in{static_cast<DWORD>(text.size()), reinterpret_cast<BYTE*>(const_cast<char*>(text.data()))}, out{};
    if (!CryptProtectData(&in, L"Rogue Launcher", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return;
    WriteFileAtomic(fs::path(dataDir) / L"account.bin", std::string(reinterpret_cast<char*>(out.pbData), out.cbData));
    LocalFree(out.pbData);
}

void Engine::ForgetAccount() {
    token.clear();
    name.clear();
    std::error_code ec;
    fs::remove(fs::path(dataDir) / L"account.bin", ec);
}

std::string Engine::AuthHeader() const { return token.empty() ? std::string() : "Authorization: Bearer " + token + "\r\n"; }

// ---- the game ----------------------------------------------------------------------------------------------------------

bool Engine::IsGameDir(const std::wstring& dir) {
    std::error_code ec;
    return !dir.empty() && fs::is_regular_file(fs::path(dir) / L"re5dx9.exe", ec);
}

bool Engine::GameRunning() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof(e);
    bool found = false;
    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e))
        if (_wcsicmp(e.szExeFile, L"re5dx9.exe") == 0) { found = true; break; }
    CloseHandle(snap);
    return found;
}

std::vector<std::wstring> Engine::FindGames() const {
    // Steam's own folder, then every library its libraryfolders.vdf names (on a Steam Deck the Linux paths, seen through
    // Wine's Z: drive), then the RE5 folder its appmanifest names.
    std::vector<std::wstring> roots;
    auto addRoot = [&](std::wstring r) {
        std::replace(r.begin(), r.end(), L'/', L'\\');
        if (!r.empty() && std::find(roots.begin(), roots.end(), r) == roots.end()) roots.push_back(r);
    };
    addRoot(RegString(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath"));
    addRoot(RegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath"));
    addRoot(RegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Valve\\Steam", L"InstallPath"));
    std::error_code ec;
    if (UnderWine()) {
        for (const auto& home : SubDirs(L"Z:\\home")) {
            addRoot((home / L".local\\share\\Steam").wstring());
            addRoot((home / L".steam\\steam").wstring());
        }
    }
    for (const wchar_t* guess : {L"C:\\Program Files (x86)\\Steam", L"C:\\Program Files\\Steam", L"D:\\Steam", L"D:\\SteamLibrary",
                                 L"E:\\SteamLibrary", L"F:\\SteamLibrary", L"G:\\SteamLibrary"})
        addRoot(guess);
    std::vector<std::wstring> libs;
    for (const auto& r : roots) {
        if (!fs::is_directory(r, ec)) continue;
        if (std::find(libs.begin(), libs.end(), r) == libs.end()) libs.push_back(r);
        std::string vdf;
        if (ReadFile(fs::path(r) / L"steamapps\\libraryfolders.vdf", vdf, 4 << 20)) {
            for (const auto& lib : L::SteamLibraries(vdf)) {
                std::wstring w = Wide(L::WinePath(lib));
                std::replace(w.begin(), w.end(), L'/', L'\\');
                if (std::find(libs.begin(), libs.end(), w) == libs.end()) libs.push_back(w);
            }
        }
    }
    std::vector<std::wstring> games;
    for (const auto& lib : libs) {
        std::string acf;
        std::wstring dir = (fs::path(lib) / L"steamapps\\common\\Resident Evil 5").wstring();
        if (ReadFile(fs::path(lib) / L"steamapps\\appmanifest_21690.acf", acf, 1 << 20))
            if (const auto d = L::AcfInstallDir(acf)) dir = (fs::path(lib) / L"steamapps\\common" / Wide(*d)).wstring();
        if (IsGameDir(dir) && std::find(games.begin(), games.end(), dir) == games.end()) games.push_back(dir);
    }
    return games;
}

std::optional<std::string> Engine::LocalHash(const std::string& rel) {
    const fs::path p = Rel(settings.game, rel);
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &a) || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return std::nullopt;
    const std::uint64_t size = (static_cast<std::uint64_t>(a.nFileSizeHigh) << 32) | a.nFileSizeLow;
    const std::uint64_t time = (static_cast<std::uint64_t>(a.ftLastWriteTime.dwHighDateTime) << 32) | a.ftLastWriteTime.dwLowDateTime;
    auto& e = hashes_[p.wstring()];
    if (!e.hash.empty() && e.size == size && e.time == time) return e.hash;
    const auto h = Sha256File(p.wstring());
    if (!h) return std::nullopt;
    e = HashEntry{size, time, *h};
    return h;
}

bool Engine::OurDll(const Catalogue* cat, const std::string& hash) {
    // The lists' `dll` is the server's word: a server someone else controls could name another mod's dinput8.dll, which
    // would then be replaced or taken away without the question. That version's signed manifest must name it too.
    const VersionInfo* v = cat ? cat->ByDll(hash) : nullptr;
    if (!v) return false;
    if (const auto it = confirmedDlls.find(hash); it != confirmedDlls.end()) return it->second;
    std::string error;
    const auto m = FetchManifest(v->version, error);
    if (!m) return false;  // offline or refused: asked again next time
    bool named = false;
    for (const auto& f : m->files)
        if ((f.path == "dinput8.dll" || f.path == "plugins/RogueMercenaries.dll") && f.sha256 == hash) named = true;
    confirmedDlls[hash] = named;
    return named;
}

Installed Engine::ReadInstalled(const Catalogue* cat) {
    Installed in;
    if (!IsGameDir(settings.game)) return in;
    const auto dll = LocalHash("plugins/RogueMercenaries.dll");
    const auto dinput = LocalHash("dinput8.dll");
    // Ours: the plugins copy every package has, or (an install from before it) a dinput8.dll that is one of our versions'.
    // Another mod's dinput8.dll is never taken for ours (nor on the server's word alone: OurDll).
    const bool dinputKnown = dinput && OurDll(cat, *dinput);
    in.any = dll.has_value() || dinputKnown;
    in.dllHash = dll ? *dll : dinputKnown ? *dinput : std::string();
    std::string text;
    const json rec = ReadFile(Rel(settings.game, "RogueMercenaries/launcher.json"), text, 16 << 20) ? json::parse(text, nullptr, false) : json();
    bool recordHolds = false;
    if (rec.is_object()) {
        if (rec.contains("files") && rec["files"].is_array())
            for (const auto& f : rec["files"])
                if (f.is_object()) in.files.push_back({f.value("p", std::string()), f.value("h", std::string())});
        if (rec.contains("packs") && rec["packs"].is_object())
            for (const auto& [id, list] : rec["packs"].items())
                if (list.is_array())
                    for (const auto& f : list)
                        if (f.is_object()) in.packs[id].push_back({f.value("p", std::string()), f.value("h", std::string())});
        // The record holds while the mod's DLL is still the one it wrote (a ZIP copied over since: by hand).
        for (const auto& f : in.files)
            if (f.path == "plugins/RogueMercenaries.dll" && dll && *dll == f.sha256) recordHolds = true;
        if (recordHolds) {
            in.version = rec.value("version", std::string());
            in.channel = rec.value("channel", std::string());
            in.sw.unlocked = rec.value("unlocked", false);
            in.sw.plugin = rec.value("plugin", false);
            in.sw.fanMaps = rec.value("fanmaps", false);
        }
    }
    if (!recordHolds) {
        in.byHand = in.any;
        if (cat) {
            if (const auto* v = cat->ByDll(in.dllHash)) {
                in.version = v->version;
                in.channel = v->channel;
            }
        }
        std::string adapter, economy;
        if (ReadFile(Rel(settings.game, std::string(L::kAdapterPath)), adapter, 1 << 20))
            in.sw.unlocked = L::AdapterFlag(adapter, "everything_unlocked");
        if (ReadFile(Rel(settings.game, std::string(L::kEconomyPath)), economy, 16 << 20)) in.sw.fanMaps = L::FanMapsOn(economy).value_or(false);
        in.sw.plugin = in.any && !(dinput && !in.dllHash.empty() && *dinput == in.dllHash);
        if (!recordHolds) in.files.clear();
    }
    // Another mod's dinput8.dll: not the one we wrote, nor any of our versions'.
    if (dinput) {
        bool ours = dinputKnown;
        for (const auto& f : in.files)
            if (f.path == "dinput8.dll" && f.sha256 == *dinput) ours = true;
        if (!in.dllHash.empty() && *dinput == in.dllHash) ours = true;
        in.foreignDinput = !ours;
    }
    return in;
}

// ---- the server --------------------------------------------------------------------------------------------------------

static void ReadCatalogue(const json& j, Catalogue& c);  // the lists, the launcher, the packs and the news

std::string Engine::ServerName() const {
    std::string s = Server();
    if (const auto at = s.find("://"); at != std::string::npos) s = s.substr(at + 3);
    return s;
}

Catalogue Engine::FetchCatalogue() {
    Catalogue c;
    net::Reply r = net::Get(Server() + "/api/channels", AuthHeader());
    // No answer at all (a name blocked or not found, a certificate refused, a port shut): the server's other addresses.
    if (r.status == 0 && settings.server.empty())
        for (std::size_t i = 1; i < std::size(kServers) && r.status == 0; ++i) {
            const std::size_t at = (serverAt + i) % std::size(kServers);
            net::Reply other = net::Get(std::string(kServers[at]) + "/api/channels", AuthHeader());
            if (other.status != 0) {
                serverAt = at;
                r = std::move(other);
            }
        }
    if (!r.ok()) {
        c.error = r.status ? "the server answered " + std::to_string(r.status) : r.error;
        return c;
    }
    const json j = json::parse(r.body, nullptr, false);
    if (!j.is_object()) {
        c.error = "the server's answer is not readable";
        return c;
    }
    try {
        ReadCatalogue(j, c);
    } catch (const std::exception&) {  // a field of the wrong kind (nlohmann's value() throws)
        Catalogue none;
        none.error = "the server's answer is not readable";
        return none;
    }
    if (j.contains("you") && j["you"].is_object()) {
        c.signedIn = true;
        c.you = j["you"].value("name", std::string());
        c.isTester = j["you"].value("tester", false);
    } else if (!token.empty()) {
        // The server no longer knows the token (signed out elsewhere, or a year unused): forget it here too.
        ForgetAccount();
    }
    c.loaded = true;
    return c;
}

static void ReadCatalogue(const json& j, Catalogue& c) {
    auto versions = [](const json& list, std::vector<VersionInfo>& out) {
        if (!list.is_array()) return;
        for (const auto& v : list) {
            if (!v.is_object()) continue;
            VersionInfo i;
            i.version = v.value("version", std::string());
            i.channel = v.value("channel", std::string());
            i.date = Local(v.value("date", std::string()));
            i.dll = v.value("dll", std::string());
            i.files = v.value("files", 0);
            i.bytes = v.value("bytes", std::uint64_t{0});
            if (v.contains("notes") && v["notes"].is_array())
                for (const auto& n : v["notes"])
                    if (n.is_string()) i.notes.push_back(n.get<std::string>());
            if (rm::launcher::ParseVersion(i.version)) out.push_back(std::move(i));
        }
        std::sort(out.begin(), out.end(), [](const VersionInfo& a, const VersionInfo& b) { return L::CompareVersions(a.version, b.version) > 0; });
    };
    versions(j.value("public", json::array()), c.pub);
    versions(j.value("tester", json::array()), c.tester);
    c.testerCount = j.value("testerCount", 0);
    if (j.contains("launcher") && j["launcher"].is_object()) {
        const auto& l = j["launcher"];
        c.launcherVersion = l.value("version", std::string());
        c.launcherHash = l.value("h", std::string());
        c.launcherSize = l.value("s", std::uint64_t{0});
        c.launcherPacked = l.value("z", std::uint64_t{0});
        c.launcherSig = l.value("sig", std::string());
    }
    if (j.contains("mods") && j["mods"].is_array()) {
        for (const auto& m : j["mods"]) {
            if (!m.is_object()) continue;
            Pack p;
            p.id = m.value("id", std::string());
            p.name = m.value("name", std::string());
            p.title = m.value("title", p.name);
            p.author = m.value("author", std::string());
            p.url = m.value("url", std::string());
            p.folder = m.value("folder", std::string());
            p.sig = m.value("sig", std::string());
            if (m.contains("guns") && m["guns"].is_array())
                for (const auto& g : m["guns"])
                    if (g.is_string()) p.guns.push_back(g.get<std::string>());
            if (m.contains("kinds") && m["kinds"].is_array())
                for (const auto& k : m["kinds"])
                    if (k.is_string()) p.kinds.push_back(k.get<std::string>());
            bool safe = L::SafePath(p.folder) && p.folder.rfind(std::string(L::kModsPrefix), 0) == 0;
            if (m.contains("files") && m["files"].is_array())
                for (const auto& f : m["files"]) {
                    PackFile pf{f.value("p", std::string()), f.value("h", std::string()), f.value("s", std::uint64_t{0}), f.value("z", std::uint64_t{0})};
                    if (pf.p.find('/') != std::string::npos || !L::SafePath(p.folder + "/" + pf.p) || !L::IsSha256(pf.h)) safe = false;
                    p.files.push_back(pf);
                }
            // Only a pack publish.py signed: its folder and every file's name, hash and size, as listed.
            std::vector<rm::launcher::SignedFile> signedFiles;
            for (const auto& f : p.files) signedFiles.push_back({f.p, f.h, f.s});
            if (safe && !p.files.empty() && rm::launcher::VerifySignature(rm::launcher::PackSigned(p.id, p.folder, signedFiles), p.sig))
                c.packs.push_back(std::move(p));
        }
    }
    if (j.contains("news") && j["news"].is_array())
        for (const auto& n : j["news"])
            if (n.is_object()) c.news.push_back({n.value("text", std::string()), Local(n.value("at", std::string())), n.value("url", std::string())});
}

std::optional<L::Manifest> Engine::FetchManifest(const std::string& version, std::string& error) {
    if (!L::ParseVersion(version)) {
        error = "not a version";
        return std::nullopt;
    }
    const net::Reply r = net::Get(Server() + "/api/version/" + version, AuthHeader());
    if (r.status == 401 || r.status == 403) {
        error = "tester builds are for Beta Testers: sign in with Discord";
        return std::nullopt;
    }
    if (!r.ok()) {
        error = r.status ? "the server answered " + std::to_string(r.status) : r.error;
        return std::nullopt;
    }
    // The bytes publish.py signed, as they came: a server (or a name) someone else controls cannot hand out its own list.
    if (!rm::launcher::VerifySignature(r.body, r.signature)) {
        error = "the server's list for " + version + " is not signed by Rogue Mercenaries";
        return std::nullopt;
    }
    auto m = L::ParseManifest(r.body, &error);
    if (m && m->version != version) {
        error = "the server sent another version";
        return std::nullopt;
    }
    return m;
}

PlanInfo Engine::MakePlan(const L::Manifest& m, const L::Switches& sw, const Installed& inst) {
    PlanInfo out;
    if (!IsGameDir(settings.game)) {
        out.error = "no game folder";
        return out;
    }
    const auto target = L::FilesFor(m, sw);
    std::vector<L::Owned> owned = inst.files;
    // A by-hand install of ours: its dinput8.dll is ours to take away for the plugin layout.
    if (owned.empty() && !inst.foreignDinput)
        if (const auto d = LocalHash("dinput8.dll")) owned.push_back({"dinput8.dll", *d});
    out.plan = L::MakePlan(target, [this](const std::string& p) { return LocalHash(p); }, owned, Cached());
    out.files = target.size();
    out.ok = true;
    return out;
}

Result Engine::CheckIn(const Installed& inst) {
    if (token.empty()) return {false, "not signed in"};
    const json body = {{"version", inst.version}, {"channel", inst.channel}, {"unlocked", inst.sw.unlocked}, {"plugin", inst.sw.plugin},
                       {"fanmaps", inst.sw.fanMaps}, {"launcher", RL_VERSION}, {"system", UnderWine() ? "wine" : "windows"}};
    const net::Reply r = net::Request("POST", Server() + "/api/hello", AuthHeader() + "Content-Type: application/json\r\n", body.dump());
    return {r.ok(), r.ok() ? "" : r.error};
}

Result Engine::Logout() {
    if (!token.empty()) net::Request("POST", Server() + "/api/logout", AuthHeader() + "Content-Type: application/json\r\n", "{}");
    ForgetAccount();
    return {true, "Signed out."};
}

std::string Engine::NewNonce() const {
    unsigned char b[16] = {};
    BCryptGenRandom(nullptr, b, sizeof(b), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    static const char* kHex = "0123456789abcdef";
    std::string s;
    for (unsigned char c : b) {
        s += kHex[c >> 4];
        s += kHex[c & 15];
    }
    return s;
}

std::string Engine::SignInUrl(const std::string& nonce) const { return Server() + "/login/start?n=" + nonce; }

int Engine::PollSignIn(const std::string& nonce, std::string& error) {
    const net::Reply r = net::Get(Server() + "/api/login/poll?n=" + nonce);
    if (r.status == 202) return 0;
    if (r.status == 200) {
        const json j = json::parse(r.body, nullptr, false);
        if (j.is_object() && j.value("token", std::string()).size() == 64) {
            token = j["token"].get<std::string>();
            name = j.value("name", std::string("Player"));
            SaveAccount();
            return 1;
        }
        error = "the sign-in came back unreadable";
        return -1;
    }
    if (r.status == 0) return 0;  // offline for a moment: keep waiting
    error = "the sign-in expired: try again";
    return -1;
}

// ---- downloads and the cache -------------------------------------------------------------------------------------------

std::wstring Engine::CacheFile(const std::string& h) const { return (fs::path(dataDir) / L"cache" / Wide(h)).wstring(); }

std::set<std::string> Engine::Cached() const {
    std::set<std::string> out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(fs::path(dataDir) / L"cache", ec)) {
        const std::string n = Utf8(e.path().filename().wstring());
        if (L::IsSha256(n)) out.insert(n);
    }
    return out;
}

void Engine::PruneCache(const std::set<std::string>& keep) const {
    // What the installed version and switches use stays (switching back costs nothing); the rest goes after 30 days.
    std::error_code ec;
    const auto now = fs::file_time_type::clock::now();
    for (const auto& e : fs::directory_iterator(fs::path(dataDir) / L"cache", ec)) {
        const std::string n = Utf8(e.path().filename().wstring());
        if (keep.count(n)) continue;
        const auto age = now - e.last_write_time(ec);
        if (ec || age > std::chrono::hours(24 * 30) || !L::IsSha256(n)) fs::remove(e.path(), ec);
    }
}

bool Engine::ReadBlob(const std::string& h, std::uint64_t packed, std::uint64_t size, std::string& out) const {
    std::string raw;
    if (!ReadFile(CacheFile(h), raw)) return false;
    if (packed) {
        std::vector<std::uint8_t> bytes;
        if (!rm::ZlibInflate(reinterpret_cast<const std::uint8_t*>(raw.data()), raw.size(), bytes, static_cast<std::size_t>(size) + 1)) return false;
        out.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    } else {
        out = std::move(raw);
    }
    return out.size() == size && Sha256(out.data(), out.size()) == h;
}

bool Engine::FetchBlob(const std::string& h, std::uint64_t size, std::uint64_t packed, const Progress& p, std::uint64_t& done, std::uint64_t total,
                       std::string& error) {
    std::error_code ec;
    fs::create_directories(fs::path(dataDir) / L"cache", ec);
    const std::wstring part = CacheFile(h) + L".part";
    const std::uint64_t base = done;
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (p.Cancelled()) { error = "stopped"; return false; }
        int status = 0;
        const bool got = net::Download(Server() + "/blob/" + h, AuthHeader(), part,
                                       [&](std::uint64_t n) {
                                           done = base + n;
                                           p("Downloading", total ? static_cast<double>(done) / static_cast<double>(total) : 0.0,
                                             Megabytes(done) + " of " + Megabytes(total));
                                       },
                                       p.cancel, error, &status);
        if (got) {
            MoveFileExW(part.c_str(), CacheFile(h).c_str(), MOVEFILE_REPLACE_EXISTING);
            std::string check;
            if (ReadBlob(h, packed, size, check)) {
                done = base + (packed ? packed : size);
                return true;
            }
            fs::remove(CacheFile(h), ec);
            error = "a download came in broken";
        }
        if (status == 401 || status == 403) {
            error = "tester builds are for Beta Testers: sign in with Discord";
            return false;
        }
        if (error == "stopped") return false;
        done = base;
        Sleep(1000 * (attempt + 1));
    }
    return false;
}

// ---- installing --------------------------------------------------------------------------------------------------------

Result Engine::WriteRecord(const std::string& version, const std::string& channel, const L::Switches& sw, const std::vector<L::FileEntry>& files,
                           const Installed& inst) {
    json list = json::array();
    for (const auto& f : files) list.push_back({{"p", f.path}, {"h", f.sha256}});
    json packs = json::object();
    for (const auto& [id, owned] : inst.packs) {
        json l = json::array();
        for (const auto& o : owned) l.push_back({{"p", o.path}, {"h", o.sha256}});
        packs[id] = l;
    }
    const json rec = {{"schema", 1}, {"version", version}, {"channel", channel}, {"unlocked", sw.unlocked}, {"plugin", sw.plugin},
                      {"fanmaps", sw.fanMaps}, {"at", NowIso()}, {"launcher", RL_VERSION}, {"files", list}, {"packs", packs}};
    if (!WriteFileAtomic(Rel(settings.game, "RogueMercenaries/launcher.json"), rec.dump(1) + "\n")) return {false, "launcher.json could not be written"};
    return {true, ""};
}

bool Engine::CopyProgress(const std::string& why, const std::wstring& spare) {
    // The mod's progress files (profile.json, profile.unlocked.json, season.json, the menus' settings, ...): its folder's
    // own .json and .txt files, small ones, not its .bak copies.
    const fs::path src = ModDataDir();
    std::error_code ec;
    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(src, ec)) {
        if (!e.is_regular_file()) continue;
        const std::wstring ext = e.path().extension().wstring();
        if ((_wcsicmp(ext.c_str(), L".json") == 0 || _wcsicmp(ext.c_str(), L".txt") == 0) && e.file_size(ec) < 8u << 20) files.push_back(e.path());
    }
    if (files.empty()) return false;
    const fs::path root = fs::path(dataDir) / L"progress";
    // Nothing changed since the last copy: no new one.
    auto dirs = SubDirs(root);
    std::sort(dirs.begin(), dirs.end());
    if (!dirs.empty()) {
        bool same = true;
        for (const auto& f : files) {
            const auto a = Sha256File(f.wstring()), b = Sha256File((dirs.back() / f.filename()).wstring());
            if (!a || !b || *a != *b) { same = false; break; }
        }
        if (same) return false;
    }
    const fs::path dir = root / Wide(Stamp());
    fs::create_directories(dir, ec);
    for (const auto& f : files) fs::copy_file(f, dir / f.filename(), fs::copy_options::overwrite_existing, ec);
    WriteFileAtomic(dir / L"copy.info", json{{"at", NowIso()}, {"why", why}, {"files", files.size()}}.dump());
    dirs.push_back(dir);
    Trim(dirs, 10, spare);
    return true;
}

std::vector<ProgressCopy> Engine::ProgressCopies() const {
    std::vector<ProgressCopy> out;
    for (const auto& d : SubDirs(fs::path(dataDir) / L"progress")) {
        std::string text;
        const json j = ReadFile(d / L"copy.info", text, 64 * 1024) ? json::parse(text, nullptr, false) : json();
        ProgressCopy c{d.wstring(), j.is_object() ? Local(j.value("at", std::string())) : Utf8(d.filename().wstring()),
                       j.is_object() ? j.value("why", std::string()) : std::string(), j.is_object() ? j.value("files", std::size_t{0}) : 0};
        out.push_back(c);
    }
    std::sort(out.begin(), out.end(), [](const ProgressCopy& a, const ProgressCopy& b) { return a.dir > b.dir; });
    return out;
}

Result Engine::RestoreProgress(const ProgressCopy& c) {
    if (checkRunning && GameRunning()) return {false, "Close Resident Evil 5 first."};
    std::error_code ec;
    std::vector<std::pair<fs::path, std::string>> files;
    for (const auto& e : fs::directory_iterator(c.dir, ec)) {
        if (!e.is_regular_file() || e.path().filename() == L"copy.info") continue;
        std::string data;
        if (!ReadFile(e.path(), data, 8u << 20)) return {false, "That copy cannot be read: nothing was changed."};
        files.emplace_back(e.path().filename(), std::move(data));
    }
    if (files.empty()) return {false, "That copy is empty: nothing was changed."};
    CopyProgress("before putting back the copy of " + c.at, c.dir);
    std::size_t failed = 0;
    for (const auto& [file, data] : files)
        if (!WriteFileAtomic(fs::path(ModDataDir()) / file, data)) ++failed;
    if (failed) return {false, std::to_string(failed) + " of " + std::to_string(files.size()) + " file(s) could not be put back (is the game running?)."};
    return {true, "Progress put back as it was on " + c.at + "."};
}

Result Engine::Install(const L::Manifest& m, const L::Switches& sw, const Installed& inst, const Progress& p) {
    if (!IsGameDir(settings.game)) return {false, "Pick the game folder first."};
    if (checkRunning && GameRunning()) return {false, "Close Resident Evil 5 first: its files are in use."};
    L::Switches use = sw;
    if (!m.fanMaps) use.fanMaps = false;
    p("Checking your files", 0.0);
    PlanInfo pi = MakePlan(m, use, inst);
    if (!pi.ok) return {false, pi.error};
    const auto& plan = pi.plan;
    const auto target = L::FilesFor(m, use);

    // 1. Downloads, into the cache: nothing in the game folder changes until every file is here.
    std::uint64_t done = 0;
    std::set<std::string> fetched;
    for (const auto& f : plan.fetch) {
        if (fetched.count(f.sha256)) continue;
        std::string error;
        if (!FetchBlob(f.sha256, f.size, f.packed, p, done, plan.fetchBytes, error)) return {false, "The download stopped: " + error + "."};
        fetched.insert(f.sha256);
    }

    // 2. The progress files and the files this install replaces, kept.
    p("Keeping a copy of your progress", 1.0);
    CopyProgress("before installing " + m.version);
    const std::string stamp = Stamp();
    const fs::path backup = fs::path(dataDir) / L"backups" / Wide(stamp);
    std::vector<std::string> saved, created;
    std::error_code ec;
    auto keep = [&](const std::string& rel) {
        const fs::path src = Rel(settings.game, rel);
        if (!fs::is_regular_file(src, ec)) {
            created.push_back(rel);
            return true;
        }
        const fs::path dst = backup / L"files" / fs::path(Rel(L"", rel)).relative_path();
        fs::create_directories(dst.parent_path(), ec);
        if (!fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec)) return false;
        saved.push_back(rel);
        return true;
    };
    std::vector<L::FileEntry> writes = plan.fetch;
    writes.insert(writes.end(), plan.copy.begin(), plan.copy.end());
    for (const auto& f : writes)
        if (!keep(f.path)) return {false, "A backup of " + f.path + " could not be made: nothing was changed."};
    for (const auto& r : plan.remove)
        if (!keep(r)) return {false, "A backup of " + r + " could not be made: nothing was changed."};
    keep("RogueMercenaries/launcher.json");
    const json info = {{"at", NowIso()}, {"from", inst.version.empty() ? std::string(inst.any ? "a by-hand install" : "nothing") : inst.version},
                       {"to", m.version}, {"saved", saved}, {"created", created}};
    if (!WriteFileAtomic(backup / L"backup.json", info.dump(1))) {
        fs::remove_all(backup, ec);
        return {false, "The backup could not be written: nothing was changed."};
    }

    // 3. The files written; a failure puts back what was there.
    std::size_t i = 0;
    auto undo = [&](const std::string& why) {
        const Result back = PutBackOne(backup, Progress{});
        if (!back.ok)
            return Result{false, why + " " + back.message + " Close Resident Evil 5, then TOOLS > PUT BACK (the newest) or REPAIR."};
        fs::remove_all(backup, ec);  // the folder is as it was: this backup holds nothing more
        hashes_.clear();
        return Result{false, why + " Everything was put back as it was."};
    };
    for (const auto& f : writes) {
        if (p.Cancelled()) return undo("Stopped.");
        p("Installing", writes.empty() ? 1.0 : static_cast<double>(++i) / static_cast<double>(writes.size()), f.path);
        std::string data;
        if (!ReadBlob(f.sha256, f.packed, f.size, data)) return undo("A downloaded file is broken (" + f.path + ").");
        if (!WriteFileAtomic(Rel(settings.game, f.path), data)) return undo("Could not write " + f.path + " (is the game running?).");
    }
    for (const auto& r : plan.remove) fs::remove(Rel(settings.game, r), ec);

    // 4. What was installed, for the next update, PUT BACK and the desk.
    Installed now = inst;
    if (const Result rec = WriteRecord(m.version, m.channel, use, target, now); !rec.ok) return undo(rec.message);
    Trim(SubDirs(fs::path(dataDir) / L"backups"), 3);  // only once this install went in: a failed one pushes none out
    std::set<std::string> keepCache;
    for (const auto& f : target) keepCache.insert(f.sha256);
    PruneCache(keepCache);
    for (const auto& f : target) hashes_.erase(Rel(settings.game, f.path).wstring());
    std::string what = "Rogue Mercenaries " + m.version + " is installed";
    if (use.unlocked) what += ", everything unlocked";
    if (use.plugin) what += ", as a plugin";
    if (use.fanMaps) what += ", fan-made maps on";
    return {true, what + "."};
}

std::vector<Backup> Engine::Backups() const {
    std::vector<Backup> out;
    for (const auto& d : SubDirs(fs::path(dataDir) / L"backups")) {
        std::string text;
        const json j = ReadFile(d / L"backup.json", text, 4 << 20) ? json::parse(text, nullptr, false) : json();
        if (!j.is_object()) continue;
        out.push_back(Backup{d.wstring(), Local(j.value("at", std::string())), j.value("from", std::string()), j.value("to", std::string()),
                             j.value("saved", json::array()).size()});
    }
    std::sort(out.begin(), out.end(), [](const Backup& a, const Backup& b) { return a.dir > b.dir; });
    return out;
}

Result Engine::PutBack(const Backup& b, const Progress& p) {
    if (checkRunning && GameRunning()) return {false, "Close Resident Evil 5 first."};
    // The installs after this one first, newest first: each backup holds the files as they were before its own install.
    std::vector<fs::path> chain;
    for (const auto& d : SubDirs(fs::path(dataDir) / L"backups"))
        if (d.wstring() >= b.dir) chain.push_back(d);
    std::sort(chain.rbegin(), chain.rend());
    if (chain.empty() || chain.back().wstring() != b.dir) return {false, "That backup is gone."};
    Result last{true, ""};
    for (const auto& d : chain) {
        last = PutBackOne(d, p);
        if (!last.ok) return last;
    }
    std::error_code ec;
    for (const auto& d : chain) fs::remove_all(d, ec);  // the folder is as it was before them: they hold nothing more
    if (chain.size() > 1) last.message += " (" + std::to_string(chain.size()) + " installs undone, newest first)";
    return last;
}

Result Engine::PutBackOne(const fs::path& dir, const Progress& p) {
    const Backup b{dir.wstring(), "", "", "", 0};
    std::string text;
    const json j = ReadFile(fs::path(b.dir) / L"backup.json", text, 4 << 20) ? json::parse(text, nullptr, false) : json();
    if (!j.is_object()) return {false, "That backup cannot be read."};
    std::error_code ec;
    std::size_t n = 0, failed = 0;
    const auto saved = j.value("saved", json::array());
    for (const auto& s : saved) {
        if (!s.is_string() || !L::SafePath(s.get<std::string>())) continue;
        const std::string rel = s.get<std::string>();
        p("Putting back", saved.empty() ? 1.0 : static_cast<double>(++n) / static_cast<double>(saved.size()), rel);
        std::string data;
        if (!ReadFile(fs::path(b.dir) / L"files" / fs::path(Rel(L"", rel)).relative_path(), data) || !WriteFileAtomic(Rel(settings.game, rel), data))
            ++failed;
    }
    for (const auto& c : j.value("created", json::array()))
        if (c.is_string() && L::SafePath(c.get<std::string>())) fs::remove(Rel(settings.game, c.get<std::string>()), ec);
    hashes_.clear();
    if (failed) return {false, std::to_string(failed) + " file(s) could not be put back (is the game running?)."};
    return {true, "Put back: the game folder is as it was before " + j.value("to", std::string("that install")) + " went in."};
}

// ---- weapon packs ------------------------------------------------------------------------------------------------------

std::vector<int> Engine::PackStates(const std::vector<Pack>& packs, const Installed& inst) const {
    // The mod finds a pack's files by name and size anywhere in its mods folder: one walk of it, then each pack looked up.
    std::error_code ec;
    std::set<std::pair<std::wstring, std::uint64_t>> seen;
    const fs::path mods = Rel(settings.game, "RogueMercenaries/mods");
    std::size_t walked = 0;
    for (auto it = fs::recursive_directory_iterator(mods, fs::directory_options::skip_permission_denied, ec); !ec && it != fs::end(it) && walked < 200000;
         it.increment(ec), ++walked) {
        if (!it->is_regular_file(ec)) continue;
        std::wstring n = it->path().filename().wstring();
        CharLowerBuffW(n.data(), static_cast<DWORD>(n.size()));
        seen.insert({n, it->file_size(ec)});
    }
    std::vector<int> out;
    for (const auto& pack : packs) {
        int state = 0;
        if (inst.packs.count(pack.id)) {
            bool all = true;
            for (const auto& f : pack.files)
                if (!fs::is_regular_file(Rel(settings.game, pack.folder + "/" + f.p), ec)) all = false;
            if (all) state = 2;
        }
        if (state == 0) {
            bool all = !pack.files.empty();
            for (const auto& f : pack.files) {
                std::wstring n = Wide(f.p);
                CharLowerBuffW(n.data(), static_cast<DWORD>(n.size()));
                if (!seen.count({n, f.s})) all = false;
            }
            if (all) state = 1;
        }
        out.push_back(state);
    }
    return out;
}

Result Engine::InstallPack(const Pack& pack, const Progress& p) {
    if (!IsGameDir(settings.game)) return {false, "Pick the game folder first."};
    if (checkRunning && GameRunning()) return {false, "Close Resident Evil 5 first."};
    std::uint64_t done = 0;
    const std::uint64_t total = pack.Bytes();
    const auto cached = Cached();
    for (const auto& f : pack.files) {
        std::string error;
        if (!cached.count(f.h) && !FetchBlob(f.h, f.s, f.z, p, done, total, error)) return {false, "The download stopped: " + error + "."};
    }
    Installed inst = ReadInstalled(nullptr);
    auto& owned = inst.packs[pack.id];
    owned.clear();
    for (const auto& f : pack.files) {
        std::string data;
        if (!ReadBlob(f.h, f.z, f.s, data)) return {false, "A downloaded file is broken."};
        const std::string rel = pack.folder + "/" + f.p;
        if (!WriteFileAtomic(Rel(settings.game, rel), data)) return {false, "Could not write " + rel + "."};
        owned.push_back({rel, f.h});
    }
    // The record keeps the version's lines as they were; only the packs change.
    std::string text;
    json rec = ReadFile(Rel(settings.game, "RogueMercenaries/launcher.json"), text, 16 << 20) ? json::parse(text, nullptr, false) : json::object();
    if (!rec.is_object()) rec = json::object();
    json l = json::array();
    for (const auto& o : owned) l.push_back({{"p", o.path}, {"h", o.sha256}});
    rec["packs"][pack.id] = l;
    WriteFileAtomic(Rel(settings.game, "RogueMercenaries/launcher.json"), rec.dump(1) + "\n");
    for (const auto& f : pack.files) {
        std::error_code ec;
        fs::remove(CacheFile(f.h), ec);  // big, and kept in the game folder now
    }
    return {true, pack.title + " is installed: its guns turn up in your runs."};
}

Result Engine::RemovePack(const Pack& pack) {
    if (checkRunning && GameRunning()) return {false, "Close Resident Evil 5 first."};
    std::string text;
    json rec = ReadFile(Rel(settings.game, "RogueMercenaries/launcher.json"), text, 16 << 20) ? json::parse(text, nullptr, false) : json::object();
    if (!rec.is_object() || !rec.contains("packs") || !rec["packs"].contains(pack.id)) return {false, "The launcher did not install that pack."};
    std::error_code ec;
    for (const auto& f : rec["packs"][pack.id]) {
        const std::string rel = f.value("p", std::string());
        if (!L::SafePath(rel)) continue;
        if (const auto h = Sha256File(Rel(settings.game, rel).wstring()); h && *h == f.value("h", std::string())) fs::remove(Rel(settings.game, rel), ec);
    }
    rec["packs"].erase(pack.id);
    WriteFileAtomic(Rel(settings.game, "RogueMercenaries/launcher.json"), rec.dump(1) + "\n");
    return {true, pack.title + " is removed."};
}

// ---- logs --------------------------------------------------------------------------------------------------------------

std::wstring Engine::CrashSince(std::int64_t sinceUnix) const {
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(fs::path(ModDataDir()) / L"logs", ec)) {
        const std::wstring n = e.path().filename().wstring();
        if (n.rfind(L"crash-", 0) != 0 || e.path().extension() != L".dmp") continue;
        const auto t = std::chrono::duration_cast<std::chrono::seconds>(e.last_write_time(ec).time_since_epoch()).count();
        // file_time_type counts from 1601 on Windows.
        const std::int64_t unix = static_cast<std::int64_t>(t) - 11644473600LL;
        if (unix >= sinceUnix) return e.path().wstring();
    }
    return {};
}

Result Engine::SendLogs(const Installed& inst, std::string& code) {
    namespace S = rmre5::sendlogs;
    const fs::path logs = fs::path(ModDataDir()) / L"logs";
    std::error_code ec;
    if (!fs::is_directory(logs, ec)) return {false, "There are no logs yet: play once first."};
    // The Windows user names out of the paths, as the game's own SEND LOGS does.
    std::vector<std::string> users;
    if (const std::string u = S::UserFromProfile(Utf8(KnownFolder(FOLDERID_Profile))); !u.empty()) users.push_back(u);
    wchar_t account[256] = {};
    DWORD size = 256;
    if (GetUserNameW(account, &size)) {
        const std::string a = Utf8(account);
        if (std::find(users.begin(), users.end(), a) == users.end()) users.push_back(a);
    }
    std::vector<S::Part> parts;
    std::vector<std::string> notes, dumps;
    for (const auto& e : fs::directory_iterator(logs, ec)) {
        if (!e.is_regular_file()) continue;
        const std::string n = Utf8(e.path().filename().wstring());
        const std::wstring ext = e.path().extension().wstring();
        if (ext == L".dmp") { dumps.push_back(n); continue; }
        if (ext != L".log" && ext != L".jsonl" && ext != L".txt") continue;
        if (S::Forbidden(n)) continue;
        std::string data;
        if (!ReadFile(e.path(), data, 64ull << 20)) { notes.push_back("logs/" + n + ": unreadable or over 64 MB"); continue; }
        for (const auto& u : users) data = S::Scrub(data, u);
        parts.push_back({"logs/" + n, std::move(data)});
    }
    std::string prevHead, head;
    ReadFile(logs / L"adapter.prev.log", prevHead, 64ull << 20);
    ReadFile(logs / L"adapter.log", head, 64ull << 20);
    const std::string pick = S::PickCrashDump(dumps, prevHead.substr(0, 4096), head.substr(0, 4096));
    if (!pick.empty() && S::ScrubbableNames(users)) {
        std::string data;
        if (ReadFile(logs / Wide(pick), data, 32ull << 20)) {
            S::ScrubBytes(data, users, {token});
            parts.push_back({"logs/" + pick, std::move(data)});
        }
    }
    for (const char* rel : {"RogueMercenaries/adapter.json", "RogueMercenaries/launcher.json"}) {
        std::string data;
        if (ReadFile(Rel(settings.game, rel), data, 16 << 20)) {
            for (const auto& u : users) data = S::Scrub(data, u);
            parts.push_back({std::string("configs/") + fs::path(rel).filename().string(), std::move(data)});
        }
    }
    for (std::string& n : S::FitToCap(parts, S::kCapBytes - 64 * 1024)) notes.push_back(std::move(n));

    // The install's id: the game's own (install_id.txt), made here when the game has not made one yet.
    std::string id;
    ReadFile(fs::path(ModDataDir()) / L"install_id.txt", id, 1024);
    while (!id.empty() && (id.back() == '\n' || id.back() == '\r' || id.back() == ' ')) id.pop_back();
    if (!S::ValidUuid(id)) {
        std::uint8_t r[16] = {};
        BCryptGenRandom(nullptr, r, sizeof(r), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
        id = S::Uuid(r);
        WriteFileAtomic(fs::path(ModDataDir()) / L"install_id.txt", id + "\n");
    }
    S::Meta meta;
    meta.install = id;
    meta.steam = name;
    meta.version = inst.version;
    meta.dll = inst.dllHash.substr(0, 16);
    meta.kind = S::kButton;
    meta.ended = "sent from Rogue Launcher " RL_VERSION;
    meta.at = NowIso();
    std::string summary = "Rogue Mercenaries logs, sent from Rogue Launcher " RL_VERSION "\nversion: " + inst.version + " (" + inst.channel + ")" +
                          (inst.byHand ? ", installed by hand" : "") + "\nunlocked: " + (inst.sw.unlocked ? "yes" : "no") +
                          ", plugin: " + (inst.sw.plugin ? "yes" : "no") + ", fan maps: " + (inst.sw.fanMaps ? "yes" : "no") +
                          "\nsystem: " + (UnderWine() ? "Steam Deck / Wine" : "Windows") + "\n";
    if (!notes.empty()) {
        summary += "\nleft out or cut:\n";
        for (const auto& n : notes) summary += "  " + n + "\n";
    }
    for (const auto& u : users) summary = S::Scrub(summary, u);
    parts.insert(parts.begin(), {"meta.json", S::MetaText(S::MetaJson(meta))});
    parts.insert(parts.begin(), {"summary.txt", summary});
    std::vector<rm::ZipEntry> entries;
    for (auto& p : parts) entries.push_back(rm::ZipEntry{std::move(p.name), std::move(p.data)});
    const fs::path zip = fs::path(dataDir) / L"logs-upload.zip";
    if (!rm::WriteStoredZip(zip, entries).ok()) return {false, "The logs could not be packed."};
    std::string body;
    ReadFile(zip, body, 16ull << 20);
    fs::remove(zip, ec);
    const std::string host = std::string("https://") + rm::leaderboard::kHost + S::kUploadPath;
    const net::Reply r = net::Request("POST", host,
                                      std::string("Content-Type: application/zip\r\nAccept: application/json\r\napikey: ") +
                                          rm::leaderboard::kPublishableKey + "\r\nx-rm-meta: " + S::Base64(S::MetaText(S::MetaJson(meta))) + "\r\n",
                                      body, 120000);
    const S::Reply reply = S::ReadReply(r.status, r.body, r.error);
    if (reply.answer == S::Answer::Sent) {
        code = reply.code;
        return {true, "Logs sent. Say the code " + reply.code + " on Discord, with what happened."};
    }
    return {false, "The logs were not sent: " + reply.why + "."};
}

// ---- the launcher itself -----------------------------------------------------------------------------------------------

bool Engine::LauncherIsSigned(const Catalogue& cat) {
    return rm::launcher::VerifySignature(rm::launcher::LauncherSigned(cat.launcherVersion, cat.launcherHash, cat.launcherSize), cat.launcherSig);
}

bool Engine::SelfUpdate(const Catalogue& cat, const Progress& p, std::string& error) {
    if (cat.launcherVersion.empty() || !L::IsNewer(cat.launcherVersion, RL_VERSION) || !L::IsSha256(cat.launcherHash)) return false;
    // Only an exe publish.py signed: its version, hash and size. The hash is checked again once the file is here.
    if (!LauncherIsSigned(cat)) {
        error = "the server's new launcher is not signed by Rogue Mercenaries: download it from " + std::string(kNexusPage);
        return false;
    }
    wchar_t self[MAX_PATH * 2] = {};
    GetModuleFileNameW(nullptr, self, MAX_PATH * 2);
    std::uint64_t done = 0;
    if (!FetchBlob(cat.launcherHash, cat.launcherSize, cat.launcherPacked, p, done, cat.launcherPacked ? cat.launcherPacked : cat.launcherSize, error))
        return false;
    std::string data;
    if (!ReadBlob(cat.launcherHash, cat.launcherPacked, cat.launcherSize, data)) {
        error = "the new launcher came in broken";
        return false;
    }
    const std::wstring me = self, fresh = me + L".new", old = me + L".old";
    if (!WriteFileAtomic(fresh, data)) {
        error = "the launcher's folder cannot be written: download the new one from " + std::string(kNexusPage);
        return false;
    }
    DeleteFileW(old.c_str());
    if (!MoveFileExW(me.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING) || !MoveFileExW(fresh.c_str(), me.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        MoveFileExW(old.c_str(), me.c_str(), MOVEFILE_REPLACE_EXISTING);
        error = "the launcher could not replace itself";
        return false;
    }
    std::error_code ec;
    fs::remove(CacheFile(cat.launcherHash), ec);
    return true;
}

}  // namespace rl
