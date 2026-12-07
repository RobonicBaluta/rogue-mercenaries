#pragma once

// The music (2026-11-22, the user: "cycle through the games battle themes ... the mercenaries theme should also be there,
// but not always"; 2026-12-07, the Rogue soundtracks: albums bought in the SHOP, picked on MOD SETTINGS' MUSIC, playing
// "Bosses, arenas, menus, everything"). The game plays every track itself, from its stream lists: a few of the lists'
// entries are slots another track can play in. The Mercenaries theme's (s_bgm020, which every match opens as it starts;
// <data>\music_theme.txt names another) plays each arena's and boss arena's track; the title menu's (bgm003) and the stage
// screen's (bgm007, where the Rogue menu opens between arenas) play an album's menu songs. A slot's file is read from the
// track's (a file redirect: a game track's .sngw, or an album's converted one under <mod>\music\<album>\) and its entry in
// the game's loaded list, and the info block made from it, take the track's size, length and loop points. A slot is only
// changed while its own track is not playing (a change under a playing track crashed the game, 2026-11-22). No game file
// is changed.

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
    rm::music::Setting setting;                    // MOD SETTINGS' MUSIC, as chosen
    bool inRun = false;                            // a run is active
    bool inMatch = false;                          // a match is on (its track may be playing: no swap of the theme's then)
    std::filesystem::path dataDir;
    std::filesystem::path musicDir;                // <mod>\music: the albums' files
    double now = 0.0;
};

/// Each tick: the streams the game opened (logged), the menus' slots once their tracks are not playing, the theme's
/// own track back once no run is on (two minutes after the last arena was armed: a run's first match starts its run).
void Tick(const Context& c);
/// The next arena's track (the match about to load): call when it is armed. The swap itself is made once no match is on
/// (Tick), never under a playing track. `bossTrack`: a boss arena's campaign track (MapBoss::music), which the battle
/// themes play there (an album plays its boss songs).
void NextArena(double now, const std::string& bossTrack = {});
/// The file redirects of the tracks playing in the slots, and a key that changes with them.
std::vector<fileredirect::Redirect> Redirects();
std::string RedirectKey();

/// An album track in the theme's place (the arena's or boss arena's music), for the now-playing card.
struct AlbumPlaying {
    std::string key;  // rm::music::TrackKey
    std::string title, composer, album;
};
std::optional<AlbumPlaying> ArenaAlbumTrack();

/// An album track's converted file.
std::filesystem::path TrackFile(const std::filesystem::path& musicDir, const rm::music::Album& album, const rm::music::AlbumTrack& track);

}  // namespace rmre5::music
