// Wesker's style calls' sounds (style_call.h): <game>\RogueMercenaries\sounds\style\D.wav, C.wav, B.wav, A.wav, S.wav
// (16-bit PCM), played through Windows' own sound player on a thread of their own: a new call stops the one playing,
// mid-word, as the user asked. A missing file plays nothing (its letter still unrolls, on a default timing).
#pragma once

#include <filesystem>

#include "style_call.h"

namespace rmre5::stylevoice {

/// Reads the five clips once (later calls do nothing).
void EnsureLoaded(const std::filesystem::path& modDir);
/// Plays letter `letter`'s clip (0 D .. 4 S), cutting the one playing.
void Call(int letter);
/// His Uroboros form's lines (the Uroboros Wesker Oomph workshop, 2026-12-10, "his voice"), from the same player (a line
/// cuts what plays): sounds\uroboros\transform.wav as he transforms, end.wav as it ends. False when its file is missing
/// or not a 16-bit PCM WAV (nothing plays).
bool UroborosLine(bool ending);
/// MOD SETTINGS' SOUND tab: the letters' gain on their clips (STYLE VOICE times MASTER, rm::soundmix::StyleGain), the
/// Uroboros lines' (0.85 times CHARACTER VOICES times MASTER); `front` false (the game behind other windows): what plays
/// stops and nothing plays until it is back. Set each tick; a new gain scales a clip anew at its next play. Any thread.
void SetMix(double letterGain, double lineGain, bool front);
/// Its timing for the slab (a default when its file is missing).
stylecall::Clip ClipFor(int letter);

}  // namespace rmre5::stylevoice
