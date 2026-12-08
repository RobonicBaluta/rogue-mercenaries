#pragma once

// Rogue soundtracks (the user, 2026-12-07: "Custom sountracks instead of the mercenaries or the battle theme in the menu,
// I'd say to unlock them via store with credits"; their idea on the workshop: "We will make albums ... I will come with
// song for menu, songs for bosses, songs for normal play. once you buy the album you can select it"). Albums are listed in
// configs\music.json: each is bought in the SHOP's MUSIC tab and picked on MOD SETTINGS' MUSIC row. Its songs play
// through the game's own music player in the arenas (the Mercenaries theme's place, a boss arena's too) and through the
// mod's own player in the menus and the shops. A song marked for no place fills those no song is marked for. The places
// are set on Rogue Desk's Albums page (the user's Music Overlaps answer, 2026-12-07), else by the album's folders.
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

namespace rm {
struct RunState;
}

namespace rm::music {

// Shop: the shops (the user's Shop Songs answers, 2026-12-07): the run's SHOP and its ORGANIZE, the Back-Room Merchant and
// the Rogue menu's SHOP play it through the mod's own player, never the game's (only a song marked for them). Arena is the
// places' BATTLE (the user's Music Overlaps ask, 2026-12-07: "menu, shop, battle, boss, character"): "battle" reads as it.
enum class Plays { Arena, Boss, Menu, Shop };

struct AlbumTrack {
    std::string id;
    std::string title;
    std::string file;          // the converted stream under <data>\music\<album id>\ ("granade-burst-tech.sngw")
    std::string source;        // the composer's file the package converts (not shipped)
    std::vector<Plays> plays;  // where it plays; empty (and `characters`, `later` empty): where no song is marked
    // "character:<id>" places: the characters (configs\characters.json ids) whose runs it joins the arenas' turns in (the
    // user's Music Overlaps answers, 2026-12-07: "Joins the battle songs", "Per character": every costume of theirs).
    std::vector<std::string> characters;
    // Places this build does not know, kept so such a song stays out of the others.
    std::vector<std::string> later;
    double loop_start = -1.0;  // seconds; below 0: from the file's own LoopStart comment, else the whole track loops
    double loop_end = -1.0;
    [[nodiscard]] bool MarkedFor(Plays p) const;
    [[nodiscard]] bool ForCharacter(std::string_view character_id) const;
    /// Marked for nothing: it plays in the places no song of its album is marked for (TracksFor).
    [[nodiscard]] bool Unmarked() const { return plays.empty() && characters.empty() && later.empty(); }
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
/// plays: ["arena"|"battle"|"boss"|"menu"|"shop"|"character:<id>"], loop_start, loop_end}]}]}. An album or track without an
/// id is skipped (`error` says so); a track without a file gets "<id>.sngw".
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
    std::vector<std::string> shop;     // album tracks the shops play (none: the shops sound as the game makes them)
};
/// MERCENARIES: the theme everywhere (bosses too, as before). BATTLE THEMES: the theme and the battle themes, a boss its
/// campaign track. An album: only its songs: arenas its arena songs, bosses its boss songs (none: the arenas' songs, the
/// Music Overlaps answer "with no boss songs, the battle songs play"), the menus its menu songs, each falling back to all
/// its songs. EVERYTHING: the battle themes' turns with every owned album's arena songs; a boss its campaign track or an
/// album's boss song; the menus the game's or an album's menu song (marked ones only).
/// The shops, under every setting, only songs marked for them (the user's Shop Songs answers, 2026-12-07: an album with
/// none changes nothing, and MERCENARIES and BATTLE THEMES keep the game's music): an album its shop songs, EVERYTHING
/// every owned album's.
/// `characters`: the run's players on this PC (split screen: both; online: this PC's own). Their character songs join the
/// arenas' turns, under an album or EVERYTHING (the Music Overlaps answers, 2026-12-07: "Joins the battle songs", split
/// screen "Take turns"); the bosses and the menus keep theirs.
Pools PoolsFor(const Setting& effective, const Catalog& catalog, const StringSet& owned, const std::vector<std::string>& characters = {});

// ---- the menus' song (the user's Music Overlaps answer, 2026-12-07: "One menu song throughout") ---------------------------
// A menu song starts as the run ends and carries on through every menu screen (the run's end, the stage screen, the Rogue
// menu, the title menu) without restarting; at its end the next menu song starts; the next run's first arena stops it. It
// plays through the mod's own player with the game's menu music faded out under it, so only one song is heard. The songs
// take turns as the shops' do (ShopVisit and ShopSongEnded, with the stretch between two runs in place of the run).

/// The game's own menu music in the menus' turns (EVERYTHING): no song of the mod's, the game's music as it plays.
inline constexpr const char* kGameMenuMusic = "@game";
/// The menus' turns: the album songs for the menus, and kGameMenuMusic where the game's own may play (with no album song,
/// it alone).
std::vector<std::string> MenuPool(const Pools& pools);

// ---- the mod's player ---------------------------------------------------------------------------------------------------

struct Envelope {
    float level = 1.0f;  // 0..1
    bool done = false;   // the play is over: its end, its taste's end or a stop's fade
};
/// The player's level `played` seconds into a play: up from 0 over `fade_in`; down over the last `fade_out` seconds before
/// `limit` (<= 0: no limit); down over `stop_fade` from a stop asked at `stop_at` (< 0: none). A fade-in's silent start is
/// never the end (the 20:42 log of 2026-12-07: every play from 0 s ended at once, the shop song restarted 152 times).
Envelope PlayEnvelope(double played, double fade_in, double limit, double fade_out, double stop_at, double stop_fade);

// ---- the shops' song (the user's Shop Songs answers, 2026-12-07) --------------------------------------------------------
// "Where it left off": a song carries on from where the last shop visit left it; at its end the next shop song starts
// (never the same one twice in a row while there is another; a lone one again from its loop's start); a new run starts
// from the top again.

struct ShopSongMemory {
    std::string run;        // the run it was heard in (empty: the Rogue menu's SHOP, no run on)
    std::string key;        // the song last playing in a shop (TrackKey; empty: none yet)
    double position = 0.0;  // where it was left, in seconds
};

struct ShopSongPick {
    std::string key;    // TrackKey; empty: none (no shop song in the pool)
    double from = 0.0;  // seconds
};

/// The next song of `pool` after `last`: any but `last` while there is another (`random` picks), else the lone one.
std::string NextShopSong(const std::vector<std::string>& pool, std::string_view last, std::uint64_t random);
/// A shop opens: the remembered song where it was left, while it is still in `pool` and the run is the same; else the
/// next song from the top.
ShopSongPick ShopVisit(const ShopSongMemory& memory, const std::vector<std::string>& pool, std::string_view run, std::uint64_t random);
/// The song `ended` played to its end (or its loop's end): the next one from the top, or, alone in `pool`, it again from
/// `loop_start` (below 0: the top).
ShopSongPick ShopSongEnded(std::string_view ended, const std::vector<std::string>& pool, double loop_start, std::uint64_t random);

// ---- a run's safe zone (the user's Map Music ask, 2026-12-08: "The shop music should be there while we are on the map too,
// since it's still technically the safe zone. It feels kinda weird to hear the battle music come back while calmly thinking
// on my next move") ----
// From its SHOP to its next fight a run plays the shops' song, never the arena's: the SHOP (and its ORGANIZE), the map, the
// "?" stops met on it (the Back-Room Merchant among them) and their picks. Once the next arena is chosen the song carries on
// until the match is left or the fight begins, but none starts there (the next match opens on that same moment).

enum class SafeZone {
    None,      // a fight, its results and its rewards; no run
    Shop,      // the run's SHOP
    Merchant,  // the Back-Room Merchant ("?" stop) and the pick he hands over
    Map,       // the run's map: the next arena to choose
    Stop,      // another "?" stop met on the map, and the pick it gives
    Leaving,   // the next arena chosen, on its way: a song playing carries on, none starts
};
/// Where a run stands between two fights.
SafeZone SafeZoneOf(const RunState& s);
/// A shop song starts there when none plays (Leaving only keeps one playing).
inline bool StartsShopSong(SafeZone z) { return z != SafeZone::None && z != SafeZone::Leaving; }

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
