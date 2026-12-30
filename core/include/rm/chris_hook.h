#pragma once

#include <string_view>

#include "rm/motion_edits.h"

namespace rm::chris_hook {

inline constexpr std::string_view kAction = R"(pawn\pl\pl00\motion\pl00action)";
inline constexpr int kHook = 0x0A, kSwapped = 0x12;

// Josh and some other characters use the exact same list, including its digest.
inline bool Outfit(std::string_view skin) { return skin.starts_with("chris_"); }

// The copy's path travels with the motion, including through the archive cache and a skill's borrowed slot.
// Mark the actual Hook, since the workshop's Hook/Straight swap puts the Straight in 0x0A.
inline std::string_view Suffix(int index) { return index == kHook ? "_hook0a" : "_hook12"; }
inline bool Playing(std::string_view path, int index, float frames) {
    return (index == kHook || index == kSwapped) && frames >= 85 && frames <= 86 &&
           path.starts_with(R"(pawn\pl\rm\m)") && path.ends_with(Suffix(index));
}

// Source frame of a rotation key in the 86-frame move. The foot targets, travel and event clock stay separate.
float SourceFrame(int bone, int frame);

// On the private copy only, after any user edit. Returns the Hook index, or -1 and no changes on an unknown list.
int Polish(motionedit::Bytes& list);

}  // namespace rm::chris_hook
