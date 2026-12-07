#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "settings.h"

// A player's own look beside another in the same costume slot (rm/costume_looks.h; 2026-12-07, Piers with Barry online:
// each machine showed both players in its own player's look): <data>\generated\looks\<skin>.arc, built from the skin's
// archive (the mod's, or the game's own for the game's skin; read, never written, past every redirect) on a thread of its
// own the first time a pair asks for it, and kept while both files it comes from are unchanged. The game reads it as
// Image\Archive\rmLook_<skin>.arc (a file redirect) with the stage's loads, so the look's body model, textures and face are in
// memory under paths of their own beside the slot's archive.
namespace rmre5::lookpack {

/// Asks for the skin's look, built from `skinArchive` around the body model and face list `classArchive` (the game's own
/// archive of that costume slot) names: at once when built before from the same files, else on the builder's thread. Asking
/// again for the same is nothing.
void Request(const Paths& paths, const std::string& skinId, const std::filesystem::path& skinArchive, const std::filesystem::path& classArchive);

struct Look {
    std::filesystem::path archive;  // the built file
    std::string modelFrom, modelTo;  // the body model as the class loads it, and its copy
    std::string faceFrom, faceTo;    // the face's motion list, and its copy ("" when the skin has none)
};
/// The skin's look once it is built; nullopt before, or when it could not be built (said in the log once).
std::optional<Look> Ready(const std::string& skinId);

}  // namespace rmre5::lookpack
