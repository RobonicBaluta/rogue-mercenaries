#pragma once

// The music (2026-11-22, the user: "cycle through the games battle themes ... the mercenaries theme should also be there,
// but not always"; 2026-12-07, the Rogue soundtracks: albums bought in the SHOP, picked on MOD SETTINGS' MUSIC, playing
// "Bosses, arenas, menus, everything"). The game plays every track itself, from its stream lists: a few of the lists'
// entries are slots another track can play in. The Mercenaries theme's (s_bgm020, which every match opens as it starts;
// <data>\music_theme.txt names another) plays each arena's and boss arena's track. The slot's file is read from the
// track's (a file redirect: a game track's .sngw, or an album's converted one under <mod>\music\<album>\) and its entry in
// the game's loaded list, and the info block made from it, take the track's size, length and loop points. The slot is only
// changed while its own track is not playing (a change under a playing track crashed the game, 2026-11-22). No game file
// is changed. The menus' album songs play through the mod's own player (mod.cpp, the Music Overlaps answers of
// 2026-12-07): the game's menu tracks keep their own music, and this tells which of them the game opened last.

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "file_redirect.h"
#include "rm/albums.h"

namespace rmre5::music {

struct Context {
    const rm::music::Catalog* catalog = nullptr;  // configs\music.json
    const rm::StringSet* owned = nullptr;          // the albums owned (all of them on the unlocked package)
    rm::music::Selection selection;                // the MUSIC screen's tiles that play (rm::music::EffectiveSelection)
    bool inRun = false;                            // a run is active
    bool inMatch = false;                          // a match is on (its track may be playing: no swap of the theme's then)
    bool stageUp = false;                          // players on the stage: an ended match's stage (and its track) still up
    std::filesystem::path dataDir;
    std::filesystem::path musicDir;                // <mod>\music: the albums' files
    std::filesystem::path modDir;                  // <game>\RogueMercenaries: a file in it is never the game's music
    std::vector<std::string> characters;           // the run's players on this PC (character ids): their songs join the arenas
    double now = 0.0;
};

/// Each tick: the streams the game opened (logged), the armed track once the one in the theme's place has given way,
/// the theme's own track back once no run is on (two minutes after the last arena was armed: a run's first match starts
/// its run) and, at a run's end, once its last stage's track has given way too (music_handover.h).
void Tick(const Context& c);
/// The next arena's track (the match about to load): call when it is armed. The swap itself is made once no match is on
/// (Tick), never under a playing track. `bossTrack`: a boss arena's campaign track (MapBoss::music), which the battle
/// themes play there (an album plays its boss songs).
void NextArena(double now, const std::string& bossTrack = {});
/// The run's players on this PC (character ids): their character songs join the arenas' turns from the next NextArena.
/// Tick sets it from its Context too.
void SetCharacters(const std::vector<std::string>& characters);
/// The map the next NextArena is for (a maps.json id; empty: none): a song set for it plays there in place of the turns.
void SetMap(const std::string& map);
/// The file redirects of the tracks playing in the slots, and a key that changes with them.
std::vector<fileredirect::Redirect> Redirects();
std::string RedirectKey();

/// An album track in the theme's place (the arena's or boss arena's music), for the now-playing card.
struct AlbumPlaying {
    std::string key;  // rm::music::TrackKey
    std::string title, composer, album;
    std::string albumId;
};
std::optional<AlbumPlaying> ArenaAlbumTrack();

/// The game's own music as the menus' song needs it: the kind of track the game opened last and when (the clock Tick is
/// given). Menu: the title menu's or the stage screen's (bgm003, bgm007); Results: the results screen's (bgm008); Other:
/// any other (an arena's, the campaign's).
enum class GameTrack { None, Menu, Results, Other };
struct GameMusic {
    GameTrack last = GameTrack::None;
    double at = -1.0;
    int opens = 0;  // tracks opened so far
};
GameMusic LastGameTrack();
/// An arena was armed (NextArena) and its match has not begun yet (a run between two arenas, or loading its first): the
/// menus the game passes through on the way are no stretch of menus.
bool ArenaOnItsWay(double now);

/// A game tile's tracks (rm::music::kThemeTile: the theme; kBattleTile: the battle themes; kReunionTile: the Reunion theme
/// and its two mixes), for the MUSIC screen's taste: each one's file and where its loop starts (seconds; 0 none). Empty when
/// the game's lists are not read yet or have none.
struct GameTrackFile {
    std::filesystem::path file;
    double loopStart = 0.0;
};
std::vector<GameTrackFile> GameTileTracks(const std::string& tile);

/// A game tile's menu or shop song (rm::music::IsGameSong: the Reunion's two mixes), which the mod's player plays from the
/// game's own file: its file, its loop (seconds) and its name. None when it is in no list or its file is missing.
struct GameSong {
    std::filesystem::path file;
    double loopStart = 0.0, loopEnd = 0.0;
    std::string title;
};
std::optional<GameSong> GameSongOf(const std::string& key);
/// The Mercenaries Reunion's three tracks are in the game's lists with their files (the Gold edition's): its MUSIC tile
/// is there (the user's answer: none where the files are missing).
bool ReunionThere();

/// An album track's converted file.
std::filesystem::path TrackFile(const std::filesystem::path& musicDir, const rm::music::Album& album, const rm::music::AlbumTrack& track);

}  // namespace rmre5::music
