#pragma once

#include <filesystem>
#include <string>

#include "settings.h"

// A unique's own look beside its base gun (rm/gun_models.h; research/beside.md): <data>\generated\beside\<named id>.arc,
// built from its weapon mod's archive (read, never written) on a thread of its own the first time a run holds the unique
// beside a gun of its base, and kept while that archive is unchanged. The game reads it as
// Image\Archive\rmBeside_<named id>.arc (a file redirect) with a run's loads, so the unique's model and textures are in
// memory under paths of their own, beside the base gun's game archive.
namespace rmre5::besidepack {

/// Asks for the unique's archive, built from `modArchive` (its mod's copy of the base gun's archive) around the base gun's
/// model path (rm::gunmodel::BaseModelPath): at once when built before from the same file, else on the builder's thread.
/// Asking again for the same is nothing.
void Request(const Paths& paths, const std::string& namedId, const std::filesystem::path& modArchive, const std::string& baseModelPath);
/// The unique's archive once it is there; empty before, or when it could not be built (said in the log once).
std::filesystem::path Ready(const std::string& namedId);
/// The path its model loads at (rm::gunmodel::BesideModelPath); empty while it is not Ready.
std::string ModelPath(const std::string& namedId);

}  // namespace rmre5::besidepack
