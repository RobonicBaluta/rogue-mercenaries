#pragma once

// The test guide's proof lines (the Online: The Next Level workshop, T6 "desk"): `test proof: <key> pass|fail <detail>` in
// adapter.log, written where a fact becomes known, on the host or the guest. Only test builds write them (test_guide.inc
// turns them on each tick from Settings::TestBuild), so a public package's log stays as it was. The line's format is
// test_guide.h's (unit tested); this header only logs it, for the code outside test_guide.inc that sees a fact itself (the
// RUN card's MOVE ME check, the relay network's start, a stop's delivery).

#include <atomic>
#include <string>
#include <string_view>

#include "log.h"
#include "test_guide.h"

namespace rmre5::testproof {

inline std::atomic<bool> g_on{false};

inline void SetOn(bool on) { g_on.store(on, std::memory_order_relaxed); }
inline bool On() { return g_on.load(std::memory_order_relaxed); }

inline void Prove(std::string_view key, bool pass, std::string_view detail) {
    if (!On()) return;
    const std::string line = testguide::ProofLine(key, pass, detail);
    RM_LOGI("%s", line.c_str());
}

}  // namespace rmre5::testproof
