#pragma once

// Rogue Launcher's rules (roadmap a-mod-launcher; the user's answers on the "A mod launcher" workshop, 2026-12-17): a version
// is a manifest of files named by SHA-256, the launcher fetches only the files whose fingerprint differs from what the game
// folder holds, and three switches change what is installed without another zip: unlocked progress, the plugin layout (no
// dinput8.dll of ours) and the fan-made maps. Each file says which of the eight switch combinations have it, so every
// combination is a package's files byte for byte (tools/launcher/publish.py reads them out of the six zips of a version).
// Shared by RogueLauncher.exe (tools/launcher/app), its tests, and the game's "a new version is out" card, which orders
// versions the same way.
//
// A manifest is read as a download: every path is checked to stay inside the mod's own places in the game folder, every
// fingerprint to be one, and a manifest that fails either is refused whole.

#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace rm::launcher {

// ---- versions ----------------------------------------------------------------------------------------------------------

/// "0.3.9d": its numbers and its letters ("0.3.9" has none). A test build's "-TesterBuild" suffix is not part of a version.
struct VersionKey {
    std::vector<int> numbers;
    std::string letters;
};
std::optional<VersionKey> ParseVersion(std::string_view text);
/// Negative when `a` is older than `b`, 0 when the same, positive when newer: numbers first, then letters ("" < "a" < "b"
/// < ... < "z" < "aa"). A text that is no version is older than any version.
int CompareVersions(std::string_view a, std::string_view b);
inline bool IsNewer(std::string_view candidate, std::string_view installed) { return CompareVersions(candidate, installed) > 0; }

// ---- the game's "a new version is out" card ----------------------------------------------------------------------------

/// Rogue Launcher's server, tried in this order: its address itself (a Let's Encrypt certificate for the IP: no DNS at
/// all), then a name for it (for a TLS stack that cannot check an IP's certificate, Wine's). sslip.io was the first name:
/// Romania's ISPs answer it with a block page (2026-12-17). GET kLatestPath answers {"public": "0.3.9b", "tester":
/// "0.3.9d", "launcher": "1.0"} (each a version or null).
inline constexpr std::string_view kServerHosts[] = {"152.70.9.24", "152-70-9-24.nip.io"};
inline constexpr std::string_view kLatestPath = "/api/latest";
/// The version the card names: the newest of the public list's and, for a test build, the tester list's too, when it is
/// newer than `installed`; "" when none is (or the answer is not the server's).
std::string NewerThan(std::string_view latestJson, std::string_view installed, bool testBuild);

// ---- manifests ---------------------------------------------------------------------------------------------------------

inline constexpr std::string_view kAdapterPath = "RogueMercenaries/adapter.json";
inline constexpr std::string_view kEconomyPath = "RogueMercenaries/configs/economy.json";
inline constexpr std::string_view kDllPath = "dinput8.dll";
inline constexpr std::string_view kModsPrefix = "RogueMercenaries/mods/";
inline constexpr std::string_view kTester = "tester";
inline constexpr std::string_view kPublic = "public";

/// The switches a launcher install can have; a combination's number is its bit in FileEntry::kinds.
struct Switches {
    bool unlocked = false;  // the everything-unlocked package's files (its own progress file; the normal one untouched)
    bool plugin = false;    // the plugin package's: plugins\RogueMercenaries.dll only, another mod's dinput8.dll stays the game's
    bool fanMaps = false;   // the fan-made maps on: economy.json's fan_maps.enabled, their pictures, the Maps folders' notes
};
inline int KindOf(const Switches& s) { return (s.unlocked ? 1 : 0) | (s.plugin ? 2 : 0) | (s.fanMaps ? 4 : 0); }

struct FileEntry {
    std::string path;            // relative to the game folder, '/' between folders
    std::string sha256;          // 64 lower-case hex digits: the file as installed
    std::uint64_t size = 0;      // the file's size
    std::uint64_t packed = 0;    // the blob's size when the server keeps it zlib-packed; 0 = kept as it is
    std::uint8_t kinds = 0xFF;   // bit KindOf(switches) set: that combination has this file
};

struct Manifest {
    int schema = 1;
    std::string version;
    std::string channel;         // kTester or kPublic
    std::string date;            // ISO time it was sent
    std::string dll;             // dinput8.dll's SHA-256: tells a by-hand install of this version
    bool fanMaps = false;        // the version has fan-made maps to switch on
    std::vector<std::string> notes;
    std::vector<FileEntry> files;
};

/// Whether a manifest path may be written: relative, '/' between parts, inside dinput8.dll, modinfo.ini, plugins/ or
/// RogueMercenaries/, no "." or ".." part, no drive, no character Windows refuses, no reserved device name.
bool SafePath(std::string_view path);
bool IsSha256(std::string_view hex);
/// The manifest, or nothing (with why in `error`) when it is not one or any of its entries is unsafe.
std::optional<Manifest> ParseManifest(std::string_view json, std::string* error = nullptr);

// ---- switches ----------------------------------------------------------------------------------------------------------

/// The files a version installs with these switches.
std::vector<FileEntry> FilesFor(const Manifest& manifest, const Switches& switches);
/// Whether adapter.json says `"key": true` (a by-hand install's unlocked or test build line).
bool AdapterFlag(std::string_view text, std::string_view key);
/// economy.json's fan_maps.enabled, found the way package_release.ps1 finds it; nothing when it is not there exactly once.
std::optional<bool> FanMapsOn(const std::string& text);

// ---- the plan ----------------------------------------------------------------------------------------------------------

struct Plan {
    std::vector<FileEntry> fetch;    // differs or missing, and not in the cache: downloaded
    std::vector<FileEntry> copy;     // differs or missing, already in the cache
    std::vector<FileEntry> same;     // already as the version has it
    std::vector<std::string> remove; // the last install's files this version has no more (never a player's own)
    std::uint64_t fetchBytes = 0;    // what the downloads weigh as sent
    bool Nothing() const { return fetch.empty() && copy.empty() && remove.empty(); }
};

/// `local(path)`: the installed file's SHA-256, or nothing when it is not there. `owned`: what the last install wrote, path
/// and fingerprint; a plan removes only those, and only while they are still what it wrote (another mod's dinput8.dll put
/// over ours stays). `cached`: the fingerprints already in the launcher's cache.
struct Owned {
    std::string path;
    std::string sha256;
};
Plan MakePlan(const std::vector<FileEntry>& target, const std::function<std::optional<std::string>(const std::string&)>& local,
              const std::vector<Owned>& owned, const std::set<std::string>& cached);

// ---- finding the game --------------------------------------------------------------------------------------------------

inline constexpr std::string_view kSteamAppId = "21690";  // Resident Evil 5 (Gold Edition)
/// The library folders of Steam's libraryfolders.vdf, unescaped.
std::vector<std::string> SteamLibraries(std::string_view vdf);
/// An appmanifest's installdir.
std::optional<std::string> AcfInstallDir(std::string_view acf);
/// A Linux path as Wine shows it ("/home/deck/x" -> "Z:\home\deck\x"); a Windows path as it is.
std::string WinePath(std::string_view path);

}  // namespace rm::launcher
