#pragma once

// The mod's own music player (the Rogue soundtracks, 2026-12-07: the user picked "a taste and a jukebox": a 20-second taste
// of an album in the SHOP's MUSIC tab, and a MUSIC page under STATISTICS that plays any track they own, start to end; and
// the shops' songs, the Shop Songs answers of the same day). In the arenas and the menus the game plays the albums itself
// (music.h); this plays on a worker thread: the Ogg file decoded with stb_vorbis, sent to the default speakers through an
// audio session of its own. The jukebox turns the game's own session (its menu music and sounds) down and back up after; a
// shop song does not (its caller turns the game's music alone down, engine::SetMusicScale). A marker
// (<data>\music_duck.flag, the game's volume in it) puts the game's volume back at the next launch if the game closes
// while a track plays with the game turned down.

#include <filesystem>
#include <string>

namespace rmre5::musicplayer {

/// Once, with the data folder: undoes a duck a closed game left behind.
void Configure(const std::filesystem::path& dataDir);

struct PlayOptions {
    double from = 0.0;     // seconds into the file
    double max = 0.0;      // seconds to play (<= 0: to its end), faded out at the end
    bool duckGame = true;  // the game's whole sound turned down under it (the jukebox, a taste); false: left as it is
    double fadeIn = 0.15;  // seconds
    float gain = 1.0f;     // times the game's own volume (a shop song: the Options music volume)
    // Loop points (seconds; loopEnd past loopStart): from loopEnd straight back to loopStart with no break, for as long as
    // `max` lasts (needed: > 0); Position stays within the file. None: to the file's end.
    double loopStart = 0.0, loopEnd = 0.0;
};

/// Plays `file` (an Ogg Vorbis stream) as `o` says; `id` names it (Current). Replaces whatever plays. A start within two
/// seconds of the file's end plays nothing and counts as played to its end (TakeFinished).
void Play(const std::filesystem::path& file, const std::string& id, const PlayOptions& o);
/// From `fromSeconds`, for `maxSeconds` (<= 0: to its end), the game turned down under it.
void Play(const std::filesystem::path& file, const std::string& id, double fromSeconds = 0.0, double maxSeconds = 0.0);
/// Fades out over `fadeSeconds` and stops (nothing when nothing plays).
void Stop(double fadeSeconds = 0.25);

/// The id of the track playing or starting (empty when none).
std::string Current();
/// The id of the track playing now (not one asked for and not started yet); Position is its.
std::string Playing();
/// Seconds played of the current track (from where it started), and its length.
double Position();
double Length();
/// The id of a track that played to its end (or its taste's) since the last call, then empty: the jukebox plays the next.
std::string TakeFinished();
/// The id of a track that could not play (no file, not Ogg Vorbis, no speakers) since the last call, then empty: the menu
/// song waits before it tries again (it tried each tick otherwise: menu-music, 2026-12-12).
std::string TakeFailed();

/// Every track's level on top of its own, 0..1: MOD SETTINGS' SOUND tab (MUSIC VOLUME times MASTER), the dip while the
/// Merchant or the announcer speaks, 0 while the game is behind other windows. Followed within kMixRamp, no click; set
/// each tick (mod.cpp's DriveSoundMix). Any thread.
void SetMix(float mix);

/// The window is closing: stop now and give the game its volume back.
void Shutdown();

/// The shop song playing, for the SHOP's header line (the user's Shop Songs answer: "a line in the SHOP's header", beside
/// the Naira, for as long as the song plays): its title and "composer / album". Set each tick by the shop songs (mod.cpp),
/// read by the panels' draw. An empty title: none.
struct ShopLine {
    std::string title, by;
};
void SetShopLine(ShopLine line);
ShopLine CurrentShopLine();

}  // namespace rmre5::musicplayer
