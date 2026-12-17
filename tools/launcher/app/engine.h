#pragma once

// Rogue Launcher's work, with no window (roadmap a-mod-launcher; the user's answers on the "A mod launcher" workshop,
// 2026-12-17). The window (ui.cpp) and the command line (cli.cpp) call it from a worker thread.
//
//   %LOCALAPPDATA%\RogueLauncher\settings.json   the game folder, the server, the switches and list picked
//   %LOCALAPPDATA%\RogueLauncher\account.bin     the Discord sign-in's launcher token (DPAPI, this Windows user only)
//   %LOCALAPPDATA%\RogueLauncher\cache\<sha256>  downloaded files as the server keeps them (zlib-packed or not)
//   %LOCALAPPDATA%\RogueLauncher\backups\<time>  the files an install replaced or removed (newest three): PUT BACK
//   %LOCALAPPDATA%\RogueLauncher\progress\<time> copies of the mod's progress files (newest ten), made before every install
//   <game>\RogueMercenaries\launcher.json         what the launcher installed (version, switches, each file's fingerprint)

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "rm/launcher.h"

namespace rl {

/// The server's addresses (rm/launcher.h kServerHosts), tried in order until one answers; the first that does is kept.
inline constexpr const char* kServers[] = {"https://152.70.9.24", "https://152-70-9-24.nip.io"};
inline constexpr const char* kNexusPage = "https://www.nexusmods.com/residentevil5goldedition/mods/1274";

std::string Utf8(const std::wstring& w);
std::wstring Wide(const std::string& s);
std::string Sha256(const void* data, std::size_t size);
std::optional<std::string> Sha256File(const std::wstring& path);
std::string NowIso();
bool UnderWine();

struct Settings {
    std::wstring game;
    std::string server;            // empty: kServers, the first that answers
    std::string channel;           // "public" or "tester": the list picked ("" = the installed version's)
    rm::launcher::Switches sw;     // wanted switches
    bool swSet = false;            // the player has picked them (else the installed version's)
};

struct VersionInfo {
    std::string version, channel, date, dll;
    std::vector<std::string> notes;
    int files = 0;
    std::uint64_t bytes = 0;
};

struct PackFile {
    std::string p, h;
    std::uint64_t s = 0, z = 0;
};

struct Pack {
    std::string id, name, title, author, url, folder;
    std::vector<std::string> guns;
    std::vector<std::string> kinds;  // each gun's kind (handgun, magnum, shotgun, smg, rifle, launcher), for its icon; may be empty
    std::vector<PackFile> files;
    std::string sig;  // publish.py's signature of id, folder and files (rm/launcher_sign.h PackSigned): checked on arrival
    std::uint64_t Bytes() const {
        std::uint64_t b = 0;
        for (const auto& f : files) b += f.z ? f.z : f.s;
        return b;
    }
};

struct NewsItem {
    std::string text, at, url;
};

struct Catalogue {
    bool loaded = false;
    std::string error;
    std::vector<VersionInfo> pub, tester;  // newest first
    int testerCount = 0;
    std::string launcherVersion, launcherHash, launcherSig;
    std::uint64_t launcherSize = 0, launcherPacked = 0;
    std::vector<Pack> packs;
    std::vector<NewsItem> news;
    bool signedIn = false;
    std::string you;
    bool isTester = false;
    const VersionInfo* Find(const std::string& v) const;
    const VersionInfo* ByDll(const std::string& dll) const;
};

struct Installed {
    bool any = false;              // the mod's DLL is there
    bool byHand = false;           // not (or no longer) as the launcher left it
    std::string version, channel;  // "" unknown
    rm::launcher::Switches sw;
    std::string dllHash;           // plugins\RogueMercenaries.dll's
    bool foreignDinput = false;    // a dinput8.dll that is not ours
    std::vector<rm::launcher::Owned> files;
    std::map<std::string, std::vector<rm::launcher::Owned>> packs;
};

struct Progress {
    std::function<void(const std::string& step, double fraction, const std::string& detail)> report;
    const std::atomic<bool>* cancel = nullptr;
    void operator()(const std::string& step, double f, const std::string& detail = {}) const {
        if (report) report(step, f, detail);
    }
    bool Cancelled() const { return cancel && cancel->load(); }
};

struct Result {
    bool ok = false;
    std::string message;  // in the player's words
};

struct PlanInfo {
    bool ok = false;
    std::string error;
    rm::launcher::Plan plan;
    std::size_t files = 0;
};

struct Backup {
    std::wstring dir;
    std::string at, from, to;
    std::size_t files = 0;
};

struct ProgressCopy {
    std::wstring dir;
    std::string at, why;
    std::size_t files = 0;
};

class Engine {
public:
    explicit Engine(std::wstring dataDir = {});

    // ---- settings and the account ----
    Settings settings;
    void LoadSettings();
    void SaveSettings() const;
    std::string Server() const;
    std::string ServerName() const;  // its host, for the footer
    std::string token, name;  // the Discord sign-in (empty: signed out)
    void LoadAccount();
    void SaveAccount() const;
    void ForgetAccount();

    // ---- the game ----
    std::vector<std::wstring> FindGames() const;
    static bool IsGameDir(const std::wstring& dir);
    static bool GameRunning();
    Installed ReadInstalled(const Catalogue* cat);
    std::wstring ModDataDir() const;  // %LOCALAPPDATA%\RogueMercenaries

    // ---- the server ----
    Catalogue FetchCatalogue();
    std::optional<rm::launcher::Manifest> FetchManifest(const std::string& version, std::string& error);
    PlanInfo MakePlan(const rm::launcher::Manifest& m, const rm::launcher::Switches& sw, const Installed& inst);
    Result CheckIn(const Installed& inst);
    Result Logout();
    std::string NewNonce() const;
    std::string SignInUrl(const std::string& nonce) const;
    /// 1 signed in (name, token set), 0 still waiting, -1 expired or failed (error set).
    int PollSignIn(const std::string& nonce, std::string& error);

    // ---- the work ----
    Result Install(const rm::launcher::Manifest& m, const rm::launcher::Switches& sw, const Installed& inst, const Progress& p);
    Result InstallPack(const Pack& pack, const Progress& p);
    Result RemovePack(const Pack& pack);
    /// Each pack: 2 installed by the launcher, 1 its files found elsewhere in the mods folder (the mod finds them there), 0 neither.
    std::vector<int> PackStates(const std::vector<Pack>& packs, const Installed& inst) const;
    std::vector<Backup> Backups() const;
    Result PutBack(const Backup& b, const Progress& p);  // this backup and every newer one, newest first
    std::vector<ProgressCopy> ProgressCopies() const;
    Result RestoreProgress(const ProgressCopy& c);
    bool CopyProgress(const std::string& why, const std::wstring& spare = {});  // false: nothing new to keep; `spare` never trimmed
    Result SendLogs(const Installed& inst, std::string& code);
    /// A crash dump written after `sinceUnix` (the PLAY button's time), or "".
    std::wstring CrashSince(std::int64_t sinceUnix) const;
    /// Downloads the newer launcher next to this one and swaps it in; true when the caller should start it and quit.
    bool SelfUpdate(const Catalogue& cat, const Progress& p, std::string& error);
    /// True when the server's launcher entry carries publish.py's signature of its version, hash and size.
    static bool LauncherIsSigned(const Catalogue& cat);

    std::wstring dataDir;  // %LOCALAPPDATA%\RogueLauncher
    bool checkRunning = true;  // the command line's tests work on a folder of their own while the game may run

private:
    std::string AuthHeader() const;
    bool FetchBlob(const std::string& h, std::uint64_t size, std::uint64_t packed, const Progress& p, std::uint64_t& done,
                   std::uint64_t total, std::string& error);
    bool ReadBlob(const std::string& h, std::uint64_t packed, std::uint64_t size, std::string& out) const;
    std::wstring CacheFile(const std::string& h) const;
    std::set<std::string> Cached() const;
    void PruneCache(const std::set<std::string>& keep) const;
    std::optional<std::string> LocalHash(const std::string& rel);
    bool OurDll(const Catalogue* cat, const std::string& hash);  // one of our versions' DLLs, by its signed manifest
    Result PutBackOne(const std::filesystem::path& dir, const Progress& p);  // one backup's files, the game not checked
    Result WriteRecord(const std::string& version, const std::string& channel, const rm::launcher::Switches& sw,
                       const std::vector<rm::launcher::FileEntry>& files, const Installed& inst);
    struct HashEntry {
        std::uint64_t size = 0, time = 0;
        std::string hash;
    };
    std::map<std::wstring, HashEntry> hashes_;
    std::map<std::string, bool> confirmedDlls;  // OurDll's answers, once per hash
    std::size_t serverAt = 0;                    // the kServers entry that answered last
};

std::string Megabytes(std::uint64_t bytes);

}  // namespace rl
