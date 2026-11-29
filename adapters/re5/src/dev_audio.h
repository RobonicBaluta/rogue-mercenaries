#pragma once

#include <filesystem>

namespace rmre5 {

bool SetOwnAudioMute(bool mute);
// Worker thread: mutes (and leaves a marker) or, if a marker from an earlier
// muted run exists, unmutes. Blocks for about 30 s while the session appears.
void ManageDevAudio(const std::filesystem::path& dataDir, bool mute);
// Window thread on WM_CLOSE: undo a developer mute while the session exists.
void RestoreDevAudioOnExit();

// The game's sound for a moment (2026-11-29): RE5's game over, the way a co-op run with a player down goes on to its
// next arena, is silent. MuteForTransition(true) from any thread mutes the session unless it is muted already (the
// player's mixer, the developer option) and leaves the developer option's marker, so a crash meanwhile is undone at the
// next launch; TickTransitionMute, once a frame, unmutes when a new match's arena runs or after 15 s.
void ConfigureTransitionMute(const std::filesystem::path& dataDir);
void MuteForTransition(const char* why);
void TickTransitionMute(int matchGeneration, bool arenaRunning);

}  // namespace rmre5
