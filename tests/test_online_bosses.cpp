// Real bosses online (2026-12-09, the Online: What's Next workshop, q-bosses "first", N1 "own": "Arena 4, 8 or 12 loads the
// boss's own stage on both PCs, with its phases, adds and holds as in solo"; "A boss the guest's PC doesn't see moving within
// 15 s turns into that arena's champion fight, and both logs say so"): the host's session plans and fights the bosses made
// to work online, the rest stay champion fights, and the guest's sight of the boss decides whether its arena stays a boss's.
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <set>

#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/online_arena_pool.h"
#include "../adapters/re5/src/online_bosses.h"
#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_specials_codec.h"
#include "rm/content.h"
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
                                       std::vector<int> bosses = ob::SupportedStages()) {
    auto host = std::make_unique<HostSession>(content, std::move(profile), Capabilities::All());
    REQUIRE(host->SetArenaPool(rmre5::online_maps::ArenaPool(*content)).ok());
    REQUIRE(host->AllowOnlyClasses(MoreEnemies(*content)).ok());
    REQUIRE(host->SetChampions(true).ok());
    REQUIRE(host->SetBosses(std::move(bosses)).ok());
    REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1.0, length).ok());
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

// The arena played out, both players through results, rewards, shop and the vote (the first route), the next arena begun.
void PlayArena(HostSession& host, double& now) {
    KillAll(host, now);
    REQUIRE(host.FinishArena(now).ok());
    for (int seat = 0; seat < 2; ++seat) SeatCommand(host, seat, CommandKind::ResultsReady);
    for (int seat = 0; seat < 2; ++seat) SeatCommand(host, seat, CommandKind::ChooseReward);
    for (int seat = 0; seat < 2; ++seat) {
        if (const auto grants = host.PendingGrantsForSeat(seat)) REQUIRE(host.AcknowledgeGrants(seat, grants->revision));
    }
    for (int seat = 0; seat < 2; ++seat) SeatCommand(host, seat, CommandKind::LeaveShop);
    for (int seat = 0; seat < 2; ++seat) SeatCommand(host, seat, CommandKind::VoteRoute, 0);
    REQUIRE(host.ResolvedRouteVote());
    now += 10.0;
    REQUIRE(host.BeginNextArena(host.controller()->PlannedMapKey(), now).ok());
}

// The boss's spawn request (a trigger's wait may hold it up to two minutes).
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
    CHECK(ob::SupportedStages() == std::vector<int>{103, 304, 108, 308});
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
    CHECK_FALSE(ob::SupportedOnline(511));
    CHECK_FALSE(ob::SupportedOnline(0));
    // A boss stage only.
    HostSession session(loaded.content, Profile{}, Capabilities::All());
    CHECK_FALSE(session.SetBosses({0}).ok());
    CHECK(session.SetBosses({103}).ok());
    CHECK(session.PlaysBoss(103));
    CHECK_FALSE(session.PlaysBoss(304));
}

TEST_CASE("An online marathon plans the online bosses at 4 and 8, a champion fight at 12 and no finale", "[online][online_bosses]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    Profile profile;
    for (const char* key : {"short:easy", "short:hard", "long:easy", "long:hard", "marathon:easy"}) profile.stats.bosses_beaten.insert(key);
    auto host = OnlineRun(loaded.content, "marathon", profile);
    const auto& layers = host->controller()->state().run_map.layers;
    REQUIRE(layers.size() == 12);  // no finale: Wesker is no online boss yet
    std::set<int> four, eight;
    for (const auto& node : layers[3]) four.insert(node.map_key);
    for (const auto& node : layers[7]) eight.insert(node.map_key);
    CHECK(four == std::set<int>{103, 304, 108});  // Short's easy and hard bosses, all online
    CHECK(eight == std::set<int>{308});           // Long's Mkono; Aheri and Jill stay off
    for (const auto& node : layers[11]) {
        INFO(node.map_key);
        const MapDef* map = loaded.content->FindMapByStage(node.map_key);
        REQUIRE(map != nullptr);
        CHECK_FALSE(map->boss);  // Uroboros Wesker stays off: arena 12 is its champion fight
        CHECK(node.champion);
    }
    // No other layer holds a boss or a champion.
    for (std::size_t i = 0; i < layers.size(); ++i) {
        if (i == 3 || i == 7 || i == 11) continue;
        for (const auto& node : layers[i]) {
            CHECK_FALSE(loaded.content->FindMapByStage(node.map_key)->boss);
            CHECK_FALSE(node.champion);
        }
    }
    // Without online bosses (the public packages): no boss arena at all, champion fights at 4, 8 and 12.
    auto none = OnlineRun(loaded.content, "marathon", profile, {});
    for (const std::size_t i : {std::size_t{3}, std::size_t{7}, std::size_t{11}}) {
        for (const auto& node : none->controller()->state().run_map.layers[i]) {
            CHECK_FALSE(loaded.content->FindMapByStage(node.map_key)->boss);
            CHECK(node.champion);
        }
    }
}

TEST_CASE("An online short run fights the real Uroboros at arena 4, its bar on both machines, and banks it beaten",
          "[online][online_bosses]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    auto host = OnlineRun(loaded.content, "short");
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
