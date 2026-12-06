// What a Majini needs loaded besides its class and the arm it is given (the Deck's crashes of 2026-12-05: "Failed open file
// ... wp6f00.mod" as six uEm12 armed with 0x7015F spawned on stage 202, and "... om1202.mod" when the Wesker arena's Majini
// add died). The game queues these with a set record (0x0072AB20); the director's units have none, so the run queues them.
#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace rmre5 {

// The classes whose set records bring uOm1202 and uOm1203 (0x0072AB20: uEm10..15, 1d..1f, 21, 92).
inline bool IsMajiniClass(std::string_view name) {
    for (const std::string_view majini : {"uEm10", "uEm11", "uEm12", "uEm13", "uEm14", "uEm15", "uEm1d", "uEm1e", "uEm1f", "uEm21", "uEm92"}) {
        if (name == majini) return true;
    }
    return false;
}

inline constexpr std::array<const char*, 2> kMajiniArchives = {"uOm1202", "uOm1203"};

// A Majini arm (an item id 0x70xxx) and every form the game can turn it into, each of which loads its own uWp archive:
// - the set-info setup (0x00CC71A4), when the save's stage (save +0x273D8) / 100 is 3: 0x15F -> 0x16F, 0x160 -> 0x163. The
//   save's stage is read as the Majini is placed, not when the stage loads (the Deck's stage-202 arena got a uWp6f);
// - the weapon's creation (0x0085DC60), one-handed: 0x160 -> 0x15F, 0x161 -> 0x165, 0x163 -> 0x16F;
// - its change in a fight (0x0085E100, called by nine of the Majini's actions): weapon state 8 (0x160, 0x163 in the arm
//   table 0x01113580) -> 0x15F for 0x160, else 0x16F; state 13 (0x161) -> 0x165.
inline std::vector<std::uint32_t> MajiniArmForms(std::uint32_t arm) {
    std::vector<std::uint32_t> forms{arm};
    if ((arm >> 16) != 7) return forms;
    auto next = [](std::uint32_t id) -> std::vector<std::uint32_t> {
        switch (id & 0xFFFF) {
            case 0x15F: return {0x7016F};
            case 0x160: return {0x7015F, 0x70163};
            case 0x163: return {0x7016F};
            case 0x161: return {0x70165};
            default: return {};
        }
    };
    for (std::size_t i = 0; i < forms.size(); ++i) {
        for (const std::uint32_t to : next(forms[i])) {
            bool seen = false;
            for (const std::uint32_t f : forms) seen = seen || f == to;
            if (!seen) forms.push_back(to);
        }
    }
    return forms;
}

}  // namespace rmre5
