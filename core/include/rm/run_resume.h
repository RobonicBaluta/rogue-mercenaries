#pragma once

#include <string>
#include <string_view>

#include "rm/run_state.h"
#include "rm/status.h"

namespace rm {

/// Version of the resume point's JSON (rm::SerializeRunResume). 1: the run before an arena (its first, or the next one
/// with its route chosen). 2 (S3 "keep", 2026-12-09): also the run between two arenas, at the screen it was left on (its
/// phase, each player's reward offer and shop, the route choices, a "?" stop, a style stage's boxes). A point before an
/// arena is still written as 1, which older builds read the same; they refuse a 2 rather than misread it. Versions from
/// kRunResumeOldestVersion to kRunResumeVersion are read; any other is refused.
inline constexpr int kRunResumeVersion = 2;
inline constexpr int kRunResumeOldestVersion = 1;

/// The run is at one of the screens between two arenas a resume point can hold (version 2): an arena's results, its
/// reward (a stop's pick too), the shop, the next route before it is chosen, a "?" stop.
bool ResumesBetweenArenas(const RunState& run);

/// A run before an arena or between two arenas as JSON: what it needs to go on there (ids, run map, ledger, weapons, perks,
/// stats, keys, results so far; between arenas also its phase and the offers its screens show). Not written: the
/// character (rebuilt from content by the controller), combat bookkeeping and cooldown times (session clocks).
std::string SerializeRunResume(const RunState& run);

/// Reads SerializeRunResume's JSON into `out` (a fresh RunState; the character left empty). A version 1 point leaves the
/// phase Idle (RunController::ResumeRun puts it before the arena).
Status ParseRunResume(std::string_view text, RunState& out);

}  // namespace rm
