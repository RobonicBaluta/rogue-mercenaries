// Real bosses online (2026-12-09, the Online: What's Next workshop, q-bosses "first", N1 "own": "Arena 4, 8 or 12 loads the
// boss's own stage on both PCs, with its phases, adds and holds as in solo"; "A boss the guest's PC doesn't see moving within
// 15 s turns into that arena's champion fight, and both logs say so"): the host's session plans and fights the bosses made
// to work online, the rest stay champion fights, and the guest's sight of the boss decides whether its arena stays a boss's.
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <set>

#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/online_arena_over.h"
#include "../adapters/re5/src/online_arena_pool.h"
#include "../adapters/re5/src/online_bosses.h"
#include "../adapters/re5/src/online_fight_keep.h"
#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_specials_codec.h"
#include "rm/content.h"
#include "rm/nightmare.h"
#include "test_support.h"

using namespace rm;
using namespace rmre5::online_run;
namespace ob = rmre5::online_bosses;
namespace np = rmre5::netprobe;
namespace sp = rmre5::online_specials;

namespace {

std::vector<std::string> MoreEnemies(const Content& content) {
    std::vector<std::string> classes{"uEm10"};
    for (const int stage : rmre5::online_maps::ArenaPool(content)) {
        for (const auto& e : content.FindMapByStage(stage)->roster) {
            if (e.weight > 0 && std::find(classes.begin(), classes.end(), e.unit_class) == classes.end()) classes.push_back(e.unit_class);
        }
    }
    return classes;
}

std::unique_ptr<HostSession> OnlineRun(const std::shared_ptr<const Content>& content, std::string_view length, Profile profile = {},
                                       std::vector<int> bosses = ob::SupportedStages(), std::uint64_t seed = 108) {
    auto host = std::make_unique<HostSession>(content, std::move(profile), Capabilities::All());
    REQUIRE(host->SetArenaPool(rmre5::online_maps::ArenaPool(*content)).ok());
    REQUIRE(host->AllowOnlyClasses(MoreEnemies(*content)).ok());
    REQUIRE(host->SetChampions(true).ok());
    REQUIRE(host->SetBosses(std::move(bosses)).ok());
    REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, seed, 0, 1.0, length).ok());
    return host;
}

void SeatCommand(HostSession& host, int seat, CommandKind kind, std::size_t choice = 0) {
    const auto revision = host.NextCommandRevision(seat);
    REQUIRE(revision);
    REQUIRE(host.ApplyCommand({seat, *revision, kind, choice}).status.ok());
}

const std::vector<PlayerSpot> kPlayers{{0, {0, 0, 0}}, {1, {100, 0, 0}}};

void KillAll(HostSession& host, double& now) {
    for (const double until = now + 300.0; now < until && host.remaining(); now += 1.0) {
        for (const auto& request : host.Tick(now, kPlayers)) {
            REQUIRE(host.Spawned(request.ticket));
            KillEvent kill;
            kill.now = now + 0.1;
            kill.by_player = true;
            kill.enemy_class = request.unit_class;
            REQUIRE(host.Killed(request.ticket, static_cast<int>(request.ticket % 2), kill).counted);
        }
    }
    REQUIRE(host.remaining() == 0);
}

// The arena played out, both players through results, rewards, shop and the vote (the route to stage `want` if given, which
// must be offered; else the first), the next arena begun.
void PlayArena(HostSession& host, double& now, int want = -1) {
    KillAll(host, now);
    REQUIRE(host.FinishArena(now).ok());
    for (int seat = 0; seat < 2; ++seat) SeatCommand(host, seat, CommandKind::ResultsReady);
    for (int seat = 0; seat < 2; ++seat) SeatCommand(host, seat, CommandKind::ChooseReward);
    for (int seat = 0; seat < 2; ++seat) {
        if (const auto grants = host.PendingGrantsForSeat(seat)) REQUIRE(host.AcknowledgeGrants(seat, grants->revision));
    }
    for (int seat = 0; seat < 2; ++seat) SeatCommand(host, seat, CommandKind::LeaveShop);
    std::size_t choice = 0;
    if (want >= 0) {
        const auto& choices = host.controller()->RouteChoices();
        const auto it = std::find_if(choices.begin(), choices.end(), [&](const auto& c) { return c.map_key == want; });
        REQUIRE(it != choices.end());
        choice = static_cast<std::size_t>(it - choices.begin());
    }
    for (int seat = 0; seat < 2; ++seat) SeatCommand(host, seat, CommandKind::VoteRoute, choice);
    REQUIRE(host.ResolvedRouteVote());
    now += 10.0;
    REQUIRE(host.BeginNextArena(host.controller()->PlannedMapKey(), now).ok());
}

// The arena played out as PlayArena, the vote to one of `nodes` of the next layer (one must be offered).
void PlayArenaToward(HostSession& host, double& now, const std::set<int>& nodes) {
    KillAll(host, now);
    REQUIRE(host.FinishArena(now).ok());
    for (int seat = 0; seat < 2; ++seat) SeatCommand(host, seat, CommandKind::ResultsReady);
    for (int seat = 0; seat < 2; ++seat) SeatCommand(host, seat, CommandKind::ChooseReward);
    for (int seat = 0; seat < 2; ++seat) {
        if (const auto grants = host.PendingGrantsForSeat(seat)) REQUIRE(host.AcknowledgeGrants(seat, grants->revision));
    }
    for (int seat = 0; seat < 2; ++seat) SeatCommand(host, seat, CommandKind::LeaveShop);
    const auto& choices = host.controller()->RouteChoices();
    const auto it = std::find_if(choices.begin(), choices.end(), [&](const auto& c) { return c.node >= 0 && nodes.count(c.node); });
    REQUIRE(it != choices.end());
    const auto choice = static_cast<std::size_t>(it - choices.begin());
    for (int seat = 0; seat < 2; ++seat) SeatCommand(host, seat, CommandKind::VoteRoute, choice);
    REQUIRE(host.ResolvedRouteVote());
    now += 10.0;
    REQUIRE(host.BeginNextArena(host.controller()->PlannedMapKey(), now).ok());
}

// The stages a run map offers at arena `arena` (1-based).
std::set<int> StagesAt(const HostSession& host, std::size_t arena) {
    std::set<int> keys;
    const auto& layers = host.controller()->state().run_map.layers;
    REQUIRE(arena >= 1);
    REQUIRE(layers.size() >= arena);
    for (const auto& node : layers[arena - 1]) keys.insert(node.map_key);
    return keys;
}

// A boss arena's offer since the Nightmares came online (NIGHTMARE online, 2026-12-23: solo's draw, RunController::BossOfferAt):
// `count` of the length's bosses `of`, the second of two its Nightmare.
void CheckOffer(const HostSession& host, std::size_t arena, const std::set<int>& of, std::size_t count) {
    INFO("arena " << arena);
    const auto& nodes = host.controller()->state().run_map.layers.at(arena - 1);
    REQUIRE(nodes.size() == count);
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        INFO(nodes[i].map_key);
        CHECK(of.count(nodes[i].map_key) == 1);
        CHECK(nodes[i].nightmare.empty() == (i + 1 < count || count == 1));
    }
}

// The boss's spawn request (a trigger's wait, Uroboros Mkono's, may hold it a minute and a half).
SpawnRequest BossRequest(HostSession& host, double& now) {
    std::vector<SpawnRequest> first;
    for (const double until = now + 200.0; now < until && first.empty(); now += 1.0) first = host.Tick(now, kPlayers);
    REQUIRE(first.size() == 1);
    return first[0];
}

}  // namespace

TEST_CASE("Online bosses: the bosses made to work online, in the ladder's order, and the rest with their reasons",
          "[online][online_bosses]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& content = *loaded.content;
    // Jill joined the first four (2026-12-10, the order's NEXT); Aheri and the Weskers the last (2026-12-20, the Online: Next
    // Moves workshop's o-bosses): every boss arena online.
    // Nemesis' hidden arena (desk nemesis-as-a-boss, 2026-12-25) with them: online in the same build.
    CHECK(ob::SupportedStages() == std::vector<int>{103, 304, 108, 308, 511, 309, 508, 506, 128});
    // Every boss arena of maps.json is listed, with its own class; each that stays off says why.
    std::set<int> listed;
    for (const auto& b : ob::kBosses) {
        INFO(b.stage);
        const MapDef* map = content.FindMapByStage(b.stage);
        REQUIRE(map != nullptr);
        REQUIRE(map->boss);
        CHECK(map->boss->unit_class == b.unit_class);
        CHECK(std::string(b.why).size() > 10);
        CHECK(rmre5::online_maps::IsCampaign(b.stage));  // its own stage loads online as a campaign area (B10)
        listed.insert(b.stage);
    }
    for (const auto& map : content.maps()) {
        if (map.boss) CHECK(listed.count(map.stage) == 1);
    }
    CHECK(ob::SupportedOnline(103));
    CHECK(ob::SupportedOnline(309));
    CHECK(ob::SupportedOnline(511));
    CHECK(ob::SupportedOnline(508));
    CHECK(ob::SupportedOnline(506));
    CHECK_FALSE(ob::SupportedOnline(0));
    // A boss stage only.
    HostSession session(loaded.content, Profile{}, Capabilities::All());
    CHECK_FALSE(session.SetBosses({0}).ok());
    CHECK(session.SetBosses({103}).ok());
    CHECK(session.PlaysBoss(103));
    CHECK_FALSE(session.PlaysBoss(304));
}

TEST_CASE("An online marathon plans the bosses at 4, 8 and 12 and Wesker's finale after them", "[online][online_bosses]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    Profile profile;
    for (const char* key : {"short:easy", "short:hard", "long:easy", "long:hard", "marathon:easy"}) profile.stats.bosses_beaten.insert(key);
    auto host = OnlineRun(loaded.content, "marathon", profile);
    const auto& layers = host->controller()->state().run_map.layers;
    REQUIRE(layers.size() == 13);  // both lengths' hard bosses beaten: Wesker's finale after arena 12 (2026-12-20)
    std::set<int> four, eight, twelve, finale;
    for (const auto& node : layers[3]) four.insert(node.map_key);
    for (const auto& node : layers[7]) eight.insert(node.map_key);
    for (const auto& node : layers[11]) twelve.insert(node.map_key);
    for (const auto& node : layers[12]) finale.insert(node.map_key);
    // Since the Nightmares came online (2026-12-23) each boss arena offers two of its length's bosses, drawn as solo's: one as
    // it is and a Nightmare (every length beaten here); over runs each of them.
    CheckOffer(*host, 4, {103, 304, 108}, 2);  // Short's easy and hard bosses, all online
    CheckOffer(*host, 8, {308, 511, 309}, 2);  // Long's Mkono, Aheri and Jill (Aheri 2026-12-20)
    CheckOffer(*host, 12, {508}, 2);           // Uroboros Wesker (2026-12-20), as he is and as his Nightmare
    for (std::uint64_t seed = 1; seed <= 24; ++seed) {
        auto other = OnlineRun(loaded.content, "marathon", profile, ob::SupportedStages(), seed);
        for (const auto& node : other->controller()->state().run_map.layers[3]) four.insert(node.map_key);
        for (const auto& node : other->controller()->state().run_map.layers[7]) eight.insert(node.map_key);
    }
    CHECK(four == std::set<int>{103, 304, 108});
    CHECK(eight == std::set<int>{308, 511, 309});
    CHECK(twelve == std::set<int>{508});
    CHECK(finale == std::set<int>{506});           // Wesker
    for (const std::size_t i : {std::size_t{3}, std::size_t{7}, std::size_t{11}, std::size_t{12}}) {
        for (const auto& node : layers[i]) {
            INFO(node.map_key);
            CHECK(loaded.content->FindMapByStage(node.map_key)->boss);
            CHECK_FALSE(node.champion);
        }
    }
    // No other layer holds a boss; a route champion at most, as solo's (2026-12-21, the Online: the next steps workshop's B):
    // a fork from route_from_arena on, never right after another.
    const auto& champions = loaded.content->economy().champions;
    bool last = false;
    for (std::size_t i = 0; i < layers.size(); ++i) {
        if (i == 3 || i == 7 || i == 11 || i == 12) {
            last = false;
            continue;
        }
        int here = 0;
        for (const auto& node : layers[i]) {
            CHECK_FALSE(loaded.content->FindMapByStage(node.map_key)->boss);
            here += node.champion ? 1 : 0;
        }
        CHECK(here <= 1);
        if (here == 1) {
            CHECK_FALSE(last);
            CHECK(static_cast<int>(i) + 1 >= champions.route_from_arena);
            CHECK(layers[i].size() > 1);
        }
        last = here == 1;
    }
    // Without online bosses (the public packages): no boss arena at all, champion fights at 4, 8 and 12, no route champion.
    auto none = OnlineRun(loaded.content, "marathon", profile, {});
    const auto& plain = none->controller()->state().run_map.layers;
    for (std::size_t i = 0; i < plain.size(); ++i) {
        const bool place = i == 3 || i == 7 || i == 11;
        for (const auto& node : plain[i]) {
            CHECK_FALSE(loaded.content->FindMapByStage(node.map_key)->boss);
            CHECK(node.champion == place);
        }
    }
}

// Solo's route champions online where its real bosses are on (2026-12-21, the Online: the next steps workshop's B, from the
// user's "whatever is left from the solo so it is more like it"): some forks offer one, never two layers in a row, never
// where a boss stands, and only a heavyweight the run may field.
TEST_CASE("Online with its bosses: route champions as solo's, never where a boss stands, only heavyweights it may field",
          "[online][online_bosses][online_champions]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& content = *loaded.content;
    const auto& champions = content.economy().champions;
    REQUIRE(champions.route_chance > 0.0);
    const std::vector<std::string> allowed = MoreEnemies(content);
    Profile profile;
    for (const char* key : {"short:easy", "short:hard"}) profile.stats.bosses_beaten.insert(key);
    int marked = 0, forks = 0;
    for (std::uint64_t seed = 1; seed <= 40; ++seed) {
        INFO("seed " << seed);
        auto host = OnlineRun(loaded.content, "long", profile, ob::SupportedStages(), seed);
        const auto& layers = host->controller()->state().run_map.layers;
        REQUIRE(layers.size() == 8);
        bool last = false;
        for (std::size_t i = 0; i < layers.size(); ++i) {
            int here = 0;
            bool bossLayer = false;
            for (const auto& node : layers[i]) {
                const MapDef* map = content.FindMapByStage(node.map_key);
                REQUIRE(map != nullptr);
                bossLayer = bossLayer || map->boss.has_value();
                if (!node.champion) continue;
                ++here;
                const auto* champion = champions.For(*map, true);
                REQUIRE(champion != nullptr);
                CHECK(champion->online);
                CHECK(std::find(allowed.begin(), allowed.end(), champion->unit_class) != allowed.end());
            }
            CHECK(here <= 1);
            if (here == 1) {
                CHECK_FALSE(bossLayer);
                CHECK_FALSE(last);
                CHECK(i != 3);
                CHECK(i != 7);
                CHECK(static_cast<int>(i) + 1 >= champions.route_from_arena);
                CHECK(layers[i].size() > 1);
            }
            last = here == 1;
            marked += here;
            forks += layers[i].size() > 1 && !bossLayer ? 1 : 0;
        }
    }
    CHECK(marked > 0);
    CHECK(marked * 2 < forks);  // some forks, not most
    // With only the Short's bosses on, the Long's arena 8 (no boss of its own online) stays its champion fight: its marks are
    // MarkChampions', never cleared by the route champions' draws.
    for (std::uint64_t seed = 1; seed <= 5; ++seed) {
        auto host = OnlineRun(loaded.content, "long", profile, {103, 304, 108}, seed);
        for (const auto& node : host->controller()->state().run_map.layers[7]) {
            INFO("seed " << seed << " stage " << node.map_key);
            CHECK_FALSE(content.FindMapByStage(node.map_key)->boss);
            CHECK(node.champion);
        }
    }
}

// With bosses on but none of the Short's, arena 4 is the champion fight where a boss would be: the numbers it had (the class's
// health times hp_mult and co-op's), its offer's plain pay, no route champion's.
TEST_CASE("An online champion fight where a boss would be keeps its numbers with bosses on, no route champion's",
          "[online][online_bosses][online_champions]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& content = *loaded.content;
    auto host = OnlineRun(loaded.content, "short", {}, {308, 511, 309});
    double now = 2.0;
    for (int arena = 1; arena < 3; ++arena) PlayArena(*host, now);
    // Arena 3's vote: arena 4's offers name the champion at its route's own pay.
    KillAll(*host, now);
    REQUIRE(host->FinishArena(now).ok());
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::ResultsReady);
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::ChooseReward);
    for (int seat = 0; seat < 2; ++seat) {
        if (const auto grants = host->PendingGrantsForSeat(seat)) REQUIRE(host->AcknowledgeGrants(seat, grants->revision));
    }
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::LeaveShop);
    const auto choices = host->controller()->RouteChoices();
    const auto offers = host->controller()->Snapshot(now).route_offers;
    REQUIRE(offers.size() == choices.size());
    REQUIRE_FALSE(choices.empty());
    for (std::size_t i = 0; i < choices.size(); ++i) {
        const RouteDef* route = content.FindRoute(choices[i].route_id);
        REQUIRE(route != nullptr);
        char pays[32];
        std::snprintf(pays, sizeof(pays), "rewards x%.2f", route->reward_mult);
        INFO(offers[i].detail);
        CHECK(offers[i].detail.rfind("Champion fight", 0) == 0);
        CHECK(offers[i].detail.find(pays) != std::string::npos);
    }
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::VoteRoute, 0);
    REQUIRE(host->ResolvedRouteVote());
    now += 10.0;
    REQUIRE(host->BeginNextArena(host->controller()->PlannedMapKey(), now).ok());
    REQUIRE(host->controller()->state().arena_index == 4);
    const auto* champion = host->Champion();
    REQUIRE(champion != nullptr);
    CHECK(host->Boss() == nullptr);
    CHECK_FALSE(host->controller()->ChampionBossNow());  // no route champion: no epic floor of its own
    // Still a champion boss to look at (its title, every online champion fight's), at the health it had.
    const auto view = host->controller()->ChampionBoss();
    REQUIRE(view);
    CHECK(view->boss);
    const SpawnRequest big = BossRequest(*host, now);
    CHECK(big.unit_class == champion->unit_class);
    CHECK(big.hp == static_cast<int>(std::lround(std::lround(champion->hp * content.economy().champions.hp_mult) * 1.6)));
}

// The route champion online: its offer's rewards x1.5, a champion boss as solo's (its title, the arena's affixes, its pauses)
// on both players' boss bar, its health grown with the run, and its arena no boss's.
TEST_CASE("An online route champion: its offer pays more, its title, affixes and pauses on both players' bar",
          "[online][online_bosses][online_champions]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& content = *loaded.content;
    const auto& champions = content.economy().champions;
    REQUIRE(!champions.boss.affix_arenas.empty());
    const int affixFrom = champions.boss.affix_arenas[0];
    Profile profile;
    for (const char* key : {"short:easy", "short:hard"}) profile.stats.bosses_beaten.insert(key);
    // A Long whose layer at the first affix arena or the next holds a route champion that a way of no "?" stop leads to: the
    // nodes of each layer on such a way (reach).
    std::unique_ptr<HostSession> host;
    std::size_t layer = 0;
    int node = -1;
    std::vector<std::set<int>> reach;
    for (std::uint64_t seed = 1; seed <= 300 && node < 0; ++seed) {
        host = OnlineRun(loaded.content, "long", profile, ob::SupportedStages(), seed);
        const auto& layers = host->controller()->state().run_map.layers;
        for (const std::size_t l : {static_cast<std::size_t>(affixFrom - 1), static_cast<std::size_t>(affixFrom)}) {
            if (l >= layers.size() || l == 7) continue;
            for (std::size_t n = 0; n < layers[l].size() && node < 0; ++n) {
                if (!layers[l][n].champion) continue;
                std::vector<std::set<int>> ways(l + 1);
                ways[l].insert(static_cast<int>(n));
                for (std::size_t j = l; j-- > 0;) {
                    for (std::size_t m = 0; m < layers[j].size(); ++m) {
                        if (layers[j][m].stop || !layers[j][m].bingo.empty()) continue;
                        for (const int next : layers[j][m].next)
                            if (ways[j + 1].count(next)) ways[j].insert(static_cast<int>(m));
                    }
                }
                if (ways[0].empty()) continue;
                layer = l;
                node = static_cast<int>(n);
                reach = std::move(ways);
            }
            if (node >= 0) break;
        }
    }
    REQUIRE(node >= 0);
    double now = 2.0;
    for (std::size_t arena = 1; arena < layer; ++arena) PlayArenaToward(*host, now, reach[arena]);
    // The vote before it: its offer names it and pays route_reward_mult times its route's.
    KillAll(*host, now);
    REQUIRE(host->FinishArena(now).ok());
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::ResultsReady);
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::ChooseReward);
    for (int seat = 0; seat < 2; ++seat) {
        if (const auto grants = host->PendingGrantsForSeat(seat)) REQUIRE(host->AcknowledgeGrants(seat, grants->revision));
    }
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::LeaveShop);
    const auto choices = host->controller()->RouteChoices();
    const auto offers = host->controller()->Snapshot(now).route_offers;
    REQUIRE(offers.size() == choices.size());
    std::size_t pick = choices.size();
    for (std::size_t i = 0; i < choices.size(); ++i) {
        if (choices[i].node == node) pick = i;
    }
    REQUIRE(pick < choices.size());
    const RouteDef* route = content.FindRoute(choices[pick].route_id);
    REQUIRE(route != nullptr);
    char pays[32];
    std::snprintf(pays, sizeof(pays), "rewards x%.2f", route->reward_mult * champions.route_reward_mult);
    INFO(offers[pick].detail);
    CHECK(offers[pick].detail.rfind("Champion fight", 0) == 0);
    CHECK(offers[pick].detail.find(pays) != std::string::npos);
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::VoteRoute, pick);
    REQUIRE(host->ResolvedRouteVote());
    now += 10.0;
    REQUIRE(host->BeginNextArena(host->controller()->PlannedMapKey(), now).ok());
    REQUIRE(host->controller()->state().arena_index == static_cast<int>(layer) + 1);
    // Its arena: the champion, no boss, a champion boss as solo's.
    const auto* champion = host->Champion();
    REQUIRE(champion != nullptr);
    CHECK(host->Boss() == nullptr);
    CHECK(host->controller()->ChampionBossNow());
    const auto view = host->controller()->ChampionBoss();
    REQUIRE(view);
    CHECK(view->boss);
    CHECK_FALSE(view->title.empty());
    CHECK(view->affixes.size() >= 1);  // one from affix_arenas[0]
    CHECK(view->enrage_at == champions.boss.enrage_at);
    const SpawnRequest big = BossRequest(*host, now);
    CHECK(big.boss);
    CHECK(big.unit_class == champion->unit_class);
    // Its health grown with the run as solo's (ChampionScales): the class's own hp_mult times Growth at this arena, co-op's 1.6.
    const int arena = host->controller()->state().arena_index;
    CHECK(big.hp == static_cast<int>(std::lround(std::lround(champion->hp * champions.HpMultOf(*champion) * champions.Growth(arena)) * 1.6)));
    CHECK(big.hp <= 32767);
    REQUIRE(host->Spawned(big.ticket));
    host->ObserveChampion(big.hp, big.hp, now);
    auto hud = host->CombatHud(now);
    REQUIRE(hud->champion);
    CHECK(hud->champion->affixes == rmre5::online_champion::AffixMask(view->affixes));
    CHECK(hud->champion->affixes != 0);
    CHECK(hud->champion->state == rmre5::online_champion::kTitled);
    // Past its first chunk it can't be hurt and stands still for pause_seconds: both bars say so.
    host->ObserveChampion(big.hp / 2, big.hp, now + 1.0);
    CHECK(host->controller()->ChampionPaused(now + 1.5));
    hud = host->CombatHud(now + 1.5);
    REQUIRE(hud->champion);
    CHECK(hud->champion->state == (rmre5::online_champion::kTitled | rmre5::online_champion::kPaused));
    hud = host->CombatHud(now + 1.0 + champions.boss.pause_seconds + 0.5);
    CHECK(hud->champion->state == rmre5::online_champion::kTitled);
    // The heartbeat carries it whole.
    namespace aw = np::arena_wire;
    aw::Message m;
    m.slot = 0;
    m.senderIsHost = true;
    m.resourcesReady = true;
    m.senderChallenge = 21;
    m.recipientChallenge = 42;
    m.snapshot.phase = np::ArenaPhase::Active;
    m.snapshot.sequence = 1;
    m.snapshot.epoch = 99;
    m.snapshot.target = 1;
    m.snapshot.remaining = 1;
    m.snapshot.hud = *hud;
    m.snapshot.hud->champion->enemy = 0x1234;
    aw::Packet packet{};
    REQUIRE(aw::Encode(m, packet));
    aw::Message copy;
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.hud);
    REQUIRE(copy.snapshot.hud->champion);
    CHECK(*copy.snapshot.hud->champion == *m.snapshot.hud->champion);
}

TEST_CASE("An online short run fights the real Uroboros at arena 4, its bar on both machines, and banks it beaten",
          "[online][online_bosses]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    auto host = OnlineRun(loaded.content, "short", {}, {103});  // the Short's offer drawn from Uroboros alone (BossOfferAt)
    double now = 2.0;
    for (int arena = 1; arena < 3; ++arena) PlayArena(*host, now);
    // Arena 3's vote offers the boss (its route row is enabled: PlaysBoss), which the pool alone would refuse.
    KillAll(*host, now);
    REQUIRE(host->FinishArena(now).ok());
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::ResultsReady);
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::ChooseReward);
    for (int seat = 0; seat < 2; ++seat) {
        if (const auto grants = host->PendingGrantsForSeat(seat)) REQUIRE(host->AcknowledgeGrants(seat, grants->revision));
    }
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::LeaveShop);
    const auto& choices = host->controller()->RouteChoices();
    REQUIRE(choices.size() == 1);
    CHECK(choices[0].map_key == 103);
    CHECK(host->PlaysBoss(choices[0].map_key));
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::VoteRoute, 0);
    REQUIRE(host->ResolvedRouteVote());
    now += 10.0;
    REQUIRE(host->BeginNextArena(103, now).ok());

    REQUIRE(host->controller()->state().arena_index == 4);
    REQUIRE(host->Boss() != nullptr);
    CHECK(host->Boss()->unit_class == "uEm40");
    CHECK(host->Champion() == nullptr);
    CHECK(host->remaining() == 1);
    const SpawnRequest boss = BossRequest(*host, now);
    CHECK(boss.boss);
    CHECK(boss.unit_class == "uEm40");
    CHECK(boss.hp > 15000);  // its own 15000 times co-op's
    REQUIRE(host->Spawned(boss.ticket));
    // No bar before the host reads its health; then the boss's own kind, phase 1 of 1 (the Uroboros has none).
    CHECK_FALSE(host->CombatHud(now)->champion);
    host->ObserveBoss(boss.hp, boss.hp);
    auto hud = host->CombatHud(now);
    REQUIRE(hud->champion);
    CHECK(hud->champion->kind == np::kRealBossKind);
    CHECK(hud->champion->phase == 1);
    CHECK(hud->champion->phases == 1);
    CHECK(hud->champion->hp == static_cast<std::uint32_t>(boss.hp));
    host->ObserveBoss(boss.hp / 2, boss.hp);
    CHECK(host->CombatHud(now)->champion->hp == static_cast<std::uint32_t>(boss.hp / 2));
    KillEvent kill;
    kill.now = now + 1.0;
    kill.by_player = true;
    kill.enemy_class = "uEm40";
    REQUIRE(host->Killed(boss.ticket, 0, kill).counted);
    CHECK(host->remaining() == 0);
    REQUIRE(host->FinishArena(now + 2.0).ok());
    CHECK_FALSE(host->BossFellBack());
    const auto& beaten = host->controller()->profile().stats.bosses_beaten;
    CHECK(beaten.count("boss:uEm40") == 1);
    CHECK(beaten.count("short:easy") == 1);
}

TEST_CASE("A Bonus Time card under way as the boss becomes a champion fight starts over with the champion", "[online][online_bosses][online_bonus]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    auto host = OnlineRun(loaded.content, "short");
    double now = 2.0;
    for (int arena = 1; arena < 4; ++arena) PlayArena(*host, now);
    REQUIRE(host->Boss() != nullptr);
    const SpawnRequest boss = BossRequest(*host, now);
    REQUIRE(host->Spawned(boss.ticket));
    const auto& arena = host->controller()->state().arenas.back();
    host->WithSeatRun(1, [&](RunController& run) {
        MissionContext ctx;
        ctx.boss_here = true;
        REQUIRE(run.OnBonusTime(now, ctx) == 1.0);
    });
    const std::string card = arena.bonus.id;
    const double length = arena.bonus.ends - arena.bonus.started;
    const int serial = arena.bonus.given;
    const auto tick = [&](double t, bool here) {
        RunController::BonusBoss b;
        b.here = here;
        b.hp = b.hp_max = here ? 4000.0 : 0.0;
        host->WithSeatRun(0, [&](RunController& run) { run.BonusTick(t, b); });
    };
    std::string why;
    REQUIRE(host->FallBackToChampion(ob::kFallbackChampion, ob::kFallbackAdd, now + length - 1.0, &why));
    CHECK_FALSE(host->controller()->BonusMission(now + length - 1.0));
    CHECK(host->controller()->BonusNextSeat() == 1);  // still its player's
    tick(now + length + 5.0, false);                  // past the old one's end: nothing missed
    CHECK(arena.bonus_missed == 0);
    const double out = now + length + 9.0;
    tick(out, true);
    const auto view = host->controller()->BonusMission(out);
    REQUIRE(view);
    CHECK(view->state.id == card);
    CHECK(view->owner == 1);
    CHECK(view->state.ends == Catch::Approx(out + length));
    CHECK(arena.bonus.given == serial + 1);  // a new start, told to both PCs
    CHECK(arena.bonus_given == 1);           // and one card for the clear
    CHECK(arena.bonus_missed == 0);
    CHECK(host->controller()->state().stop_next.enemy_mult == 1.0);
}

TEST_CASE("A boss the guest's PC does not see becomes its arena's champion fight, and no boss is beaten", "[online][online_bosses]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    auto host = OnlineRun(loaded.content, "short");
    double now = 2.0;
    // No boss in a regular arena to fall back from.
    std::string why;
    CHECK_FALSE(host->FallBackToChampion(ob::kFallbackChampion, ob::kFallbackAdd, now, &why));
    CHECK_FALSE(why.empty());
    for (int arena = 1; arena < 4; ++arena) PlayArena(*host, now);
    REQUIRE(host->Boss() != nullptr);
    const SpawnRequest boss = BossRequest(*host, now);
    REQUIRE(host->Spawned(boss.ticket));
    host->ObserveBoss(boss.hp, boss.hp);
    // Not the class list's: refused, the boss stays.
    CHECK_FALSE(host->FallBackToChampion("uEm40", ob::kFallbackAdd, now, &why));
    REQUIRE(host->Boss() != nullptr);
    const auto tickets = host->FallBackToChampion(ob::kFallbackChampion, ob::kFallbackAdd, now, &why);
    REQUIRE(tickets);
    CHECK(*tickets == std::vector<std::uint64_t>{boss.ticket});
    CHECK(host->BossFellBack());
    CHECK(host->Boss() == nullptr);
    const auto* champion = host->Champion();
    REQUIRE(champion != nullptr);
    CHECK(champion->unit_class == "uEm13");
    CHECK(host->remaining() == 1);
    CHECK_FALSE(host->FallBackToChampion(ob::kFallbackChampion, ob::kFallbackAdd, now, &why));  // once
    // The boss's ticket is gone; the champion comes alone at its health, calls Town Majini, and its fall ends the arena.
    CHECK_FALSE(host->Spawned(boss.ticket));
    const SpawnRequest big = BossRequest(*host, now);
    CHECK(big.boss);
    CHECK(big.unit_class == "uEm13");
    CHECK(big.hp > 4000);
    CHECK(big.hp <= 32000);
    REQUIRE(host->Spawned(big.ticket));
    CHECK(host->ObserveChampion(big.hp, big.hp, now) == 0);
    const auto hud = host->CombatHud(now);
    REQUIRE(hud->champion);
    CHECK(&loaded.content->economy().champions.classes[hud->champion->kind] == champion);
    // A champion boss as every online champion fight (2026-12-21, the workshop's B): its title over its name, both bars.
    const auto view = host->controller()->ChampionBoss();
    REQUIRE(view);
    CHECK(view->boss);
    CHECK(view->name == champion->name);
    CHECK(view->title == champion->title);
    CHECK_FALSE(view->title.empty());
    CHECK(hud->champion->state == rmre5::online_champion::kTitled);
    CHECK(hud->champion->affixes == rmre5::online_champion::AffixMask(view->affixes));
    CHECK(host->ObserveChampion(big.hp / 2, big.hp, now + 1.0) == 4);
    std::vector<SpawnRequest> adds;
    for (double t = now + 2.0; t < now + 40.0 && adds.size() < 4; t += 1.0) {
        for (auto& r : host->Tick(t, kPlayers)) adds.push_back(r);
    }
    REQUIRE(adds.size() == 4);
    for (const auto& a : adds) {
        CHECK(a.add);
        CHECK(a.unit_class == "uEm10");
        REQUIRE(host->Spawned(a.ticket));
        KillEvent kill;
        kill.now = now + 41.0;
        kill.by_player = true;
        CHECK(host->Killed(a.ticket, 0, kill).counted);
    }
    KillEvent kill;
    kill.now = now + 42.0;
    kill.by_player = true;
    kill.enemy_class = "uEm13";
    REQUIRE(host->Killed(big.ticket, 1, kill).counted);
    CHECK(host->remaining() == 0);
    REQUIRE(host->FinishArena(now + 43.0).ok());
    const auto& beaten = host->controller()->profile().stats.bosses_beaten;
    CHECK(beaten.count("boss:uEm40") == 0);
    CHECK(beaten.count("short:easy") == 0);
}

TEST_CASE("The guest's watch: standing until it moves 50 cm or does something else, then seen moving", "[online][online_bosses]") {
    ob::GuestWatch w;
    CHECK(w.Observe(0, {0, 0, 0}, "") == ob::Seen::None);
    CHECK(w.Observe(7, {100, 0, 100}, "cEm40ActWait") == ob::Seen::Standing);
    CHECK(w.Observe(7, {130, 0, 100}, "cEm40ActWait") == ob::Seen::Standing);
    CHECK(w.Observe(7, {100, 0, 100}, "") == ob::Seen::Standing);  // an unread action is no change
    CHECK(w.Observe(7, {100.0f, std::nanf(""), 100.0f}, "cEm40ActRun") == ob::Seen::Standing);  // an unreadable look counts for nothing
    CHECK(w.Observe(7, {151, 0, 100}, "cEm40ActWait") == ob::Seen::Moving);
    CHECK(w.Observe(0, {0, 0, 0}, "") == ob::Seen::Moving);  // gone (beaten): still seen
    CHECK(w.id() == 7);
    ob::GuestWatch roar;
    roar.Observe(9, {0, 0, 0}, "cEm40ActWait");
    CHECK(roar.Observe(9, {0, 0, 0}, "cEm40ActRoar") == ob::Seen::Moving);
}

TEST_CASE("The host's check: the boss seen moving within 15 s stays a boss, else its arena falls back", "[online][online_bosses]") {
    ob::SightCheck c;
    CHECK(c.verdict() == ob::Verdict::Off);
    c.Start(10.0, 7);
    CHECK(c.Observe(11.0, ob::Seen::Moving, 8) == ob::Verdict::Waiting);  // another unit's report
    CHECK(c.Observe(12.0, ob::Seen::Standing, 7) == ob::Verdict::Waiting);
    CHECK(c.Observe(24.9, ob::Seen::Standing, 7) == ob::Verdict::Waiting);
    CHECK(c.Observe(25.0, ob::Seen::Standing, 7) == ob::Verdict::FallBack);
    CHECK(c.last() == ob::Seen::Standing);
    CHECK(c.Observe(26.0, ob::Seen::Moving, 7) == ob::Verdict::FallBack);  // its verdict stays
    ob::SightCheck seen;
    seen.Start(0.0, 7);
    CHECK(seen.Observe(4.0, ob::Seen::Moving, 7) == ob::Verdict::Seen);
    CHECK(seen.Observe(100.0, ob::Seen::None, 0) == ob::Verdict::Seen);
    ob::SightCheck none;
    none.Start(0.0, 0);  // no network id: nothing the guest could report
    CHECK(none.verdict() == ob::Verdict::FallBack);
    ob::SightCheck silent;
    silent.Start(0.0, 5);
    CHECK(silent.Observe(15.0, ob::Seen::None, 0) == ob::Verdict::FallBack);
    CHECK(silent.last() == ob::Seen::None);
}

// 2026-12-21, the user (host, the Deck beside them): "Uroboros Aheri after dealing a bit of damage it despawns and a champion
// stand-in appears". She hangs in one place in one action (cEm42ActWait), so the guest never reported her moving.
TEST_CASE("A boss that fights from where it stands is seen by being there; every other one still has to move", "[online][online_bosses]") {
    for (const auto& boss : ob::kBosses) {
        INFO(boss.unit_class);
        CHECK(ob::StandsStill(boss.unit_class) == (std::string_view(boss.unit_class) == "uEm42"));
    }
    CHECK_FALSE(ob::StandsStill("uEm10"));
    CHECK_FALSE(ob::StandsStill(""));
    // Her fight as the guest's PC saw it: the same spot and action for as long as it lasts.
    ob::GuestWatch guest;
    ob::SightCheck aheri;
    aheri.Start(10.0, 7, ob::StandsStill("uEm42"));
    CHECK(aheri.Observe(10.5, guest.Observe(0, {0, 0, 0}, ""), 0) == ob::Verdict::Waiting);  // not made there yet
    CHECK(aheri.Observe(11.0, ob::Seen::Standing, 8) == ob::Verdict::Waiting);               // another unit's report
    CHECK(aheri.Observe(11.5, guest.Observe(7, {0, 600, 0}, "cEm42ActWait"), 7) == ob::Verdict::Seen);
    CHECK(aheri.Observe(60.0, ob::Seen::Standing, 7) == ob::Verdict::Seen);
    // Never seen there: her arena still falls back.
    ob::SightCheck missing;
    missing.Start(10.0, 7, true);
    CHECK(missing.Observe(25.0, ob::Seen::None, 0) == ob::Verdict::FallBack);
    // The test guide's proof asks the same.
    CHECK(ob::SeenEnough(ob::Seen::Standing, true));
    CHECK_FALSE(ob::SeenEnough(ob::Seen::Standing, false));
    CHECK(ob::SeenEnough(ob::Seen::Moving, false));
    CHECK_FALSE(ob::SeenEnough(ob::Seen::None, true));
}

TEST_CASE("The guest's specials message carries what it sees of the boss in its reserved bytes", "[online][online_bosses]") {
    const rmre5::online_inventory::Binding guest{1, 0, 0x2222, 0x1111, 77};
    const rmre5::online_inventory::Binding host{0, 1, 0x1111, 0x2222, 77};
    sp::Message m;
    m.epoch = 77;
    m.revision = 3;
    m.bossSeen = 2;
    m.bossId = 0x1234;
    sp::Packet p{};
    REQUIRE(sp::Encode(guest, m, p));
    CHECK(p[42] == 2);
    sp::Message out;
    REQUIRE(sp::Decode(host, p, out));
    CHECK(out == m);
    // None: the bytes stay zero (as an older guest's).
    auto none = m;
    none.bossSeen = 0;
    none.bossId = 0;
    REQUIRE(sp::Encode(guest, none, p));
    for (std::size_t i = 42; i < 45; ++i) CHECK(p[i] == 0);
    // A state past moving, one without its unit or a unit without one: refused; so is a stray byte after them.
    for (const auto& [seen, id] : {std::pair<std::uint8_t, std::uint16_t>{3, 1}, {1, 0}, {0, 5}}) {
        auto bad = m;
        bad.bossSeen = seen;
        bad.bossId = id;
        CHECK_FALSE(sp::Encode(guest, bad, p));
    }
    REQUIRE(sp::Encode(guest, m, p));
    auto stray = p;
    stray[45] = 1;
    CHECK_FALSE(sp::Decode(host, stray, out));
}

TEST_CASE("An online run banks the bosses its players beat as solo's wins keep them", "[online][online_bosses][persistence]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& economy = loaded.content->economy().credits;
    const auto credits = std::llround((economy.per_kill * 10.0 + economy.per_arena_clear * economy.rating_mult[3]) *
                                      loaded.content->routes().front().credit_mult);
    test::TempDir dir("online-bosses");
    ProfileStore store(dir.path() / "profile.json");
    constexpr std::uint64_t epoch = 4242;
    {
        test::Harness h(loaded.content, {}, Capabilities::All(), &store);
        OnlineArenaEarnings forged{10, 10, credits, Rating::C, false};
        forged.boss = 0;  // no boss arena
        CHECK_FALSE(h.rc.RecordOnlineEarnings(epoch, "chris", 1, forged).ok());
        forged.boss = 103;
        forged.rating.reset();  // a boss is beaten in a cleared arena only
        CHECK_FALSE(h.rc.RecordOnlineEarnings(epoch, "chris", 1, forged).ok());
        for (int arena = 1; arena <= 4; ++arena) {
            OnlineArenaEarnings a{10, 10, credits, Rating::C, false};
            if (arena == 4) a.boss = 103;
            REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", arena, a).ok());
        }
    }
    // Saved with its boss and read back.
    const auto reloaded = store.Load();
    REQUIRE(reloaded.profile.online_run);
    REQUIRE(reloaded.profile.online_run->arenas.size() == 4);
    CHECK(reloaded.profile.online_run->arenas.back().boss == 103);
    CHECK(reloaded.profile.online_run->arenas.front().boss == -1);
    test::Harness h(loaded.content, reloaded.profile, Capabilities::All(), &store);
    const auto receipt = h.rc.BankOnlineEarnings(epoch, true);
    REQUIRE(receipt.ok());
    const auto& beaten = h.rc.profile().stats.bosses_beaten;
    CHECK(beaten.count("boss:uEm40") == 1);
    CHECK(beaten.count("short:easy") == 1);
    CHECK(beaten.count("short:hard") == 0);
    CHECK(store.Load().profile.stats.bosses_beaten.count("short:easy") == 1);
}

// ---- The rest of the bosses (2026-12-10, the order's NEXT: "Uroboros Aheri and Jill at arena 8 (beside Mkono), Uroboros
// Wesker at arena 12, then Wesker himself") -------------------------------------------------------------------------------
// Jill came online; Aheri and both Weskers followed (2026-12-20, the Online: Next Moves workshop's o-bosses). The ladder
// online is solo's.

TEST_CASE("An online long run fights Mkono at 8 until it is beaten, then Mkono, Aheri or Jill", "[online][online_bosses]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    Profile open;  // the Long opened by a Short's hard boss
    for (const char* key : {"short:easy", "short:hard"}) open.stats.bosses_beaten.insert(key);
    auto first = OnlineRun(loaded.content, "long", open);
    REQUIRE(first->controller()->state().run_map.layers.size() == 8);  // no finale after a Long
    // Drawn as solo's since the Nightmares came online (2026-12-23): the Short beaten, a boss of it and a Nightmare at 4; the
    // Long not yet, one of its bosses as it is at 8.
    CheckOffer(*first, 4, {103, 304, 108}, 2);
    CheckOffer(*first, 8, {308, 511, 309}, 1);
    Profile mkono = open;
    mkono.stats.bosses_beaten.insert("long:easy");
    auto second = OnlineRun(loaded.content, "long", mkono);
    CheckOffer(*second, 8, {308, 511, 309}, 2);  // and its Nightmare once a boss of the Long was beaten
    for (const std::size_t arena : {std::size_t{4}, std::size_t{8}}) {
        for (const auto& node : second->controller()->state().run_map.layers[arena - 1]) CHECK_FALSE(node.champion);
    }
    // Solo's ladder (every boss stage) is the online one now.
    std::vector<int> every;
    for (const auto& b : ob::kBosses) every.push_back(b.stage);
    auto solo = OnlineRun(loaded.content, "long", mkono, every);
    CHECK(StagesAt(*solo, 8) == StagesAt(*second, 8));
}

TEST_CASE("An online long run fights the real Jill at arena 8, her bar on both machines; the Long's hard win opens the Marathon",
          "[online][online_bosses]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    Profile profile;
    for (const char* key : {"short:easy", "short:hard", "long:easy"}) profile.stats.bosses_beaten.insert(key);
    auto host = OnlineRun(loaded.content, "long", profile);
    double now = 2.0;
    for (int arena = 1; arena < 7; ++arena) PlayArena(*host, now);
    PlayArena(*host, now, 309);  // arena 7's vote: Jill's route
    REQUIRE(host->controller()->state().arena_index == 8);
    REQUIRE(host->Boss() != nullptr);
    CHECK(host->Boss()->unit_class == "uEm84");
    // The tuning the host runs on her as solo's (DriveBossTuning) and the rescue both PCs refuse (no_rescue).
    CHECK_FALSE(host->Boss()->tuning.empty());
    CHECK(host->Boss()->Tuning("no_rescue", 0.0) > 0.0);
    CHECK(host->Champion() == nullptr);
    CHECK(host->remaining() == 1);
    const SpawnRequest jill = BossRequest(*host, now);
    CHECK(jill.boss);
    CHECK(jill.unit_class == "uEm84");
    CHECK(jill.hp >= 19500);  // her own 15000 times the Long's 1.3 (and co-op's)
    CHECK(jill.hp <= 32767);  // the game's 16-bit health
    REQUIRE(host->Spawned(jill.ticket));
    host->ObserveBoss(jill.hp, jill.hp);
    const auto hud = host->CombatHud(now);
    REQUIRE(hud->champion);
    CHECK(hud->champion->kind == np::kRealBossKind);
    CHECK(hud->champion->phase == 1);
    CHECK(hud->champion->phases == 1);  // no phases: her death ends the arena
    KillEvent kill;
    kill.now = now + 1.0;
    kill.by_player = true;
    kill.enemy_class = "uEm84";
    REQUIRE(host->Killed(jill.ticket, 1, kill).counted);
    CHECK(host->remaining() == 0);
    REQUIRE(host->FinishArena(now + 2.0).ok());
    CHECK_FALSE(host->BossFellBack());
    const auto& beaten = host->controller()->profile().stats.bosses_beaten;
    CHECK(beaten.count("boss:uEm84") == 1);
    // With the Nightmares on (online too since 2026-12-23) a boss as it is is its length's easy win, as solo's; the Long's hard
    // win is its Nightmare's ("An online long run's Nightmare at arena 8", below).
    CHECK(beaten.count("long:easy") == 1);
    CHECK(beaten.count("long:hard") == 0);
    // The Marathon online, once open (unlocked_by long:hard): Mkono, Aheri or Jill at 8, Uroboros Wesker at 12 and Wesker's
    // finale after him (2026-12-20).
    Profile opened = host->controller()->profile();
    opened.stats.bosses_beaten.insert("long:hard");
    auto marathon = OnlineRun(loaded.content, "marathon", opened);
    REQUIRE(marathon->controller()->state().run_map.layers.size() == 13);
    CheckOffer(*marathon, 8, {308, 511, 309}, 2);
    CHECK(StagesAt(*marathon, 12) == std::set<int>{508});
    CHECK(StagesAt(*marathon, 13) == std::set<int>{506});
    for (const auto& node : marathon->controller()->state().run_map.layers[11]) CHECK_FALSE(node.champion);
}

// NIGHTMARE online (desk nightmare-online, 2026-12-23): the run's own Nightmare at a boss arena, voted to and fought on the
// host's session: Jill with her clone, the second boss a boss itself; both have to fall, then the Long's hard win.
TEST_CASE("An online long run's Nightmare at arena 8: Jill and her clone both fall, the Long's hard win and the Marathon open",
          "[online][online_bosses][nightmare]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& cfg = loaded.content->economy().nightmare;
    Profile profile;
    for (const char* key : {"short:easy", "short:hard", "long:easy"}) profile.stats.bosses_beaten.insert(key);
    // A run whose arena 8 offers Jill as its Nightmare, reached through fought arenas alone (no "?" stop on the way).
    using Layers = std::vector<std::vector<RunMapNode>>;
    const std::function<bool(const Layers&, std::size_t, int)> leads = [&](const Layers& layers, std::size_t layer, int node) {
        const RunMapNode& n = layers[layer][static_cast<std::size_t>(node)];
        if (n.stop || n.map_key < 0) return false;
        if (layer == 7) return node == 1;
        return std::any_of(n.next.begin(), n.next.end(), [&](int next) { return leads(layers, layer + 1, next); });
    };
    std::uint64_t seed = 0;
    for (std::uint64_t s = 1; s < 300 && !seed; ++s) {
        auto probe = OnlineRun(loaded.content, "long", profile, ob::SupportedStages(), s);
        const Layers& layers = probe->controller()->state().run_map.layers;
        const auto& nodes = layers[7];
        if (nodes.size() == 2 && nodes[1].map_key == 309 && !nodes[1].nightmare.empty() && leads(layers, 0, 0)) seed = s;
    }
    REQUIRE(seed);
    INFO("seed " << seed);
    auto host = OnlineRun(loaded.content, "long", profile, ob::SupportedStages(), seed);
    double now = 2.0;
    const Layers& layers = host->controller()->state().run_map.layers;
    for (std::size_t next = 1; next < 8; ++next) {
        std::set<int> toward;
        for (std::size_t i = 0; i < layers[next].size(); ++i)
            if (leads(layers, next, static_cast<int>(i))) toward.insert(static_cast<int>(i));
        REQUIRE_FALSE(toward.empty());
        PlayArenaToward(*host, now, toward);
    }
    REQUIRE(host->controller()->state().arena_index == 8);
    REQUIRE(host->Boss() != nullptr);
    CHECK(host->Boss()->unit_class == "uEm84");
    const auto* nightmare = host->Nightmare();
    REQUIRE(nightmare != nullptr);
    REQUIRE(nightmare->own != nullptr);  // her own difficulty: the clone
    CHECK(nightmare->own->second_class == "uEm83");
    CHECK(host->remaining() == 2);  // both have to fall
    // Jill first, then her clone: a boss itself (its health its share of hers), named, an add of the boss's.
    std::optional<SpawnRequest> jill, clone;
    for (const double until = now + 120.0; now < until && !(jill && clone); now += 1.0) {
        for (const auto& r : host->Tick(now, kPlayers)) {
            REQUIRE(host->Spawned(r.ticket));
            if (r.boss) jill = r;
            if (r.second_boss) clone = r;
        }
    }
    REQUIRE(jill);
    REQUIRE(clone);
    CHECK(jill->unit_class == "uEm84");
    CHECK(clone->unit_class == "uEm83");
    CHECK(clone->add);
    CHECK(clone->break_in_name == "Jill's Clone");
    CHECK(std::abs(clone->hp - jill->hp * cfg.OwnOf("uEm84")->second_hp) <= jill->hp * 0.05 + 1);
    host->ObserveBoss(jill->hp, jill->hp);
    CHECK(host->NightmareSecond() == Director::SecondBoss::Standing);
    // Her clone falls first: she is left, the arena goes on.
    KillEvent kill;
    kill.now = now + 1.0;
    kill.by_player = true;
    kill.enemy_class = "uEm83";
    REQUIRE(host->Killed(clone->ticket, 0, kill).counted);
    CHECK(host->remaining() == 1);
    CHECK(host->NightmareSecond() == Director::SecondBoss::Fallen);
    kill.now = now + 2.0;
    kill.enemy_class = "uEm84";
    REQUIRE(host->Killed(jill->ticket, 1, kill).counted);
    CHECK(host->remaining() == 0);
    REQUIRE(host->FinishArena(now + 3.0).ok());
    const auto& beaten = host->controller()->profile().stats.bosses_beaten;
    CHECK(beaten.count("boss:uEm84") == 1);
    CHECK(beaten.count("long:hard") == 1);  // the Nightmare is the length's hard win: the Marathon opens
    CHECK(beaten.count(rm::nightmare::BeatenKey("uEm84")) == 1);
    auto marathon = OnlineRun(loaded.content, "marathon", host->controller()->profile());
    REQUIRE(marathon->controller()->state().run_map.layers.size() == 13);
    CheckOffer(*marathon, 12, {508}, 1);  // his Nightmare once the Marathon's boss was beaten
    CHECK(StagesAt(*marathon, 13) == std::set<int>{506});
}

TEST_CASE("Jill's arena falls back to its champion fight as any boss's", "[online][online_bosses]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    Profile profile;
    for (const char* key : {"short:easy", "short:hard", "long:easy"}) profile.stats.bosses_beaten.insert(key);
    auto host = OnlineRun(loaded.content, "long", profile);
    double now = 2.0;
    for (int arena = 1; arena < 7; ++arena) PlayArena(*host, now);
    PlayArena(*host, now, 309);
    const SpawnRequest jill = BossRequest(*host, now);
    REQUIRE(host->Spawned(jill.ticket));
    std::string why;
    const auto tickets = host->FallBackToChampion(ob::kFallbackChampion, ob::kFallbackAdd, now, &why);
    REQUIRE(tickets);
    CHECK(*tickets == std::vector<std::uint64_t>{jill.ticket});
    CHECK(host->Boss() == nullptr);
    REQUIRE(host->Champion() != nullptr);
    CHECK(host->Champion()->unit_class == "uEm13");
    const SpawnRequest big = BossRequest(*host, now);
    CHECK(big.unit_class == "uEm13");
    REQUIRE(host->Spawned(big.ticket));
    KillEvent kill;
    kill.now = now + 1.0;
    kill.by_player = true;
    kill.enemy_class = "uEm13";
    REQUIRE(host->Killed(big.ticket, 0, kill).counted);
    REQUIRE(host->FinishArena(now + 2.0).ok());
    CHECK(host->controller()->profile().stats.bosses_beaten.count("long:hard") == 0);  // no boss beaten
}

TEST_CASE("An online endless run turns through the online bosses: Short's at 4, then the Long's at 8", "[online][online_bosses]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    Profile profile;  // Endless opened by Mkono (unlocked_by long:easy); the Marathon not yet
    for (const char* key : {"short:easy", "short:hard", "long:easy"}) profile.stats.bosses_beaten.insert(key);
    auto host = OnlineRun(loaded.content, "endless", profile);
    CheckOffer(*host, 4, {103, 304, 108}, 2);  // drawn as solo's, a Nightmare beside (2026-12-23)
    double now = 2.0;
    for (int arena = 1; arena <= 4; ++arena) PlayArena(*host, now);
    REQUIRE(host->controller()->state().run_map.layers.size() >= 8);  // grown past its first boss
    CheckOffer(*host, 8, {308, 511, 309}, 2);  // the Long's turn, Aheri too (2026-12-20)
}

TEST_CASE("The dead boss: its fall if it fights on at zero, again when it attacks, its story flags while the match lasts",
          "[online][online_bosses]") {
    const rmre5::ScriptedFall* popo = rmre5::FindScriptedFall("uEm44");
    const rmre5::ScriptedFall* jill = rmre5::FindScriptedFall("uEm84");
    REQUIRE(popo != nullptr);
    REQUIRE(jill != nullptr);
    CHECK(std::string(jill->action) == "cEm84ActDieNormal");
    ob::DeadBoss d;
    CHECK_FALSE(d.Watching());
    CHECK_FALSE(d.FlagsDue(5.0, true));
    CHECK(d.Step(5.0, jill, "cEm84ActWalk", true) == ob::AfterDeath::Nothing);  // nothing died
    // Jill walking on at zero after a burn: her fall waits for one of her own (0.3 s), then is started, again if refused.
    d.Died(0x1000, 3, 10.0);
    CHECK(d.Watching());
    CHECK(d.unit() == 0x1000);
    CHECK(d.generation() == 3);
    CHECK(d.Step(10.1, jill, "cEm84ActWalk", true) == ob::AfterDeath::Nothing);
    CHECK(d.Step(10.4, jill, "cEm84ActWalk", true) == ob::AfterDeath::Fall);
    CHECK(d.Step(10.5, jill, "cEm84ActWalk", true) == ob::AfterDeath::Fall);
    d.Started(ob::AfterDeath::Fall);
    CHECK(d.fell());
    CHECK(d.Step(10.6, jill, "cEm84ActDieNormal", true) == ob::AfterDeath::Nothing);
    // Its story flags: from 0.3 s after its death, while the match lasts, whatever its fall does.
    CHECK_FALSE(d.FlagsDue(10.2, true));
    CHECK(d.FlagsDue(10.3, true));
    CHECK_FALSE(d.FlagsDue(30.0, false));
    // Gone from the game's list: never acted on again, its flags still seen to.
    CHECK(d.Step(12.0, jill, "cEm84ActDieNormal", false) == ob::AfterDeath::Nothing);
    CHECK_FALSE(d.Watching());
    CHECK(d.Step(12.1, jill, "cEm84ActWalk", true) == ob::AfterDeath::Nothing);
    CHECK(d.FlagsDue(12.1, true));

    // Popokarimu falling by itself from the killing hit: left; then an attack (solo's refall, an action named Atk) puts it
    // back in its fall, at most kMaxRefalls times.
    d.Died(0x2000, 4, 20.0);
    CHECK_FALSE(d.fell());
    CHECK(d.Step(20.1, popo, "cEm44ActDie", true) == ob::AfterDeath::FellByItself);
    CHECK(d.Step(20.2, popo, "cEm44ActDie", true) == ob::AfterDeath::Nothing);
    for (int i = 0; i < rmre5::kMaxRefalls; ++i) {
        REQUIRE(d.Step(21.0 + i, popo, "cEm44ActAtkDie", true) == ob::AfterDeath::Refall);
        d.Started(ob::AfterDeath::Refall);
    }
    CHECK(d.refalls() == rmre5::kMaxRefalls);
    CHECK(d.Step(50.0, popo, "cEm44ActAtkDie", true) == ob::AfterDeath::Nothing);
    CHECK_FALSE(d.Watching());

    // The Uroboros dies by itself (no scripted fall): one look, then only its flags (its cEm40ActDead sets them).
    d.Died(0x3000, 5, 30.0);
    CHECK(d.Step(30.0, nullptr, "", true) == ob::AfterDeath::Nothing);
    CHECK_FALSE(d.Watching());
    CHECK(d.FlagsDue(30.3, true));
    // A fall never begun within its 3 s: no more asks, and it is no falling boss any more (the arena's end holds it still).
    d.Died(0x4000, 6, 40.0);
    CHECK(d.Falling());
    CHECK(d.Step(43.5, jill, "cEm84ActWalk", true) == ob::AfterDeath::GaveUp);
    CHECK_FALSE(d.Watching());
    CHECK_FALSE(d.Falling());
    CHECK(d.Step(43.6, jill, "cEm84ActWalk", true) == ob::AfterDeath::Nothing);
}

TEST_CASE("The Uroboros at zero from no hit online: its own death 0.3 s on, not a fight under the stage's end",
          "[online][online_bosses]") {
    // Discord "Cheating Uroboros" (1585799777956790304, MrPatriot, 0.4.0a, the host's log 2026-12-25): a Plague poison's tick
    // took the Uroboros to 0 of 24000 at 00:19:17 ("online combat: checking ticket=1 ... last_hp=0", "kill ... (a special)");
    // the host counted it beaten and opened the stage's end, and it fought on in cEm40ActSSUDamage, then held the guest's
    // Sheva in its near grab until her health was gone (00:19:40). A killing hit starts its death; damage that was no hit
    // does not, and online nothing gave it one (solo's zero-health net does, 1 s on). Now its own death is its fall online.
    const rmre5::ScriptedFall* uro = ob::OnlineFall("uEm40");
    const rmre5::ScriptedFall* u8 = ob::OnlineFall("uEm43");
    REQUIRE(uro != nullptr);
    REQUIRE(u8 != nullptr);
    CHECK(std::string(uro->action) == "cEm40ActDead");
    CHECK(std::string(u8->action) == "cEm43ActDie");
    CHECK(uro->after == Catch::Approx(0.3));
    // Solo keeps its own net (DriveZeroHealth gives them their death once the boss's unit is let go): its tables unchanged.
    CHECK(rmre5::FindScriptedFall("uEm40") == nullptr);
    CHECK(rmre5::FindScriptedFall("uEm43") == nullptr);
    // Uroboros Mkono keeps the Uroboros' death as before.
    REQUIRE(ob::OnlineFall("uEm41") != nullptr);
    CHECK(std::string(ob::OnlineFall("uEm41")->action) == "cEm40ActDead");

    // The report's fight: beaten at 17.653 in cEm40ActSSUDamage; its own death may still come for 0.3 s, then it is started.
    ob::DeadBoss d;
    d.Died(0xBBEBE00, 7, 17.653);
    CHECK(d.Step(17.70, uro, "cEm40ActSSUDamage", true) == ob::AfterDeath::Nothing);
    CHECK(d.Falling());  // the arena's end leaves it to its fall meanwhile
    CHECK(d.Step(17.96, uro, "cEm40ActSSUDamage", true) == ob::AfterDeath::Fall);
    CHECK(d.Step(17.97, uro, "cEm40ActSunnySideUpLoop", true) == ob::AfterDeath::Fall);  // refused: asked again
    d.Started(ob::AfterDeath::Fall);
    CHECK(d.fell());
    CHECK(d.Falling());
    CHECK(d.Step(18.0, uro, "cEm40ActDead", true) == ob::AfterDeath::Nothing);
    CHECK(d.Step(19.0, uro, "cEm40ActDead", true) == ob::AfterDeath::Nothing);
    // Its story flags (cEm40ActDead sets them) cleared from 0.3 s on while the match lasts.
    CHECK(d.FlagsDue(17.96, true));

    // A killing hit's own death, at once: nothing started over it.
    d.Died(0xBBEBE00, 8, 30.0);
    CHECK(d.Step(30.0, uro, "cEm40ActDead", true) == ob::AfterDeath::FellByItself);
    CHECK(d.Step(30.5, uro, "cEm40ActDead", true) == ob::AfterDeath::Nothing);

    // U-8 at zero in its down's end (as solo's net found it, 2026-12-15): its own death.
    d.Died(0x5000, 9, 50.0);
    CHECK(d.Step(50.4, u8, "cEm43ActDownEnd", true) == ob::AfterDeath::Fall);

    // Its death refused for 3 s: given up, then held still with the other leftovers under the stage's end, never left to
    // fight on as a "falling" boss.
    namespace over = rmre5::online_arena_over;
    d.Died(0xBBEBE00, 10, 60.0);
    for (double t = 60.35; t <= 63.0; t += 0.5) REQUIRE(d.Step(t, uro, "cEm40ActRun", true) == ob::AfterDeath::Fall);
    CHECK(d.Step(63.1, uro, "cEm40ActRun", true) == ob::AfterDeath::GaveUp);
    over::Unit u;
    u.hp = 0;
    u.boss = true;
    u.bossFalling = d.Falling();
    u.canReact = true;
    u.ownedHere = true;
    CHECK(over::Next(u, true, {}, 63.2) == over::Step::Hold);
    u.bossFalling = true;  // as it was before: left alone, and it fought on
    CHECK(over::Next(u, true, {}, 63.2) == over::Step::Leave);
}

TEST_CASE("A beaten boss in its grab online: let go first, its own death waits for the player, held while it fights on",
          "[online][online_bosses]") {
    // The second read (2026-12-25): the escape from the near grab was started where StartAction refuses a unit at zero health
    // (now asked at zero), an own death forced over a player in the boss's event could leave their part waiting, and a fallen
    // Uroboros taken back into its grab was left alone under the arena's end.
    const rmre5::ScriptedFall* uro = ob::OnlineFall("uEm40");
    const rmre5::ScriptedFall* u8 = ob::OnlineFall("uEm43");
    const rmre5::ScriptedFall* wesker = ob::OnlineFall("uEm82");
    REQUIRE(uro != nullptr);
    REQUIRE(u8 != nullptr);
    REQUIRE(wesker != nullptr);
    CHECK(ob::OwnDeathFall(uro));
    CHECK(ob::OwnDeathFall(u8));
    CHECK_FALSE(ob::OwnDeathFall(wesker));
    CHECK_FALSE(ob::OwnDeathFall(&ob::kAheriCorpse));
    CHECK_FALSE(ob::OwnDeathFall(ob::OnlineFall("uEm41")));  // Uroboros Mkono's is solo's scripted fall
    CHECK_FALSE(ob::OwnDeathFall(nullptr));

    // The players' parts in a boss's events, as the logs name them.
    CHECK(ob::PlayerInEventOf("uEm40", "cEm40ActNearCatch_PL"));
    CHECK(ob::PlayerInEventOf("uEm40", "cEm40ActNearCatchEscape_PL"));
    CHECK(ob::PlayerInEventOf("uEm43", "cEm43ActShakeAttack_Pl"));
    CHECK(ob::PlayerInEventOf("uEm43", "cEm43GrenadDamageStart_Pl"));
    CHECK_FALSE(ob::PlayerInEventOf("uEm40", "cEm43ActShakeAttack_Pl"));  // another boss's
    CHECK_FALSE(ob::PlayerInEventOf("uEm4", "cEm40ActNearCatch_PL"));     // a class that is only the start of another's
    CHECK_FALSE(ob::PlayerInEventOf("uEm40", "cPlAction_pl_act_damage_get_up_front"));
    CHECK_FALSE(ob::PlayerInEventOf("uEm40", "cEm40ActNearCatch"));  // the boss's own action: no player's part
    CHECK_FALSE(ob::PlayerInEventOf("uEm40", ""));
    CHECK_FALSE(ob::PlayerInEventOf("", "cEm40ActNearCatch_PL"));

    // Its near grab at zero: let go first (its escape), whatever its fall.
    CHECK(ob::BeforeFallStep(uro, "cEm40ActNearCatchOk", true) == ob::BeforeFall::LetGo);
    CHECK(ob::BeforeFallStep(uro, "cEm40ActNearCatchOk", false) == ob::BeforeFall::LetGo);
    CHECK(ob::BeforeFallStep(wesker, "cEm82AtkDrillWait", true) == ob::BeforeFall::LetGo);
    // Then, while the player is in the escape from it, its own death waits; out of it, it is started.
    CHECK(ob::BeforeFallStep(uro, "cEm40ActNearEscape", true) == ob::BeforeFall::Wait);
    CHECK(ob::BeforeFallStep(uro, "cEm40ActNearEscape", false) == ob::BeforeFall::Start);
    CHECK(ob::BeforeFallStep(u8, "cEm43ActShakeAttack", true) == ob::BeforeFall::Wait);
    CHECK(ob::BeforeFallStep(u8, "cEm43ActDownEnd", false) == ob::BeforeFall::Start);
    // The falls forced online before (Wesker's, Aheri's corpse) are forced as before.
    CHECK(ob::BeforeFallStep(wesker, "cEm82AtkTornado", true) == ob::BeforeFall::Start);
    CHECK(ob::BeforeFallStep(&ob::kAheriCorpse, "cEm42ActWalk", true) == ob::BeforeFall::Start);

    // DeadBoss asks again (Fall, not started) while it is let go and while it waits.
    ob::DeadBoss d;
    d.Died(0xBBEBE00, 11, 70.0);
    CHECK(d.Step(70.35, uro, "cEm40ActNearCatchOk", true) == ob::AfterDeath::Fall);  // let go here
    CHECK(d.Step(70.40, uro, "cEm40ActNearEscape", true) == ob::AfterDeath::Fall);   // the player still in it: waits
    CHECK(d.Step(71.40, uro, "cEm40ActNearEscape", true) == ob::AfterDeath::Fall);   // out of it: started
    d.Started(ob::AfterDeath::Fall);
    CHECK(d.Step(71.45, uro, "cEm40ActDead", true) == ob::AfterDeath::Nothing);
    // Fallen, the game takes it back into its grab or its slam: its fall again (none of the Uroboros' attacks is named Atk).
    CHECK(d.Step(72.0, uro, "cEm40ActNearCatch", true) == ob::AfterDeath::Refall);
    d.Started(ob::AfterDeath::Refall);
    CHECK(d.refalls() == 1);
    CHECK(d.Step(72.1, uro, "cEm40ActRun", true) == ob::AfterDeath::Nothing);  // a walk is no fight: left to it
    CHECK(d.Step(72.2, uro, "cEm40ActDead", true) == ob::AfterDeath::Nothing);
    // Wesker's refalls stay solo's (an attack named Atk): a hold of his alone is none.
    ob::DeadBoss w;
    w.Died(0x6000, 12, 80.0);
    CHECK(w.Step(80.0, wesker, wesker->action, true) == ob::AfterDeath::FellByItself);
    CHECK(w.Step(80.5, wesker, "cEm82DmgCatch", true) == ob::AfterDeath::Nothing);
    CHECK(w.Step(80.6, wesker, "cEm82AtkTornado", true) == ob::AfterDeath::Refall);

    // The arena's end: a falling boss that grabs or attacks is held as a standing boss is, on both PCs; let go once it is
    // out of it (its escape, its fall).
    namespace over = rmre5::online_arena_over;
    CHECK(over::FightsOn("cEm40ActNearCatchOk"));
    CHECK(over::FightsOn("cEm40ActNearCatch"));
    CHECK(over::FightsOn("cEm82AtkTornado"));
    CHECK_FALSE(over::FightsOn("cEm40ActNearEscape"));
    CHECK_FALSE(over::FightsOn("cEm40ActDead"));
    CHECK_FALSE(over::FightsOn("cEm43ActDownEnd"));
    over::Unit u;
    u.hp = 0;
    u.boss = u.bossFalling = true;
    u.grabbing = u.fightsOn = true;  // cEm40ActNearCatchOk
    CHECK(over::Next(u, true, {}, 72.0) == over::Step::Hold);
    CHECK(over::Next(u, false, {}, 72.0) == over::Step::Hold);  // the guest's copy too
    u.grabbing = u.fightsOn = false;  // its escape: its motion back
    CHECK(over::Next(u, true, {}, 72.1) == over::Step::Leave);
    CHECK(over::LetGo(over::Next(u, false, {}, 72.1), true));
    u.dying = u.fightsOn = true;  // a death named for an attack (cEm82AtkDrillDie): dying, left alone
    CHECK(over::Next(u, true, {}, 72.2) == over::Step::Leave);
}

TEST_CASE("The soldier's gift online: each player's spray and grenades at the boss arena's start, its notice on both PCs",
          "[online][online_bosses][online-stops]") {
    // Card E (2026-12-22, "Online: the rest of the run": "the soldier's gift never comes back" online): the soldier helped at a
    // stop, his gift at the next boss arena's start as solo's, each player's own, handed out by the host once.
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& content = *loaded.content;
    REQUIRE(content.stops().gifts.size() == 1);
    const StopGift& gift = content.stops().gifts.front();
    CHECK(rm::OnlineStops(content, content.stops()).gifts.size() == 1);  // online keeps it now
    auto host = OnlineRun(loaded.content, "short", {}, {103});  // the Short's offer drawn from Uroboros alone (BossOfferAt)
    double now = 2.0;
    for (int arena = 1; arena < 3; ++arena) PlayArena(*host, now);
    KillAll(*host, now);
    REQUIRE(host->FinishArena(now).ok());
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::ResultsReady);
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::ChooseReward);
    for (int seat = 0; seat < 2; ++seat) {
        if (const auto grants = host->PendingGrantsForSeat(seat)) REQUIRE(host->AcknowledgeGrants(seat, grants->revision));
    }
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::LeaveShop);
    REQUIRE(host->controller()->RouteChoices().size() == 1);
    REQUIRE(host->controller()->RouteChoices()[0].map_key == 103);
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::VoteRoute, 0);
    REQUIRE(host->ResolvedRouteVote());
    const auto saved = host->SaveResume();
    REQUIRE(saved);
    // The soldier helped: his flag in the run, as the stop's choice remembers it (a saved run going on at its boss arena).
    auto j = nlohmann::json::parse(*saved);
    auto run = nlohmann::json::parse(j["run"].get<std::string>());
    run["stop_flags"] = std::vector<std::string>{gift.flag};
    j["run"] = run.dump();
    const auto expectGift = [&](HostSession& s) {
        for (int seat = 0; seat < 2; ++seat) {
            INFO(seat);
            const auto given = s.TakeArenaGifts(seat);
            REQUIRE(given.size() == gift.items.size());
            for (std::size_t i = 0; i < given.size(); ++i) {
                CHECK(given[i].game_item == gift.items[i].first);
                CHECK(given[i].count == gift.items[i].second);
                CHECK(given[i].source == "stop_gift");
            }
            CHECK(s.TakeArenaGifts(seat).empty());  // once
        }
        CHECK(s.GiftArena());
        const auto hud = s.CombatHud(now);
        REQUIRE(hud);
        REQUIRE(hud->stop);
        CHECK(hud->stop->gift);
    };
    {
        HostSession again(loaded.content, Profile{}, Capabilities::All());
        REQUIRE(again.SetArenaPool(rmre5::online_maps::ArenaPool(content)).ok());
        REQUIRE(again.AllowOnlyClasses(MoreEnemies(content)).ok());
        REQUIRE(again.SetChampions(true).ok());
        REQUIRE(again.SetBosses(ob::SupportedStages()).ok());
        REQUIRE(again.Resume(j.dump(), now + 5.0).ok());
        REQUIRE(again.controller()->state().arena_index == 4);
        expectGift(again);
        // Given once: its flag is gone with it, so a save of the run after has none.
        CHECK(again.controller()->state().stop_flags.count(gift.flag) == 0);
    }
    // Without the soldier: nothing at the boss arena, and no gift on the wire.
    now += 10.0;
    REQUIRE(host->BeginNextArena(103, now).ok());
    for (int seat = 0; seat < 2; ++seat) CHECK(host->TakeArenaGifts(seat).empty());
    CHECK_FALSE(host->GiftArena());
    const auto plain = host->CombatHud(now);
    REQUIRE(plain);
    CHECK_FALSE((plain->stop && plain->stop->gift));
    // The gift's bit crosses the heartbeat's stop block; a bit past it is refused.
    namespace aw = np::arena_wire;
    aw::Message m;
    m.slot = 0;
    m.senderIsHost = true;
    m.resourcesReady = true;
    m.senderChallenge = 21;
    m.recipientChallenge = 42;
    m.snapshot.phase = np::ArenaPhase::Active;
    m.snapshot.sequence = 1;
    m.snapshot.epoch = 99;
    m.snapshot.target = 30;
    m.snapshot.remaining = 30;
    m.snapshot.hud = np::ArenaHud{};
    np::ArenaStop st;
    st.gift = true;
    m.snapshot.hud->stop = st;
    aw::Packet packet{};
    REQUIRE(aw::Encode(m, packet));
    aw::Message copy;
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.hud);
    REQUIRE(copy.snapshot.hud->stop);
    CHECK(copy.snapshot.hud->stop->gift);
    CHECK_FALSE(copy.snapshot.hud->stop->hunterIn);
    CHECK_FALSE(copy.snapshot.hud->stop->contractLost);
    CHECK(packet[aw::kStopAt + 3] == 4);  // the flags byte: 1 a lost contract, 2 the hunter in, 4 the gift (8, 16 the bet's)
    aw::Packet past = packet;
    past[aw::kStopAt + 3] |= 96;  // both of Wesker's Test's rules at once (32 and 64, 2026-12-22)
    aw::Message refused;
    CHECK_FALSE(aw::Decode(past.data(), past.size(), refused));
    // 128: a stop's supply drop came with the arena (Josh on the Radio online, 2026-12-28), beside the gift.
    aw::Packet dropped = packet;
    dropped[aw::kStopAt + 3] |= 128;
    REQUIRE(aw::Decode(dropped.data(), dropped.size(), copy));
    CHECK(copy.snapshot.hud->stop->drop);
    CHECK(copy.snapshot.hud->stop->gift);
}

TEST_CASE("CONTINUE after a drop mid-fight online: the host's session plays the arena again as one redone, its start's items "
          "not given twice", "[online][online_bosses][online_fight_keep]") {
    // Card E (2026-12-22, "CONTINUE after a drop mid-fight with health and ammo"): the parts were kept during the boss arena's
    // fight (the gift in the bags by then), so the run goes on from the host's save before it with `redo`, as solo's fight left.
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& content = *loaded.content;
    REQUIRE(content.stops().gifts.size() == 1);
    const StopGift& gift = content.stops().gifts.front();
    auto host = OnlineRun(loaded.content, "short", {}, {103});  // the Short's offer drawn from Uroboros alone (BossOfferAt)
    double now = 2.0;
    for (int arena = 1; arena < 3; ++arena) PlayArena(*host, now);
    KillAll(*host, now);
    REQUIRE(host->FinishArena(now).ok());
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::ResultsReady);
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::ChooseReward);
    for (int seat = 0; seat < 2; ++seat) {
        if (const auto grants = host->PendingGrantsForSeat(seat)) REQUIRE(host->AcknowledgeGrants(seat, grants->revision));
    }
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::LeaveShop);
    REQUIRE(host->controller()->RouteChoices().size() == 1);
    REQUIRE(host->controller()->RouteChoices()[0].map_key == 103);
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::VoteRoute, 0);
    REQUIRE(host->ResolvedRouteVote());
    const auto saved = host->SaveResume();
    REQUIRE(saved);
    auto j = nlohmann::json::parse(*saved);
    auto run = nlohmann::json::parse(j["run"].get<std::string>());
    run["stop_flags"] = std::vector<std::string>{gift.flag};
    j["run"] = run.dump();
    const std::string save = j.dump();
    const auto resumed = [&](const std::string& part, const std::string& fight) {
        auto s = std::make_unique<HostSession>(loaded.content, Profile{}, Capabilities::All());
        REQUIRE(s->SetArenaPool(rmre5::online_maps::ArenaPool(content)).ok());
        REQUIRE(s->AllowOnlyClasses(MoreEnemies(content)).ok());
        REQUIRE(s->SetChampions(true).ok());
        REQUIRE(s->SetBosses(ob::SupportedStages()).ok());
        REQUIRE(s->Resume(rmre5::fightkeep::RedoResume(save, part, fight), now + 5.0).ok());
        REQUIRE(s->controller()->state().arena_index == 4);
        return s;
    };
    // The host's fight kept in arena 4 (online_fight_keep.h): played again, no Untouched for either player, and the soldier's gift
    // is not given again (it is in the bags kept), nor its notice; his flag is gone all the same.
    const std::string own = R"({"stage":103,"arena":4,"character":"chris","hp":1000})";
    const std::string fight = rmre5::fightkeep::Marked(R"({"stage":103,"arena":4,"character":"chris","hp":420})");
    REQUIRE_FALSE(fight.empty());
    {
        const auto again = resumed(own, fight);
        CHECK(again->ResumedRedone());
        const auto& arenas = again->controller()->state().arenas;
        REQUIRE_FALSE(arenas.empty());
        CHECK(arenas.back().redone);
        CHECK_FALSE(arenas.back().SeatUntouched(0));
        CHECK_FALSE(arenas.back().SeatUntouched(1));
        for (int seat = 0; seat < 2; ++seat) CHECK(again->TakeArenaGifts(seat).empty());
        CHECK_FALSE(again->GiftArena());
        const auto hud = again->CombatHud(now + 6.0);
        REQUIRE(hud);
        CHECK_FALSE((hud->stop && hud->stop->gift));
        CHECK(again->controller()->state().stop_flags.count(gift.flag) == 0);
        CHECK(again->remaining() > 0);  // the boss arena is fought again from its start
    }
    // Its save from before the arena (no fight kept, or another arena's fight): the arena as a new one, the gift given.
    for (const std::string& other : {std::string(), rmre5::fightkeep::Marked(R"({"stage":103,"arena":5,"character":"chris"})")}) {
        INFO(other);
        const auto again = resumed(own, other);
        CHECK_FALSE(again->ResumedRedone());
        CHECK_FALSE(again->controller()->state().arenas.back().redone);
        for (int seat = 0; seat < 2; ++seat) CHECK(again->TakeArenaGifts(seat).size() == gift.items.size());
        CHECK(again->GiftArena());
    }
}

