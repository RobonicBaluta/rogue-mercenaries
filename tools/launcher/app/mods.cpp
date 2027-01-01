// Rogue Launcher's MODS tabs: costumes, enemy mods, Project Bingo and Enhanced Movement from their makers' own pages (desk
// costume-mods-inside; the user, 2026-12-25: "add them directly on the launcher to get from nexus, but not from us, since
// its going to be a very large size"; their answers on https://claude.ai/artifact/JNqHNU4CrvbPKDQhx33U4g). Nexus lets no
// program download for a free account, so GET opens the file on its page in the player's browser and the launcher
// catches what arrives in their Downloads folder: it unpacks it beside the download's drop folder (the game's own ZIP,
// RAR and 7z readers, or Windows' tar first, as the game), checks it against the configs' files, then moves the download
// in with its folder and the game's .rm-unpacked note, so the game takes it as unpacked. Nothing passes through our server.

#include <windows.h>
#include <shlobj.h>
#include <wincrypt.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <set>
#include <filesystem>
#include <fstream>

#include "engine.h"
#include "mod_extract.h"
#include "mod_file_scan.h"
#include "mod_unpack.h"
#include "movement_files.h"
#include "net.h"
#include "rm/common.h"
#include "rm/zip.h"
#include "version.h"

namespace fs = std::filesystem;
namespace M = rm::moddl;
namespace mf = rmre5::modfiles;
namespace mu = rmre5::modunpack;

namespace rl {

namespace {

constexpr const char* kModsRel = "RogueMercenaries/mods/";
constexpr const wchar_t* kNote = L"PUT THE DOWNLOAD HERE.txt";  // scripts/mod_folders.py's note in each drop folder
constexpr const char* kInGame = "nativePC_MT/Image/Archive/";      // the game's own archives (a costume Fluffy put in)

std::string BaseName(const std::string& rel) {
    const std::size_t slash = rel.find_last_of('/');
    return slash == std::string::npos ? rel : rel.substr(slash + 1);
}

fs::path Below(const std::wstring& root, const std::string& rel) {
    std::wstring w = Wide(rel);
    std::replace(w.begin(), w.end(), L'/', L'\\');
    return fs::path(root) / w;
}

bool ReadText(const fs::path& p, std::string& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

std::string LowerText(std::string s) { return mf::LowerAscii(std::move(s)); }

// A file's path from `root`, '/' between parts.
std::string RelText(const fs::path& root, const fs::path& file) {
    std::string s = rm::PathText(mf::PlainPath(file).lexically_normal().lexically_relative(mf::PlainPath(root).lexically_normal()));
    std::replace(s.begin(), s.end(), '\\', '/');
    return s;
}

std::vector<M::FileSeen> FilesBelow(const fs::path& root, int depth = -1) {
    std::vector<M::FileSeen> out;
    std::error_code ec;
    if (!fs::is_directory(root, ec)) return out;
    mf::WalkFiles(root, depth, [&](const fs::path& f, int) {
        std::error_code e2;
        const auto size = fs::file_size(f, e2);
        out.push_back({RelText(root, f), e2 ? 0 : static_cast<std::uint64_t>(size)});
    });
    return out;
}

std::wstring Known(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) out = p;
    CoTaskMemFree(p);
    return out;
}

bool SamePath(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    return fs::equivalent(a, b, ec) && !ec;
}

// "<name> (2).rar" and on: a free name in `dir` for a download whose name is taken by another file.
fs::path FreeName(const fs::path& dir, const fs::path& name) {
    std::error_code ec;
    for (int i = 2; i < 1000; ++i) {
        const fs::path p = dir / (name.stem().wstring() + L" (" + std::to_wstring(i) + L")" + name.extension().wstring());
        if (!fs::exists(p, ec)) return p;
    }
    return dir / (name.stem().wstring() + L" (" + std::to_wstring(GetTickCount64()) + L")" + name.extension().wstring());
}

// Windows' own tar (bsdtar: ZIP and 7z, RAR on Windows 11 since 2023), as the game runs it; its first line when it fails.
bool RunTar(const fs::path& archive, const fs::path& stage, std::string& why) {
    wchar_t windows[MAX_PATH] = {};
    GetWindowsDirectoryW(windows, MAX_PATH);
    const fs::path tar = fs::path(windows) / L"System32" / L"tar.exe";
    if (GetFileAttributesW(tar.c_str()) == INVALID_FILE_ATTRIBUTES) {
        why = "no tar.exe";
        return false;
    }
    std::wstring command = L"\"" + tar.wstring() + L"\" -xf \"" + archive.wstring() + L"\" -C \"" + stage.wstring() + L"\"";
    static std::atomic<unsigned> n{0};
    wchar_t temp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, temp);
    const fs::path said = fs::path(temp) / (L"rl-tar-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(n++) + L".txt");
    SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE output = CreateFileW(said.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    if (output != INVALID_HANDLE_VALUE) {
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = output;
        si.hStdError = output;
    }
    PROCESS_INFORMATION pi{};
    bool done = false;
    if (CreateProcessW(tar.c_str(), command.data(), nullptr, nullptr, output != INVALID_HANDLE_VALUE, CREATE_NO_WINDOW, nullptr, stage.c_str(), &si, &pi)) {
        const DWORD waited = WaitForSingleObject(pi.hProcess, 30 * 60 * 1000);
        DWORD code = 1;
        if (waited == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
        else {
            TerminateProcess(pi.hProcess, ERROR_CANCELLED);
            WaitForSingleObject(pi.hProcess, 5000);
            why = "it took over 30 minutes";
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        done = waited == WAIT_OBJECT_0 && code == 0;
    } else {
        why = "tar did not start";
    }
    if (output != INVALID_HANDLE_VALUE) CloseHandle(output);
    if (!done && why.empty()) {
        std::string text;
        ReadText(said, text);
        why = mu::FirstLine(text.substr(0, 4096));
    }
    std::error_code ec;
    fs::remove(said, ec);
    return done;
}

// As the game's RunUnpack (mod.cpp): a RAR with the mod's own reader first, a ZIP or a 7z with tar first (it streams),
// then the mod's own. The launcher is 64-bit: a 7z block up to 4 GiB is read whole.
bool Extract(const fs::path& archive, const fs::path& stage, std::string& why) {
    const mu::Kind kind = mu::KindOf(archive);
    const auto fresh = [&]() {
        std::error_code ec;
        fs::remove_all(mf::LongForm(stage), ec);
        ec.clear();
        fs::create_directories(stage, ec);
        return !ec;
    };
    const auto own = [&]() -> bool {
        if (!fresh()) {
            why = "the folder to unpack it in could not be made";
            return false;
        }
        try {
            if (kind == mu::Kind::Zip) {
                const rm::Status st = rm::ExtractZip(archive, stage, 0, nullptr);
                if (!st.ok()) why = st.message;
                return st.ok();
            }
            if (kind == mu::Kind::Rar || kind == mu::Kind::SevenZip) {
                const rmre5::modextract::Result r =
                    kind == mu::Kind::Rar ? rmre5::modextract::ExtractRar(archive, stage) : rmre5::modextract::Extract7z(archive, stage, 4096ull << 20);
                if (!r.ok) why = r.error;
                return r.ok;
            }
        } catch (const std::exception& e) {
            why = std::string("out of memory or a file error (") + e.what() + ")";
            return false;
        }
        why = "it is not a ZIP, RAR or 7z file";
        return false;
    };
    if (kind == mu::Kind::Unknown) {
        why = "it is not a ZIP, RAR or 7z file";
        return false;
    }
    if (kind == mu::Kind::Rar) {
        if (own()) return true;
        std::string tarWhy;
        return fresh() && RunTar(archive, stage, tarWhy);
    }
    std::string tarWhy;
    if (fresh() && RunTar(archive, stage, tarWhy)) return true;
    return own();
}

bool StartsWithNoCase(const std::string& s, const std::string& head) { return s.size() >= head.size() && LowerText(s.substr(0, head.size())) == LowerText(head); }

std::string Parent(const std::string& rel) {
    const std::size_t cut = rel.find_last_of('/');
    return cut == std::string::npos ? std::string() : rel.substr(0, cut);
}

}  // namespace

M::List Engine::ReadMods() const {
    M::List l;
    if (!IsGameDir(settings.game)) {
        l.error = "Pick the game's folder first: TOOLS, GAME FOLDER.";
        return l;
    }
    const fs::path cfg = Below(settings.game, "RogueMercenaries/configs");
    std::string c, e, d;
    if (!ReadText(cfg / L"characters.json", c) || !ReadText(cfg / L"economy.json", e)) {
        l.error = "Install Rogue Mercenaries first (PLAY): its files name the costumes and enemies it plays.";
        return l;
    }
    if (!ReadText(cfg / L"downloads.json", d)) {
        l.error = "The installed version is older than this list: install the newest version (PLAY), it brings it.";
        return l;
    }
    return M::Read(c, e, d);
}

std::vector<std::wstring> Engine::DownloadFolders() const {
    std::vector<std::wstring> out;
    const auto add = [&](const std::wstring& p) {
        std::error_code ec;
        if (p.empty() || !fs::is_directory(p, ec)) return;
        for (const auto& o : out)
            if (_wcsicmp(o.c_str(), p.c_str()) == 0 || SamePath(o, p)) return;
        out.push_back(p);
    };
    add(settings.downloads);
    add(Known(FOLDERID_Downloads));
    if (UnderWine()) {
        // Proton's own Downloads is its prefix's; a Steam Deck's browser saves to the Linux user's (/home/deck/Downloads).
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(L"Z:\\home", ec)) add((e.path() / L"Downloads").wstring());
    }
    return out;
}

std::vector<Arrival> Engine::ListDownloads() const {
    std::vector<Arrival> out;
    for (const auto& dir : DownloadFolders()) {
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec)) {
            std::error_code e2;
            if (!e.is_regular_file(e2)) continue;
            const std::string leaf = rm::PathText(e.path().filename());
            const bool partial = M::IsPartialName(leaf);
            if (!partial && !M::IsArchiveName(leaf)) continue;
            Arrival a;
            a.path = e.path().wstring();
            a.size = e.file_size(e2);
            a.time = static_cast<std::int64_t>(e.last_write_time(e2).time_since_epoch().count());
            a.partial = partial;
            out.push_back(std::move(a));
        }
    }
    return out;
}

std::vector<ModState> Engine::ScanMods(const M::List& l) const {
    std::vector<ModState> out(l.items.size());
    if (!IsGameDir(settings.game)) return out;
    const fs::path mods = Below(settings.game, "RogueMercenaries/mods");
    // One walk of the mods folder: the game finds a costume's files by name and size anywhere in it.
    const std::vector<M::FileSeen> all = FilesBelow(mods);
    const std::vector<M::FileSeen> plugins = FilesBelow(fs::path(settings.game) / L"plugins", 1);
    // As the game plays a costume (mod.cpp's mod skins): its files at a listed size anywhere in the mods folder, or in the
    // game's own nativePC_MT\Image\Archive (where Fluffy Mod Manager puts them), or a same-named file of a size no costume
    // lists (another version), here only in its own drop folder.
    const fs::path archiveDir = fs::path(settings.game) / L"nativePC_MT" / L"Image" / L"Archive";
    std::vector<M::FileSeen> everywhere = all;
    std::set<std::string> asked;
    std::set<std::pair<std::string, std::uint64_t>> listed;
    for (const auto& d : l.items)
        for (const auto& look : d.looks)
            for (const auto& n : look.needs) {
                for (const auto z : n.sizes) listed.insert({LowerText(n.name), z});
                if (!asked.insert(LowerText(n.name)).second) continue;
                std::error_code ec;
                const auto z = fs::file_size(archiveDir / Wide(n.name), ec);
                if (!ec) everywhere.push_back({std::string(kInGame) + n.name, z});
            }
    const auto otherVersion = [&](const M::Look& look, const std::vector<M::FileSeen>& files) {
        for (const auto& n : look.needs) {
            bool found = false;
            for (const auto& f : files)
                if (LowerText(BaseName(f.rel)) == LowerText(n.name) && !listed.count({LowerText(n.name), f.size})) {
                    found = true;
                    break;
                }
            if (!found) return false;
        }
        return !look.needs.empty();
    };
    std::vector<Arrival> arrivals;
    bool downloadsListed = false;
    for (std::size_t i = 0; i < l.items.size(); ++i) {
        const M::Download& d = l.items[i];
        ModState& s = out[i];
        const std::string drop = (StartsWithNoCase(d.rel, kModsRel) ? d.rel.substr(std::strlen(kModsRel)) : d.rel) + "/";
        std::vector<M::FileSeen> own;
        for (const auto& f : all)
            if (StartsWithNoCase(f.rel, drop)) own.push_back(f);
        s.looks.assign(d.looks.size(), false);
        if (d.kind == M::Kind::Skin) {
            bool every = !d.looks.empty(), allOwn = every;
            for (std::size_t k = 0; k < d.looks.size(); ++k) {
                const bool exact = M::CheckLook(d, d.looks[k], everywhere).ok;
                const bool other = !exact && otherVersion(d.looks[k], own);
                s.looks[k] = exact || other;
                s.other = s.other || other;
                every = every && s.looks[k];
                allOwn = allOwn && (M::CheckLook(d, d.looks[k], own).ok || other);
            }
            if (every) {
                s.state = 2;
                s.inFolder = allOwn;
                s.where = drop.substr(0, drop.size() - 1);
                if (!s.inFolder && !d.looks.empty() && !d.looks.front().needs.empty()) {
                    // Where its first file is, from the game's folder: the folder the player (or Fluffy) put it in.
                    const auto& n = d.looks.front().needs.front();
                    for (const auto& f : everywhere) {
                        if (LowerText(BaseName(f.rel)) == LowerText(n.name) &&
                            (n.sizes.empty() || std::find(n.sizes.begin(), n.sizes.end(), f.size) != n.sizes.end())) {
                            s.where = f.rel.rfind(kInGame, 0) == 0 ? Parent(f.rel) : "RogueMercenaries/mods/" + Parent(f.rel);
                            break;
                        }
                    }
                }
            }
        } else if (d.kind == M::Kind::Movement) {
            const auto copies = d.needsEm ? rmre5::movementfiles::FindEmFix(settings.game)
                                          : rmre5::movementfiles::FindEnhancedMovement(settings.game);
            const auto first = std::find_if_not(copies.begin(), copies.end(), rmre5::movementfiles::IsPluginLoader);
            if (first != copies.end()) {
                const fs::path active = *first;
                s.state = 2;
                s.inFolder = mf::IsBelowFolder(active, Below(settings.game, d.rel));
                s.where = s.inFolder ? d.folder : RelText(settings.game, active.parent_path());
            }
        } else if (M::Check(d, own).ok) {
            s.state = 2;
            s.inFolder = true;
            s.where = drop.substr(0, drop.size() - 1);
        } else if (d.kind == M::Kind::Bingo && M::Check(d, plugins).ok) {
            s.state = 2;  // installed the way its own page says: the game's plugins folder
            s.where = "plugins";
        }
        if (s.state == 2) {
            std::fill(s.looks.begin(), s.looks.end(), true);
            std::replace(s.where.begin(), s.where.end(), '/', '\\');  // shown as Windows has it
            continue;
        }
        // Its download, not unpacked yet: in its own folder (the game unpacks it when it starts), or in Downloads.
        // Every one found, its folder's first: the window passes over one that failed already.
        for (const auto& f : own) {
            const std::string below = f.rel.substr(drop.size());
            if (std::count(below.begin(), below.end(), '/') <= 2 && M::IsArchiveName(below))
                s.archives.push_back({Below(mods.wstring(), f.rel).wstring(), "its folder"});
        }
        {
            if (!downloadsListed) {
                arrivals = ListDownloads();
                downloadsListed = true;
            }
            for (const auto& a : arrivals) {
                if (a.partial || a.size == 0) continue;
                // Firefox's empty file of the final name, beside its X.zip.part: still coming.
                const bool growing = std::any_of(arrivals.begin(), arrivals.end(), [&](const Arrival& b) {
                    return b.partial && SamePath(fs::path(b.path).replace_extension(), fs::path(a.path));
                });
                if (growing) continue;
                if (M::ByArchive(l, rm::PathText(fs::path(a.path).filename()), a.size) == static_cast<int>(i)) s.archives.push_back({a.path, "Downloads"});
            }
        }
        if (!s.archives.empty()) {
            s.state = 1;
            s.archive = s.archives.front().first;
            s.where = s.archives.front().second;
        }
    }
    const int em = l.Find("movement:Enhanced Movement");
    if (em < 0 || out[em].state != 2)
        for (std::size_t i = 0; i < l.items.size(); ++i)
            out[i].missingEm = l.items[i].needsEm && out[i].state == 2;
    return out;
}

Result Engine::TakeMod(const M::Download& d, const std::wstring& archive, const Progress& p, bool* notThis, bool* broken) {
    if (notThis) *notThis = false;
    if (broken) *broken = false;
    if (!IsGameDir(settings.game)) return {false, "Pick the game's folder first."};
    const fs::path src = mf::PlainPath(archive);
    const std::string leaf = rm::PathText(src.filename());
    std::error_code ec;
    if (!fs::is_regular_file(src, ec)) return {false, leaf + " is not there any more."};
    if (!d.sha256.empty() && Sha256File(src.wstring()) != d.sha256) {
        if (notThis) *notThis = true;
        if (broken) *broken = true;
        return {false, leaf + " does not match " + d.file + ". Get the listed file from its Nexus page."};
    }
    const fs::path drop = Below(settings.game, d.rel);
    fs::create_directories(drop, ec);
    if (ec) return {false, "The folder " + d.folder + " could not be made: " + ec.message() + "."};
    // Unpacked beside its final folder first: the game's walk leaves ".rm-unpack-*" folders alone.
    static std::atomic<unsigned> n{0};
    const fs::path stage = drop / (L".rm-unpack-" + std::to_wstring(GetCurrentProcessId()) + L"-launcher-" + std::to_wstring(n++));
    const auto clean = [&]() {
        std::error_code e2;
        fs::remove_all(mf::LongForm(stage), e2);
    };
    p("Unpacking " + d.title, 0.3, leaf);
    std::string why;
    if (!Extract(src, stage, why)) {
        clean();
        if (broken) *broken = true;
        return {false, leaf + " could not be unpacked" + (why.empty() ? std::string(".") : " (" + why + ").") + " Download it again."};
    }
    p("Checking " + d.title, 0.8, leaf);
    const M::Verdict v = M::Check(d, FilesBelow(stage));
    if (!v.ok) {
        clean();
        if (notThis) *notThis = true;
        if (broken) *broken = true;
        return {false, leaf + " is not the right file for " + d.title + ": " + v.why + "."};
    }
    // The download into its folder (moved, so it is not on the disk twice), unless it is there already.
    fs::path dst = drop / src.filename();
    if (!SamePath(src, dst)) {
        std::error_code e2;
        if (fs::exists(dst, e2)) {
            std::error_code e3, e4;
            if (fs::file_size(dst, e3) == fs::file_size(src, e4) && !e3 && !e4) fs::remove(dst, e2);  // the same download again
            else dst = FreeName(drop, src.filename());
        }
        // Across drives the move is a copy: made under a name the game leaves alone (not an archive's), then renamed, so a
        // launcher closed halfway never leaves a cut-off download that looks whole.
        const fs::path part = fs::path(dst.wstring() + L".rm-moving");
        bool moved = MoveFileExW(src.c_str(), part.c_str(), MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH | MOVEFILE_REPLACE_EXISTING) != 0;
        if (moved && !MoveFileExW(part.c_str(), dst.c_str(), 0)) {
            MoveFileExW(part.c_str(), src.c_str(), MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH);  // back where it was
            moved = false;
        }
        if (!moved) {
            clean();
            return {false, leaf + " could not be moved into " + d.folder + " (is it open in another program?)."};
        }
    }
    // Its folder, as the game names it, with the game's note: the game takes it as unpacked.
    const fs::path dest = mu::UnpackDestination(drop, dst);
    const std::string stamp = mu::ArchiveStamp(dst);
    {
        std::ofstream note(mu::UnpackMarker(stage), std::ios::binary | std::ios::trunc);
        note.write(stamp.data(), static_cast<std::streamsize>(stamp.size()));
    }
    if (fs::exists(dest, ec)) fs::remove_all(mf::LongForm(dest), ec);  // UnpackDestination names one that exists only when it is this download's
    ec.clear();
    fs::rename(mf::LongForm(stage), mf::LongForm(dest), ec);
    if (ec) {
        clean();
        return {false, leaf + " is in " + d.folder + ", but its folder could not be made (" + ec.message() + "): the game unpacks it when it starts."};
    }
    p("Ready", 1.0, leaf);
    switch (d.kind) {
        case M::Kind::Skin:
            return {true, d.title + " is ready: " + (d.looks.size() > 1 ? "its costumes are" : "its costume is") + " in your runs' character menu."};
        case M::Kind::Enemy: return {true, d.title + " is ready: it plays in the arenas MOD SETTINGS lists for it."};
        case M::Kind::Bingo: return {true, d.title + " is ready: its enemies join offline runs."};
        case M::Kind::Movement:
            if (d.needsEm) return {true, d.title + " installed. It starts with Enhanced Movement the next time you open RE5."};
            return {true, d.title + " is ready: the game starts it from the mods folder."};
    }
    return {true, d.title + " is ready."};
}

Result Engine::RemoveMod(const M::Download& d) {
    if (checkRunning && GameRunning()) return {false, "Close Resident Evil 5 first: its files are in use."};
    if (!IsGameDir(settings.game)) return {false, "Pick the game's folder first."};
    const fs::path drop = Below(settings.game, d.rel);
    std::error_code ec;
    if (!fs::is_directory(drop, ec)) return {true, d.title + " is not in the mods folder."};
    int failed = 0;
    for (const auto& e : fs::directory_iterator(drop, ec)) {
        if (_wcsicmp(e.path().filename().c_str(), kNote) == 0) continue;
        std::error_code e2;
        fs::remove_all(mf::LongForm(e.path()), e2);
        if (e2) ++failed;
    }
    if (failed) return {false, std::to_string(failed) + " thing(s) in " + d.folder + " could not be removed (is one open in another program?)."};
    return {true, d.title + " is removed from the mods folder."};
}

namespace {

// What every call to Nexus's API carries (its API policy: the application's name and version, the same in every release).
std::string NexusHeaders(const std::string& key) {
    return (key.empty() ? std::string() : "apikey: " + key + "\r\n") + "Application-Name: Rogue Launcher\r\nApplication-Version: " RL_VERSION
           "\r\nAccept: application/json\r\n";
}

// A key goes into a request header: printable ASCII only, no spaces or line breaks.
bool PlainKey(const std::string& k) {
    if (k.empty() || k.size() > 512) return false;
    for (const char c : k)
        if (c <= 32 || c >= 127) return false;
    return true;
}

std::string Answer(const net::Reply& r) { return r.status ? "HTTP " + std::to_string(r.status) : r.error; }

}  // namespace

std::set<int> Engine::NexusNewer(const M::List& l) {
    const std::string body = M::NexusQuery(l);
    if (body.empty()) return {};
    const net::Reply r = net::Request("POST", "https://api.nexusmods.com/v2/graphql", "Content-Type: application/json\r\n" + NexusHeaders({}), body, 15000);
    if (!r.ok()) return {};
    return M::NexusNewer(l, r.body);
}

M::NexusAccount Engine::NexusCheck(const std::string& key, std::string& error) const {
    if (!PlainKey(key)) {
        error = "That is not an API key: copy the whole key from nexusmods.com > Site preferences > API Keys.";
        return {};
    }
    const net::Reply r = net::Request("GET", "https://api.nexusmods.com/v1/users/validate.json", NexusHeaders(key), {}, 15000);
    if (r.status == 401) {
        error = "Nexus does not know that key: copy it again from your API Keys page.";
        return {};
    }
    if (!r.ok()) {
        error = "Nexus did not answer (" + Answer(r) + ").";
        return {};
    }
    M::NexusAccount a = M::NexusUser(r.body);
    if (!a.ok) error = "Nexus's answer could not be read.";
    return a;
}

Result Engine::SetNexusKey(const std::string& key, M::NexusAccount& who) {
    std::string error;
    who = NexusCheck(key, error);
    if (!who.ok) return {false, error};
    DATA_BLOB in{static_cast<DWORD>(key.size()), reinterpret_cast<BYTE*>(const_cast<char*>(key.data()))}, out{};
    if (!CryptProtectData(&in, L"Rogue Launcher", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return {false, "The key could not be kept on this PC."};
    std::error_code ec;
    fs::create_directories(dataDir, ec);
    bool kept = false;
    {
        std::ofstream f(fs::path(dataDir) / L"nexus.bin", std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(out.pbData), static_cast<std::streamsize>(out.cbData));
        kept = static_cast<bool>(f);
    }
    LocalFree(out.pbData);
    if (!kept) return {false, "The key could not be kept on this PC."};
    return {true, "Nexus knows you as " + who.name +
                      (who.premium ? " (Premium): GET now downloads by itself, with no browser."
                                   : ": a free account, so GET still opens the page (Nexus gives a program download links for Premium accounts only).")};
}

void Engine::ForgetNexusKey() {
    std::error_code ec;
    fs::remove(fs::path(dataDir) / L"nexus.bin", ec);
}

std::string Engine::NexusKey() const {
    std::string blob;
    if (!ReadText(fs::path(dataDir) / L"nexus.bin", blob) || blob.empty() || blob.size() > 64 * 1024) return {};
    DATA_BLOB in{static_cast<DWORD>(blob.size()), reinterpret_cast<BYTE*>(blob.data())}, out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return {};
    std::string key(reinterpret_cast<char*>(out.pbData), out.cbData);
    LocalFree(out.pbData);
    return PlainKey(key) ? key : std::string();
}

Result Engine::FetchMod(const M::List& l, const M::Download& d, const Progress& p, std::wstring& file, bool* notPremium) {
    if (notPremium) *notPremium = false;
    file.clear();
    if (!IsGameDir(settings.game)) return {false, "Pick the game's folder first."};
    if (!d.Nexus()) return {false, d.title + " is not on Nexus: GET opens its maker's link."};
    const std::string key = NexusKey();
    if (key.empty()) return {false, "There is no Nexus key on this PC: paste one first."};
    p("Asking Nexus for " + d.title, 0.02, d.file);
    const net::Reply r = net::Request("GET", M::NexusLinkCall(l, d), NexusHeaders(key), {}, 20000);
    if (r.status == 403) {
        if (notPremium) *notPremium = true;
        return {false, "Nexus gives a program download links for Premium accounts only: GET opens the page instead."};
    }
    if (r.status == 401) return {false, "Nexus no longer knows the key: paste it again."};
    if (r.status == 404) return {false, d.file + " is not on its page any more: open the page and pick its newest file."};
    if (r.status == 429) return {false, "Nexus asks the launcher to slow down (too many requests): try again later."};
    if (!r.ok()) return {false, "Nexus did not answer (" + Answer(r) + ")."};
    const std::string link = M::NexusLink(r.body);
    const std::string leaf = M::LinkFileName(link, d.archive);
    if (link.empty() || leaf.empty()) return {false, "Nexus's answer had no download link for " + d.title + "."};
    // Beside its drop folder, in a folder the game's walk leaves alone, until TakeMod has checked it.
    const fs::path drop = Below(settings.game, d.rel);
    static std::atomic<unsigned> n{0};
    const fs::path dir = drop / (L".rm-unpack-" + std::to_wstring(GetCurrentProcessId()) + L"-nexus-" + std::to_wstring(n++));
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) return {false, "The folder " + d.folder + " could not be made: " + ec.message() + "."};
    const fs::path dst = dir / Wide(leaf);
    const std::uint64_t total = d.Bytes();
    std::string error;
    int status = 0;
    const bool ok = net::Download(
        link, {}, dst.wstring(),
        [&](std::uint64_t got) {
            const double f = total ? std::min(0.95, 0.05 + 0.9 * static_cast<double>(got) / static_cast<double>(total)) : 0.5;
            p("Downloading " + d.title + " from Nexus", f, M::SizeText(got) + (total ? " of " + M::SizeText(total) : std::string()));
        },
        p.cancel, error, &status);
    if (!ok) {
        fs::remove_all(mf::LongForm(dir), ec);
        if (p.Cancelled()) return {false, "Stopped: nothing of " + d.title + " was kept."};
        return {false, "The download from Nexus stopped (" + (status ? "HTTP " + std::to_string(status) : error) + "). GET tries again."};
    }
    file = dst.wstring();
    return {true, {}};
}

void Engine::ForgetFetch(const std::wstring& f) const {
    if (f.empty()) return;
    const fs::path dir = fs::path(f).parent_path();
    if (dir.filename().wstring().rfind(L".rm-unpack-", 0) != 0) return;  // only FetchMod's own folder
    std::error_code ec;
    fs::remove_all(mf::LongForm(dir), ec);
}

}  // namespace rl
