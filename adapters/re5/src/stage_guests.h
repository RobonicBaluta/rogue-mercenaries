#pragma once

#include <cstdint>
#include <span>

// The story allies a few campaign stages add themselves (map pack 3, 2026-12-17): the scene's own code calls the game's
// add-player (re5_layout.h kFnPlayerAdd) for slot 2, Josh on the oil field's s203, s204 and s209, Irving (0x86) on its s207.
// A match on such a stage gets nobody: on the Dock Josh stood on his story spot all arena (2026-11-02), and Irving's archive is
// in no arena's preload, so adding him would end the game ("Failed open file"). Every one of those callers copes with a 0.
namespace rmre5 {

/// Whether the call that returns to `from` is one of the stages' own (`calls`: re5::addr::kStoryGuestCalls).
inline bool StoryGuestCall(std::span<const std::uintptr_t> calls, std::uintptr_t from) {
    for (const std::uintptr_t call : calls) {
        if (call == from) return true;
    }
    return false;
}

}  // namespace rmre5
