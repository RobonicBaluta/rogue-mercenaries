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

// Since 2026-12-28 (desk next-things-for-online, the "Online: the next batch" workshop's M) a fan map both PCs have (and a hidden
// map made over one: Nemesis' Raccoon City Cemetery) rides its own Mercenaries row, its maker's file in place of the game's on
// both PCs. Its key is each PC's own (rm/fan_maps.h: 40..91, fan_maps.json), so the session lists the shared maps in one order on
// both PCs (online_fan_maps.h, SetFanSession) and the wire says a map's place in that list: 128 + its place in a byte (wire codes
// 128..159, chapter 4's, which no campaign area has), kFanPartnerFirst + its place where a packet carries a raw key (the run
// screens' map, the stuck arena's note; PartnerKey and FromPartnerKey). A key in the fan range the session does not list never
// goes: the partner's PC may have another map under that number, or none.
inline constexpr int kFanLocalFirst = 40, kFanLocalLast = 91;  // rm::fanmaps::kFirstKey..kLastKey (test_online_fan_maps checks)
inline constexpr int kFanWireFirst = 128;
inline constexpr std::size_t kMaxFan = 32;  // wire codes 128..159
inline constexpr int kFanPartnerFirst = 0xF000;

// One shared map of the session as this PC has it: its key, the Mercenaries row it rides (its stage's) and its name.
struct FanSlot {
    int key = -1;
    int row = -1;
    std::string name;
    bool operator==(const FanSlot&) const = default;
};

namespace detail {
struct Names {
    std::mutex mutex;
    std::map<int, std::string> campaign;  // entries are only added, never changed or erased: Name's pointers stay valid
    std::map<int, int> loads;             // a yard's key -> the stage it loads (SetLoads)
    std::vector<int> special;             // the mod's own maps' keys, sorted (RegisterSpecial)
    std::vector<FanSlot> fan;             // the session's shared fan maps, in the session's order (SetFanSession)
    std::map<int, std::string> fanNames;  // a fan map's name as last listed (only added or kept: Name's pointers stay valid)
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

// The place of `key` among the session's shared fan maps (-1: not one of them).
inline int FanIndex(int key) {
    if (key < kSpecialFirstKey || key > kSpecialLastKey) return -1;
    auto& names = detail::CampaignNames();
    std::lock_guard lock(names.mutex);
    for (std::size_t i = 0; i < names.fan.size(); ++i)
        if (names.fan[i].key == key) return static_cast<int>(i);
    return -1;
}
// A fan map both PCs have (or a hidden map over one): rides its own stage's Mercenaries row, its maker's file in its place.
inline bool IsFan(int key) { return FanIndex(key) >= 0; }
inline int FanRow(int key) {
    const int i = FanIndex(key);
    if (i < 0) return -1;
    auto& names = detail::CampaignNames();
    std::lock_guard lock(names.mutex);
    return static_cast<std::size_t>(i) < names.fan.size() ? names.fan[static_cast<std::size_t>(i)].row : -1;
}

inline bool Supported(int key) { return IsDuo(key) || IsCarried(key) || IsFan(key); }

// The session's shared fan maps, in the session's order (online_fan_maps.h: the same on both PCs), each with this PC's key; none
// when one is not a key of the mod's own maps (8..99, no Duo row's), twice, or rides no Mercenaries row. False then.
inline bool SetFanSession(std::vector<FanSlot> slots) {
    bool ok = slots.size() <= kMaxFan;
    for (std::size_t i = 0; ok && i < slots.size(); ++i) {
        const FanSlot& s = slots[i];
        ok = s.key >= kSpecialFirstKey && s.key <= kSpecialLastKey && !IsDuo(s.key) && !IsSpecial(s.key) && IsDuo(s.row);
        for (std::size_t j = 0; ok && j < i; ++j) ok = slots[j].key != s.key;
    }
    if (!ok) slots.clear();
    auto& names = detail::CampaignNames();
    std::lock_guard lock(names.mutex);
    for (const FanSlot& s : slots)
        if (!s.name.empty()) names.fanNames.emplace(s.key, s.name);
    names.fan = std::move(slots);
    return ok;
}
inline std::vector<FanSlot> FanSession() {
    auto& names = detail::CampaignNames();
    std::lock_guard lock(names.mutex);
    return names.fan;
}

// A key in a packet's raw field (the run screens' map, the stuck arena's note), as the partner's PC reads it: a shared fan map as
// kFanPartnerFirst + its place, another key of the fan range as none (-1), any other key as itself.
inline int PartnerKey(int key) {
    if (const int i = FanIndex(key); i >= 0) return kFanPartnerFirst + i;
    return key >= kFanLocalFirst && key <= kFanLocalLast ? -1 : key;
}
inline int FromPartnerKey(int value) {
    if (value >= kFanPartnerFirst && value < kFanPartnerFirst + static_cast<int>(kMaxFan)) {
        auto& names = detail::CampaignNames();
        std::lock_guard lock(names.mutex);
        const auto i = static_cast<std::size_t>(value - kFanPartnerFirst);
        return i < names.fan.size() ? names.fan[i].key : -1;
    }
    return value >= kFanLocalFirst && value <= kFanLocalLast ? -1 : value;
}

// The Mercenaries row the native stage screen and match setup take for `key` (-1: none).
inline int NativeRow(int key) { return IsDuo(key) ? key : IsCarried(key) ? kCampaignCarrierRow : FanRow(key); }
constexpr int FromNativeStage(int stage) {
    for (const auto& candidate : kStages) if (stage == 400 + candidate.key) return candidate.key;
    return IsCampaign(stage) ? stage : -1;
}

// One byte on the wire: a Duo row as itself (0..7), a map of the mod's own as 8 + its place (8..31), a campaign area as
// chapter * 32 + area (32..253 but chapter 4's), a shared fan map as 128 + its place in the session (128..159). 0xFF: no key.
inline std::uint8_t WireCode(int key) {
    if (IsDuo(key)) return static_cast<std::uint8_t>(key);
    if (IsCampaign(key)) return static_cast<std::uint8_t>((key / 100) * 32 + key % 100);
    if (key >= kSpecialFirstKey && key <= kSpecialLastKey) {
        auto& names = detail::CampaignNames();
        std::lock_guard lock(names.mutex);
        const auto it = std::lower_bound(names.special.begin(), names.special.end(), key);
        if (it != names.special.end() && *it == key) return static_cast<std::uint8_t>(kSpecialWireFirst + (it - names.special.begin()));
    }
    if (const int i = FanIndex(key); i >= 0) return static_cast<std::uint8_t>(kFanWireFirst + i);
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
    if (code >= kFanWireFirst && code < kFanWireFirst + static_cast<int>(kMaxFan)) {
        auto& names = detail::CampaignNames();
        std::lock_guard lock(names.mutex);
        const auto i = static_cast<std::size_t>(code - kFanWireFirst);
        return i < names.fan.size() ? names.fan[i].key : -1;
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

// The stage number the match loads for `key` (the save's stage field after the setup): a fan map's own Mercenaries stage's.
inline int NativeStage(int key) {
    if (IsDuo(key)) return 400 + key;
    if (IsCarried(key)) return LoadedStage(key);
    const int row = FanRow(key);
    return row >= 0 ? 400 + row : -1;
}

inline const char* Name(int key) {
    for (const auto& stage : kStages) if (stage.key == key) return stage.name;
    if (IsCarried(key)) {
        auto& names = detail::CampaignNames();
        std::lock_guard lock(names.mutex);
        const auto it = names.campaign.find(key);
        return it != names.campaign.end() ? it->second.c_str() : "Campaign area";
    }
    if (IsFan(key)) {
        auto& names = detail::CampaignNames();
        std::lock_guard lock(names.mutex);
        const auto it = names.fanNames.find(key);
        return it != names.fanNames.end() ? it->second.c_str() : "Fan map";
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
    if (special < 0) {
        for (const FanSlot& f : names.fan)
            if (title == f.name) return f.key;
    }
    return special;
}

} // namespace rmre5::online_maps
