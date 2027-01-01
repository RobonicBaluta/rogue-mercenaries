#pragma once

// The sight belongs to one local shoulder weapon. RE5 controls visibility, trace, falloff,
// material alpha and particle lifetimes. Only the menu preview draws a synthetic beam.
#include <array>
#include <cstdint>
#include <iterator>
#include "aim_options.h"
#include "re5_layout.h"

namespace rmre5::aim {

// The 01xx inventory page also contains grenades, eggs, mines, knives and tools.
// Require RE5's positive laser capability. The longbow alone supports a mark without it.
enum class Weapon { None, Gun, Bow };
inline Weapon SightWeapon(unsigned item, int scope, int laser) {
    if (item < 0x0102 || item >= 0x0100 + re5::addr::kWeaponRecordCount || scope != 0) return Weapon::None;
    if (item == 0x010F && laser == 0) return Weapon::Bow;
    return laser == 1 ? Weapon::Gun : Weapon::None;
}

inline bool ShoulderAction(int action) {
    return action == 0x1B || action == 0x1C || action == 0x1E;  // raising, aiming, firing
}

enum class Presentation { Original, Mark, Laser, Both };
inline Presentation Present(const Options& o, Weapon weapon, bool mouse, bool ready, bool active) {
    if (weapon == Weapon::None || !ready || (weapon == Weapon::Gun && !active)) return Presentation::Original;
    if (weapon == Weapon::Gun && o.Beam()) return o.Cross() ? Presentation::Both : Presentation::Laser;
    // The standard bow has no laser. A free mouse ray still needs a moving guide.
    if (o.Cross() || (mouse && o.free)) return Presentation::Mark;
    return Presentation::Original;
}

inline bool NativeBeam(Presentation p) { return p == Presentation::Laser || p == Presentation::Both; }
inline bool DrawMark(Presentation p) { return p == Presentation::Mark || p == Presentation::Both; }

using Light = std::array<float, 3>;
inline bool ValidSegment(const Light& start, const Light& end) {
    // Both RE5 passes normalize the direction of the beam.
    const float x = end[0] - start[0], y = end[1] - start[1], z = end[2] - start[2];
    const float length2 = x * x + y * y + z * z;
    return std::isfinite(length2) && length2 > 1e-6f;
}
enum class LaserStage { Update, Owner, OtherView };
inline Light ColourAt(Rgb rgb, float level) {
    return {level * rgb[0] / 255.0f, level * rgb[1] / 255.0f, level * rgb[2] / 255.0f};
}

// RE5 interpolates two packed ARGB colours. Preserve both the intensity and the alpha
// of each endpoint, including black and transparent particles at the end of the fade.
inline std::uint32_t DotColour(std::uint32_t argb, Rgb rgb) {
    const auto level = std::max({argb & 255u, (argb >> 8) & 255u, (argb >> 16) & 255u});
    const auto channel = [level](int value) { return (level * static_cast<unsigned>(value) + 127u) / 255u; };
    return (argb & 0xFF000000u) | (channel(rgb[0]) << 16) | (channel(rgb[1]) << 8) | channel(rgb[2]);
}

// Small, bounded substitutions for one native pass. Never retain a game object across frames.
// If the engine has already replaced a value, leave its newer value alone.
template<class T> struct Change {
    std::uintptr_t at = 0;
    T before{}, applied{};
    template<class Memory> void Apply(Memory& memory, std::uintptr_t address, T value) {
        if (memory.Read(address, before) && before != value && memory.Write(address, value)) {
            at = address;
            applied = value;
        }
    }
    template<class Memory> void Restore(Memory& memory) {
        T now;
        if (at && memory.Read(at, now) && now == applied) memory.Write(at, before);
    }
};

template<class Memory> class NativeLaser {
    using Ptr = std::uintptr_t;
    using Pair = std::array<std::uint32_t, 2>;
    Memory& memory_;
    Change<std::uint8_t> permit_;
    Change<Light> end_;
    std::array<Change<Light>, std::size(re5::off::kLaserColours)> beam_{};
    std::array<Change<Pair>, 32> spots_{};
    std::size_t count_ = 0;

    void TintDot(Ptr laser, Rgb rgb) {
        using namespace re5::off;
        std::uint8_t enabled, special;
        std::uint16_t size;
        Ptr parts;
        if (!memory_.Read(laser + kLaserHasDot, enabled) || !enabled ||
            !memory_.Read(laser + kLaserSpecial, special) || special ||
            !memory_.Read(laser + kLaserPartCount, size) || !size || size > spots_.size() ||
            !memory_.Read(laser + kLaserParts, parts) || !parts) return;
        for (unsigned i = 0; i < size; ++i) {
            const Ptr part = parts + i * kLaserPartStride;
            std::uint8_t kind;
            Ptr node;
            if (!memory_.Read(part + kLaserPartKind, kind) || kind != 0 || !memory_.Read(part, node)) continue;
            while (node && count_ < spots_.size()) {
                const auto at = node + kLaserSpriteColours;
                for (std::size_t j = 0; j < count_; ++j) if (spots_[j].at == at) return;
                Pair original;
                if (!memory_.Read(at, original)) break;
                spots_[count_++].Apply(memory_, at, {DotColour(original[0], rgb), DotColour(original[1], rgb)});
                if (!memory_.Read(node + kLaserSpriteNext, node)) break;
            }
        }
    }

public:
    NativeLaser(Memory& memory, Ptr laser, Rgb rgb, const Light* mouseHit, LaserStage stage) : memory_(memory) {
        using namespace re5::off;
        if (mouseHit) {
            // The mouse's second trace goes from the muzzle to the actual hit. The pad already
            // supplies this information on the laser. No change to either player's shot data.
            end_.Apply(memory_, laser + kLaserEnd, *mouseHit);
        }
        // Both views draw the same world models built in Update. Keep the impact point
        // consistent, and leave the other view's visibility and colours to the game.
        if (stage == LaserStage::OtherView) return;
        if (mouseHit) permit_.Apply(memory_, laser + kLaserShowLocal, 1);
        const bool draw = stage == LaserStage::Owner;
        // Update reads the base colour only. Draw uses the other five groups as well.
        for (std::size_t i = 0; i < (draw ? beam_.size() : 1u); ++i) {
            const auto at = laser + kLaserColours[i];
            Light old;
            if (!memory_.Read(at, old)) continue;
            const float level = std::max({old[0], old[1], old[2]});
            if (std::isfinite(level) && level > 0) beam_[i].Apply(memory_, at, ColourAt(rgb, level));
        }
        if (draw) TintDot(laser, rgb);
    }
    NativeLaser(const NativeLaser&) = delete;
    NativeLaser& operator=(const NativeLaser&) = delete;
    ~NativeLaser() {
        for (std::size_t i = 0; i < count_; ++i) spots_[i].Restore(memory_);
        for (auto& colour : beam_) colour.Restore(memory_);
        permit_.Restore(memory_);
        end_.Restore(memory_);
    }
};
}  // namespace rmre5::aim
