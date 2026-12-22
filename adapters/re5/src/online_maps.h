#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <string_view>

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
constexpr bool Supported(int key) { return IsDuo(key) || IsCampaign(key); }

// The Mercenaries row the native stage screen and match setup take for `key` (-1: none).
constexpr int NativeRow(int key) { return IsDuo(key) ? key : IsCampaign(key) ? kCampaignCarrierRow : -1; }
constexpr int FromNativeStage(int stage) {
    for (const auto& candidate : kStages) if (stage == 400 + candidate.key) return candidate.key;
    return IsCampaign(stage) ? stage : -1;
}

// One byte on the wire: a Duo row as itself (0..7), a campaign area as chapter * 32 + area (32..253). 0xFF: no key.
constexpr std::uint8_t WireCode(int key) {
    if (IsDuo(key)) return static_cast<std::uint8_t>(key);
    if (IsCampaign(key)) return static_cast<std::uint8_t>((key / 100) * 32 + key % 100);
    return 0xFF;
}
constexpr int FromWire(int code) {
    if (code < 0 || code > 0xFF) return -1;
    if (code < 32) return IsDuo(code) ? code : -1;
    const int key = (code / 32) * 100 + code % 32;
    return IsCampaign(key) ? key : -1;
}

namespace detail {
struct Names {
    std::mutex mutex;
    std::map<int, std::string> campaign;  // entries are only added, never changed or erased: Name's pointers stay valid
    std::map<int, int> loads;             // a yard's key -> the stage it loads (SetLoads)
};
inline Names& CampaignNames() {
    static Names names;
    return names;
}
}  // namespace detail

// A campaign area's name as the content has it (online_arena_pool.h RegisterCampaignAreas, once the content is loaded).
inline void SetCampaignName(int key, std::string name) {
    if (!IsCampaign(key) || name.empty()) return;
    auto& names = detail::CampaignNames();
    std::lock_guard lock(names.mutex);
    names.campaign.emplace(key, std::move(name));
}

// The stage a map's key loads when it is not the key itself (the content's MapDef::loads).
inline void SetLoads(int key, int stage) {
    if (!IsCampaign(key) || !IsCampaign(stage)) return;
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
inline int NativeStage(int key) { return IsDuo(key) ? 400 + key : IsCampaign(key) ? LoadedStage(key) : -1; }

inline const char* Name(int key) {
    for (const auto& stage : kStages) if (stage.key == key) return stage.name;
    if (IsCampaign(key)) {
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
    for (const auto& [key, name] : names.campaign) if (title == name) return key;
    return -1;
}

} // namespace rmre5::online_maps
