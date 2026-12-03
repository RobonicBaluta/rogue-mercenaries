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
/// Its timing for the slab (a default when its file is missing).
stylecall::Clip ClipFor(int letter);

}  // namespace rmre5::stylevoice
