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

enum class Kind : std::uint8_t { None, Demolition, Umbrella, Bolt, Mark };
constexpr std::uint8_t kLastKind = static_cast<std::uint8_t>(Kind::Mark);
constexpr std::size_t kSize = 20;  // kind, serial, amount, tenths; yaw 2, 0, 0; the place 3 x 4
constexpr float kFarthest = 1.0e6f;  // a place farther out than this is none of a stage's
constexpr float kYawUnits = 10000.0f;  // the yaw's units a radian

struct Cue {
    Kind kind = Kind::None;
    std::uint8_t serial = 0;  // counted on with each use (never 0 once there was one)
    std::uint8_t amount = 0;  // Mark: how many enemies
    std::uint8_t tenths = 0;  // Demolition, Umbrella: until it goes off; Mark: how long the marks stay
    std::int16_t yaw = 0;     // Umbrella, Bolt: where it was aimed (kYawUnits a radian)
    std::array<float, 3> at{};  // Demolition, Umbrella: where it lands; Bolt: where it was fired from; Mark: where she stood
    bool operator==(const Cue&) const = default;
    [[nodiscard]] float Yaw() const { return static_cast<float>(yaw) / kYawUnits; }
    [[nodiscard]] double Seconds() const { return tenths / 10.0; }
};

inline bool Valid(const Cue& c) {
    if (c.kind == Kind::None) return c == Cue{};
    if (static_cast<std::uint8_t>(c.kind) > kLastKind || c.serial == 0) return false;
    if (c.kind == Kind::Mark ? (c.amount == 0 || c.tenths == 0) : c.amount != 0) return false;
    if (c.kind == Kind::Bolt && c.tenths != 0) return false;
    if (c.kind != Kind::Umbrella && c.kind != Kind::Bolt && c.yaw != 0) return false;
    for (const float v : c.at)
        if (!std::isfinite(v) || std::fabs(v) > kFarthest) return false;
    return true;
}

/// This player's next cue: `last` counted on.
inline Cue Next(const Cue& last, Kind kind, const float at[3], float yaw, double seconds, int amount) {
    Cue c;
    c.kind = kind;
    c.serial = static_cast<std::uint8_t>(last.serial + 1);
    if (c.serial == 0) c.serial = 1;
    if (kind == Kind::Mark) c.amount = static_cast<std::uint8_t>(amount < 1 ? 1 : amount > 255 ? 255 : amount);
    if (kind != Kind::Bolt) {
        const long t = std::lround(seconds * 10.0);
        c.tenths = static_cast<std::uint8_t>(t < 0 ? 0 : t > 255 ? 255 : t);
        if (kind == Kind::Mark && c.tenths == 0) c.tenths = 1;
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

inline void Write(std::uint8_t* p, const Cue& c) {
    p[0] = static_cast<std::uint8_t>(c.kind);
    p[1] = c.serial;
    p[2] = c.amount;
    p[3] = c.tenths;
    const auto yaw = static_cast<std::uint16_t>(c.yaw);
    p[4] = static_cast<std::uint8_t>(yaw);
    p[5] = static_cast<std::uint8_t>(yaw >> 8);
    p[6] = p[7] = 0;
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
    std::memcpy(c.at.data(), p + 8, 12);
    if (p[6] || p[7] || !Valid(c)) return false;
    out = c;
    return true;
}

}  // namespace rmre5::skillcue
