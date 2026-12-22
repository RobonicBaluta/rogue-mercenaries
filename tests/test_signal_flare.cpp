// The Signal Flare, a "?" stop (configs/stops.json "flare"; the Next Improvements workshop, 2026-12-10, kept as drawn with a
// 45 s hold): "Light it: hold the flare's ring for 45 s (the clock waits while nobody is in the ring); pick 1 of 3 from the
// crate"; "Throw it and run: the crate lands in your next arena with an elite on it"; "Keep it: your next arena starts with
// every Majini blinded for 5 s"; Missile Area. The hold fight (its ring, its clock, its prize, not for an arena ended early),
// the crate in the next arena (its spot, its guard, its pick after the reward), the blinding's mark on the next arena, the
// save, the Field Medkit, the loader's checks, the director's guard and the adapter's rules (signal_flare.h).
#include <algorithm>
#include <array>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "../adapters/re5/src/signal_flare.h"
#include "rm/director.h"
#include "rm/run_resume.h"
#include "rm/stops.h"
#include "test_support.h"

using namespace rm;
using namespace rmre5;

namespace {

// One stop, "flare", as the shipped one: a hold of 45 s on stage 5 with the crate as its prize, the crate in the next arena,
// the next arena's Majini blinded.
constexpr const char* kFlareStops = R"({"schema_version": 1, "enabled": true, "layer_chance": 1.0, "min_gap": 2,
  "crate": {"perk": "stop_medkit_test", "items": [["grenade", 3], ["spray", 2]]},
  "stops": [
    {"id": "flare", "kind": "HOLD", "title": "The Flare", "scene": "A flare.", "map": 5,
     "choices": [
       {"label": "Light it", "win": {"next": {"fight": "hold", "hold_seconds": 45, "map": 5}, "text": "Hold."},
        "fight_win": {"crate": true, "text": "The crate."}},
       {"label": "Throw it", "win": {"next": {"crate": true}, "text": "Run."}},
       {"label": "Keep it", "win": {"next": {"blind_seconds": 5}, "text": "Kept."}}]}
  ]})";

// Stage 5's middle (of its points) is (2020, 2020): its chest spot nearest it is (2000, 0, 2000).
constexpr const char* kFlareMaps = R"({"schema_version": 1, "maps": [
  {"id": "plain_map", "name": "Plain Map", "stage": 4, "max_alive": 8, "min_player_distance": 500,
   "points": [[0, 0, 0], [1000, 0, 0], [0, 0, 1000], [2000, 0, 2000]],
   "roster": [{"class": "uEm10", "weight": 1}]},
  {"id": "flare_map", "name": "Flare Map", "stage": 5, "max_alive": 2, "min_player_distance": 500,
   "points": [[0, 0, 0], [4000, 0, 0], [0, 0, 4000], [4000, 0, 4000], [2100, 0, 2100]],
   "chests": [[2000, 0, 2000], [200, 0, 3900], [3900, 0, 200]],
   "roster": [{"class": "uEm11", "weight": 3}, {"class": "uEm10", "weight": 10}, {"class": "uEm34", "weight": 20, "special": true}]}]})";

ContentSources FlareSources(const char* stops = kFlareStops) {
    ContentSources src = test::EditFixture([](nlohmann::json& perks, nlohmann::json&, nlohmann::json&, nlohmann::json&, nlohmann::json& eco) {
        perks["perks"].push_back({{"id", "stop_tough"}, {"name", "Tough"}, {"category", "support"}, {"rarity", "common"}, {"run_only", true},
                                  {"effects", {{{"kind", "incoming_damage_mult"}, {"value", -0.1}}}}});
        perks["perks"].push_back({{"id", "stop_medkit_test"}, {"name", "Medkit"}, {"category", "support"}, {"rarity", "rare"},
                                  {"run_only", true}, {"stop_prize", true}, {"heal_on_take", 1.0},
                                  {"effects", {{{"kind", "max_health_mult"}, {"value", 0.25}}}}});
        eco["run"]["arena_count"] = 6;
        // Elites locked (no boss beaten): the crate's guard is one whatever the unlock.
        eco["elites"] = {{"unlock", "boss:uEm82"}, {"chance", 1.0}, {"affixes", {"vampiric"}}, {"max_alive", 1}};
    });
    src.stops = stops;
    src.maps = kFlareMaps;
    return src;
}

void ToRouteChoice(test::Harness& h, double& t) {
    test::ClearArena(h.rc, t);
    t += 100.0;
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.phase() == Phase::RouteSelection);
}

int StopChoiceIndex(const RunController& rc) {
    const auto& layers = rc.state().run_map.layers;
    const auto& next = layers[static_cast<std::size_t>(rc.state().map_layer + 1)];
    const auto& choices = rc.RouteChoices();
    for (std::size_t i = 0; i < choices.size(); ++i) {
        if (choices[i].node >= 0 && next[static_cast<std::size_t>(choices[i].node)].stop) return static_cast<int>(i);
    }
    return -1;
}

int ArenaChoiceIndex(const RunController& rc) {
    const auto& layers = rc.state().run_map.layers;
    const auto& next = layers[static_cast<std::size_t>(rc.state().map_layer + 1)];
    const auto& choices = rc.RouteChoices();
    for (std::size_t i = 0; i < choices.size(); ++i) {
        if (choices[i].node < 0 || !next[static_cast<std::size_t>(choices[i].node)].stop) return static_cast<int>(i);
    }
    return -1;
}

// A run at the stop with choice `pick` made: a fight's arena begun on stage 5; another's next arena begun there.
void ToFlareArena(test::Harness& h, std::size_t pick, double& t) {
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    ToRouteChoice(h, t);
    const int stop = StopChoiceIndex(h.rc);
    REQUIRE(stop >= 0);
    REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(stop), t).ok());
    REQUIRE(h.rc.ChooseStop(pick, false, t).ok());
    REQUIRE(h.rc.phase() == Phase::RouteSelection);
    if (pick != 0) REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(ArenaChoiceIndex(h.rc)), t).ok());
    h.rc.SetMapStage(5);
    REQUIRE(h.rc.BeginArena(t).ok());
}

int OfferIndex(const RunController& rc, RewardKind kind) {
    const auto& offer = rc.state().reward_offer;
    for (std::size_t i = 0; i < offer.size(); ++i) {
        if (offer[i].kind == kind) return static_cast<int>(i);
    }
    return -1;
}

// The crate's pick on offer: a gun upgrade, the perk, a rare item of the crate's.
void CheckCratePick(const RunController& rc) {
    const auto& offer = rc.state().reward_offer;
    REQUIRE(offer.size() == 3);
    CHECK((offer[0].kind == RewardKind::Refine || offer[0].kind == RewardKind::Weapon));
    CHECK(offer[1].kind == RewardKind::Perk);
    CHECK(offer[1].perk_id == "stop_medkit_test");
    CHECK(offer[2].kind == RewardKind::Item);
    CHECK(offer[2].rarity == Rarity::Rare);
    CHECK(((offer[2].item_id == "grenade" && offer[2].item_count == 3) || (offer[2].item_id == "spray" && offer[2].item_count == 2)));
}

std::vector<std::string> LoadErrors(const char* stops) {
    const ContentLoadResult r = Content::LoadFromStrings(FlareSources(stops));
    return r.errors;
}

bool AnyError(const std::vector<std::string>& errors, const std::string& part) {
    return std::any_of(errors.begin(), errors.end(), [&](const std::string& e) { return e.find(part) != std::string::npos; });
}

bool Same(const std::array<double, 3>& a, const std::array<double, 3>& b) {
    return std::abs(a[0] - b[0]) < 0.01 && std::abs(a[1] - b[1]) < 0.01 && std::abs(a[2] - b[2]) < 0.01;
}

}  // namespace

TEST_CASE("the shipped Signal Flare: a 45 s hold on Missile Area for the crate, the crate next arena, the Majini blinded", "[stops][flare]") {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : shipped.errors) UNSCOPED_INFO(e);
    REQUIRE(shipped.ok());
    const StopsConfig& stops = shipped.content->stops();
    REQUIRE(stops.stops.size() > 19);
    const StopDef& s = stops.stops[19];  // appended 20th (the online wire names a stop by its place; The Executioner's Promise came after it)
    REQUIRE(s.id == "flare");
    CHECK(s.title == "The Signal Flare");
    CHECK(s.arenas_after == 1);  // the crate's arena is never the run's last: its pick comes after its reward
    const MapDef* picture = shipped.content->FindMapByStage(s.map);
    REQUIRE(picture != nullptr);
    CHECK(picture->name == "Missile Area");
    REQUIRE(s.choices.size() == 3);
    const StopChoice& light = s.choices[0];
    CHECK(light.win.next.fight == "hold");
    CHECK(light.win.next.hold_seconds == Catch::Approx(45.0));  // "Kept as drawn, with a 45 s hold"
    CHECK(light.win.next.map == s.map);
    CHECK(light.fight_win.crate);  // "pick 1 of 3 from the crate"
    CHECK(s.choices[1].win.next.crate);
    CHECK(s.choices[1].win.next.fight.empty());
    CHECK(s.choices[2].win.next.blind_seconds == Catch::Approx(5.0));
    for (const StopChoice& c : s.choices) CHECK(c.chance == 1.0);
    // The crate: "a gun upgrade, full health plus 25 max health for the run, or a rare item".
    REQUIRE(stops.crate.perk == "stop_field_medkit");
    const PerkDef* medkit = shipped.content->FindPerk(stops.crate.perk);
    REQUIRE(medkit != nullptr);
    CHECK(medkit->name == "Field Medkit");
    CHECK(medkit->run_only);
    CHECK(medkit->stop_prize);  // never a random stop perk: only the crate offers it
    CHECK(medkit->heal_on_take == Catch::Approx(1.0));
    REQUIRE(medkit->effects.size() == 1);
    CHECK(medkit->effects[0].kind == EffectKind::MaxHealthMult);
    CHECK(medkit->effects[0].params.value == Catch::Approx(0.25));
    REQUIRE_FALSE(stops.crate.items.empty());
    for (const auto& [id, count] : stops.crate.items) {
        INFO(id);
        const EquipmentDef* e = shipped.content->loadouts().FindEquipment(id);
        REQUIRE(e != nullptr);
        CHECK(e->Offerable());
        CHECK(count > e->bundle - 1);  // at least a shop bundle: a rare one
    }
    CHECK(StopOnlineGap(*shipped.content, s).empty());  // online too since 2026-12-22 (card E; test_online_stop_fights.cpp)
}

TEST_CASE("Light it: on its map, the ring at the middle, a clock that runs only while held, the crate's pick", "[stops][flare]") {
    test::Harness h(test::Load(FlareSources()));
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    double t = 0.0;
    ToRouteChoice(h, t);
    REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(StopChoiceIndex(h.rc)), t).ok());
    REQUIRE(h.rc.ChooseStop(0, false, t).ok());
    CHECK(h.rc.PlannedMapKey() == 5);
    CHECK(h.rc.state().stop_next.fight == "hold");
    CHECK(h.rc.state().stop_next.hold_seconds == Catch::Approx(45.0));
    RunState back;
    REQUIRE(ParseRunResume(SerializeRunResume(h.rc.state()), back).ok());
    CHECK(back.stop_next.fight == "hold");
    CHECK(back.stop_next.hold_seconds == Catch::Approx(45.0));

    h.rc.SetMapStage(5);
    REQUIRE(h.rc.BeginArena(t).ok());
    const auto ring = h.rc.HoldRing();
    REQUIRE(ring.has_value());
    CHECK(Same(*ring, {2000.0, 0.0, 2000.0}));  // the chest spot nearest the map's middle
    REQUIRE(h.rc.director() != nullptr);
    for (const auto& chest : h.rc.director()->chests()) CHECK_FALSE(Same(chest, *ring));  // no chest in the ring
    CHECK_FALSE(h.rc.StopCrateSpot().has_value());

    // Nobody in the ring: the clock waits, however long the arena runs.
    REQUIRE(h.rc.ArenaTimeLeft(t + 30.0).has_value());
    CHECK(*h.rc.ArenaTimeLeft(t + 30.0) == Catch::Approx(45.0));
    CHECK(h.rc.ArenaTimeLeft(t + 300.0).value_or(0.0) == Catch::Approx(45.0));
    for (int i = 0; i < 40; ++i) h.rc.NoteHold(0.25);
    CHECK(h.rc.HeldSeconds() == Catch::Approx(10.0));
    CHECK(*h.rc.ArenaTimeLeft(t + 300.0) == Catch::Approx(35.0));
    h.rc.NoteHold(30.0);  // a hitch: a second at most
    CHECK(h.rc.HeldSeconds() == Catch::Approx(11.0));
    h.rc.NoteHold(-5.0);
    CHECK(h.rc.HeldSeconds() == Catch::Approx(11.0));
    CHECK(h.rc.CompleteArena(t + 300.0).code() == ErrorCode::ArenaNotComplete);
    for (int i = 0; i < 40; ++i) h.rc.NoteHold(1.0);
    CHECK(h.rc.HeldSeconds() == Catch::Approx(45.0));
    CHECK(h.rc.ArenaTimeUp(t + 300.0));
    const Result<ArenaResult> done = h.rc.CompleteArena(t + 300.0);
    REQUIRE(done.ok());
    CHECK(done->stop_title == "The Flare");
    CHECK(done->hold_seconds == Catch::Approx(45.0));
    CHECK(done->held == Catch::Approx(45.0));
    CHECK_FALSE(done->crate);

    // Its prize: the crate's pick in place of the reward, not rerolled, a run-only perk in it.
    REQUIRE(h.rc.ContinueToRewards().ok());
    CheckCratePick(h.rc);
    CHECK(h.rc.Snapshot(t + 301.0).crate_pick);
    CHECK(h.rc.RerollReward().code == ErrorCode::WrongPhase);
    const int perk = OfferIndex(h.rc, RewardKind::Perk);
    REQUIRE(perk >= 0);
    (void)h.rc.ConsumeHealRequests();
    REQUIRE(h.rc.ChooseReward(static_cast<std::size_t>(perk)).ok());
    CHECK(h.rc.state().perks.count("stop_medkit_test") == 1);
    const std::vector<HealRequest> heals = h.rc.ConsumeHealRequests();
    CHECK(std::any_of(heals.begin(), heals.end(), [](const HealRequest& r) { return r.source == "stop_medkit_test" && r.fraction_of_max == 1.0; }));
    CHECK(h.rc.PerkEffectSum(EffectKind::MaxHealthMult, &EffectParams::value) == Catch::Approx(0.25));
    CHECK(h.rc.phase() == Phase::Shop);  // a fight's pick: the shop after it
    CHECK(h.rc.state().crate_picking == 0);
    CHECK_FALSE(h.rc.Snapshot(t + 302.0).crate_pick);
}

TEST_CASE("Light it: an arena ended early from the RUN card never held its ring: no crate", "[stops][flare]") {
    test::Harness h(test::Load(FlareSources()));
    double t = 0.0;
    ToFlareArena(h, 0, t);
    REQUIRE(h.rc.HoldRing().has_value());
    for (int i = 0; i < 20; ++i) h.rc.NoteHold(1.0);
    const Result<ArenaResult> cut = h.rc.CompleteArena(t + 60.0, ArenaEnd::Cut);
    REQUIRE(cut.ok());
    CHECK(cut->held == Catch::Approx(20.0));
    REQUIRE(h.rc.ContinueToRewards().ok());
    CHECK(h.rc.state().crate_picking == 0);
    const int cutPerk = OfferIndex(h.rc, RewardKind::Perk);
    const bool medkitOffered =
        cutPerk >= 0 && h.rc.state().reward_offer[static_cast<std::size_t>(cutPerk)].perk_id == "stop_medkit_test";
    CHECK_FALSE(medkitOffered);
    CHECK_FALSE(h.rc.Snapshot(t + 61.0).crate_pick);
}

TEST_CASE("Throw it and run: the crate at a free chest spot of the next arena, an elite on it, its pick after the reward", "[stops][flare]") {
    test::Harness h(test::Load(FlareSources()));
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    double t = 0.0;
    ToRouteChoice(h, t);
    REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(StopChoiceIndex(h.rc)), t).ok());
    REQUIRE(h.rc.ChooseStop(1, false, t).ok());
    CHECK(h.rc.state().stop_next.crate);
    CHECK(h.rc.state().stop_next.fight.empty());
    RunState back;
    REQUIRE(ParseRunResume(SerializeRunResume(h.rc.state()), back).ok());
    CHECK(back.stop_next.crate);
    REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(ArenaChoiceIndex(h.rc)), t).ok());
    h.rc.SetMapStage(5);
    REQUIRE(h.rc.BeginArena(t).ok());
    CHECK_FALSE(h.rc.HoldRing().has_value());
    CHECK_FALSE(h.rc.ArenaTimeLeft(t + 5.0).has_value());  // a normal arena: no clock
    const auto spot = h.rc.StopCrateSpot();
    REQUIRE(spot.has_value());
    const std::vector<std::array<double, 3>> chests = {{2000, 0, 2000}, {200, 0, 3900}, {3900, 0, 200}};
    CHECK(std::any_of(chests.begin(), chests.end(), [&](const auto& c) { return Same(c, *spot); }));
    for (const auto& chest : h.rc.director()->chests()) CHECK_FALSE(Same(chest, *spot));  // a spot of its own

    // The guard: the arena's first spawn, the map's most common enemy (not its special), an elite though elites are locked,
    // at the spawn point nearest the crate. A failed spawn tries again, 2 s later (not in the next frames).
    const std::vector<std::array<double, 3>> points = {{0, 0, 0}, {4000, 0, 0}, {0, 0, 4000}, {4000, 0, 4000}, {2100, 0, 2100}};
    std::array<double, 3> nearest = points[0];
    for (const auto& p : points) {
        const auto d = [&](const std::array<double, 3>& q) { return (q[0] - (*spot)[0]) * (q[0] - (*spot)[0]) + (q[2] - (*spot)[2]) * (q[2] - (*spot)[2]); };
        if (d(p) < d(nearest)) nearest = p;
    }
    const std::array<double, 3> far{90000.0, 0.0, 90000.0};
    std::vector<SpawnRequest> first = h.rc.DirectorTick(t + 0.1, far);
    REQUIRE_FALSE(first.empty());
    CHECK(first[0].unit_class == "uEm10");
    CHECK(first[0].elite == "vampiric");
    CHECK(Same(first[0].pos, nearest));
    for (std::size_t i = 1; i < first.size(); ++i) CHECK(first[i].elite.empty());  // the others are not elites (locked)
    h.rc.DirectorSpawnFailed(first[0].ticket);
    for (std::size_t i = 1; i < first.size(); ++i) h.rc.DirectorSpawned(first[i].ticket, "m" + std::to_string(i));
    for (const SpawnRequest& r : h.rc.DirectorTick(t + 0.2, far)) CHECK(r.elite.empty());
    for (const SpawnRequest& r : h.rc.DirectorTick(t + 1.5, far)) CHECK(r.elite.empty());
    const std::vector<SpawnRequest> again = h.rc.DirectorTick(t + 2.2, far);
    REQUIRE_FALSE(again.empty());
    CHECK(again[0].elite == "vampiric");
    CHECK(Same(again[0].pos, nearest));

    // Broken open: once.
    CHECK(h.rc.TakeStopCrate());
    CHECK_FALSE(h.rc.TakeStopCrate());
    CHECK_FALSE(h.rc.StopCrateSpot().has_value());
    const Result<ArenaResult> done = h.rc.CompleteArena(t + 60.0, ArenaEnd::Cut);  // taken is taken, an arena cut short too
    REQUIRE(done.ok());
    CHECK(done->crate);
    CHECK(done->crate_taken);
    REQUIRE(h.rc.ContinueToRewards().ok());
    CHECK(h.rc.state().crate_picking == 0);  // the reward first
    CHECK_FALSE(h.rc.Snapshot(t + 61.0).crate_pick);
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.phase() == Phase::RewardSelection);  // then the crate's pick, before the shop
    CHECK_FALSE(h.rc.state().reward_chosen);
    CheckCratePick(h.rc);
    CHECK(h.rc.Snapshot(t + 62.0).crate_pick);
    CHECK(h.rc.RerollReward().code == ErrorCode::WrongPhase);
    // A save on the crate's pick comes back to it.
    RunState saved;
    REQUIRE(ParseRunResume(SerializeRunResume(h.rc.state()), saved).ok());
    CHECK(saved.crate_picking == 1);
    CHECK(saved.crate_owed == 0);
    CHECK(saved.reward_offer.size() == 3);
    const ArenaResult& r = saved.results.back();
    CHECK(r.crate);
    CHECK(r.crate_taken);
    const int item = OfferIndex(h.rc, RewardKind::Item);
    REQUIRE(item >= 0);
    REQUIRE(h.rc.ChooseReward(static_cast<std::size_t>(item)).ok());
    CHECK(h.rc.phase() == Phase::Shop);
    CHECK(h.rc.state().crate_picking == 0);
    CHECK(h.rc.state().crate_owed == 0);
}

TEST_CASE("Throw it and run: a crate nobody broke open gives no pick; a save in the arena keeps it owed", "[stops][flare]") {
    test::Harness h(test::Load(FlareSources()));
    double t = 0.0;
    ToFlareArena(h, 1, t);
    REQUIRE(h.rc.StopCrateSpot().has_value());
    const Result<ArenaResult> done = h.rc.CompleteArena(t + 60.0, ArenaEnd::Cut);
    REQUIRE(done.ok());
    CHECK(done->crate);
    CHECK_FALSE(done->crate_taken);
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    CHECK(h.rc.phase() == Phase::Shop);

    // Taken, then the run saved before its reward: still owed after a load.
    test::Harness w(test::Load(FlareSources()));
    double u = 0.0;
    ToFlareArena(w, 1, u);
    REQUIRE(w.rc.TakeStopCrate());
    REQUIRE(w.rc.CompleteArena(u + 60.0, ArenaEnd::Cut).ok());
    RunState saved;
    REQUIRE(ParseRunResume(SerializeRunResume(w.rc.state()), saved).ok());
    CHECK(saved.crate_owed == 1);
}

TEST_CASE("Keep it: the next arena is marked for its blinding; the save keeps it", "[stops][flare]") {
    test::Harness h(test::Load(FlareSources()));
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    double t = 0.0;
    ToRouteChoice(h, t);
    REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(StopChoiceIndex(h.rc)), t).ok());
    REQUIRE(h.rc.ChooseStop(2, false, t).ok());
    CHECK(h.rc.state().stop_next.blind_seconds == Catch::Approx(5.0));
    RunState back;
    REQUIRE(ParseRunResume(SerializeRunResume(h.rc.state()), back).ok());
    CHECK(back.stop_next.blind_seconds == Catch::Approx(5.0));
    REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(ArenaChoiceIndex(h.rc)), t).ok());
    h.rc.SetMapStage(5);
    REQUIRE(h.rc.BeginArena(t).ok());
    REQUIRE(h.rc.ArenaStopMods() != nullptr);
    CHECK(h.rc.ArenaStopMods()->blind_seconds == Catch::Approx(5.0));
    CHECK_FALSE(h.rc.StopCrateSpot().has_value());
    CHECK(h.rc.state().stop_next.blind_seconds == 0.0);  // taken by the arena
}

TEST_CASE("the flare's loader checks: a hold's clock, its ring, the crate's config, the next arena's fields", "[stops][flare]") {
    CHECK(LoadErrors(kFlareStops).empty());
    const auto with = [](const std::string& next, const std::string& crate = R"("crate": {"perk": "stop_medkit_test", "items": [["grenade", 3]]},)") {
        static std::string text;
        text = R"({"schema_version": 1, "enabled": true, )" + crate + R"( "stops": [{"id": "x", "kind": "T", "title": "X", "scene": "S.",
          "choices": [{"label": "Go", "win": {"next": )" + next + R"(, "text": "Go."}, "fight_win": {"crate": true, "text": "Won."}},
                      {"label": "No", "win": {"text": "No."}}]}]})";
        return text.c_str();
    };
    CHECK(AnyError(LoadErrors(with(R"({"fight": "hold", "map": 5})")), "a hold fight needs 'hold_seconds'"));
    CHECK(AnyError(LoadErrors(with(R"({"hold_seconds": 45})")), "a hold fight needs 'hold_seconds'"));
    CHECK(AnyError(LoadErrors(with(R"({"fight": "hold", "hold_seconds": 2, "map": 5})")), "hold_seconds"));
    CHECK(AnyError(LoadErrors(with(R"({"fight": "ambush", "time_limit": 30, "ring": [0, 0, 0]})")), "'ring' and 'ring_radius' go with a hold fight"));
    CHECK(AnyError(LoadErrors(with(R"({"fight": "hold", "hold_seconds": 45, "ring": [0, 0]})")), "field 'ring' must be [x, y, z]"));
    CHECK(AnyError(LoadErrors(with(R"({"fight": "ambush", "time_limit": 30, "crate": true})")), "'crate' and 'blind_seconds' are for the next arena"));
    CHECK(AnyError(LoadErrors(with(R"({"fight": "ambush", "time_limit": 30, "blind_seconds": 5})")), "'crate' and 'blind_seconds' are for the next arena"));
    CHECK(AnyError(LoadErrors(with(R"({"blind_seconds": 60})")), "blind_seconds"));
    CHECK(LoadErrors(with(R"({"fight": "hold", "hold_seconds": 45, "ring": [10, 0, 10], "ring_radius": 600})")).empty());
    // The crate's pick needs the crate's config; its perk run-only; its items ones the rewards can give.
    CHECK(AnyError(LoadErrors(with(R"({"crate": true})", "")), "a crate needs stops.json's 'crate'"));
    CHECK(AnyError(LoadErrors(with(R"({"fight": "hold", "hold_seconds": 45})", "")), "a crate needs stops.json's 'crate'"));
    CHECK(AnyError(LoadErrors(with(R"({"crate": true})", R"("crate": {"perk": "stop_tough_x"},)")), "unknown perk"));
    CHECK(AnyError(LoadErrors(with(R"({"crate": true})", R"("crate": {"items": [["herb", 1]]},)")), "is not an item the rewards can give"));
    CHECK(AnyError(LoadErrors(with(R"({"crate": true})", R"("crate": {"items": [["nothing", 1]]},)")), "unknown equipment"));
    CHECK(AnyError(LoadErrors(with(R"({"crate": true})", R"("crate": {"items": [["grenade", 0]]},)")), "count 1..9"));
}

TEST_CASE("the flare online: each of its choices works between two PCs since 2026-12-22 (card E)", "[stops][flare]") {
    const auto content = test::Load(FlareSources());
    const StopDef* s = content->stops().Find("flare");
    REQUIRE(s != nullptr);
    CHECK(StopOnlineGap(*content, *s).empty());
    for (std::size_t i = 0; i < s->choices.size(); ++i) {
        INFO("choice " << i);
        StopDef one = *s;
        one.choices = {s->choices[i]};
        CHECK(StopOnlineGap(*content, one).empty());
    }
    // The hold's map out of the online pool: left out.
    const OnlineLimits assembly{{}, {0}};
    CHECK(StopOnlineGap(*content, *s, &assembly).find("stage 5") != std::string::npos);
    // The crate's perk works between two PCs (its heal on taking it reaches its player in the next arena).
    CHECK(PerkWorksOnline(*content->FindPerk(content->stops().crate.perk)));
}

TEST_CASE("the director's guard: the first spawn at its own spot, an elite, three tries", "[stops][flare][director]") {
    MapDef map;
    map.id = "m";
    map.stage = 1;
    map.max_alive = 1;
    map.min_player_distance = 100;
    map.points = {{0, 0, 0}, {1000, 0, 0}, {0, 0, 1000}};
    MapEnemy e;
    e.unit_class = "uEm10";
    e.weight = 1.0;
    map.roster = {e};
    ArenaThreat threat;
    ArenaThreat::Guard guard;
    guard.enemy = e;
    guard.at = {500, 0, 500};
    guard.elite = "vampiric";
    threat.guard = guard;
    Director d(map, 5, 1, 42, threat);
    double t = 0.0;
    for (int tries = 0; tries < 3; ++tries) {
        INFO(tries);
        const std::vector<SpawnRequest> asked = d.Tick(t, std::nullopt);
        REQUIRE(asked.size() == 1);  // the guard takes the one place
        CHECK(Same(asked[0].pos, guard.at));
        CHECK(asked[0].elite == "vampiric");
        CHECK(asked[0].unit_class == "uEm10");
        d.SpawnFailed(asked[0].ticket);
        CHECK(d.Tick(t + 0.05, std::nullopt).empty());  // not again in the next frame
        t += 10.0;
    }
    // Three failures drop it: the next spawn is a regular one at a map point.
    const std::vector<SpawnRequest> after = d.Tick(t, std::nullopt);
    REQUIRE(after.size() == 1);
    CHECK_FALSE(Same(after[0].pos, guard.at));
    CHECK(after[0].elite.empty());

    // Spawned, it is one of the budget's: its death counts.
    Director once(map, 2, 1, 42, threat);
    const std::vector<SpawnRequest> g = once.Tick(0.0, std::nullopt);
    REQUIRE(g.size() == 1);
    once.Spawned(g[0].ticket, "guard");
    CHECK(once.Died("guard"));
    CHECK(once.dead() == 1);
    CHECK(once.remaining() == 1);
}

TEST_CASE("the flare's adapter rules: the ring, the hold's step, its card and top line, the crate's card and line, the blinding", "[stops][flare]") {
    const flare::Ring ring{{100.0f, 50.0f, 100.0f}, 450.0f};
    const float in[3] = {400.0f, 60.0f, 100.0f};
    const float edge[3] = {100.0f, 50.0f, 549.0f};
    const float out[3] = {600.0f, 50.0f, 100.0f};
    const float below[3] = {100.0f, -400.0f, 100.0f};
    CHECK(flare::InRing(ring, in));
    CHECK(flare::InRing(ring, edge));
    CHECK_FALSE(flare::InRing(ring, out));
    CHECK_FALSE(flare::InRing(ring, below));  // another floor
    const auto points = flare::RingPoints(ring, 24, 5.0f);
    REQUIRE(points.size() == 24);
    for (const auto& p : points) {
        CHECK(std::hypot(p[0] - 100.0f, p[2] - 100.0f) == Catch::Approx(450.0f).margin(0.5));
        CHECK(p[1] == Catch::Approx(55.0f));
    }
    CHECK(flare::HoldStep(0.016, true) == Catch::Approx(0.016));
    CHECK(flare::HoldStep(0.016, false) == 0.0);
    CHECK(flare::HoldStep(3.0, true) == Catch::Approx(flare::kMostStep));  // a hitch or a load
    CHECK(flare::HoldStep(-1.0, true) == 0.0);
    CHECK(flare::Clock(45.0) == "0:45");
    CHECK(flare::Clock(30.2) == "0:31");
    CHECK(flare::Clock(0.0) == "0:00");
    CHECK(flare::Clock(75.0) == "1:15");

    const contract::Card holding = flare::HoldCard("The Signal Flare", 14.0, 45.0, true);
    CHECK(holding.head == "THE SIGNAL FLARE");
    CHECK(holding.status == "IN THE RING   0:31 LEFT");
    CHECK(holding.target == 450);
    CHECK(holding.progress == 140);
    CHECK(holding.state != contract::State::Met);
    const contract::Card waiting = flare::HoldCard("The Signal Flare", 14.0, 45.0, false);
    CHECK(waiting.status == "OUT   THE CLOCK WAITS   0:31");
    const contract::Card full = flare::HoldCard("", 45.0, 45.0, true);
    CHECK(full.head == "THE SIGNAL FLARE");
    CHECK(full.state == contract::State::Met);
    CHECK(flare::HoldTopLine(14.0, 45.0, true) == "HOLD THE RING   0:31");
    CHECK(flare::HoldTopLine(14.0, 45.0, false) == "GET TO THE RING   0:31");

    CHECK(flare::CrateCard("The Signal Flare", flare::Crate::Coming, 0.0f, false).status == "THE CRATE IS COMING DOWN");
    CHECK(flare::CrateCard("The Signal Flare", flare::Crate::Standing, 23.4f, true).status == "AN ELITE GUARDS IT   23 M AWAY");
    CHECK(flare::CrateCard("The Signal Flare", flare::Crate::Standing, 3.0f, false).status == "BREAK IT OPEN   3 M AWAY");
    const contract::Card taken = flare::CrateCard("The Signal Flare", flare::Crate::Taken, 0.0f, false);
    CHECK(taken.state == contract::State::Met);
    const auto took = flare::CrateLine("The Signal Flare", true);
    CHECK(took.label == "THE SIGNAL FLARE   CRATE TAKEN");
    CHECK(took.value == "DONE");
    const auto left = flare::CrateLine("The Signal Flare", false);
    CHECK(left.label == "THE SIGNAL FLARE   CRATE LEFT");
    CHECK(left.value == "MISSED");
    const auto never = flare::CrateLine("The Signal Flare", false, false);  // the game never stood it
    CHECK(never.label == "THE SIGNAL FLARE   CRATE LOST");
    CHECK(never.value == "MISSED");
    CHECK(flare::CrateLine("The Signal Flare", true, false).label == "THE SIGNAL FLARE   CRATE TAKEN");
    const auto held = flare::HoldLine("The Signal Flare", 45.0, 45.0);
    CHECK(held.label == "THE SIGNAL FLARE   RING HELD");
    CHECK(held.value == "DONE");
    const auto lost = flare::HoldLine("The Signal Flare", 44.5, 45.0);
    CHECK(lost.label == "THE SIGNAL FLARE   RING LOST");
    CHECK(lost.value == "MISSED");
    CHECK(flare::HoldLine("", 0.0, 0.0).value == "MISSED");

    // The blinding: the Majini out within 5 s of the arena's first, each kept blind 5 s from its first stun.
    CHECK(flare::Blinds(10.0, 10.0, 5.0));
    CHECK(flare::Blinds(10.0, 14.9, 5.0));
    CHECK_FALSE(flare::Blinds(10.0, 15.1, 5.0));
    CHECK_FALSE(flare::Blinds(-1.0, 10.0, 5.0));  // no enemy seen yet
    CHECK_FALSE(flare::Blinds(10.0, 11.0, 0.0));
    CHECK(flare::KeepBlind(12.0, 16.9, 5.0));
    CHECK_FALSE(flare::KeepBlind(12.0, 17.0, 5.0));
    CHECK_FALSE(flare::KeepBlind(-1.0, 13.0, 5.0));  // never stunned
}
