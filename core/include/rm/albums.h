#pragma once

// Rogue soundtracks (the user, 2026-12-07: "Custom sountracks instead of the mercenaries or the battle theme in the menu,
// I'd say to unlock them via store with credits"; their idea on the workshop: "We will make albums ... I will come with
// song for menu, songs for bosses, songs for normal play. once you buy the album you can select it"). Albums are listed in
// configs\music.json: each is bought in the SHOP's MUSIC tab and picked on MOD SETTINGS' MUSIC row. Its songs play
// through the game's own music player: an arena's in the Mercenaries theme's place, a boss arena's too, the menus' in the
// title menu's and stage screen's places. A song marked for none of the three plays wherever its album does.
// The files are Ogg Vorbis, 48 kHz stereo, made from the composer's masters when the package is built
// (scripts/music_pack.py), as the game's own .sngw streams are.

#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "rm/common.h"
#include "rm/music.h"

namespace rm::music {

enum class Plays { Arena, Boss, Menu };

struct AlbumTrack {
    std::string id;
    std::string title;
    std::string file;          // the converted stream under <data>\music\<album id>\ ("granade-burst-tech.sngw")
    std::string source;        // the composer's file the package converts (not shipped)
    std::vector<Plays> plays;  // where it plays; empty (and `later` empty): wherever its album does
    // Places this build plays no song yet, kept so such a song stays out of the others: "shop", "character:<id>" (the
    // user, 2026-12-07: "how can I select what song is supposed to be menu or shop or boss ... the future posibility to add
    // character songs"). scripts/music_pack.py sets both from the album folder's subfolders.
    std::vector<std::string> later;
    double loop_start = -1.0;  // seconds; below 0: from the file's own LoopStart comment, else the whole track loops
    double loop_end = -1.0;
    [[nodiscard]] bool MarkedFor(Plays p) const;
    /// Marked for nothing: it plays wherever its album does.
    [[nodiscard]] bool Unmarked() const { return plays.empty() && later.empty(); }
};

struct Album {
    std::string id;
    std::string title;
    std::string composer;
    std::string cover;            // its square picture under <data>\music\<album id>\ (a PNG)
    std::string color = "#C9A227"; // its tile's colour when no cover loads
    std::int64_t price = 150;      // Credits
    bool public_release = false;   // in public packages too (the composer said yes); else closed betas only
    std::vector<AlbumTrack> tracks;
    [[nodiscard]] const AlbumTrack* FindTrack(std::string_view track_id) const;
};

struct Catalog {
    std::vector<Album> albums;
    [[nodiscard]] const Album* Find(std::string_view album_id) const;
};

/// configs\music.json: {"albums": [{id, title, composer, cover, color, price, public, tracks: [{id, title, file, source,
/// plays: ["arena"|"boss"|"menu"], loop_start, loop_end}]}]}. An album or track without an id is skipped (`error` says
/// so); a track without a file gets "<id>.sngw".
Catalog ParseCatalog(const nlohmann::json& json, std::string* error = nullptr);

/// A track's key in the music's turns ("album:<album>/<track>"), and back.
std::string TrackKey(std::string_view album_id, std::string_view track_id);
bool IsTrackKey(std::string_view key);
bool SplitTrackKey(std::string_view key, std::string& album_id, std::string& track_id);

/// The tracks of `album` that play in `where`: those marked for it, else (`fallback`) every track.
std::vector<const AlbumTrack*> TracksFor(const Album& album, Plays where, bool fallback);

// ---- MOD SETTINGS' MUSIC ---------------------------------------------------------------------------------------------

enum class Choice { Mercenaries, BattleThemes, Album, Everything };

struct Setting {
    Choice choice = Choice::BattleThemes;
    std::string album;  // Choice::Album
    friend bool operator==(const Setting& a, const Setting& b) { return a.choice == b.choice && a.album == b.album; }
    friend bool operator!=(const Setting& a, const Setting& b) { return !(a == b); }
};

/// settings' "music": "mercenaries", "battle", "album:<id>" or "everything"; empty (older settings): from
/// "music_rotation" (true the battle themes, false the theme).
Setting ParseSetting(std::string_view text, bool legacy_rotation);
std::string SettingText(const Setting& s);

/// What MUSIC can say: MERCENARIES, BATTLE THEMES, each owned album (the catalogue's order), EVERYTHING (with one owned).
std::vector<Setting> SettingValues(const Catalog& catalog, const StringSet& owned);
/// The value after `current` (an unknown one goes to the first).
Setting NextSetting(const Setting& current, const Catalog& catalog, const StringSet& owned);
/// The setting as it plays: an album no longer owned or no longer listed plays the battle themes, as does EVERYTHING
/// with none owned.
Setting Effective(const Setting& s, const Catalog& catalog, const StringSet& owned);

/// Where each kind of music comes from under a setting (album tracks by TrackKey; the adapter adds the game's).
struct Pools {
    bool theme = true;                 // the Mercenaries theme in the arena turns
    bool battle = false;               // the game's battle themes in the arena turns
    std::vector<std::string> arena;    // album tracks in the arena turns
    bool boss_campaign = false;        // a boss arena may play its campaign track
    std::vector<std::string> boss;     // album tracks a boss arena may play (none, nor campaign: the arena turns)
    bool menu_game = true;             // the menus may play the game's own tracks
    std::vector<std::string> menu;     // album tracks the menus may play
};
/// MERCENARIES: the theme everywhere (bosses too, as before). BATTLE THEMES: the theme and the battle themes, a boss its
/// campaign track. An album: only its songs: arenas its arena songs, bosses its boss songs, the menus its menu songs, each
/// falling back to all its songs. EVERYTHING: the battle themes' turns with every owned album's arena songs; a boss its
/// campaign track or an album's boss song; the menus the game's or an album's menu song (marked ones only).
Pools PoolsFor(const Setting& effective, const Catalog& catalog, const StringSet& owned);

// ---- the streams --------------------------------------------------------------------------------------------------

struct OggInfo {
    int channels = 0;
    std::uint32_t rate = 0;
    std::uint64_t samples = 0;  // the last page's granule position
    std::uint32_t loop_start = kNoLoop, loop_end = kNoLoop;  // its LoopStart / LoopEnd comments
    std::string title;          // its TITLE comment
};
/// An Ogg Vorbis file's numbers: `head` its first bytes (the identification and comment headers; 64 KB is plenty),
/// `tail` its last bytes (the last page). False, with `error`, when they are not one's.
bool ProbeOgg(const std::vector<std::uint8_t>& head, const std::vector<std::uint8_t>& tail, OggInfo& out, std::string* error = nullptr);

/// A stream-list entry for a converted track (what the theme's entry takes while it plays there): its size, length,
/// channels, and loop points (the config's seconds, else the file's comments, else the whole track).
StreamEntry EntryFor(const OggInfo& info, std::uint32_t file_size, const AlbumTrack& track, std::string path);

}  // namespace rm::music
