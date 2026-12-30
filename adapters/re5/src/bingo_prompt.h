#pragma once

// Project Bingo V3 checks Climb on each PC, but allows only one rider across both.
// The prompt follows that PC's check and the current mount, never the arena's accumulated rider bits.
#include <cstdint>

#include "bingo_cuts.h"

namespace rmre5::bingoprompt {

enum class Cue { None, Approach, Climb, Cut };

struct Mount {
    std::uintptr_t unit = 0, player = 0;
    unsigned rider = 4, phase = 0, presses = 0;
};

struct Watch {
    std::uintptr_t unit = 0;
    std::uintptr_t player = 0;
    unsigned slot = 0;
    bool allowed = false;
    double at = 0.0;

    // V3 loops over all four slots, passing a null player for the other three. Those calls must
    // neither erase a local yes nor turn a remote request into a local prompt.
    void See(std::uintptr_t who, unsigned seat, bool yes, double now) {
        if (who && seat < 4) *this = {unit, who, seat, yes, now};
    }

    Cue For(std::uintptr_t local, int seat, double now, bool climbWindow, const Mount* mount) {
        // A claim on either giant ends both Climb prompts immediately, before the rider gets on.
        if (mount || !climbWindow) player = 0;
        if (!unit || !local || seat < 0 || seat > 3) return Cue::None;
        if (mount) {
            // _validate_gigante_cut requires both the player and slot. The approach, throw and jump
            // off also have an active mount, but only phases 4 and 5 accept the rider's button.
            if (unit != mount->unit || local != mount->player || static_cast<unsigned>(seat) != mount->rider) return Cue::None;
            return mount->phase == 4 || (mount->phase == 5 && mount->presses < bingocuts::kPresses) ? Cue::Cut : Cue::None;
        }
        // V3 asks every update. Expire the answer if those updates stop.
        if (player != local || seat != static_cast<int>(slot) || now < at || now - at > 0.1) return Cue::None;
        return allowed ? Cue::Climb : Cue::Approach;
    }
};

// V3 reads these physical keys directly in _read_mount_key, independently of RE5's action binding.
inline const char* Label(Cue cue, bool pad) {
    switch (cue) {
        case Cue::Approach: return "TO CLIMB, MOVE CLOSE TO HIS FRONT OR BACK";
        case Cue::Climb: return pad ? "[X]   CLIMB" : "[F]   CLIMB";
        case Cue::Cut: return pad ? "TAP [X]   CUT" : "TAP [V]   CUT";
        default: return "";
    }
}

}  // namespace rmre5::bingoprompt
