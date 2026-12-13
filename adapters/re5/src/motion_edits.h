#pragma once

#include <memory>
#include <string>
#include <vector>

#include "rm/motion_edits.h"
#include "settings.h"

// Your own animation edits (rm/motion_edits.h; roadmap a-loader-for-your-animation-edits). At start, on a thread of its own:
//
// - Each edited motion list (.lmt) in mods\Motions (at its top or in a folder there, two folders down) is turned into the
//   bytes you changed: <its name>.rmedit beside it, made against the game's own copy of that list in this PC's
//   nativePC_MT\Image\Archive\uPl*.arc (read, never written; the copy that needs the fewest added bytes), and made again
//   only when the .lmt changes. Its edit.json may name the list ("lists": {"<file>.lmt": "pawn\pl\..."}); otherwise the
//   file's name does (pl00action.lmt, pl00action_events.lmt).
// - Every .rmedit there and in configs\motions (the mod's own, shipped with it) is read; the player's own beat the mod's,
//   one edit a list and copy (rm::motionedit::Choose).
//
// The lists themselves are made per player as their costume archive is read (lookpack moves: rm::looks::BuildMovesArchive),
// loaded with the stage and put in their motion slots (DriveOwnMoves).
namespace rmre5::motionedits {

struct Loaded {
    std::shared_ptr<const std::vector<rm::motionedit::Edit>> edits;  // null until read (an empty list when there are none)
    std::string key;                                                  // rm::motionedit::Key: what a moves archive is built with
};

/// Starts the work above (once).
void Start(const Paths& paths);
/// The edits once read; `edits` null before.
Loaded Ready();

}  // namespace rmre5::motionedits
