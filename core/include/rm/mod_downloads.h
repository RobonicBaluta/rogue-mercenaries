#pragma once

// Rogue Launcher's MODS tabs for the downloads the mod finds in its mods folder: costumes, enemy mods, Project Bingo and
// Enhanced Movement (desk costume-mods-inside; the user, 2026-12-25: "add them directly on the launcher to get from nexus,
// but not from us, since its going to be a very large size"; their answers on the "Costume mods in the launcher"
// workshop, https://claude.ai/artifact/JNqHNU4CrvbPKDQhx33U4g). The list comes with the installed version
// (configs/characters.json, economy.json, downloads.json): what each download must bring, the file on its maker's page,
// its size. GET opens that file's page in the player's browser; the launcher catches the download in their Downloads
// folder, unpacks it into its drop folder as the game would and checks it here. No windows.h: the tests read it too.

#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace rm::moddl {

enum class Kind { Skin, Enemy, Bingo, Movement };

/// "skin", "enemy", "bingo", "movement": downloads.json's words, and the command line's.
const char* KindName(Kind k);

/// A file a costume's download must bring, found by name in any folder (as the game finds it): one of `sizes`, any if none.
struct Need {
    std::string name;
    std::vector<std::uint64_t> sizes;
};

/// What a download gives the player, for its tile: a costume, or an enemy.
struct Look {
    std::string who;       // the character's short name ("Chris"); "" for an enemy
    std::string whoId;     // the character's id ("chris")
    std::string name;      // the costume's or the enemy's name ("Western Gunslinger", "Regenerator")
    std::string portrait;  // its picture in configs/portraits ("" none)
    std::uint64_t bytes = 0;  // its own files (a costume's), the first size of each
    std::vector<Need> needs;  // a costume's own files (Piers's six share one name, each its own size)
};

struct Download {
    Kind kind = Kind::Skin;
    std::string folder;   // its drop folder's name ("Chris - Western Gunslinger")
    std::string rel;      // that folder from the game's folder, '/' between parts
    std::string title;    // the mod's name ("Chris Western Gunslinger")
    std::string author;   // its makers, as the configs credit them
    std::string page;     // its maker's page (Nexus, or the forum post)
    std::string get;      // what GET opens: the page's Files tab at the file, or the post's own download link
    std::string host;     // where GET goes: "Nexus Mods", "MediaFire", "Google Drive"
    std::string file;     // the file's name on that page ("Chris Western Gunslinger 1.1.2")
    std::string archive;  // the download's own file name, when known
    std::uint64_t size = 0;  // the download's size in bytes (0: not known)
    std::uint64_t kb = 0;    // only its size in KB is known (shown, never matched on)
    int nexusMod = 0, nexusFile = 0;
    std::vector<int> known;  // the file ids its Nexus page had when it was checked
    std::string dll;         // Project Bingo or a Movement plugin
    std::string sha256;      // exact download to accept when supplied
    bool needsEm = false;    // optional Movement add-on, installed separately from Enhanced Movement
    std::vector<Look> looks;

    std::string Id() const { return std::string(KindName(kind)) + ":" + folder; }
    bool Nexus() const { return nexusMod > 0 && nexusFile > 0; }
    /// The download's size, else its KB, else its costumes' files: what the tile says comes down.
    std::uint64_t Bytes() const;
};

struct List {
    std::vector<Download> items;
    std::string error;       // "" when read
    int nexusGameId = 2760;  // Resident Evil 5 Gold Edition's, on Nexus
    std::string nexusGame = "residentevil5goldedition";  // its name in Nexus's addresses
    int Find(std::string_view id) const;  // by Id() or folder (any case); -1 none
};

/// The installed version's three configs, as text. A drop folder of the configs that downloads.json has no line for still
/// shows (GET opens its page). Movement downloads have no other config and follow the costumes, enemies and Project Bingo.
List Read(const std::string& characters, const std::string& economy, const std::string& downloads);

/// A browser's download that may be a mod's: .zip, .rar or .7z.
bool IsArchiveName(std::string_view name);
/// A browser's file still coming in (Chrome and Edge .crdownload, Firefox .part, Opera .opdownload, Safari .download).
bool IsPartialName(std::string_view name);

/// A file found below a folder: its path from there, '/' or '\' between parts, and its size.
struct FileSeen {
    std::string rel;
    std::uint64_t size = 0;
};

struct Verdict {
    bool ok = false;
    std::string why;  // in the player's words, when not
};

/// Whether `files` (an unpacked download's, or the whole mods folder's) hold this download: every costume's files by name
/// and size, an enemy's .arc, the plugin's DLL.
Verdict Check(const Download& d, const std::vector<FileSeen>& files);
/// One costume of it: its own files by name and size.
Verdict CheckLook(const Download& d, const Look& look, const std::vector<FileSeen>& files);

/// The download a browser's file is, by its exact size, else by its name: -1 none.
int ByArchive(const List& l, std::string_view name, std::uint64_t size);

/// The Nexus page's Files tab, opened at the file: <page>?tab=files&file_id=<file>.
std::string NexusFileUrl(const std::string& page, int file);

/// api.nexusmods.com/v2/graphql's question (no key needed) for every Nexus page's files: the request's JSON body, "" when
/// the list has no Nexus download.
std::string NexusQuery(const List& l);
/// The Nexus mods whose page has a MAIN or UPDATE file that `known` has not: "a newer file on its page".
std::set<int> NexusNewer(const List& l, const std::string& reply);

// ---- Nexus with the player's personal API key: the test build Nexus asks to see before it gives the launcher a sign-in
// (its API policy: "a testing build of the application which demonstrates the intended usage", usable with a personal key).

struct NexusAccount {
    bool ok = false;       // the key works
    std::string name;
    bool premium = false;  // Nexus gives a program download links for Premium accounts only
};
/// api.nexusmods.com/v1/users/validate.json's answer.
NexusAccount NexusUser(const std::string& reply);
/// The REST call for a file's download links: .../v1/games/<game>/mods/<mod>/files/<file>/download_link.json.
std::string NexusLinkCall(const List& l, const Download& d);
/// The first https link of download_link.json's answer, "" when none.
std::string NexusLink(const std::string& reply);
/// The file name a download is saved as: `archive` when the list has it, else the link's last part (%-decoded). Only a
/// plain name with a ZIP, RAR or 7z ending; "" otherwise.
std::string LinkFileName(const std::string& link, const std::string& archive);

/// "10 MB", "720 MB", "1.4 GB".
std::string SizeText(std::uint64_t bytes);

}  // namespace rm::moddl
