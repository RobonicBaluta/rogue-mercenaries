#pragma once

// What a character skill shows on the partner's screen (2026-12-21, the user: "all skills have to work too"). A skill's blows
// play on the partner's copy of its player by name (wesker::Look), but Barry's charge, HUNK's strike, Piers's bolt and Sheva's
// marks play no motion: the PC they are used on says which one, where and when it lands, and the other PC shows the same rings,
// explosions, arcs and marks. It only shows them: their hits are the host's, as before. A cue counts its serial on, stays in
// every message after it (the heartbeat's cue block, the guest's specials message), and is shown once.
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace rmre5::skillcue {

// The Skills Upgrade workshop (2026-12-27): each cue carries its move's level (the partner's PC draws Lv 3's five blasts, a
// wider charge, the jumping marks, the bolt's arcs), and two more kinds: Blast, a blow's shockwave or explosion where it lands
// (Chris's shockwave, Josh's bowling, the spin's finale, Claire's shotgun blast); Zone, ground that stays (Rebecca's green mist
// around her, HUNK's napalm where his blasts fell).
// Surge (the Sherry surge rework, 2026-12-27): G-Virus Surge runs on her for `tenths` more (sent again as each kill adds a second):
// the partner's PC colours her red for that long.
enum class Kind : std::uint8_t { None, Demolition, Umbrella, Bolt, Mark, Blast, Zone, Surge };
constexpr std::uint8_t kLastKind = static_cast<std::uint8_t>(Kind::Surge);
constexpr std::size_t kSize = 20;  // kind, serial, amount, tenths; yaw 2, level, flags; the place 3 x 4
// flags: a Blast's explosion (else a ring and the blow alone) and its fire; a Zone's one kind.
constexpr std::uint8_t kBoom = 1, kBurn = 2, kMist = 4, kNapalm = 8, kGas = 16;
constexpr float kFarthest = 1.0e6f;  // a place farther out than this is none of a stage's
constexpr float kYawUnits = 10000.0f;  // the yaw's units a radian

struct Cue {
    Kind kind = Kind::None;
    std::uint8_t serial = 0;  // counted on with each use (never 0 once there was one)
    std::uint8_t amount = 0;  // Mark: how many enemies; Blast, Zone: its radius in tenths of a metre
    std::uint8_t tenths = 0;  // Demolition, Umbrella, Blast: until it goes off; Mark: how long the marks stay; Zone: how long
    std::int16_t yaw = 0;     // Umbrella, Bolt: where it was aimed (kYawUnits a radian)
    std::uint8_t level = 0;   // its move's level, 0..2
    std::uint8_t flags = 0;   // Blast: kBoom, kBurn; Zone: kMist or kNapalm
    std::array<float, 3> at{};  // Demolition, Umbrella: where it lands; Bolt: where it was fired from; Mark: where she stood
    bool operator==(const Cue&) const = default;
    [[nodiscard]] float Yaw() const { return static_cast<float>(yaw) / kYawUnits; }
    [[nodiscard]] double Seconds() const { return tenths / 10.0; }
    [[nodiscard]] float Radius() const { return amount * 10.0f; }  // a Blast's, a Zone's: engine units (cm)
};

inline bool Valid(const Cue& c) {
    if (c.kind == Kind::None) return c == Cue{};
    if (static_cast<std::uint8_t>(c.kind) > kLastKind || c.serial == 0 || c.level > 2) return false;
    const bool sized = c.kind == Kind::Mark || c.kind == Kind::Blast || c.kind == Kind::Zone;
    if (sized ? c.amount == 0 : c.amount != 0) return false;
    if ((c.kind == Kind::Mark || c.kind == Kind::Zone || c.kind == Kind::Surge) && c.tenths == 0) return false;
    if (c.kind == Kind::Blast ? (c.flags & ~(kBoom | kBurn)) != 0 : c.kind == Kind::Zone ? (c.flags != kMist && c.flags != kNapalm && c.flags != kGas) : c.flags != 0)
        return false;
    if (c.kind == Kind::Bolt && c.tenths != 0) return false;
    if (c.kind != Kind::Umbrella && c.kind != Kind::Bolt && c.yaw != 0) return false;
    for (const float v : c.at)
        if (!std::isfinite(v) || std::fabs(v) > kFarthest) return false;
    return true;
}

/// This player's next cue: `last` counted on.
/// `amount`: Mark's count, a Blast's or a Zone's radius in tenths of a metre; `level` its move's (0..2); `flags` a Blast's or a Zone's.
inline Cue Next(const Cue& last, Kind kind, const float at[3], float yaw, double seconds, int amount, int level = 0, std::uint8_t flags = 0) {
    Cue c;
    c.kind = kind;
    c.serial = static_cast<std::uint8_t>(last.serial + 1);
    if (c.serial == 0) c.serial = 1;
    c.level = static_cast<std::uint8_t>(level < 0 ? 0 : level > 2 ? 2 : level);
    if (kind == Kind::Mark || kind == Kind::Blast || kind == Kind::Zone)
        c.amount = static_cast<std::uint8_t>(amount < 1 ? 1 : amount > 255 ? 255 : amount);
    if (kind == Kind::Blast) c.flags = static_cast<std::uint8_t>(flags & (kBoom | kBurn));
    if (kind == Kind::Zone) c.flags = flags == kGas ? kGas : flags == kNapalm ? kNapalm : kMist;
    if (kind != Kind::Bolt) {
        const long t = std::lround(seconds * 10.0);
        c.tenths = static_cast<std::uint8_t>(t < 0 ? 0 : t > 255 ? 255 : t);
        if ((kind == Kind::Mark || kind == Kind::Zone || kind == Kind::Surge) && c.tenths == 0) c.tenths = 1;
    }
    if (kind == Kind::Umbrella || kind == Kind::Bolt) {
        constexpr float kPi = 3.14159265f;
        float y = std::isfinite(yaw) ? std::fmod(yaw, 2.0f * kPi) : 0.0f;
        if (y > kPi) y -= 2.0f * kPi;
        if (y < -kPi) y += 2.0f * kPi;
        c.yaw = static_cast<std::int16_t>(std::lround(y * kYawUnits));  // 31416 at most
    }
    for (std::size_t k = 0; k < c.at.size(); ++k) c.at[k] = std::isfinite(at[k]) && std::fabs(at[k]) <= kFarthest ? at[k] : 0.0f;
    return c;
}

/// The other PC's side: `now` is a use it has not shown (with nothing heard before, the first is only learnt: it may be old).
inline bool IsNew(const Cue* before, const Cue& now) { return before != nullptr && now.kind != Kind::None && now.serial != before->serial; }

// SkillBlast and SkillZone use nonnegative slots for local or split-screen work.
// Remote effects stay separate from those turns until the damage owner is needed.
constexpr int RemoteTurn(int source) { return -2 - source; }
constexpr bool IsRemote(int turn) { return turn <= -2 && turn >= -5; }
constexpr int Owner(int turn, int local) { return IsRemote(turn) ? -2 - turn : local; }

struct ZoneEffects {
    bool healHere = false, poison = false, burn = false;
};
constexpr ZoneEffects Effects(std::uint8_t kind, bool enemiesHere) {
    return {kind == kMist, enemiesHere && kind == kMist, enemiesHere && kind == kNapalm};
}
constexpr bool LeavesNapalm(int level) { return level >= 2; }

struct TeamCues {
    std::uint64_t epoch = 0;
    std::array<std::uint8_t, 4> last{};

    // Each group sender clears its cue at the arena boundary. A cast can be the first message of the fight.
    bool Take(std::uint64_t arena, int players, int local, int source, const Cue& cue) {
        if (!arena || players < 3 || players > 4 || source < 0 || source >= players || local < 0 ||
            local >= players || local == source || !Valid(cue) || cue.kind == Kind::None) return false;
        if (arena != epoch) { epoch = arena; last = {}; }
        if (last[source] == cue.serial) return false;
        last[source] = cue.serial;
        return true;
    }
};

inline void Write(std::uint8_t* p, const Cue& c) {
    p[0] = static_cast<std::uint8_t>(c.kind);
    p[1] = c.serial;
    p[2] = c.amount;
    p[3] = c.tenths;
    const auto yaw = static_cast<std::uint16_t>(c.yaw);
    p[4] = static_cast<std::uint8_t>(yaw);
    p[5] = static_cast<std::uint8_t>(yaw >> 8);
    p[6] = c.level;
    p[7] = c.flags;
    std::memcpy(p + 8, c.at.data(), 12);  // both ends are the same little-endian game
}
/// False on anything Write would not have made.
inline bool Read(const std::uint8_t* p, Cue& out) {
    Cue c;
    c.kind = static_cast<Kind>(p[0]);
    c.serial = p[1];
    c.amount = p[2];
    c.tenths = p[3];
    c.yaw = static_cast<std::int16_t>(static_cast<std::uint16_t>(p[4] | p[5] << 8));
    c.level = p[6];
    c.flags = p[7];
    std::memcpy(c.at.data(), p + 8, 12);
    if (!Valid(c)) return false;
    out = c;
    return true;
}

}  // namespace rmre5::skillcue
