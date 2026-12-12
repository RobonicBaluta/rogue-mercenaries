#pragma once

#include <filesystem>
#include <string>

#include "rm/gun_finish.h"
#include "settings.h"

// A season gun finish on a gun (rm/gun_finish.h; desk card seasonal-shop, the Season Shop Rework, 2026-12-11):
// <data>\generated\finish\<id>.arc, built from the player's own copy of the gun's archive (nativePC_MT\Image\Archive\
// uWpNN.arc, read, never written) on a thread of its own the first time a look worn here (this player's, or the online
// partner's) has it, and kept while that file and the finish's look are unchanged. The game reads it as
// Image\Archive\rmFinish_<id>.arc (a file redirect) with a run's loads, so the gun's painted copy is in memory under paths
// of its own, beside the game's gun; DriveFinishModels puts it on the gun's object.
namespace rmre5::finishpack {

/// Asks for the gun's finish archive (`id`: rm::gunfinish::FinishId), built from `gameArchive` around the gun's model path
/// with `paint`: at once when built before from the same file and look, else on a thread of its own. Asking again for the
/// same is nothing.
void Request(const Paths& paths, const std::string& id, const std::filesystem::path& gameArchive, const std::string& baseModelPath,
             const rm::gunfinish::Paint& paint);
/// The archive once it is there; empty before, or when it could not be built (said in the log once).
std::filesystem::path Ready(const std::string& id);
/// The path its model loads at; empty while it is not Ready.
std::string ModelPath(const std::string& id);
/// What a paint is, as text (the stamp's: a look changed in season.json builds the archive again).
std::string PaintKey(const rm::gunfinish::Paint& paint);

}  // namespace rmre5::finishpack
