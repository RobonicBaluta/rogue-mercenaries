#pragma once

// A gun's traits on the wire (2026-12-20, the "Online: the same run as solo" workshop, desk next-online-work, R1 "solo": the
// refine tile in its tier's colour with before -> after and ? ? ?, the REFINED card, guns for sale with every trait). The host's
// run holds the guns; it sends each one's tier, element, the elements it offers and its affixes, and each PC writes solo's own
// lines from them with its own content (rm::WeaponLines, rm::DescribeRefine; the gameplay files are in the handshake's content
// hash, so both write the same). Values go as doubles, so a line's rounding is the host's.
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "rm/content.h"
#include "rm/rarity.h"
#include "rm/upgrade_stats.h"
#include "rm/weapons.h"
#include "wire_text.h"

namespace rmre5::online_traits {

constexpr std::size_t kMaxAffixes = 8;   // Exotic's four, a named gun's own and its legendary effects
constexpr std::size_t kMaxElements = 2;  // one since 2026-11-11 (older guns two); an Epic refine offers two
constexpr std::size_t kMaxOffer = 3;     // the elements a gun waits to choose from: the Tricell Lab Bench's three (2026-12-28)
constexpr std::size_t kUniqueLimit = 32;
constexpr std::uint8_t kLastAffixKind = static_cast<std::uint8_t>(rm::AffixKind::UniqueBloodthirst);
constexpr std::uint8_t kElementKinds = 5;  // rm::kAllElements

struct Affix {
    std::uint8_t kind = 0;  // rm::AffixKind
    double value = 0.0, threshold = 0.0;
    std::string unique;     // a legendary effect's id (weapons.json unique_affixes)
    bool operator==(const Affix&) const = default;
};

// `known` false: no traits (the row says what it can in its text).
struct Gun {
    bool known = false;
    std::uint8_t rarity = 0;  // rm::RarityIndex
    bool evolved = false;     // its elements play their evolved numbers
    std::vector<std::uint8_t> elements, offer;  // rm::Element
    std::vector<Affix> affixes;
    bool operator==(const Gun&) const = default;
};

inline bool Finite(double v) { return std::isfinite(v); }

inline bool Valid(const Gun& g) {
    if (!g.known) return g == Gun{};
    if (g.rarity >= rm::kRarityCount || g.elements.size() > kMaxElements || g.offer.size() > kMaxOffer ||
        g.affixes.size() > kMaxAffixes) return false;
    for (const auto e : g.elements) if (e >= kElementKinds) return false;
    for (const auto e : g.offer) if (e >= kElementKinds) return false;
    for (const auto& a : g.affixes) {
        if (a.kind > kLastAffixKind || !Finite(a.value) || !Finite(a.threshold) || a.unique.size() > kUniqueLimit ||
            !wiretext::Allowed(a.unique)) return false;
    }
    return true;
}

// The host's gun as the wire carries it; none (`known` false) when it holds more than the wire does.
inline Gun FromWeapon(const rm::WeaponInstance& w) {
    Gun g;
    g.known = true;
    g.rarity = static_cast<std::uint8_t>(rm::RarityIndex(w.rarity));
    g.evolved = w.element_evolved;
    for (const auto e : w.elements) g.elements.push_back(static_cast<std::uint8_t>(e));
    for (const auto e : w.element_offer) g.offer.push_back(static_cast<std::uint8_t>(e));
    for (const auto& a : w.affixes) g.affixes.push_back({static_cast<std::uint8_t>(a.kind), a.value, a.threshold, a.unique_id});
    return Valid(g) ? g : Gun{};
}

// The gun back, for the core's own lines (its base for its name; nothing else of it is read).
inline rm::WeaponInstance ToWeapon(const Gun& g, const std::string& base = {}) {
    rm::WeaponInstance w;
    w.base_id = base;
    w.rarity = rm::kAllRarities[std::min<std::size_t>(g.rarity, rm::kRarityCount - 1)];
    w.element_evolved = g.evolved;
    for (const auto e : g.elements) w.elements.push_back(static_cast<rm::Element>(e));
    for (const auto e : g.offer) w.element_offer.push_back(static_cast<rm::Element>(e));
    for (const auto& a : g.affixes) {
        rm::Affix affix;
        affix.kind = static_cast<rm::AffixKind>(a.kind);
        affix.value = a.value;
        affix.threshold = a.threshold;
        affix.unique_id = a.unique;
        w.affixes.push_back(std::move(affix));
    }
    return w;
}

// Solo's lines for a gun (the shop's and the rewards' detail: its element, its legendary effects, its bonuses).
inline std::string Detail(const Gun& g, const rm::Content& content) {
    std::string out;
    for (const std::string& line : rm::WeaponLines(ToWeapon(g), content)) out += (out.empty() ? "" : "; ") + line;
    return out.empty() ? std::string("no affixes") : out;
}

// A refine's parts (solo's rm::DescribeRefine): `now` the gun as it is (unknown: nothing grows), `after` the refined gun.
inline rm::RefineSummary Refine(const Gun& now, const Gun& after, const rm::Content& content) {
    const rm::WeaponInstance held = ToWeapon(now), refined = ToWeapon(after);
    return rm::DescribeRefine(now.known ? &held : nullptr, refined, content);
}

// ---- its bytes: rarity, flags (1 evolved), elements (a count, each), offer (a count, each), affixes (a count, then each: kind,
// flags (1 a threshold), the effect id's length, its value (8), its threshold (8, with its flag), the id) ----
inline std::size_t Size(const Gun& g) {
    if (!g.known) return 0;
    std::size_t n = 5 + g.elements.size() + g.offer.size();
    for (const auto& a : g.affixes) n += 11 + (std::bit_cast<std::uint64_t>(a.threshold) != 0 ? 8 : 0) + a.unique.size();
    return n;
}
inline void Put64(std::uint8_t* p, double v) {
    const auto bits = std::bit_cast<std::uint64_t>(v);
    for (int i = 0; i < 8; ++i) p[i] = static_cast<std::uint8_t>(bits >> (8 * i));
}
inline double Get64(const std::uint8_t* p) {
    std::uint64_t bits = 0;
    for (int i = 0; i < 8; ++i) bits |= static_cast<std::uint64_t>(p[i]) << (8 * i);
    return std::bit_cast<double>(bits);
}
// Writes a known gun at `p` (moved past it); false when it is not valid or does not fit before `end`.
inline bool Put(std::uint8_t*& p, const std::uint8_t* end, const Gun& g) {
    if (!g.known || !Valid(g) || static_cast<std::size_t>(end - p) < Size(g)) return false;
    *p++ = g.rarity;
    *p++ = g.evolved ? 1 : 0;
    *p++ = static_cast<std::uint8_t>(g.elements.size());
    for (const auto e : g.elements) *p++ = e;
    *p++ = static_cast<std::uint8_t>(g.offer.size());
    for (const auto e : g.offer) *p++ = e;
    *p++ = static_cast<std::uint8_t>(g.affixes.size());
    for (const auto& a : g.affixes) {
        const bool threshold = std::bit_cast<std::uint64_t>(a.threshold) != 0;
        *p++ = a.kind;
        *p++ = threshold ? 1 : 0;
        *p++ = static_cast<std::uint8_t>(a.unique.size());
        Put64(p, a.value);
        p += 8;
        if (threshold) {
            Put64(p, a.threshold);
            p += 8;
        }
        std::memcpy(p, a.unique.data(), a.unique.size());
        p += a.unique.size();
    }
    return true;
}
// Reads a gun at `p` (moved past it); false when its bytes are not one Put writes.
inline bool Get(const std::uint8_t*& p, const std::uint8_t* end, Gun& out) {
    const auto left = [&] { return static_cast<std::size_t>(end - p); };
    Gun g;
    g.known = true;
    if (left() < 3) return false;
    g.rarity = *p++;
    if (*p > 1) return false;
    g.evolved = *p++ != 0;
    for (auto* list : {&g.elements, &g.offer}) {
        if (left() < 1) return false;
        const std::size_t count = *p++;
        if (count > (list == &g.offer ? kMaxOffer : kMaxElements) || left() < count) return false;
        list->assign(p, p + count);
        p += count;
    }
    if (left() < 1) return false;
    const std::size_t affixes = *p++;
    if (affixes > kMaxAffixes) return false;
    for (std::size_t i = 0; i < affixes; ++i) {
        if (left() < 11) return false;
        Affix a;
        a.kind = p[0];
        const std::uint8_t flags = p[1];
        const std::size_t length = p[2];
        if (flags > 1 || length > kUniqueLimit) return false;
        a.value = Get64(p + 3);
        p += 11;
        if (flags) {
            if (left() < 8) return false;
            a.threshold = Get64(p);
            if (std::bit_cast<std::uint64_t>(a.threshold) == 0) return false;
            p += 8;
        }
        if (left() < length) return false;
        a.unique.assign(reinterpret_cast<const char*>(p), length);
        p += length;
        g.affixes.push_back(std::move(a));
    }
    if (!Valid(g)) return false;
    out = std::move(g);
    return true;
}

}  // namespace rmre5::online_traits
