#pragma once

#include <algorithm>
#include <vector>

#include "online_maps.h"
#include "rm/content.h"

namespace rmre5::online_maps {

namespace detail {
inline bool HasMajini(const rm::MapDef& map) {
    return std::any_of(map.roster.begin(), map.roster.end(), [](const auto& enemy) { return enemy.unit_class == "uEm10" && enemy.weight > 0; });
}
// A class of its roster the online director may spawn with more enemy types (OnlineEnemyClasses: not offline-only).
inline bool HasRegular(const rm::MapDef& map) {
    return std::any_of(map.roster.begin(), map.roster.end(), [](const auto& enemy) { return enemy.weight > 0 && !enemy.offline; });
}
}  // namespace detail

// The Duo stages an online run goes to: those whose roster has the Town Majini, or with more enemy types (`moreEnemies`, on
// for every host since 2026-12-09) any regular class of its own, which the stage loads itself (Village, Ancient Ruins and
// Experimental Facility since 2026-12-22, card E). Without it, the five of the Town Majini: DAILY FOR TWO's first map is
// drawn from those, so a day's pair starts on the same map with every build (rm::DailyFirstStage).
inline std::vector<int> ArenaPool(const rm::Content& content, bool moreEnemies = false) {
    std::vector<int> result;
    for (const auto& stage : kStages) {
        const auto* map = content.FindMapByStage(stage.key);
        if (map && !map->boss && (detail::HasMajini(*map) || (moreEnemies && detail::HasRegular(*map)))) result.push_back(stage.key);
    }
    return result;
}

// Campaign areas that stay offline: the Port (s113) adds its own computer partner, Josh, with the game's add-player (slot 2,
// control 1), which a Duo session has no seat for on the other machine.
inline constexpr std::array<int, 1> kOfflineOnly{{113}};
constexpr bool OfflineOnly(int key) {
    for (const int stage : kOfflineOnly) if (stage == key) return true;
    return false;
}

// A campaign area an online run can travel to (2026-12-06, "Campaign arenas online"): in the run rotation, not a boss's,
// not offline-only, and with enemies the online director spawns there: the Town Majini, or with more enemy types (on for
// every host since 2026-12-09) any regular class of its own roster (loaded with the area on both machines).
inline bool OnlineCampaignArea(const rm::MapDef& map, bool moreEnemies) {
    return IsCampaign(map.stage) && map.rotation && !map.boss && !OfflineOnly(map.stage) && !map.roster.empty() &&
           (moreEnemies || detail::HasMajini(map));
}

// The maps an online run's routes go to: the Duo stages it may start on, then (`campaign`: the host's campaign_arenas
// setting) the campaign areas that work online, in maps.json's order.
inline std::vector<int> RoutePool(const rm::Content& content, bool campaign, bool moreEnemies) {
    std::vector<int> result = ArenaPool(content, moreEnemies);
    if (!campaign) return result;
    for (const auto& map : content.maps()) {
        if (OnlineCampaignArea(map, moreEnemies) && std::find(result.begin(), result.end(), map.stage) == result.end())
            result.push_back(map.stage);
    }
    return result;
}

// The maps an online run may START on (the host's HOST ARENA list): any map of its routes (2026-12-22, card E's "any first
// arena", as a solo run's), the Duo stages first. A campaign area rides its carrier row's match, as a saved run going on at
// one has since 2026-12-06 (host.cpp; the lobby names its stage number for the guest).
inline std::vector<int> HostArenas(const rm::Content& content, bool campaign, bool moreEnemies) {
    return RoutePool(content, campaign, moreEnemies);
}

// DAILY FOR TWO's first map (2026-12-28, desk next-things-for-online's p-daily: "from any first arena", as solo's daily; the
// five Duo stages of the Town Majini before): any map an online run may start on with campaign areas and more enemy types,
// whatever this host's settings, so a day's pair starts on the same map on every PC with these maps (rm::DailyFirstStage). A
// host whose settings leave that map out cannot play the day (OnlineDailyBlocked).
inline std::vector<int> DailyPool(const rm::Content& content) { return HostArenas(content, true, true); }

// Every campaign area's name, so both machines name a key the same way (logs, the route's map, the loading card), and the
// stage a yard's key loads.
inline void RegisterCampaignAreas(const rm::Content& content) {
    for (const auto& map : content.maps()) {
        if (!IsCampaign(map.stage)) continue;
        SetCampaignName(map.stage, map.name);
        if (map.loads >= 0) SetLoads(map.stage, map.loads);
    }
    // The hidden arenas (Nemesis' 128 on Public Assembly at night, desk nemesis-as-a-boss): a yard's way, a key of its own that
    // loads another area's stage, so the host loads that stage for it, solo and online.
    for (const auto& map : content.hidden_maps()) {
        if (!IsCampaign(map.stage)) continue;
        SetCampaignName(map.stage, map.name);
        if (map.loads >= 0) SetLoads(map.stage, map.loads);
    }
    // The mod's own maps on a campaign stage (2026-12-25: Project Bingo's El Gigante arena), for the online bosses.
    for (const auto& map : content.hidden_maps())
        if (!IsCampaign(map.stage) && !IsDuo(map.stage) && map.loads >= 0) (void)RegisterSpecial(map.stage, map.loads, map.name);
}

}  // namespace rmre5::online_maps
