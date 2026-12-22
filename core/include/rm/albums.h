#pragma once

// Rogue soundtracks (the user, 2026-12-07: "Custom sountracks instead of the mercenaries or the battle theme in the menu,
// I'd say to unlock them via store with credits"; their idea on the workshop: "We will make albums ... I will come with
// song for menu, songs for bosses, songs for normal play. once you buy the album you can select it"). Albums are listed in
// configs\music.json: each is bought in the SHOP's MUSIC tab (or on the MUSIC screen) and switched on there. Its songs play
// through the game's own music player in the arenas (the Mercenaries theme's place, a boss arena's too) and through the
// mod's own player in the menus and the shops. A song marked for no place fills those no song is marked for. The places
// are set on Rogue Desk's Albums page (the user's Music Overlaps answer, 2026-12-07), else by the album's folders.
// The files are Ogg Vorbis, 48 kHz stereo, made from the composer's masters when the package is built
// (scripts/music_pack.py), as the game's own .sngw streams are.

#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <utility>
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
    std::vector<Plays> plays;  // where it plays; empty (and `characters`, `maps`, `later` empty): where no song is marked
    // "character:<id>" places: the characters (configs\characters.json ids) whose runs it joins the arenas' turns in (the
    // user's Music Overlaps answers, 2026-12-07: "Joins the battle songs", "Per character": every costume of theirs).
    std::vector<std::string> characters;
    // "map:<id>" places: the maps (configs\maps.json ids) whose arena it plays in, in place of the arenas' turns (the New Maps
    // and Arenas workshop, 2026-12-15, p-theme: "A song can be set to one map. The arena playlist plays everywhere else.").
    std::vector<std::string> maps;
    // Places this build does not know, kept so such a song stays out of the others.
    std::vector<std::string> later;
    double loop_start = -1.0;  // seconds; below 0: from the file's own LoopStart comment, else the whole track loops
    double loop_end = -1.0;
    [[nodiscard]] bool MarkedFor(Plays p) const;
    [[nodiscard]] bool ForCharacter(std::string_view character_id) const;
    [[nodiscard]] bool ForMap(std::string_view map_id) const;
    /// Marked for nothing: it plays in the places no song of its album is marked for (TracksFor).
    [[nodiscard]] bool Unmarked() const { return plays.empty() && characters.empty() && maps.empty() && later.empty(); }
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
    /// The game's Mercenaries Reunion tracks are in this install (the adapter sets it from the game's files; kReunionTile):
    /// without them its tile is not there.
    bool reunion = true;
    [[nodiscard]] const Album* Find(std::string_view album_id) const;
};

/// configs\music.json: {"albums": [{id, title, composer, cover, color, price, public, tracks: [{id, title, file, source,
/// plays: ["arena"|"battle"|"boss"|"menu"|"shop"|"character:<id>"|"map:<id>"], loop_start, loop_end}]}]}. An album or track without an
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

// ---- the MUSIC screen (the user, 2026-12-08: "it has to be the album covers and a selector of what albums are gonna be
// playing"; their Music Menu workshop answers, https://claude.ai/artifact/PKK5EAGo6WD3sPDjKc29Wr) ---------------------------
// Every album is a cover switched on or off, the game's own music two tiles beside them (MERCENARIES THEME, BATTLE THEMES:
// "Two tiles of the game's"); every tile that's on plays, each in the places its songs are set for ("One switch per album").
// Several on take turns ("Albums take turns", their note: "a bit more random, not sequencial"): each time a random tile
// that's on, every one as likely, then the next of its songs. The selection replaces MOD SETTINGS' MUSIC cycle; today's
// value carries over (SelectionFromSetting).

inline constexpr const char* kThemeTile = "@mercenaries";  // the Mercenaries theme
inline constexpr const char* kBattleTile = "@battle";      // the game's battle themes (a boss arena: its campaign track)
/// The Mercenaries Reunion's music (the Reunion Music workshop, 2026-12-22, the user's answers: "its own tile, the third of
/// the game's", "all three, each in its place", free, on for everyone after the update): the Reunion theme in the arenas
/// and boss arenas, Colors -Reunion Mix- the menu song, Dreamy Loops -Reunion Mix- the shops' song. The game's own Gold
/// edition files; the adapter leaves the tile out where they are missing.
inline constexpr const char* kReunionTile = "@reunion";
/// The Reunion tile's menu and shop songs (game songs: the adapter plays the game's own files through the mod's player).
inline constexpr const char* kReunionMenuSong = "@reunion#colors";
inline constexpr const char* kReunionShopSong = "@reunion#dreamy";
/// The game's own menu music in the menus' turns while a game tile is on (its group's id; kGameMenuMusic its one key).
inline constexpr const char* kGameMenuGroup = "@game";

/// The tiles switched on: kThemeTile, kBattleTile, kReunionTile and album ids.
using Selection = std::vector<std::string>;

bool IsGameTile(std::string_view id);
/// A game tile's own song for the menus or the shops (kReunionMenuSong, kReunionShopSong): not an album's TrackKey.
bool IsGameSong(std::string_view key);
bool IsOn(const Selection& on, std::string_view id);
/// Today's MUSIC value as tiles (the workshop's "decided without asking"): MERCENARIES the theme alone, BATTLE THEMES the
/// theme and the battle themes, an album that album alone, EVERYTHING every tile and every album owned; the Reunion beside
/// each (its workshop's "on, taking turns").
Selection SelectionFromSetting(const Setting& s, const Catalog& catalog, const StringSet& owned);
/// What plays: the tiles on that still exist (the game's three, the Reunion's only with Catalog::reunion; albums listed and
/// owned), in the screen's order (the game's tiles, then the catalogue's); none left (an album no longer owned was the only
/// one): the theme and the battle themes.
Selection EffectiveSelection(const Selection& on, const Catalog& catalog, const StringSet& owned);
/// The game tiles an update added, switched on once beside a selection saved before them (kReunionTile, 2026-12-22: "it
/// comes on beside what they have"). `offered`: the ones already offered (menu_settings.json), each added to it; `saved`
/// false (no selection saved: SelectionFromSetting has them) leaves `on` as it is. A tile this install lacks (the Reunion
/// without Catalog::reunion) waits, offered once its files are there. True when `on` or `offered` changed.
bool OfferNewTiles(Selection& on, bool saved, std::vector<std::string>& offered, const Catalog& catalog);
/// Tile `id` switched (on what plays now, EffectiveSelection's). False, `on` as it was, when it is the last one on ("At least
/// one stays on") or no tile that plays (an album not owned).
bool Toggle(Selection& on, std::string_view id, const Catalog& catalog, const StringSet& owned);
/// An album just bought comes on, beside the ones on ("An album you buy comes on straight away").
Selection WithAlbum(const Selection& on, std::string_view album_id, const Catalog& catalog, const StringSet& owned);
/// The value MOD SETTINGS' MUSIC of an older build reads for a selection (saved beside it): the theme alone MERCENARIES, the
/// game's tiles BATTLE THEMES, one album alone that album, anything else EVERYTHING (the Reunion, unknown there, aside).
Setting SettingForOlderBuilds(const Selection& effective);

/// A tile's songs for a place: its id (kThemeTile, kBattleTile, kReunionTile, kGameMenuGroup or an album's) and its tracks
/// (TrackKey; a game tile's arena tracks are the adapter's own, so empty here; kGameMenuGroup's kGameMenuMusic; the Reunion's
/// menu and shop songs kReunionMenuSong, kReunionShopSong).
struct SongGroup {
    std::string id;
    std::vector<std::string> keys;
    friend bool operator==(const SongGroup& a, const SongGroup& b) { return a.id == b.id && a.keys == b.keys; }
};

/// Where each tile on plays (EffectiveSelection's), a group per tile and place ("Each place plays the songs set for it from
/// the albums that are on. If none of them has a song for a place, it falls back as it does today"; with one album on,
/// everything sounds as picking that album did):
/// - arena: the theme's tile, the battle themes' tile, the Reunion's, each album's battle songs (else its unmarked songs,
///   else all), with the players' character songs (`characters`) in their album's group;
/// - boss: the theme's tile, the battle themes' (the boss's campaign track), the Reunion's, each album's boss songs; none: `boss_fallback`,
///   `arena`'s groups without the character songs ("with no boss songs, the battle songs play"), which a boss arena also
///   plays when the adapter finds none of `boss` (a battle themes' tile alone and no campaign track for the boss);
/// - menu: the game's menu music (kGameMenuGroup) while the theme's or the battle themes' tile is on, the Reunion's menu song
///   (kReunionMenuSong), each album's menu songs; none: each album's unmarked songs, else all of them;
/// - shop: the Reunion's shop song (kReunionShopSong), each album's shop songs; none: the shops keep the game's music.
/// On a map with songs of its own (`map`: its id, AlbumTrack::maps; the albums on and owned) those alone are `arena`, `boss` and
/// `boss_fallback`.
struct PlacePools {
    std::vector<SongGroup> arena, boss, boss_fallback, menu, shop;
};
PlacePools PoolsForSelection(const Selection& effective, const Catalog& catalog, const StringSet& owned,
                             const std::vector<std::string>& characters = {}, std::string_view map = {});
/// Every key of `groups`, each once, in order.
std::vector<std::string> GroupKeys(const std::vector<SongGroup>& groups);

/// The arenas' turns over groups: each arena a random group (every one as likely), never the same one three arenas in a
/// row while there is another; within it the next of its own shuffled round (rm::music::Rotation).
class GroupTurns {
public:
    explicit GroupTurns(std::uint64_t seed = 0x5DEECE66Dull);
    /// The next track; empty with no group that has a track. `groups`' order does not matter.
    std::string Next(const std::vector<SongGroup>& groups);
    [[nodiscard]] const std::string& LastGroup() const { return last_; }

private:
    std::uint64_t NextRandom();
    std::uint64_t state_;
    std::string last_;
    int run_ = 0;  // arenas in a row the last group had
    std::vector<std::pair<std::string, Rotation>> rounds_;
};

/// The menus' and the shops' next song over groups: a random group (every one as likely; one whose only song is `last` is
/// passed over while another has one), then a random song of it, not `last` while it has another.
std::string NextGroupedSong(const std::vector<SongGroup>& groups, std::string_view last, std::uint64_t random);

// ---- the mod's player ---------------------------------------------------------------------------------------------------

struct Envelope {
    float level = 1.0f;  // 0..1
    bool done = false;   // the play is over: its end, its taste's end or a stop's fade
};
/// The player's level `played` seconds into a play: up from 0 over `fade_in`; down over the last `fade_out` seconds before
/// `limit` (<= 0: no limit); down over `stop_fade` from a stop asked at `stop_at` (< 0: none). A fade-in's silent start is
/// never the end (the 20:42 log of 2026-12-07: every play from 0 s ended at once, the shop song restarted 152 times).
Envelope PlayEnvelope(double played, double fade_in, double limit, double fade_out, double stop_at, double stop_fade);
/// How long a song with loop points (seconds) plays in one turn from `from`: round its loop without a break until at least
/// `turn` seconds have played, to its loop's end (the Reunion's mixes loop every 24 and 64 seconds: played to their loop's
/// end and faded back in, the shops' song dipped every 24 s; the Reunion Music build's second read, 2026-12-22). 0: no loop
/// (`loop_end` not past `loop_start` by a second).
double LoopedTurn(double from, double loop_start, double loop_end, double turn);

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
/// ShopVisit and ShopSongEnded over the MUSIC screen's groups (their pool: GroupKeys; the next song NextGroupedSong's).
ShopSongPick GroupedVisit(const ShopSongMemory& memory, const std::vector<SongGroup>& groups, std::string_view run, std::uint64_t random);
ShopSongPick GroupedSongEnded(std::string_view ended, const std::vector<SongGroup>& groups, double loop_start, std::uint64_t random);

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
