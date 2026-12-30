#pragma once

// What an arena's new enemies need loaded, as both PCs name it (online_new_enemies.h): the plain data and its 8 bytes on the
// wire, for the codecs (the intermission view's extras, the guest's readiness pulse) without the content's headers.
#include <cstddef>
#include <cstdint>
#include <optional>

namespace rmre5::online_new_enemies {

constexpr std::size_t kMaxClasses = 32;  // a bit each in Extras::classes
constexpr std::size_t kMaxVariants = 8;  // a bit each in Extras::variants
constexpr std::size_t kMaxMods = 31;     // Extras::mod: its place in economy.json's enemy_mods from 1
constexpr std::size_t kBytes = 8;        // on the wire: classes 4, variants, mod, Project Bingo's parts, the Kijuju looks
constexpr std::uint8_t kBingoBits = 15;  // Extras::bingo (online_bingo.h: cult 1, the Sisters 2, El Gigante 4, Zealots among the Majini 8)
constexpr std::uint8_t kLookBits = 3;    // Extras::looks (majini_look.h LookBit: uEm1d 1, uEm1e 2)

struct Extras {
    std::uint32_t classes = 0;  // bit i: Classes(content)[i]
    std::uint8_t variants = 0;  // bit i: economy.json's variants.kinds[i]
    std::uint8_t mod = 0;       // economy.json's enemy_mods[mod - 1] (0: none)
    // Project Bingo's parts (2026-12-25, desk project-bingo-online; online_bingo.h's bits): the host's view, the part the next
    // arena brings; the guest's pulse, the parts its PC holds in memory (made as the mod's own when the host announces them).
    std::uint8_t bingo = 0;
    // The Kijuju looks (2026-12-28, desk next-things-for-online R; majini_look.h "A look online"): the guest's pulse, the looks
    // its PC dresses the host's copies in (its lookup the mod's, the look's table made, both archives in memory: DressedLooks).
    // The host marks a look's message only for one of these; the view's extras carry none (0).
    std::uint8_t looks = 0;
    bool operator==(const Extras&) const = default;
    [[nodiscard]] bool Empty() const { return classes == 0 && variants == 0 && mod == 0 && bingo == 0 && looks == 0; }
};

// What both PCs hold: the classes, variants, Project Bingo's parts and Kijuju looks each holds (the mod is each PC's own look:
// the host's).
inline Extras Both(const Extras& host, const Extras& guest) {
    return {host.classes & guest.classes, static_cast<std::uint8_t>(host.variants & guest.variants), host.mod,
            static_cast<std::uint8_t>(host.bingo & guest.bingo), static_cast<std::uint8_t>(host.looks & guest.looks)};
}

// ---- the wire (8 bytes) -------------------------------------------------------------------------------------------------
inline void Put(std::uint8_t* p, const Extras& e) {
    for (int i = 0; i < 4; ++i) p[i] = static_cast<std::uint8_t>(e.classes >> (8 * i));
    p[4] = e.variants;
    p[5] = e.mod;
    p[6] = static_cast<std::uint8_t>(e.bingo & kBingoBits);
    p[7] = static_cast<std::uint8_t>(e.looks & kLookBits);
}
inline std::optional<Extras> Get(const std::uint8_t* p) {
    if (p[6] > kBingoBits || p[7] > kLookBits || p[5] > kMaxMods) return std::nullopt;
    Extras e;
    for (int i = 0; i < 4; ++i) e.classes |= static_cast<std::uint32_t>(p[i]) << (8 * i);
    e.variants = p[4];
    e.mod = p[5];
    e.bingo = p[6];
    e.looks = p[7];
    return e;
}
}  // namespace rmre5::online_new_enemies
