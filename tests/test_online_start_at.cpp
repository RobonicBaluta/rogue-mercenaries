// START AT and the last bosses online (desk online-2, the Online: Next Moves workshop's B1 and o-bosses, 2026-12-11: "Test
// builds' ONLINE CO-OP gets a START AT row under TEST BUILD: arena 1 (a normal run), 4, 8 or 12. The run opens at that boss
// with a loadout for its place (guns at its level, Naira for one shop) and posts nothing"; "Uroboros Aheri at arena 8 (her
// cores, slimes and tentacles on both PCs), Uroboros Wesker at 12 (his transformation, drill and last fall), then Wesker's
// finale. B1 is how we test them.").
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <set>

#include "../adapters/re5/src/online_arena_pool.h"
#include "../adapters/re5/src/online_bosses.h"
#include "../adapters/re5/src/online_character_pick.h"
#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_start_at.h"
#include "rm/content.h"
#include "test_support.h"

using namespace rm;
using namespace rmre5::online_run;
namespace ob = rmre5::online_bosses;
namespace sa = rmre5::online_start_at;
namespace np = rmre5::netprobe;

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

// A host's session set up as the adapter's startup sets it (online_stage_startup.h ConfigureSession), START AT before Start.
std::unique_ptr<HostSession> Session(const std::shared_ptr<const Content>& content, Profile profile = {}) {
    auto host = std::make_unique<HostSession>(content, std::move(profile), Capabilities::All());
    REQUIRE(host->SetArenaPool(rmre5::online_maps::ArenaPool(*content)).ok());
    REQUIRE(host->AllowOnlyClasses(MoreEnemies(*content)).ok());
    REQUIRE(host->SetChampions(true).ok());
    REQUIRE(host->SetBosses(ob::SupportedStages()).ok());
    return host;
}

const std::vector<PlayerSpot> kPlayers{{0, {0, 0, 0}}, {1, {100, 0, 0}}};

SpawnRequest BossRequest(HostSession& host, double& now) {
    std::vector<SpawnRequest> first;
    for (const double until = now + 200.0; now < until && first.empty(); now += 1.0) first = host.Tick(now, kPlayers);
    REQUIRE(first.size() == 1);
    return first[0];
}

void SeatCommand(HostSession& host, int seat, CommandKind kind, std::size_t choice = 0) {
    const auto revision = host.NextCommandRevision(seat);
    REQUIRE(revision);
    REQUIRE(host.ApplyCommand({seat, *revision, kind, choice}).status.ok());
}

// START AT's loadout for one seat: every gun at the top level and tier with its element, and one rocket launcher among them.
void CheckReady(const RunController& run, int seat) {
    INFO("seat " << seat);
    SeatScope scope(const_cast<RunController&>(run), seat);
    REQUIRE(scope.ok());
    const auto& weapons = run.state().weapons;
    REQUIRE(weapons.size() >= 2);
    int launchers = 0;
    for (const auto& w : weapons) {
        INFO(w.base_id);
        CHECK(w.level == run.content().economy().upgrades.max_level);
        CHECK(w.rarity == run.MaxRefineRarity());
        CHECK_FALSE(w.elements.empty());
        CHECK(w.element_offer.empty());
        launchers += w.base_id == kStartAtLauncher;
    }
    CHECK(launchers == 1);
}

}  // namespace

TEST_CASE("START AT's row: a normal run, then each online boss at its own arena, stepping round", "[online][online_start_at]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& eco = loaded.content->economy();
    const auto choices = sa::Choices(eco, ob::SupportedStages());
    // Every online boss at its arena, easy first, each followed by its Nightmare (NIGHTMARE online, 2026-12-23); Wesker's
    // finale is no value of its own (it follows Uroboros Wesker at 12).
    const std::vector<sa::Choice> want{{1, -1},        {4, 103},       {4, 103, true}, {4, 304},       {4, 304, true},
                                       {4, 108},       {4, 108, true}, {8, 308},       {8, 308, true}, {8, 511},
                                       {8, 511, true}, {8, 309},       {8, 309, true}, {12, 508},      {12, 508, true}};
    CHECK(choices == want);
    // With the bosses off (the public packages): arena 1 alone; with the Nightmares off, each boss as it is.
    CHECK(sa::Choices(eco, {}) == std::vector<sa::Choice>{{1, -1}});
    auto plain = eco;
    plain.nightmare.enabled = false;
    CHECK(sa::Choices(plain, ob::SupportedStages()) ==
          std::vector<sa::Choice>{{1, -1}, {4, 103}, {4, 304}, {4, 108}, {8, 308}, {8, 511}, {8, 309}, {12, 508}});
    // Stepping: right from the last wraps to arena 1, left from arena 1 to the last; a value no longer listed is arena 1's.
    CHECK(sa::Step(choices, {12, 508, true}, 1) == sa::Choice{1, -1});
    CHECK(sa::Step(choices, {1, -1}, -1) == sa::Choice{12, 508, true});
    CHECK(sa::Step(choices, {8, 308}, 1) == sa::Choice{8, 308, true});
    CHECK(sa::Step(choices, {8, 308, true}, 1) == sa::Choice{8, 511});
    CHECK(sa::Step(choices, {8, 999}, 1) == sa::Choice{4, 103});
    CHECK(sa::Step({}, {8, 511}, 1) == sa::Choice{});
    // Fits: a boss of that arena's length that an online run fights.
    CHECK(sa::Fits(eco, 8, 511, ob::SupportedStages()));
    CHECK_FALSE(sa::Fits(eco, 4, 511, ob::SupportedStages()));   // Aheri is the Long's
    CHECK_FALSE(sa::Fits(eco, 12, 506, ob::SupportedStages()));  // the finale is no length's boss
    CHECK_FALSE(sa::Fits(eco, 8, 511, {308}));                   // not an online boss
    CHECK_FALSE(sa::Fits(eco, 1, 103, ob::SupportedStages()));
    CHECK_FALSE(sa::Fits(eco, 5, 103, ob::SupportedStages()));
    // Labels.
    CHECK(sa::Label({1, -1}, "") == "ARENA 1");
    CHECK(sa::Label({8, 511}, "Uroboros Aheri") == "ARENA 8   UROBOROS AHERI");
    CHECK(sa::Label({7, 511}, "Uroboros Aheri") == "ARENA 1");
    CHECK(sa::LobbyChip(12) == "TEST BUILD \xC2\xB7 BOSSES \xC2\xB7 START AT ARENA 12");
    CHECK(sa::LobbyChip(8, true) == "TEST BUILD \xC2\xB7 BOSSES \xC2\xB7 START AT ARENA 8 NIGHTMARE");
    CHECK(sa::kBudget == 1);
}

TEST_CASE("START AT's length and plan: the host's length if it reaches the arena, else the shortest that does",
          "[online][online_start_at]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& eco = loaded.content->economy();
    CHECK(sa::Length(eco, 4, "short") == "short");
    CHECK(sa::Length(eco, 8, "short") == "long");
    CHECK(sa::Length(eco, 8, "marathon") == "marathon");
    CHECK(sa::Length(eco, 12, "long") == "marathon");
    CHECK(sa::Length(eco, 12, "endless") == "marathon");
    CHECK(sa::Length(eco, 13, "marathon").empty());
    // The plan's profile: shorter lengths beaten both ways, the arena's own easy one, nothing longer.
    const Profile eight = sa::PlanProfile({}, eco, 8);
    for (const char* key : {"short:easy", "short:hard", "long:easy"}) CHECK(eight.stats.bosses_beaten.count(key) == 1);
    CHECK(eight.stats.bosses_beaten.count("long:hard") == 0);
    CHECK(eight.stats.bosses_beaten.count("marathon:easy") == 0);
    const Profile twelve = sa::PlanProfile({}, eco, 12);
    for (const char* key : {"short:hard", "long:hard", "marathon:easy"}) CHECK(twelve.stats.bosses_beaten.count(key) == 1);
}

TEST_CASE("START AT 8 on Aheri's stage: the run opens at arena 8 with its loadout, a developer run, its boss alone",
          "[online][online_start_at]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& eco = loaded.content->economy();
    auto host = Session(loaded.content);
    // Refused: an arena outside the row, a stage that is no online boss, after the start.
    CHECK_FALSE(host->SetStartAt(5, 511).ok());
    CHECK_FALSE(host->SetStartAt(8, 108).ok());
    CHECK_FALSE(host->SetStartAt(8, 506).ok());
    REQUIRE(host->SetStartAt(8, 511).ok());
    CHECK(host->StartAt() == 8);
    // Started on any other stage: refused (both machines loaded the boss's stage).
    CHECK_FALSE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 108, 1.0, "short").ok());
    REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 511, 1.0, "short").ok());
    const RunController& run = *host->controller();
    CHECK(run.state().length_id == "long");  // the host's Short does not reach arena 8
    CHECK(run.state().arena_index == 8);
    CHECK(run.StartedAt() == 8);
    CHECK(run.DeveloperRun());  // it posts nothing
    REQUIRE(host->Boss() != nullptr);
    CHECK(host->Boss()->unit_class == "uEm42");
    CHECK(host->remaining() == 1);
    // Its loadout (the user, 2026-12-21: "fully upgraded fully refined weapons and at least 1 rocket launcher each"): both
    // seats' guns at the top, a launcher each to be made with the rest of the start's items, and Naira for one shop for two.
    CHECK(StartAtGunLevel(eco) == eco.upgrades.max_level);
    CHECK(StartAtGunLevel(eco) == 5);
    for (int seat = 0; seat < 2; ++seat) {
        CheckReady(run, seat);
        const auto grants = host->PendingGrantsForSeat(seat);
        REQUIRE(grants);
        const auto launchers = std::count_if(grants->items.begin(), grants->items.end(), [](const ItemGrant& g) {
            return g.source == kStartAtSource && g.game_item == 0x010D && g.count == 1;
        });
        CHECK(launchers == 1);
    }
    CHECK(StartAtNaira(eco, 2) == (eco.shop.weapon_reference_price + eco.shop.heal_price) * 2);
    CHECK(run.state().supplies.balance() >= StartAtNaira(eco, 2));
    // Its boss: Aheri's request, her health the Long's (her 12000 times 1.3, and co-op's).
    double now = 2.0;
    const SpawnRequest aheri = BossRequest(*host, now);
    CHECK(aheri.boss);
    CHECK(aheri.unit_class == "uEm42");
    CHECK(aheri.hp >= 15600);
    CHECK(aheri.hp <= 32767);
}

// 2026-12-21, the user's START AT 4 try: "seat 0 could not adopt h_and_k_mp5 (starting weapon cannot be changed now)", so both
// seats played the costumes' Mercenaries bags instead of the outfits'.
TEST_CASE("START AT: each seat's gun in hand becomes the run's at the arena it opens at, as ready as the rest", "[online][online_start_at]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    auto host = Session(loaded.content);
    REQUIRE(host->SetStartAt(4, 304).ok());
    REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 304, 1.0, "short").ok());
    const RunController& run = *host->controller();
    REQUIRE(run.state().arena_index == 4);
    for (int seat = 0; seat < 2; ++seat) {
        INFO(seat);
        const char* gun = seat == 0 ? "vz61" : "h_and_k_p8";
        const Status taken = host->SetObservedStartingWeapon(seat, gun);
        INFO(taken.message);
        REQUIRE(taken.ok());
        CHECK(host->SetObservedStartingWeapon(seat, gun).ok());        // the same again
        CHECK_FALSE(host->SetObservedStartingWeapon(seat, "m3").ok());  // never another
        REQUIRE(host->LoadoutForSeat(seat));
        CHECK(host->LoadoutForSeat(seat)->weapon_id == gun);
        CheckReady(run, seat);
        SeatScope scope(const_cast<RunController&>(run), seat);
        REQUIRE(scope.ok());
        const auto& weapons = run.state().weapons;
        CHECK(std::count_if(weapons.begin(), weapons.end(), [&](const auto& w) { return w.base_id == gun; }) == 1);
    }
    // Once the arena is on, no more.
    auto late = Session(loaded.content);
    REQUIRE(late->SetStartAt(4, 304).ok());
    REQUIRE(late->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 304, 1.0, "short").ok());
    (void)late->Tick(2.0, {{0, {0, 0, 0}}, {1, {100, 0, 0}}});
    CHECK_FALSE(late->SetObservedStartingWeapon(0, "vz61").ok());
}

TEST_CASE("START AT 12: Uroboros Wesker with the shorter lengths' hard bosses beaten, so Wesker's finale follows",
          "[online][online_start_at]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    auto host = Session(loaded.content);
    REQUIRE(host->SetStartAt(12, 508).ok());
    REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 508, 1.0, "long").ok());
    const RunController& run = *host->controller();
    CHECK(run.state().length_id == "marathon");
    CHECK(run.state().arena_index == 12);
    const auto& layers = run.state().run_map.layers;
    REQUIRE(layers.size() == 13);  // the finale planned after arena 12
    for (const auto& node : layers[12]) CHECK(node.map_key == 506);
    REQUIRE(host->Boss() != nullptr);
    CHECK(host->Boss()->unit_class == "uEm82");
    CHECK(host->BossPhasesLeft() == static_cast<int>(host->Boss()->phases.size()));
    // A normal run: arena 1 (or less) clears START AT.
    auto normal = Session(loaded.content);
    REQUIRE(normal->SetStartAt(12, 508).ok());
    REQUIRE(normal->SetStartAt(1, -1).ok());
    CHECK(normal->StartAt() == 0);
    REQUIRE(normal->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1.0, "short").ok());
    CHECK(normal->controller()->state().arena_index == 1);
    CHECK_FALSE(normal->controller()->DeveloperRun());
    CHECK(normal->controller()->StartedAt() == 0);
}

TEST_CASE("START AT: a player whose own launcher comes with the run gets no second one, and a normal run's guns are never made ready",
          "[online][online_start_at]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const int hunk = GENERATE(0, 1);
    const auto seat = [&](const char* character, const char* skin, std::array<std::string, 3> perks) {
        OnlineSeatContext context;
        rmre5::ClaimCharacter(*loaded.content, character, skin, context);
        for (const auto& id : perks)
            if (!id.empty()) context.unlocked_perks.insert(id);
        context.equipped = std::move(perks);
        return context;
    };
    const auto start = [&](int at, int stage) {
        auto host = Session(loaded.content);
        REQUIRE(host->SetSeatContext(hunk, seat("hunk", "hunk_re2r", {"hunk_umbrella_cleaner", "hunk_rocket", "second_wind"})).ok());
        REQUIRE(host->SetSeatContext(1 - hunk, seat("chris", "chris_bsaa", {})).ok());
        if (at > 1) REQUIRE(host->SetStartAt(at, stage).ok());
        const Player a{"hunk", "hunk_re2r"}, b{"chris", "chris_bsaa"};
        const auto status = host->Start(hunk == 0 ? a : b, hunk == 0 ? b : a, 108, stage, 1.0, "short");
        INFO(status.message);
        REQUIRE(status.ok());
        return host;
    };
    const auto boss = start(4, 304);
    for (int i = 0; i < 2; ++i) {
        CheckReady(*boss->controller(), i);
        const auto grants = boss->PendingGrantsForSeat(i);
        REQUIRE(grants);
        // One launcher in the start's items either way: HUNK's by his perk, Chris's by START AT.
        std::vector<std::string> sources;
        for (const auto& g : grants->items)
            if (g.game_item == 0x010D) sources.push_back(g.source);
        REQUIRE(sources.size() == 1);
        CHECK((sources[0] == kStartAtSource) == (i != hunk));
    }
    // A normal run: level 1 guns, no launcher for Chris, and nothing makes them ready.
    const auto normal = start(1, 0);
    auto& run = const_cast<RunController&>(*normal->controller());
    CHECK_FALSE(run.ReadyStartAtGuns().ok());
    SeatScope scope(run, 1 - hunk);
    REQUIRE(scope.ok());
    CHECK_FALSE(run.ReadyStartAtGuns().ok());
    for (const auto& w : run.state().weapons) {
        CHECK(w.base_id != kStartAtLauncher);
        CHECK(w.level == 1);
        CHECK(w.rarity == Rarity::Common);
    }
}

TEST_CASE("RunController::StartAtArena: only before the first arena, inside the run, on a stage its layer holds",
          "[online][online_start_at]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    test::Harness h(loaded.content, sa::PlanProfile({}, loaded.content->economy(), 8), Capabilities::All());
    REQUIRE(h.rc.StartRun("chris", 7, "", "long").ok());
    CHECK_FALSE(h.rc.StartAtArena(1, 511).ok());
    CHECK_FALSE(h.rc.StartAtArena(9, 511).ok());
    CHECK_FALSE(h.rc.StartAtArena(8, 103).ok());  // arena 8's layer holds no Uroboros
    CHECK(h.rc.StartedAt() == 0);
    CHECK_FALSE(h.rc.DeveloperRun());
    // A solo run draws two of the Long's bosses there (its Nightmares): one its layer holds.
    const auto& eight = h.rc.state().run_map.layers.at(7);
    REQUIRE_FALSE(eight.empty());
    const int stage = eight.front().map_key;
    REQUIRE(h.rc.StartAtArena(8, stage).ok());
    CHECK(h.rc.StartedAt() == 8);
    CHECK(h.rc.state().arena_index == 7);  // at its route's choice: the arena it begins next is the 8th
    CHECK(h.rc.state().phase == Phase::RouteSelection);
    CHECK(h.rc.DeveloperRun());
    CHECK_FALSE(h.rc.StartAtArena(8, stage).ok());  // once
}

TEST_CASE("RunController::StartAtArena as a Nightmare (NIGHTMARE online, 2026-12-23): the boss asked for, of the kind asked for",
          "[online][online_start_at][nightmare]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& eco = loaded.content->economy();
    for (const int stage : {511, 309, 308}) {
        for (const bool nightmare : {true, false}) {
            for (const std::uint64_t seed : {3u, 7u, 11u}) {
                INFO("stage " << stage << " nightmare " << nightmare << " seed " << seed);
                test::Harness h(loaded.content, sa::PlanProfile({}, eco, 8), Capabilities::All());
                REQUIRE(h.rc.StartRun("chris", seed, "", "long").ok());
                REQUIRE(h.rc.state().nightmares);
                REQUIRE(h.rc.StartAtArena(8, stage, nightmare).ok());
                const auto& node = h.rc.state().run_map.layers.at(7).at(static_cast<std::size_t>(h.rc.state().map_node));
                CHECK(node.map_key == stage);
                CHECK(node.nightmare.empty() != nightmare);
                // A boss with its own difficulty is always its own Nightmare: Jill with her clone (the second boss).
                if (nightmare && stage == 309) CHECK(std::find(node.nightmare.begin(), node.nightmare.end(), "own") != node.nightmare.end());
                h.rc.SetMapStage(h.rc.PlannedMapKey());
                REQUIRE(h.rc.BeginArena(0.0).ok());
                CHECK(h.rc.RemainingEnemies() == (nightmare && stage == 309 ? 2 : 1));
                CHECK((h.rc.Nightmare() != nullptr) == nightmare);
            }
        }
    }
    // Not a boss of that arena's length, as before.
    test::Harness h(loaded.content, sa::PlanProfile({}, eco, 8), Capabilities::All());
    REQUIRE(h.rc.StartRun("chris", 7, "", "long").ok());
    CHECK_FALSE(h.rc.StartAtArena(8, 103, true).ok());
    CHECK_FALSE(h.rc.StartAtArena(8, 108, true).ok());
}

TEST_CASE("The host's phases: down at the last point with a phase left, kept down, up again; dead at it with none left",
          "[online][online_bosses]") {
    ob::HostPhases p;
    CHECK(p.Step(1.0, false, 1, 2, "x") == ob::PhaseStep::Nothing);  // no phases on its map
    CHECK(p.Step(1.0, true, 500, 2, "cEm80ActWait") == ob::PhaseStep::Nothing);
    CHECK(p.Step(1.0, true, 1, 2, "cEm80ActWait") == ob::PhaseStep::GoDown);
    CHECK(p.Step(1.0, true, 0, 1, "cEm80ActWait") == ob::PhaseStep::GoDown);
    ob::PhaseDown down;
    down.index = 0;
    down.count = 2;
    down.seconds = 6.0;
    down.downAction = "cEm80ActProduction#3";
    down.riseAction = "cEm80ActTaunt";
    down.hp = 4000;
    p.WentDown(2.0, down, true);
    CHECK(p.down());
    CHECK(p.Step(2.1, true, 1, 1, "cEm80ActProduction") == ob::PhaseStep::HoldDown);
    CHECK(p.Step(2.2, true, 1, 1, "cEm80ActDmgS") == ob::PhaseStep::HoldDown);  // a hurt reaction is left
    CHECK(p.Step(2.3, true, 1, 1, "cEm80ActAtkKick") == ob::PhaseStep::HoldDown);  // within 0.4 s of the last start
    CHECK(p.Step(2.5, true, 1, 1, "cEm80ActAtkKick") == ob::PhaseStep::KeepDown);
    p.KeptDown(2.5);
    CHECK(p.Step(2.6, true, 1, 1, "cEm80ActAtkKick") == ob::PhaseStep::HoldDown);
    CHECK(p.Step(8.0, true, 1, 1, "cEm80ActProduction") == ob::PhaseStep::Rise);
    p.Rose();
    CHECK_FALSE(p.down());
    CHECK_FALSE(p.ranOut());
    // The last phase used: at the last point he is dead (Wesker's own hits stop there); above it nothing.
    CHECK(p.Step(20.0, true, 2, 0, "cEm80ActWait") == ob::PhaseStep::Nothing);
    CHECK(p.Step(20.0, true, 1, 0, "cEm80ActWait") == ob::PhaseStep::CountDead);
    CHECK(std::string(ob::PhaseStepText(ob::PhaseStep::CountDead)) == "count dead");
}

TEST_CASE("Uroboros Wesker's transformation: held down until it played and ended, at most 20 s", "[online][online_bosses]") {
    // maps.json's phase for him: the core's hurt as the transformation's down (cEm82ActDmgCore, transform).
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const MapDef* uro = loaded.content->FindMapByStage(508);
    REQUIRE(uro != nullptr);
    REQUIRE(uro->boss);
    REQUIRE(uro->boss->phases.size() == 1);
    CHECK(uro->boss->phases[0].transform);
    CHECK(ob::ActionName(uro->boss->phases[0].down_action) == "cEm82ActDmgCore");
    ob::PhaseDown t;
    t.seconds = 2.0;
    t.downAction = "cEm82ActDmgCore";
    t.transform = true;
    t.hp = 9000;
    ob::HostPhases p;
    p.WentDown(10.0, t, true);
    CHECK(p.Step(10.5, true, 1, 0, "cEm82ActWait") == ob::PhaseStep::HoldDown);      // not seen yet
    CHECK(p.Step(11.0, true, 1, 0, "cEm82ActDmgCore") == ob::PhaseStep::HoldDown);   // playing
    CHECK(p.transformSeen());
    CHECK(p.Step(15.0, true, 1, 0, "cEm82ActWait") == ob::PhaseStep::Rise);  // played and left, past its seconds
    p.Rose();
    CHECK_FALSE(p.ranOut());
    // Refused at its start: nothing to wait for but its seconds.
    ob::HostPhases refused;
    refused.WentDown(10.0, t, false);
    CHECK(refused.transformSeen());
    CHECK(refused.Step(11.0, true, 1, 0, "cEm82ActWait") == ob::PhaseStep::HoldDown);
    CHECK(refused.Step(12.5, true, 1, 0, "cEm82ActWait") == ob::PhaseStep::Rise);
    // Never ending: risen at 20 s, ran out.
    ob::HostPhases stuck;
    stuck.WentDown(10.0, t, true);
    CHECK(stuck.Step(29.0, true, 1, 0, "cEm82ActDmgCore") == ob::PhaseStep::HoldDown);
    CHECK(stuck.Step(30.5, true, 1, 0, "cEm82ActDmgCore") == ob::PhaseStep::Rise);
    CHECK(stuck.ranOut());
}

TEST_CASE("The guest's copy keeps its last point for the whole of a phased boss's fight; its downs known",
          "[online][online_bosses]") {
    const std::vector<std::string> downs{"cEm80ActProduction#3", "cEm80ActProduction#4"};
    CHECK(ob::GuestKeepsLastHealth(1, 3));
    CHECK(ob::GuestKeepsLastHealth(2, 3));
    CHECK(ob::GuestKeepsLastHealth(3, 3));  // the last phase too: its death is the host's to count
    CHECK_FALSE(ob::GuestKeepsLastHealth(1, 1));  // no phases
    CHECK_FALSE(ob::GuestKeepsLastHealth(0, 3));  // no bar yet
    CHECK(ob::InPhaseDown("cEm80ActProduction", downs));
    CHECK_FALSE(ob::InPhaseDown("cEm80ActWait", downs));
    CHECK_FALSE(ob::InPhaseDown("", {""}));
    // The transformation on the guest's copy: once per play, as it leaves it.
    ob::TransformWatch w;
    CHECK_FALSE(w.Observe("cEm82ActWait"));
    CHECK_FALSE(w.Observe(ob::kTransformAction));
    CHECK(w.in());
    CHECK_FALSE(w.Observe(""));  // unread: still in it
    CHECK(w.Observe("cEm82ActWait"));
    CHECK_FALSE(w.Observe("cEm82ActWait"));
    CHECK(w.ended() == 1);
    // Phase adds: every one online since 2026-12-22, Uroboros Mkono among them as a boss's add that is a boss itself.
    CHECK(ob::PhaseAddOnline("uEm41"));
    CHECK_FALSE(ob::PhaseAddOnline(""));
    CHECK(ob::PhaseAddOnline("uEm10"));
    CHECK(ob::BossAdd("uEm41"));
    CHECK_FALSE(ob::BossAdd("uEm40"));
    CHECK_FALSE(ob::BossAdd("uEm20"));
    CHECK_FALSE(ob::BossAdd(""));
    // Counted dead on the host at its last point once its health has settled; the guest's copy goes at its last point.
    CHECK_FALSE(ob::BossAddCountsDead(10000, 10000, 10.0));
    CHECK_FALSE(ob::BossAddCountsDead(2, 10000, 10.0));
    CHECK(ob::BossAddCountsDead(1, 10000, 10.0));
    CHECK(ob::BossAddCountsDead(0, 10000, ob::kBossAddSettle));
    CHECK_FALSE(ob::BossAddCountsDead(1, 10000, ob::kBossAddSettle - 0.1));  // its first updates
    CHECK_FALSE(ob::BossAddCountsDead(1, 0, 10.0));                          // unread
    CHECK(ob::BossAddCopyGoes(1, 10000));
    CHECK(ob::BossAddCopyGoes(0, 10000));
    CHECK_FALSE(ob::BossAddCopyGoes(2, 10000));
    CHECK_FALSE(ob::BossAddCopyGoes(0, 0));
    CHECK(ob::ActionName("cEm80ActProduction#3") == "cEm80ActProduction");
    CHECK(ob::ActionName("cEm82ActStageChange") == "cEm82ActStageChange");
}

TEST_CASE("Wesker's finale online: his phases start on the host's session, his adds the director's, Uroboros Mkono among them",
          "[online][online_bosses]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    auto host = Session(loaded.content);
    REQUIRE(host->SetStartAt(12, 508).ok());
    REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 508, 1.0, "marathon").ok());
    double now = 2.0;
    // Uroboros Wesker: his phase (the transformation) on the session, then his death.
    const SpawnRequest uro = BossRequest(*host, now);
    CHECK(uro.unit_class == "uEm82");
    REQUIRE(host->Spawned(uro.ticket));
    const int phases = host->BossPhasesLeft();
    REQUIRE(phases >= 1);
    const auto first = host->BossWouldDie(now);
    REQUIRE(first);
    CHECK(first->index == 0);
    CHECK(first->phase.transform);
    CHECK(host->BossPhasesLeft() == phases - 1);
    for (int i = 1; i < phases; ++i) REQUIRE(host->BossWouldDie(now));
    CHECK_FALSE(host->BossWouldDie(now));  // none left: the death is real
    KillEvent kill;
    kill.now = now + 1.0;
    kill.by_player = true;
    kill.enemy_class = "uEm82";
    REQUIRE(host->Killed(uro.ticket, 0, kill).counted);
    REQUIRE(host->FinishArena(now + 2.0).ok());
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::ResultsReady);
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::ChooseReward);
    for (int seat = 0; seat < 2; ++seat) {
        if (const auto grants = host->PendingGrantsForSeat(seat)) REQUIRE(host->AcknowledgeGrants(seat, grants->revision));
    }
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::LeaveShop);
    for (int seat = 0; seat < 2; ++seat) SeatCommand(*host, seat, CommandKind::VoteRoute, 0);
    REQUIRE(host->ResolvedRouteVote());
    now += 10.0;
    REQUIRE(host->controller()->PlannedMapKey() == 506);
    REQUIRE(host->BeginNextArena(506, now).ok());
    REQUIRE(host->Boss() != nullptr);
    CHECK(host->Boss()->unit_class == "uEm81");
    const SpawnRequest wesker = BossRequest(*host, now);
    CHECK(wesker.unit_class == "uEm81");
    REQUIRE(host->Spawned(wesker.ticket));
    // His phases: each brings its adds from the director, Uroboros Mkono too (2026-12-22), at his home's health.
    std::set<std::string> adds;
    while (const auto phase = host->BossWouldDie(now)) {
        for (double until = now + phase->phase.down_seconds + 120.0; now < until; now += 1.0) {
            for (const auto& request : host->Tick(now, kPlayers)) {
                CHECK(request.add);
                CHECK_FALSE(request.boss);
                if (request.unit_class == "uEm41") {
                    CHECK(request.hp == 16000);  // his home's 10000, co-op's 1.6
                } else {
                    CHECK(request.hp == 0);
                }
                CHECK(ob::BossAdd(request.unit_class) == (request.hp > 0));
                adds.insert(request.unit_class);
                REQUIRE(host->Spawned(request.ticket));
                KillEvent k;
                k.now = now;
                k.by_player = true;
                k.enemy_class = request.unit_class;
                REQUIRE(host->Killed(request.ticket, 1, k).counted);
            }
        }
    }
    CHECK_FALSE(adds.empty());
    CHECK(adds.count("uEm41") == 1);
    CHECK(host->BossPhasesLeft() == 0);
}

TEST_CASE("An add left standing after its champion's or boss's fall is taken away; Aheri's drops go to the nearer player",
          "[online][online_bosses]") {
    // The fall's adds get kAddsGoneWait from the first try; then one still there is counted and taken away.
    CHECK_FALSE(ob::TakeStuckAdd(-1.0, 100.0));  // no fall yet
    CHECK_FALSE(ob::TakeStuckAdd(10.0, 10.0));
    CHECK_FALSE(ob::TakeStuckAdd(10.0, 10.0 + ob::kAddsGoneWait - 0.1));
    CHECK(ob::TakeStuckAdd(10.0, 10.0 + ob::kAddsGoneWait));
    CHECK(ob::TakeStuckAdd(0.0, 60.0));
    // A slime's or a tentacle's rounds: this PC's player's when nearer, or within a metre of the partner; a partner down or not
    // there takes nothing.
    CHECK(ob::FightSeats(false, 4, 3) == 3u);  // offline slots unchanged
    CHECK(ob::FightSeats(true, 3, 3) == 4u);   // Jill faces P3 when P1 and P2 fall
    CHECK(ob::FightSeats(true, 4, 7) == 8u);
    CHECK(ob::FightSeats(true, 4, 0) == 15u);
    CHECK(ob::NearestDropSeat({500.0f, 1000.0f, 100.0f, std::nullopt}) == 2);
    CHECK(ob::NearestDropSeat({500.0f, 1000.0f, std::nullopt, 100.0f}) == 3);
    CHECK(ob::NearestDropSeat({500.0f, 1000.0f, 500.0f, 900.0f}) == 0);
    CHECK(ob::NearestDropSeat({}) == -1);
    CHECK(ob::OwnDrop(500.0f, 900.0f));
    CHECK_FALSE(ob::OwnDrop(900.0f, 500.0f));
    CHECK(ob::OwnDrop(550.0f, 500.0f));                     // half a metre farther: both views give it
    CHECK(ob::OwnDrop(500.0f + ob::kDropMargin, 500.0f));  // the margin itself
    CHECK_FALSE(ob::OwnDrop(500.0f + ob::kDropMargin + 1.0f, 500.0f));
    CHECK(ob::OwnDrop(5000.0f, std::nullopt));
    // Two views at most a metre apart (each distance off by up to half a metre) never leave a drop to nobody, whoever is nearer.
    for (const float d : {0.0f, 30.0f, 49.0f}) {
        for (const float a : {200.0f, 600.0f}) {
            for (const float gap : {-400.0f, -150.0f, -40.0f, 0.0f, 40.0f, 150.0f, 400.0f}) {
                const float b = a + gap;                           // the host's view: its player at a, the guest at b
                const bool hostGives = ob::OwnDrop(a, b);
                const bool guestGives = ob::OwnDrop(b + d, a - d);  // the guest's view, off by d each way
                INFO("a " << a << " gap " << gap << " d " << d);
                CHECK((hostGives || guestGives));
                if (gap <= -150.0f) CHECK_FALSE(hostGives);  // the guest clearly nearer: the guest's PC alone gives it
                if (gap >= 150.0f) CHECK_FALSE(guestGives);  // the host clearly nearer: the host's PC alone
            }
        }
    }
}

TEST_CASE("Uroboros Aheri online: her death refused, counted at her last point, her corpse as her fall", "[online][online_bosses]") {
    // Only hers: her own death refused (its end removes her under the results), no other boss's or action.
    CHECK(ob::CountsAtLastPoint("uEm42"));
    CHECK_FALSE(ob::CountsAtLastPoint("uEm82"));
    CHECK_FALSE(ob::CountsAtLastPoint(""));
    CHECK(ob::RefusedDeath("cEm42ActDead"));
    CHECK_FALSE(ob::RefusedDeath("cEm42ActDeadLock"));
    CHECK_FALSE(ob::RefusedDeath("cEm42ActDeathBeat"));
    CHECK_FALSE(ob::RefusedDeath("cEm40ActDead"));
    CHECK_FALSE(ob::RefusedDeath(""));
    // The host counts her at her last point, or at once when the game asked for her death (refused) with health left.
    CHECK(ob::LastPointStep(5000, false) == ob::PhaseStep::Nothing);
    CHECK(ob::LastPointStep(2, false) == ob::PhaseStep::Nothing);
    CHECK(ob::LastPointStep(1, false) == ob::PhaseStep::CountDead);
    CHECK(ob::LastPointStep(0, false) == ob::PhaseStep::CountDead);
    CHECK(ob::LastPointStep(32767, true) == ob::PhaseStep::CountDead);
    // Her fall online: the corpse, at once; the other bosses keep solo's falls.
    const rmre5::ScriptedFall* corpse = ob::OnlineFall("uEm42");
    REQUIRE(corpse != nullptr);
    CHECK(std::string(corpse->action) == "cEm42ActDeadLock");
    CHECK(rmre5::FindScriptedFall("uEm42") == nullptr);  // solo: her own death, as before
    CHECK(ob::OnlineFall("uEm82") == rmre5::FindScriptedFall("uEm82"));
    CHECK(ob::OnlineFall("uEm40") != nullptr);  // its own death (kOwnDeathFalls, 2026-12-25)
    CHECK(ob::OnlineFall("uEm99") == nullptr);
    ob::DeadBoss d;
    d.Died(0x2000, 1, 10.0);
    CHECK(d.Step(10.0, corpse, "cEm42ActWait", true) == ob::AfterDeath::Fall);
    d.Started(ob::AfterDeath::Fall);
    CHECK(d.Step(10.5, corpse, "cEm42ActDeadLock", true) == ob::AfterDeath::Nothing);
    CHECK(d.Step(11.0, corpse, "cEm42ActAtkTentacle", true) == ob::AfterDeath::Refall);  // an attack gives way to it again
    // She is an online boss of arena 8, START AT's too.
    CHECK(ob::SupportedOnline(511));
}
