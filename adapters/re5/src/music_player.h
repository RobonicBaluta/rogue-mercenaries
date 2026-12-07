#pragma once

// The mod's own music player (the Rogue soundtracks, 2026-12-07: the user picked "a taste and a jukebox": a 20-second taste
// of an album in the SHOP's MUSIC tab, and a MUSIC page under STATISTICS that plays any track they own, start to end). In
// the arenas and the menus the game plays the albums itself (music.h); this plays in the menus only, on a worker thread:
// the Ogg file decoded with stb_vorbis, sent to the default speakers through an audio session of its own, while the game's
// own session (its menu music and sounds) is turned down and back up after. A marker (<data>\music_duck.flag, the game's
// volume in it) puts the game's volume back at the next launch if the game closes while a track plays.

#include <filesystem>
#include <string>

namespace rmre5::musicplayer {

/// Once, with the data folder: undoes a duck a closed game left behind.
void Configure(const std::filesystem::path& dataDir);

/// Plays `file` (an Ogg Vorbis stream) from `fromSeconds`, for `maxSeconds` (<= 0: to its end), fading in and out; `id`
/// names it (Current). Replaces whatever plays.
void Play(const std::filesystem::path& file, const std::string& id, double fromSeconds = 0.0, double maxSeconds = 0.0);
/// Fades out and stops (nothing when nothing plays).
void Stop();

/// The id of the track playing or starting (empty when none).
std::string Current();
/// Seconds played of the current track (from where it started), and its length.
double Position();
double Length();
/// The id of a track that played to its end (or its taste's) since the last call, then empty: the jukebox plays the next.
std::string TakeFinished();

/// The window is closing: stop now and give the game its volume back.
void Shutdown();

}  // namespace rmre5::musicplayer
