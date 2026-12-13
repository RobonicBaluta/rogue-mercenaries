#pragma once

#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "rm/motion_edits.h"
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

// A player's own motion lists beside another player's archive holding the same paths with other lists (rm/costume_looks.h
// BuildMovesArchive; 2026-12-13, Claire Ultimate's melee lost to Battle Suit Jill's lists in split screen):
// <data>\generated\looks\<skin>.moves.arc, built from the motion lists alone of the skin's archive and the others' (read past
// every redirect) on a thread of its own, kept while the files it comes from are unchanged, read by the game as
// Image\Archive\rmMoves_<skin>.arc with the stage's loads.

/// Asks for the skin's own lists: those of `skinArchive` (the archive the player is shown in) that one of `others` (the
/// archives the other players are shown in) holds at the same path with other data. Asking again for the same is nothing.
/// With `edits` (your own animation edits, motion_edits.h; `editsKey` their rm::motionedit::Key): a list of the skin's archive an
/// edit was made from is that edit's list, copied with or without another player (`others` may then be empty).
void RequestMoves(const Paths& paths, const std::string& skinId, const std::filesystem::path& skinArchive,
                  const std::vector<std::filesystem::path>& others, std::shared_ptr<const std::vector<rm::motionedit::Edit>> edits = nullptr,
                  const std::string& editsKey = std::string());

struct Moves {
    std::filesystem::path archive;  // the built file (empty when no list differs: nothing to load)
    std::vector<std::pair<std::string, std::string>> lists;  // each list as the class loads it, and its copy
    std::map<std::string, std::string> edited;               // each copy carrying your edit: its path -> the edit's name
};
/// The skin's own lists once worked out (`lists` empty when none differs); nullopt before, or when they could not be.
std::optional<Moves> ReadyMoves(const std::string& skinId);

}  // namespace rmre5::lookpack
