#pragma once

#include "online_maps.h"
#include <cstdint>

namespace rmre5::online_maps {

// The native Duo session must survive replay, but the game work and players
// have to belong to a newly observed match before restoring a run.
enum class Transfer { OldMatch, Loading, NewMatch, WrongSession, WrongStage, TimedOut };
struct Replay {
    std::uintptr_t session;
    int previousGeneration;
    int destination;
    double deadline;

    Transfer Observe(std::uintptr_t live, bool inMatch, int generation, int stage, double now) const {
        if (now >= deadline) return Transfer::TimedOut;
        if (live && live != session) return Transfer::WrongSession;
        if (!inMatch || !live) return Transfer::Loading;
        if (generation == previousGeneration) return Transfer::OldMatch;
        if (stage != destination || generation != previousGeneration + 1) return Transfer::WrongStage;
        return Transfer::NewMatch;
    }
};
}
