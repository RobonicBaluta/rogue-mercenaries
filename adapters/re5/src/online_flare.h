#pragma once

// The Signal Flare online (2026-12-22, card E, "Online: the rest of the run": "whatever is left from the solo so it is more
// like it"; signal_flare.h is solo's). Its three choices as solo's, between two PCs:
// - Light it: the host's run keeps the ring's clock (RunController::NoteHold), which runs while any surviving player stands in the
//   ring as the host's PC sees them; the heartbeat's stop block carries the ring's spot, the clock and whether someone is in
//   it, so both PCs draw the ring and the same card. The arena ends on the host's clock as a timed fight does
//   (HostSession::EndOnTime); the chopper's crate is the arena's pick, each player's own.
// - Throw it and run: the crate's spot and state go in the stop block; each PC stands a statue of its own there once the
//   host's stood. Whoever breaks theirs takes it for both (the guest's supply message tells the host); each player picks
//   from it after their reward, in the shop's screen as a stop's pick is.
// - Keep it: the host's PC blinds its enemies as solo's (the game sends their stun to the guest's copies); the stop block
//   counts them for the guest's notice.
// Spots go on the wire as the map's own: a chest spot or a spawn point of maps.json, which both PCs read (the handshake's
// content hash). Pure: no engine, no transport.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

#include "rm/director.h"
#include "rm/stops.h"
#include "signal_flare.h"

namespace rmre5::online_flare {

// The host advances the clock only once per frame, even when several teammates hold it together.
template <class Inside>
inline bool HeldByTeam(int players, unsigned fallen, Inside inside) {
    if (players < 2 || players > 4) return false;
    for (int seat = 0; seat < players; ++seat)
        if (!(fallen & (1u << seat)) && inside(seat)) return true;
    return false;
}

// A spot on the wire: 1 + its index among the map's chest spots, or kPointCodes + its index among its spawn points; 0 none.
inline constexpr int kPointCodes = 201;
inline constexpr int kMostCode = 500;

inline int SpotCode(const rm::MapDef& map, const std::array<double, 3>& at) {
    for (std::size_t i = 0; i < map.chests.size() && static_cast<int>(i) + 1 < kPointCodes; ++i)
        if (map.chests[i] == at) return static_cast<int>(i) + 1;
    for (std::size_t i = 0; i < map.points.size() && kPointCodes + static_cast<int>(i) <= kMostCode; ++i)
        if (map.points[i] == at) return kPointCodes + static_cast<int>(i);
    return 0;
}

inline std::optional<std::array<double, 3>> SpotAt(const rm::MapDef& map, int code) {
    if (code >= 1 && code < kPointCodes && static_cast<std::size_t>(code - 1) < map.chests.size()) return map.chests[code - 1];
    if (code >= kPointCodes && code <= kMostCode && static_cast<std::size_t>(code - kPointCodes) < map.points.size())
        return map.points[code - kPointCodes];
    return std::nullopt;
}

// The ring's radius: the stop's (its hold choice's ring_radius), else solo's.
inline double RingRadius(const rm::StopsConfig& stops) {
    for (const rm::StopDef& s : stops.stops)
        for (const rm::StopChoice& c : s.choices)
            for (const rm::StopOutcome* o : {&c.win, &c.lose})
                if (o->next.fight == "hold" && o->next.ring_radius > 0.0) return o->next.ring_radius;
    return flare::kRingRadius;
}

// The stop's title on the cards: the stop whose hold or crate it is (configs/stops.json "flare").
inline std::string Title(const rm::StopsConfig& stops) {
    for (const rm::StopDef& s : stops.stops)
        for (const rm::StopChoice& c : s.choices)
            if (c.win.next.fight == "hold" || c.win.next.crate) return s.title;
    return {};
}

// The crate as the stop block has it.
enum class Crate : std::uint8_t { Coming = 0, Standing = 1, Taken = 2, Lost = 3 };
inline constexpr std::uint8_t kMostCrate = 3;

// The card's state (signal_flare.h's): none for a crate that never stood.
inline std::optional<flare::Crate> CardState(Crate c) {
    switch (c) {
        case Crate::Coming: return flare::Crate::Coming;
        case Crate::Standing: return flare::Crate::Standing;
        case Crate::Taken: return flare::Crate::Taken;
        case Crate::Lost: break;
    }
    return std::nullopt;
}

// The host's crate: it comes down kLandSeconds after the arena's start, a time statue tried again a moment later, kTries
// times at most (solo's kFlareCrateLandSeconds, kFlareCrateTries).
inline constexpr double kLandSeconds = 4.0;
inline constexpr double kRetrySeconds = 2.5;
inline constexpr int kTries = 5;

struct HostCrate {
    std::uint64_t epoch = 0;
    Crate state = Crate::Coming;
    double tryAt = -1.0;
    int failures = 0;

    // A new arena (`epoch`): its crate comes down from `now`. True once an arena.
    bool At(std::uint64_t e, double now) {
        if (epoch == e) return false;
        *this = {};
        epoch = e;
        tryAt = now + kLandSeconds;
        return true;
    }
    bool TryNow(double now) const { return state == Crate::Coming && tryAt >= 0.0 && now >= tryAt; }
    // The statue's try: it stands, or the next try comes; the last failure loses the crate.
    void Placed(bool stood, double now) {
        if (state != Crate::Coming) return;
        if (stood) {
            state = Crate::Standing;
            tryAt = -1.0;
        } else if (++failures >= kTries) {
            state = Crate::Lost;
            tryAt = -1.0;
        } else {
            tryAt = now + kRetrySeconds;
        }
    }
};

// The ring's clock on the card between heartbeats: it runs on from the last one only while someone is in the ring (at most a
// second past it: the next heartbeat says it again).
inline double ShownLeft(std::uint16_t leftTenths, bool someoneIn, double sinceHeard) {
    const double left = leftTenths / 10.0;
    return std::max(0.0, someoneIn ? left - std::clamp(sinceHeard, 0.0, 1.0) : left);
}

// How the guest's statue of the crate stands: placed while the host's stands, taken down once it is taken or lost.
inline bool GuestStands(Crate c) { return c == Crate::Standing; }

}  // namespace rmre5::online_flare
