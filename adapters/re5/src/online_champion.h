#pragma once

// Champion fights online as solo's (2026-12-21, the Online: the next steps workshop's B: "champion titles, affixes and
// enrage"; its solo row "Titles, affixes, enrage; the boss bar names them" for online's "Plain"). The host plays its champion
// as solo plays a champion boss (mod.cpp RegisterChampionTraits, DriveTraits: its speed, enrage, regeneration, armor,
// vampiric heals and blast; its pauses, held still and unhurt). Its heartbeat's champion block (netprobe::ArenaChampion)
// carries what the guest's PC needs for its copy and its boss bar: the affixes, whether it is a champion boss (its title),
// enraged or paused, its armor left and its network id. No game memory here (tests/test_online_champions.cpp).
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace rmre5::online_champion {

// A champion's affixes on the wire, one bit each in this order (economy.json champions.boss.affixes).
inline constexpr std::string_view kAffixes[] = {"armored", "swift", "regenerating", "vampiric", "volatile"};
inline constexpr std::uint8_t kAllAffixes = 0x1F;
// Its state: a champion boss (its title and affixes said), enraged, in its pause.
inline constexpr std::uint8_t kTitled = 1, kEnraged = 2, kPaused = 4, kAllStates = 7;

inline std::uint8_t AffixMask(const std::vector<std::string>& affixes) {
    std::uint8_t mask = 0;
    for (const std::string& a : affixes)
        for (std::size_t i = 0; i < std::size(kAffixes); ++i)
            if (a == kAffixes[i]) mask = static_cast<std::uint8_t>(mask | (1u << i));
    return mask;
}

inline std::vector<std::string> AffixNames(std::uint8_t mask) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < std::size(kAffixes); ++i)
        if (mask & (1u << i)) out.emplace_back(kAffixes[i]);
    return out;
}

// What the guest's PC says as the host's champion block changes (the notices solo shows): its title once, IS ENRAGED once,
// ARMOR BROKEN once, INVULNERABLE as each pause starts. A new champion (another network id, or the block gone and back) starts
// over.
struct Said {
    bool title = false, enraged = false, armorBroken = false, paused = false, moving = false;
};
class GuestWatch {
  public:
    Said Observe(std::uint16_t enemy, std::uint8_t affixes, std::uint8_t state, std::uint8_t armor) {
        Said said;
        if (enemy != enemy_ || !seen_) {
            *this = {};
            enemy_ = enemy;
            seen_ = true;
            said.title = (state & kTitled) != 0;
        }
        if ((state & kEnraged) && !enraged_) said.enraged = enraged_ = true;
        const bool armored = (affixes & 1u) != 0;
        if (armored && armor > 0) armorUp_ = true;
        if (armored && armorUp_ && armor == 0 && !broken_) said.armorBroken = broken_ = true;
        const bool paused = (state & kPaused) != 0;
        said.paused = paused && !paused_;
        said.moving = !paused && paused_;
        paused_ = paused;
        return said;
    }
    void Reset() { *this = {}; }
    std::uint16_t enemy() const { return enemy_; }

  private:
    std::uint16_t enemy_ = 0;
    bool seen_ = false, enraged_ = false, armorUp_ = false, broken_ = false, paused_ = false;
};

// The guest's copy of the champion keeps its last health point while the host's bar shows it alive: the game's own death on
// this PC would mark the copy dead (+0x18DC bit 0x80) and turn this player's every later shot away. It dies by the host's
// death message, as every enemy's copy does.
inline bool GuestKeepsLastPoint(bool bar, std::uint32_t hostHp) { return bar && hostHp > 0; }

}  // namespace rmre5::online_champion
