#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace rmre5::online_maps {

// An online map key is the run's own map key (maps.json "stage"): a native Duo stage by its Mercenaries row (0..7), or,
// since 2026-12-06 (the roadmap's "Campaign arenas online"), a campaign area by its stage number (s1xx..s7xx but s4xx,
// the Mercenaries' own). RE5's online Mercenaries offers only its own stages, so a campaign area rides a Duo match: the
// match setup is given the carrier row (kCampaignCarrierRow) and both machines load the area in its place, as offline
// runs do (host.cpp). Packets carry a key as one byte (WireCode).
// Since 2026-12-15 (the New Maps and Arenas workshop) a key need not be the stage it loads: the yards of one long campaign
// area are maps of their own on that stage (rm::MapDef::loads, SetLoads here), their keys unused numbers of its chapter. What
// the engine is given, or has loaded, is NativeStage(key); several keys can have the same one, so a loaded stage is checked
// against the key the match was set up with, never turned back into a key by its number alone.

struct Stage { int key; const char* name; };
// The native Duo stages, the Mercenaries' rows 0..7. Until 2026-12-22 only the five with the Town Majini, the network
// director's one class then; Village, Ancient Ruins and Experimental Facility since (card E, "Online: the rest of the run"):
// their own classes spawn online with more enemy types, as on the campaign areas that field them (online_arena_pool.h).
inline constexpr std::array<Stage, 8> kStages{{
    {0, "Public Assembly"}, {1, "The Mines"}, {2, "Village"}, {3, "Ancient Ruins"}, {4, "Experimental Facility"},
    {5, "Missile Area"}, {6, "Ship Deck"}, {7, "Prison"}
}};
// The Duo row a campaign area's match is set up with (Public Assembly, as offline runs use row 0 for theirs).
inline constexpr int kCampaignCarrierRow = 0;

constexpr bool IsDuo(int key) {
    for (const auto& stage : kStages) if (stage.key == key) return true;
    return false;
}
// A campaign stage number that fits the wire's byte: chapters 1-3 and 5-7, its area number under 30.
constexpr bool IsCampaign(int key) { return key >= 100 && key < 800 && key / 100 != 4 && key % 100 < 30; }

// Since 2026-12-25 (desk project-bingo-online) a map of the mod's own whose key is no stage of the game's (8..99, the content's
// hidden maps: Project Bingo's El Gigante arena, 92, a copy of the Savanna 109) rides the carrier row too, loading its campaign
// stage as a yard does. Its key goes on the wire as 8 + its place among them by key (the same list on both PCs: the content is
// in the handshake's hash), at most kMaxSpecial of them. RegisterSpecial names them (online_arena_pool.h RegisterCampaignAreas).
inline constexpr int kSpecialFirstKey = 8, kSpecialLastKey = 99;
inline constexpr int kSpecialWireFirst = 8;
inline constexpr std::size_t kMaxSpecial = 24;  // wire codes 8..31

namespace detail {
struct Names {
    std::mutex mutex;
    std::map<int, std::string> campaign;  // entries are only added, never changed or erased: Name's pointers stay valid
    std::map<int, int> loads;             // a yard's key -> the stage it loads (SetLoads)
    std::vector<int> special;             // the mod's own maps' keys, sorted (RegisterSpecial)
};
inline Names& CampaignNames() {
    static Names names;
    return names;
}
}  // namespace detail

inline bool IsSpecial(int key) {
    if (key < kSpecialFirstKey || key > kSpecialLastKey || IsDuo(key)) return false;
    auto& names = detail::CampaignNames();
    std::lock_guard lock(names.mutex);
    return std::binary_search(names.special.begin(), names.special.end(), key);
}
// A campaign area, or a map of the mod's own on one: rides the carrier row's match and loads its campaign stage.
inline bool IsCarried(int key) { return IsCampaign(key) || IsSpecial(key); }
inline bool Supported(int key) { return IsDuo(key) || IsCarried(key); }

// The Mercenaries row the native stage screen and match setup take for `key` (-1: none).
inline int NativeRow(int key) { return IsDuo(key) ? key : IsCarried(key) ? kCampaignCarrierRow : -1; }
constexpr int FromNativeStage(int stage) {
    for (const auto& candidate : kStages) if (stage == 400 + candidate.key) return candidate.key;
    return IsCampaign(stage) ? stage : -1;
}

// One byte on the wire: a Duo row as itself (0..7), a map of the mod's own as 8 + its place (8..31), a campaign area as
// chapter * 32 + area (32..253). 0xFF: no key.
inline std::uint8_t WireCode(int key) {
    if (IsDuo(key)) return static_cast<std::uint8_t>(key);
    if (IsCampaign(key)) return static_cast<std::uint8_t>((key / 100) * 32 + key % 100);
    if (key >= kSpecialFirstKey && key <= kSpecialLastKey) {
        auto& names = detail::CampaignNames();
        std::lock_guard lock(names.mutex);
        const auto it = std::lower_bound(names.special.begin(), names.special.end(), key);
        if (it != names.special.end() && *it == key) return static_cast<std::uint8_t>(kSpecialWireFirst + (it - names.special.begin()));
    }
    return 0xFF;
}
inline int FromWire(int code) {
    if (code < 0 || code > 0xFF) return -1;
    if (code < kSpecialWireFirst) return IsDuo(code) ? code : -1;
    if (code < 32) {
        auto& names = detail::CampaignNames();
        std::lock_guard lock(names.mutex);
        const auto i = static_cast<std::size_t>(code - kSpecialWireFirst);
        return i < names.special.size() ? names.special[i] : -1;
    }
    const int key = (code / 32) * 100 + code % 32;
    return IsCampaign(key) ? key : -1;
}

// A map of the mod's own (a content's hidden map: its key no stage of the game's, the campaign stage it loads), its name.
// False: not such a key, or no room left on the wire.
inline bool RegisterSpecial(int key, int loads, std::string name) {
    if (key < kSpecialFirstKey || key > kSpecialLastKey || IsDuo(key) || !IsCampaign(loads)) return false;
    auto& names = detail::CampaignNames();
    std::lock_guard lock(names.mutex);
    const auto it = std::lower_bound(names.special.begin(), names.special.end(), key);
    if (it == names.special.end() || *it != key) {
        if (names.special.size() >= kMaxSpecial) return false;
        names.special.insert(it, key);
    }
    if (!name.empty()) names.campaign.emplace(key, std::move(name));
    names.loads[key] = loads;
    return true;
}

// A campaign area's name as the content has it (online_arena_pool.h RegisterCampaignAreas, once the content is loaded).
inline void SetCampaignName(int key, std::string name) {
    if (!IsCarried(key) || name.empty()) return;
    auto& names = detail::CampaignNames();
    std::lock_guard lock(names.mutex);
    names.campaign.emplace(key, std::move(name));
}

// The stage a map's key loads when it is not the key itself (the content's MapDef::loads).
inline void SetLoads(int key, int stage) {
    if (!IsCarried(key) || !IsCampaign(stage)) return;
    auto& names = detail::CampaignNames();
    std::lock_guard lock(names.mutex);
    names.loads[key] = stage;
}

// The stage number the engine loads for a campaign area's key (any other number: itself, as the developer's "stage <n>").
inline int LoadedStage(int key) {
    auto& names = detail::CampaignNames();
    std::lock_guard lock(names.mutex);
    const auto it = names.loads.find(key);
    return it != names.loads.end() ? it->second : key;
}

// The stage number the match loads for `key` (the save's stage field after the setup).
inline int NativeStage(int key) { return IsDuo(key) ? 400 + key : IsCarried(key) ? LoadedStage(key) : -1; }

inline const char* Name(int key) {
    for (const auto& stage : kStages) if (stage.key == key) return stage.name;
    if (IsCarried(key)) {
        auto& names = detail::CampaignNames();
        std::lock_guard lock(names.mutex);
        const auto it = names.campaign.find(key);
        return it != names.campaign.end() ? it->second.c_str() : "Campaign area";
    }
    return "Unknown arena";
}

// The key a map's name stands for (a route row's title, or its part before " / "); -1 when none.
inline int FromName(std::string_view title) {
    if (const auto cut = title.find(" / "); cut != std::string_view::npos) title = title.substr(0, cut);
    for (const auto& stage : kStages) if (title == stage.name) return stage.key;
    auto& names = detail::CampaignNames();
    std::lock_guard lock(names.mutex);
    // A campaign area first: a map of the mod's own may be a copy of one, under its name (El Gigante's arena is the Savanna's).
    int special = -1;
    for (const auto& [key, name] : names.campaign) {
        if (title != name) continue;
        if (IsCampaign(key)) return key;
        if (special < 0) special = key;
    }
    return special;
}

} // namespace rmre5::online_maps
