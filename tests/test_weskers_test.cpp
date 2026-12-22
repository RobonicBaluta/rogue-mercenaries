// Wesker's Test, a "?" stop (configs/stops.json; the Next Improvements workshop, 2026-12-10, kept as drawn: "Prove him wrong:
// guns put away for the next arena, knife and a flash grenade every 15 s; a new run-only perk, Wesker's Approval (a melee kill
// reloads the gun in your hands)"; "Handguns only: no shotguns, rifles or magnums next arena; 8,000 Naira"; "Hang up: walk
// on"; Ship Deck). The next arena's weapons rule (rm/stops.h StopArenaMods::weapons) taken by its arena, its prize at the clear
// and not for an arena ended early, the save, Wesker's Approval and its stop-only draw, the loader's checks, and the
// adapter's rules (weapons_rule.h): what each rule holds, where held items go back, the flash grenades' clock, the card. And
// that the guns a rule holds are still the run's at the clear (MrPatriot, 2026-12-15: his Thunderclap came back a plain one).
#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "../adapters/re5/src/online_weapons_rule.h"
#include "../adapters/re5/src/weapons_rule.h"
#include "rm/run_resume.h"
#include "rm/stops.h"
#include "test_support.h"

using namespace rm;
using namespace rmre5;

namespace {

// One stop, "test", as the shipped Wesker's Test with smaller numbers: the knife's rule with flash grenades and a perk, the
// handguns' with Naira, a way out.
constexpr const char* kTestStops = R"({"schema_version": 1, "enabled": true, "layer_chance": 1.0, "min_gap": 2,
  "curses": ["curse_test"],
  "stops": [
    {"id": "test", "kind": "TEST", "title": "The Test", "scene": "A voice.",
     "choices": [
       {"label": "Knife", "win": {"next": {"weapons": "knife", "flash_every": 15, "flash_most": 5, "clear_perk": "stop_prize_test"},
                                  "text": "Knife."}},
       {"label": "Handguns", "win": {"next": {"weapons": "handguns", "clear_naira": 700}, "text": "Handguns."}},
       {"label": "Walk on", "win": {"text": "Bye."}}]}
  ]})";

ContentSources TestSources(const char* stops) {
    ContentSources src = test::EditFixture([](nlohmann::json& perks, nlohmann::json&, nlohmann::json&, nlohmann::json&, nlohmann::json& eco) {
        perks["perks"].push_back({{"id", "stop_tough"}, {"name", "Tough"}, {"category", "support"}, {"rarity", "common"}, {"run_only", true},
                                  {"effects", {{{"kind", "incoming_damage_mult"}, {"value", -0.1}}}}});
        perks["perks"].push_back({{"id", "stop_prize_test"}, {"name", "Approval"}, {"category", "support"}, {"rarity", "epic"},
                                  {"run_only", true}, {"stop_prize", true}, {"effects", {{{"kind", "reload_on_melee_kill"}}}}});
        perks["perks"].push_back({{"id", "curse_test"}, {"name", "Shaky"}, {"category", "curse"}, {"rarity", "common"},
                                  {"effects", {{{"kind", "no_crits"}}}}});
        eco["run"]["arena_count"] = 6;
    });
    src.stops = stops;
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

// The first route choice to an arena, not another stop (-1: none).
int ArenaChoiceIndex(const RunController& rc) {
    const auto& layers = rc.state().run_map.layers;
    const auto& next = layers[static_cast<std::size_t>(rc.state().map_layer + 1)];
    const auto& choices = rc.RouteChoices();
    for (std::size_t i = 0; i < choices.size(); ++i) {
        if (choices[i].node < 0 || !next[static_cast<std::size_t>(choices[i].node)].stop) return static_cast<int>(i);
    }
    return -1;
}

// A run at the stop, its choice `pick` made, the next arena begun.
void ToRuleArena(test::Harness& h, std::size_t pick, double& t) {
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    ToRouteChoice(h, t);
    const int stop = StopChoiceIndex(h.rc);
    REQUIRE(stop >= 0);
    REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(stop), t).ok());
    REQUIRE(h.rc.ChooseStop(pick, false, t).ok());
    REQUIRE(h.rc.phase() == Phase::RouteSelection);
    REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(ArenaChoiceIndex(h.rc)), t).ok());
    REQUIRE(h.rc.BeginArena(t).ok());
}

KillOutcome Kill(RunController& rc, double t, bool melee) {
    KillEvent k;
    k.now = t;
    k.by_player = true;
    k.was_melee = melee;
    return rc.OnEnemyKilled(k);
}

// The fixture's stops with guns the inventory can place and Hammer, a shotgun's unique.
ContentSources GunSources() {
    ContentSources src = TestSources(kTestStops);
    nlohmann::json weapons = nlohmann::json::parse(src.weapons);
    for (nlohmann::json& w : weapons["weapons"]) {
        if (w["id"] == "pistol") w["game_item"] = 0x0102;
        if (w["id"] == "shotgun") w["game_item"] = 0x0103;
    }
    weapons["named"] = {{{"id", "hammer"}, {"name", "Hammer"}, {"base", "shotgun"}, {"description", "Every hit knocks down."}, {"knockdown", true}}};
    src.weapons = weapons.dump();
    return src;
}

// The adapter's inventory as mod.cpp's InventoryBridge answers for it (weaponsrule::StillTheirs): the guns in the grid, those a
// weapons rule holds out of it until the clear, and the storage, which keeps no run id (so many records of a base).
struct RulePort final : InventoryPort {
    const RunController* rc = nullptr;
    std::set<std::string> grid;
    std::vector<weaponsrule::HeldItem> held;
    std::map<std::string, int> storage;
    int Give(std::int64_t, int count, std::string_view) override { return count; }
    int GiveWeapon(const WeaponInstance& w, std::int64_t, std::string_view) override {
        grid.insert(w.instance_id);
        return 1;
    }
    std::optional<bool> Holds(std::int64_t, int) override { return true; }
    std::optional<bool> HoldsWeapon(const WeaponInstance& w, std::int64_t, int) override {
        std::vector<std::string> guns, records, away;
        for (const bool plain : {true, false}) {
            for (const WeaponInstance& g : rc->state().weapons) {
                if (g.base_id != w.base_id || g.named_id.empty() != plain) continue;
                guns.push_back(g.instance_id);
                if (grid.count(g.instance_id) > 0) records.push_back(g.instance_id);
            }
        }
        for (const weaponsrule::HeldItem& h : held) away.push_back(h.what.gun);
        const auto stored = storage.find(w.base_id);
        return weaponsrule::StillTheirs(w.instance_id, guns, records, away, stored != storage.end() ? stored->second : 0);
    }
    void Hold(const std::string& gun) {  // the rule takes it out of the grid
        grid.erase(gun);
        weaponsrule::HeldItem h;
        h.cell = static_cast<int>(held.size());
        h.what.id = 0x0103;
        h.what.weapon = true;
        h.what.gun = gun;
        held.push_back(h);
    }
    void GiveBack() {
        for (const weaponsrule::HeldItem& h : held) grid.insert(h.what.gun);
        held.clear();
    }
};

const WeaponInstance* Gun(const RunController& rc, std::string_view instance) {
    for (const WeaponInstance& w : rc.state().weapons) {
        if (w.instance_id == instance) return &w;
    }
    return nullptr;
}

std::vector<std::string> LoadErrors(const char* stops) {
    const ContentLoadResult r = Content::LoadFromStrings(TestSources(stops));
    return r.errors;
}

bool AnyError(const std::vector<std::string>& errors, const std::string& part) {
    return std::any_of(errors.begin(), errors.end(), [&](const std::string& e) { return e.find(part) != std::string::npos; });
}

}  // namespace

TEST_CASE("the shipped Wesker's Test: the knife's rule and its perk, handguns for 8,000, a way out, Ship Deck behind it", "[stops][wesker_test]") {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : shipped.errors) UNSCOPED_INFO(e);
    REQUIRE(shipped.ok());
    const StopsConfig& stops = shipped.content->stops();
    REQUIRE_FALSE(stops.stops.empty());
    REQUIRE(stops.stops.size() > 18);
    const StopDef& s = stops.stops[18];  // appended 19th (the online wire names a stop by its place)
    REQUIRE(s.id == "wesker");
    CHECK(s.title == "Wesker's Test");
    const MapDef* picture = shipped.content->FindMapByStage(s.map);
    REQUIRE(picture != nullptr);
    CHECK(picture->name == "Ship Deck");
    REQUIRE(s.choices.size() == 3);
    const StopArenaMods& prove = s.choices[0].win.next;
    CHECK(prove.weapons == "knife");
    CHECK(prove.flash_every == Catch::Approx(15.0));  // "a flash every 15 s"
    CHECK(prove.flash_most > 0);
    CHECK(prove.clear_perk == "stop_weskers_approval");
    CHECK(prove.fight.empty());  // the next arena, not a fight of its own
    const StopArenaMods& handguns = s.choices[1].win.next;
    CHECK(handguns.weapons == "handguns");
    CHECK(handguns.clear_naira == 8000);
    CHECK(handguns.flash_every == 0.0);
    CHECK_FALSE(s.choices[2].win.next.Any());  // Hang up: walk on
    for (const StopChoice& c : s.choices) CHECK(c.chance == 1.0);  // no roll: the rule is the risk
    const PerkDef* approval = shipped.content->FindPerk("stop_weskers_approval");
    REQUIRE(approval != nullptr);
    CHECK(approval->name == "Wesker's Approval");
    CHECK(approval->run_only);
    CHECK(approval->stop_prize);
    REQUIRE(approval->effects.size() == 1);
    CHECK(approval->effects[0].kind == EffectKind::ReloadOnMeleeKill);
    // Online since 2026-12-22 (card E): the same rules, the guns kept in the bag (its online text says so), Wesker's Approval
    // for both (a melee kill is told apart online).
    CHECK(StopOnlineGap(*shipped.content, s).empty());
    CHECK(PerkWorksOnline(*approval));
    const StopDef online = OnlineVersion(s);
    REQUIRE(online.choices.size() == 3);
    for (std::size_t i = 0; i < 2; ++i) {
        INFO("choice " << i);
        CHECK(online.choices[i].label == s.choices[i].label);
        CHECK(online.choices[i].win.next.weapons == s.choices[i].win.next.weapons);
        CHECK(online.choices[i].win.next.flash_every == s.choices[i].win.next.flash_every);
        CHECK(online.choices[i].win.next.flash_most == s.choices[i].win.next.flash_most);
        CHECK(online.choices[i].win.next.clear_naira == s.choices[i].win.next.clear_naira);
        CHECK(online.choices[i].win.next.clear_perk == s.choices[i].win.next.clear_perk);
        CHECK(online.choices[i].win.text.find("stay in your bag") != std::string::npos);
    }
    // The online card's and stage end's terms from the stops (online_rule::OnlineTerms): by the rule, the stop's own.
    const auto name = [&](const std::string& id) { return shipped.content->FindPerk(id)->name; };
    const weaponsrule::Terms knife = rmre5::online_rule::OnlineTerms(stops, weaponsrule::Rule::Knife, name);
    CHECK(knife.rule == weaponsrule::Rule::Knife);
    CHECK(knife.kept);
    CHECK(knife.title == "Wesker's Test");
    CHECK(knife.perk == "Wesker's Approval");
    CHECK(knife.naira == 0);
    CHECK(knife.flash_every == Catch::Approx(15.0));
    CHECK(knife.flash_most == prove.flash_most);
    const weaponsrule::Terms hand = rmre5::online_rule::OnlineTerms(stops, weaponsrule::Rule::Handguns, name);
    CHECK(hand.naira == 8000);
    CHECK(hand.perk.empty());
    CHECK(hand.flash_every == 0.0);
    CHECK(rmre5::online_rule::OnlineTerms(stops, weaponsrule::Rule::None, name).title.empty());
    // The wire's byte both ways.
    for (const auto r : {weaponsrule::Rule::None, weaponsrule::Rule::Knife, weaponsrule::Rule::Handguns})
        CHECK(rmre5::online_rule::FromWire(rmre5::online_rule::Wire(r)) == r);
    CHECK(rmre5::online_rule::Wire(weaponsrule::Rule::Knife) == 1);
    CHECK(rmre5::online_rule::Wire(weaponsrule::Rule::Handguns) == 2);
    CHECK(rmre5::online_rule::FromWire(3) == weaponsrule::Rule::None);
}

TEST_CASE("a weapons rule: the next arena takes it, its clear pays the perk, the save keeps it", "[stops][wesker_test]") {
    test::Harness h(test::Load(TestSources(kTestStops)));
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    double t = 0.0;
    ToRouteChoice(h, t);
    REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(StopChoiceIndex(h.rc)), t).ok());
    REQUIRE(h.rc.ChooseStop(0, false, t).ok());
    const StopArenaMods& next = h.rc.state().stop_next;
    CHECK(next.weapons == "knife");
    CHECK(next.flash_every == Catch::Approx(15.0));
    CHECK(next.flash_most == 5);
    CHECK(next.clear_perk == "stop_prize_test");
    CHECK(next.rule_stop == "test");
    CHECK(h.rc.state().perks.count("stop_prize_test") == 0);  // earned at the clear, not now

    // A save between the stop and the arena keeps the rule.
    RunState back;
    REQUIRE(ParseRunResume(SerializeRunResume(h.rc.state()), back).ok());
    CHECK(back.stop_next.weapons == "knife");
    CHECK(back.stop_next.flash_every == Catch::Approx(15.0));
    CHECK(back.stop_next.flash_most == 5);
    CHECK(back.stop_next.clear_perk == "stop_prize_test");
    CHECK(back.stop_next.rule_stop == "test");

    REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(ArenaChoiceIndex(h.rc)), t).ok());
    REQUIRE(h.rc.BeginArena(t).ok());
    REQUIRE(h.rc.ArenaStopMods() != nullptr);
    CHECK(h.rc.ArenaStopMods()->weapons == "knife");
    CHECK(h.rc.state().stop_next.weapons.empty());  // taken by the arena
    CHECK_FALSE(h.rc.ArenaTimeLeft(t + 5.0).has_value());  // a normal arena: no clock
    test::KillN(h.rc, h.rc.RemainingEnemies(), t + 1.0);
    const Result<ArenaResult> done = h.rc.CompleteArena(t + 60.0);
    REQUIRE(done.ok());
    CHECK(done->rule == "knife");
    CHECK(done->rule_stop == "test");
    CHECK(done->rule_done);
    CHECK(done->rule_perk == "stop_prize_test");
    CHECK(h.rc.state().perks.count("stop_prize_test") == 1);
    CHECK(h.rc.ArenaStopMods() == nullptr);  // over: the adapter gives the guns back

    // The stage's end reads the result from the save too.
    RunState saved;
    REQUIRE(ParseRunResume(SerializeRunResume(h.rc.state()), saved).ok());
    const ArenaResult& r = saved.results.back();
    CHECK(r.rule == "knife");
    CHECK(r.rule_stop == "test");
    CHECK(r.rule_done);
    CHECK(r.rule_perk == "stop_prize_test");
}

TEST_CASE("a weapons rule: handguns pay their Naira at the clear; an arena ended early pays nothing", "[stops][wesker_test]") {
    test::Harness h(test::Load(TestSources(kTestStops)));
    double t = 0.0;
    ToRuleArena(h, 1, t);
    CHECK(h.rc.ArenaStopMods()->weapons == "handguns");
    test::KillN(h.rc, h.rc.RemainingEnemies(), t + 1.0);
    const std::int64_t before = h.rc.state().supplies.balance();
    const Result<ArenaResult> done = h.rc.CompleteArena(t + 60.0);
    REQUIRE(done.ok());
    CHECK(done->rule == "handguns");
    CHECK(done->rule_done);
    CHECK(done->rule_naira == 700);
    CHECK(h.rc.state().supplies.balance() >= before + 700);

    // END THIS ARENA from the RUN card: the rule's arena ends, no prize.
    test::Harness c(test::Load(TestSources(kTestStops)));
    double u = 0.0;
    ToRuleArena(c, 0, u);
    test::KillN(c.rc, 1, u + 1.0);
    const Result<ArenaResult> cut = c.rc.CompleteArena(u + 20.0, ArenaEnd::Cut);
    REQUIRE(cut.ok());
    CHECK(cut->rule == "knife");
    CHECK_FALSE(cut->rule_done);
    CHECK(cut->rule_perk.empty());
    CHECK(c.rc.state().perks.count("stop_prize_test") == 0);

    // Hang up: nothing on the next arena.
    test::Harness w(test::Load(TestSources(kTestStops)));
    double v = 0.0;
    ToRuleArena(w, 2, v);
    CHECK(w.rc.ArenaStopMods() != nullptr);
    CHECK(w.rc.ArenaStopMods()->weapons.empty());
    test::KillN(w.rc, w.rc.RemainingEnemies(), v + 1.0);
    const Result<ArenaResult> plain = w.rc.CompleteArena(v + 60.0);
    REQUIRE(plain.ok());
    CHECK(plain->rule.empty());
}

TEST_CASE("Wesker's Approval: a melee kill reloads the gun in hand, a gun's kill does not; never drawn at random", "[stops][wesker_test]") {
    test::Harness h(test::Load(TestSources(kTestStops)));
    double t = 0.0;
    ToRuleArena(h, 0, t);
    CHECK_FALSE(Kill(h.rc, t + 1.0, true).melee_reload);  // not yet: earned at the clear
    test::KillN(h.rc, h.rc.RemainingEnemies(), t + 2.0);
    REQUIRE(h.rc.CompleteArena(t + 60.0).ok());
    REQUIRE(h.rc.state().perks.count("stop_prize_test") == 1);
    CHECK(h.rc.HasPerkEffect(EffectKind::ReloadOnMeleeKill));
    t += 100.0;
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    const int arena = ArenaChoiceIndex(h.rc);
    REQUIRE(arena >= 0);
    REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(arena), t).ok());
    REQUIRE(h.rc.BeginArena(t).ok());
    CHECK(Kill(h.rc, t + 1.0, true).melee_reload);
    CHECK_FALSE(Kill(h.rc, t + 2.0, false).melee_reload);
    CHECK_FALSE(test::KillN(h.rc, 1, t + 3.0).melee_reload);  // not known as melee: not one

    // A run-only perk: only a stop grants it.
    const PerkDef* prize = h.rc.content().FindPerk("stop_prize_test");
    REQUIRE(prize != nullptr);
    CHECK(prize->stop_prize);
    CHECK(CheckPerk(*prize, PerkGateInput{}) == PerkGate::RunOnly);
}

TEST_CASE("a stop's own prize perk is never in a random run-only draw (a merchant's pick)", "[stops][wesker_test]") {
    constexpr const char* kRandom = R"({"schema_version": 1, "enabled": true, "layer_chance": 1.0, "min_gap": 2,
      "curses": ["curse_test"],
      "stops": [
        {"id": "luck", "kind": "GIFT", "title": "Luck", "scene": "A box.",
         "choices": [
           {"label": "A perk", "win": {"perk": "random", "text": "One."}},
           {"label": "A pick of perks", "win": {"perk_offer": 3, "text": "Pick."}},
           {"label": "Walk on", "win": {"text": "Bye."}}]}
      ]})";
    for (std::uint64_t seed = 1; seed <= 16; ++seed) {
        INFO(seed);
        test::Harness h(test::Load(TestSources(kRandom)));
        REQUIRE(h.rc.StartRun("alpha", seed).ok());
        double t = 0.0;
        ToRouteChoice(h, t);
        const int at = StopChoiceIndex(h.rc);
        if (at < 0) continue;
        REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(at), t).ok());
        REQUIRE(h.rc.ChooseStop(0, false, t).ok());
        CHECK(h.rc.state().perks.count("stop_tough") == 1);  // the only other run-only perk
        CHECK(h.rc.state().perks.count("stop_prize_test") == 0);
    }
    test::Harness p(test::Load(TestSources(kRandom)));
    REQUIRE(p.rc.StartRun("alpha", 3).ok());
    double t = 0.0;
    ToRouteChoice(p, t);
    REQUIRE(p.rc.ChooseRoute(static_cast<std::size_t>(StopChoiceIndex(p.rc)), t).ok());
    REQUIRE(p.rc.ChooseStop(1, false, t).ok());
    for (const RewardChoice& c : p.rc.state().reward_offer) CHECK(c.perk_id != "stop_prize_test");
}

TEST_CASE("a weapons rule's fields are checked when stops.json and perks.json load", "[stops][wesker_test]") {
    const auto stopWith = [](const std::string& next) {
        return std::string(R"({"schema_version": 1, "enabled": true, "curses": ["curse_test"], "stops": [
          {"id": "bad", "kind": "TEST", "title": "Bad", "scene": "Bad.", "choices": [
            {"label": "Go", "win": {"next": )") + next + R"(, "text": "Go."}, "fight_win": {"text": "Won."}},
            {"label": "Walk on", "win": {"text": "Bye."}}]}]})";
    };
    CHECK(LoadErrors(kTestStops).empty());
    CHECK(AnyError(LoadErrors(stopWith(R"({"weapons": "rifles"})").c_str()), "'weapons' must be"));
    CHECK(AnyError(LoadErrors(stopWith(R"({"weapons": "knife", "flash_every": 15})").c_str()), "'flash_every' and 'flash_most' go together"));
    CHECK(AnyError(LoadErrors(stopWith(R"({"flash_every": 15, "flash_most": 3})").c_str()), "'flash_every' goes with 'weapons'"));
    CHECK(AnyError(LoadErrors(stopWith(R"({"clear_naira": 500})").c_str()), "go with 'weapons'"));
    CHECK(AnyError(LoadErrors(stopWith(R"({"weapons": "knife", "fight": "ambush", "time_limit": 30})").c_str()), "not a stop's own fight"));
    CHECK(AnyError(LoadErrors(stopWith(R"({"weapons": "knife", "clear_perk": "nobody"})").c_str()), "unknown perk"));
    CHECK(AnyError(LoadErrors(stopWith(R"({"weapons": "knife", "clear_perk": "curse_test"})").c_str()), "not a run-only perk"));
    CHECK(AnyError(LoadErrors(stopWith(R"({"weapons": "knife", "flash_every": 2, "flash_most": 3})").c_str()), "flash_every"));
    // A stop's picture on a map that is not there.
    std::string badMap = kTestStops;
    badMap.replace(badMap.find("\"scene\": \"A voice.\","), 20, "\"scene\": \"A voice.\", \"map\": 4242,");
    CHECK(AnyError(LoadErrors(badMap.c_str()), "its picture names unknown map"));
    // A stop's own prize is a run-only perk.
    ContentSources src = test::EditFixture([](nlohmann::json& perks, nlohmann::json&, nlohmann::json&, nlohmann::json&, nlohmann::json&) {
        perks["perks"].push_back({{"id", "loose_prize"}, {"name", "Loose"}, {"category", "support"}, {"rarity", "rare"}, {"stop_prize", true},
                                  {"effects", {{{"kind", "reload_on_melee_kill"}}}}});
    });
    const ContentLoadResult r = Content::LoadFromStrings(src);
    CHECK(AnyError(r.errors, "'stop_prize' goes with 'run_only'"));
}

// MrPatriot, 2026-12-15 (Discord "Wesker Scammed Me :("): "After his knife-only challenge, instead of giving back the beloved
// Thunderclap, he just gave me a normal Grenade Launcher". His log: at the clear the run dropped every gun nobody held
// (weapon_lost "not_held": a Px4, an M29 and Thunderclap, in one tick) and only then were they given back, as plain guns.
TEST_CASE("the guns a weapons rule holds are still the run's at the clear, level, rarity and unique", "[stops][wesker_test]") {
    for (const ArenaEnd end : {ArenaEnd::Cleared, ArenaEnd::Cut}) {
        INFO((end == ArenaEnd::Cut ? "ended from the RUN card" : "cleared"));
        test::Harness h(test::Load(GunSources()));
        double t = 0.0;
        ToRuleArena(h, 0, t);
        RulePort port;
        port.rc = &h.rc;
        for (const WeaponInstance& w : h.rc.state().weapons) port.grid.insert(w.instance_id);
        h.rc.SetInventory(&port);
        Rng rng(1);
        const NamedWeaponDef* hammer = h.rc.content().FindNamedWeapon("hammer");
        REQUIRE(hammer != nullptr);
        WeaponInstance unique = MakeNamedWeapon(rng, h.rc.content(), Capabilities::All(), *hammer, "w_hammer");
        unique.level = 2;
        const Rarity rarity = unique.rarity;
        REQUIRE(h.rc.DevGrantWeapon(unique).ok());
        REQUIRE(h.rc.DevGrantWeapon(MakeStartingWeapon("pistol", "w_pistol")).ok());
        REQUIRE(h.rc.DevGrantWeapon(MakeStartingWeapon("shotgun", "w_gone")).ok());
        port.Hold("w_hammer");
        port.Hold("w_pistol");
        port.grid.erase("w_gone");  // let go of in the arena: nobody's, and the rule does not hold it
        test::KillN(h.rc, end == ArenaEnd::Cut ? 1 : h.rc.RemainingEnemies(), t + 1.0);
        REQUIRE(h.rc.CompleteArena(t + 60.0, end).ok());
        // The clear asked while the rule still held them.
        REQUIRE(Gun(h.rc, "w_hammer") != nullptr);
        CHECK(Gun(h.rc, "w_hammer")->named_id == "hammer");
        CHECK(Gun(h.rc, "w_hammer")->level == 2);
        CHECK(Gun(h.rc, "w_hammer")->rarity == rarity);
        CHECK(Gun(h.rc, "w_pistol") != nullptr);
        CHECK(Gun(h.rc, "w_gone") == nullptr);
        // Given back: theirs on through the rewards and the shop.
        port.GiveBack();
        REQUIRE(h.rc.ContinueToRewards().ok());
        if (h.rc.phase() == Phase::RewardSelection) REQUIRE(h.rc.ChooseReward(0).ok());
        REQUIRE(h.rc.phase() == Phase::Shop);
        CHECK(Gun(h.rc, "w_hammer") != nullptr);
    }
}

// The second read of that fix: the storage names no gun, so with the plain one held by the rule the stored unique stood for it,
// and left the run.
TEST_CASE("a unique in the storage stays the run's while the rule holds its plain base gun", "[stops][wesker_test]") {
    test::Harness h(test::Load(GunSources()));
    double t = 0.0;
    ToRuleArena(h, 0, t);
    RulePort port;
    port.rc = &h.rc;
    for (const WeaponInstance& w : h.rc.state().weapons) port.grid.insert(w.instance_id);
    h.rc.SetInventory(&port);
    Rng rng(1);
    const NamedWeaponDef* hammer = h.rc.content().FindNamedWeapon("hammer");
    REQUIRE(hammer != nullptr);
    REQUIRE(h.rc.DevGrantWeapon(MakeStartingWeapon("shotgun", "w_plain")).ok());
    REQUIRE(h.rc.DevGrantWeapon(MakeNamedWeapon(rng, h.rc.content(), Capabilities::All(), *hammer, "w_hammer")).ok());
    port.Hold("w_plain");
    port.grid.erase("w_hammer");
    port.storage["shotgun"] = 1;
    test::KillN(h.rc, h.rc.RemainingEnemies(), t + 1.0);
    REQUIRE(h.rc.CompleteArena(t + 60.0).ok());
    CHECK(Gun(h.rc, "w_plain") != nullptr);
    CHECK(Gun(h.rc, "w_hammer") != nullptr);
}

// ---- the adapter's rules (weapons_rule.h) ----------------------------------------------------------------------------------

TEST_CASE("weapons_rule.h: whose gun is it still: the grid's records, the rule's, then the storage's count", "[wesker_test]") {
    using weaponsrule::StillTheirs;
    const std::vector<std::string> one = {"w10"}, two = {"w_p", "w_u"};  // a base's guns, the plain one first
    CHECK(StillTheirs("w10", one, {"w10"}, {}, 0));   // in the grid
    CHECK(StillTheirs("w10", one, {}, {"w1", "w10"}, 0));  // the rule's
    CHECK(StillTheirs("w10", one, {}, {}, 1));        // the storage's
    CHECK_FALSE(StillTheirs("w10", one, {}, {"w1", "w2"}, 0));  // nobody's: another gun held is not it
    CHECK_FALSE(StillTheirs("", one, {}, {""}, 1));
    // A unique and its plain base gun, one record in the storage: the one that is neither in the grid nor the rule's.
    CHECK(StillTheirs("w_u", two, {"w_p"}, {}, 1));
    CHECK(StillTheirs("w_u", two, {}, {"w_p"}, 1));
    CHECK(StillTheirs("w_p", two, {}, {"w_u"}, 1));
    CHECK(StillTheirs("w_p", two, {}, {}, 1));        // neither: the storage's one counts as the plain one
    CHECK_FALSE(StillTheirs("w_u", two, {}, {}, 1));
    CHECK(StillTheirs("w_u", two, {}, {}, 2));
    CHECK_FALSE(StillTheirs("w_u", two, {"w_p"}, {}, 0));
    CHECK_FALSE(StillTheirs("w_u", two, {}, {"w_p"}, 0));
}

TEST_CASE("weapons_rule.h: the knife's rule holds every gun and every thrown item but the flash; handguns' every other gun", "[wesker_test]") {
    using weaponsrule::Held;
    using weaponsrule::Item;
    using weaponsrule::Rule;
    CHECK(weaponsrule::Parse("knife") == Rule::Knife);
    CHECK(weaponsrule::Parse("handguns") == Rule::Handguns);
    CHECK(weaponsrule::Parse("") == Rule::None);
    CHECK(weaponsrule::Parse("rifles") == Rule::None);
    const Item m92{0x0102, true, true};
    const Item shotgun{0x0104, true, false};
    const Item magnum{0x011A, true, false};
    const Item hand{0x0106, false, false}, fire{0x0107, false, false}, flash{0x0108, false, false}, mine{0x010A, false, false};
    const Item spray{0x0304, false, false}, rounds{0x0201, false, false};
    CHECK(Held(Rule::Knife, m92));
    CHECK(Held(Rule::Knife, shotgun));
    CHECK(Held(Rule::Knife, magnum));
    CHECK(Held(Rule::Knife, hand));
    CHECK(Held(Rule::Knife, fire));
    CHECK(Held(Rule::Knife, mine));
    CHECK_FALSE(Held(Rule::Knife, flash));
    CHECK_FALSE(Held(Rule::Knife, spray));
    CHECK_FALSE(Held(Rule::Knife, rounds));
    CHECK_FALSE(Held(Rule::Handguns, m92));
    CHECK(Held(Rule::Handguns, shotgun));
    CHECK(Held(Rule::Handguns, magnum));  // "no shotguns, rifles or magnums"
    CHECK_FALSE(Held(Rule::Handguns, hand));
    CHECK_FALSE(Held(Rule::Handguns, flash));
    CHECK_FALSE(Held(Rule::None, shotgun));
}

TEST_CASE("weapons_rule.h: held items go back to their cells, else free ones, guns before stacks, the rest to the storage", "[wesker_test]") {
    using weaponsrule::Cell;
    using weaponsrule::Grid;
    using weaponsrule::HeldItem;
    const Cell m92{0x0102, 15, "gun_m92", true, 0};
    const Cell shotgun{0x0104, 6, "gun_ithaca", true, 0};
    const Cell grenades{0x0106, 3, "", false, 5};
    const Cell flash{0x0108, 2, "", false, 5};
    const Cell herb{0x0305, 1, "", false, 1};
    const Cell ammo{0x0201, 30, "", false, 50};

    // Their own cells free: each to its own.
    {
        Grid now{};
        now[4] = flash;
        const auto r = weaponsrule::PlanReturn(now, {{0, m92}, {1, shotgun}, {2, grenades}});
        CHECK(r.grid[0].id == 0x0102);
        CHECK(r.grid[0].count == 15);
        CHECK(r.grid[0].gun == "gun_m92");
        CHECK(r.grid[1].id == 0x0104);
        CHECK(r.grid[2].id == 0x0106);
        CHECK(r.grid[2].count == 3);
        CHECK(r.grid[4].id == 0x0108);
        CHECK(r.storage.empty());
    }
    // A picked-up herb in a gun's cell: the gun to the first free one.
    {
        Grid now{};
        now[0] = herb;
        const auto r = weaponsrule::PlanReturn(now, {{0, m92}});
        CHECK(r.grid[0].id == 0x0305);
        CHECK(r.grid[1].id == 0x0102);
        CHECK(r.storage.empty());
    }
    // A full grid: the gun takes its own cell back, its stack to the storage; a held stack tops up its own kind first.
    {
        Grid now{};
        for (int c = 0; c < weaponsrule::kCells; ++c) now[static_cast<std::size_t>(c)] = ammo;
        now[8] = Cell{0x0106, 4, "", false, 5};
        const auto r = weaponsrule::PlanReturn(now, {{3, m92}, {7, grenades}});
        CHECK(r.grid[3].id == 0x0102);
        REQUIRE(r.storage.size() == 2);
        CHECK(r.storage[0].id == 0x0201);  // what the gun put aside
        CHECK(r.grid[8].count == 5);       // one of the three topped up the stack
        CHECK(r.storage[1].id == 0x0106);
        CHECK(r.storage[1].count == 2);    // the other two found no room
    }
    // A full grid of guns: a held gun goes to the storage, never in place of another gun.
    {
        Grid now{};
        for (int c = 0; c < weaponsrule::kCells; ++c) now[static_cast<std::size_t>(c)] = m92;
        const auto r = weaponsrule::PlanReturn(now, {{2, shotgun}});
        CHECK(r.grid[2].id == 0x0102);
        REQUIRE(r.storage.size() == 1);
        CHECK(r.storage[0].id == 0x0104);
    }
    // A gun taken from the hands (no cell known): the first free cell.
    {
        Grid now{};
        now[0] = flash;
        const auto r = weaponsrule::PlanReturn(now, {{-1, shotgun}});
        CHECK(r.grid[1].id == 0x0104);
    }
}

TEST_CASE("weapons_rule.h: a flash grenade at the start, then every 15 s while under the most; full, the clock waits", "[wesker_test]") {
    weaponsrule::FlashClock c;
    CHECK(weaponsrule::FlashDue(c, 0.0, 0, 15.0, 5));  // the arena's start
    CHECK_FALSE(weaponsrule::FlashDue(c, 10.0, 1, 15.0, 5));
    CHECK(weaponsrule::FlashSecondsLeft(c, 15.0) == 5);
    CHECK_FALSE(weaponsrule::FlashDue(c, 0.0, 1, 15.0, 5));  // paused: no time
    CHECK(weaponsrule::FlashDue(c, 5.0, 1, 15.0, 5));
    CHECK(weaponsrule::FlashSecondsLeft(c, 15.0) == 15);
    // Full: the clock stays at its start; a throw brings the next one 15 s later, not at once.
    CHECK_FALSE(weaponsrule::FlashDue(c, 14.0, 5, 15.0, 5));
    CHECK_FALSE(weaponsrule::FlashDue(c, 30.0, 5, 15.0, 5));
    CHECK_FALSE(weaponsrule::FlashDue(c, 0.5, 4, 15.0, 5));
    CHECK_FALSE(weaponsrule::FlashDue(c, 14.0, 4, 15.0, 5));
    CHECK(weaponsrule::FlashDue(c, 0.5, 4, 15.0, 5));
    // Holding the most at the start: none then.
    weaponsrule::FlashClock full;
    CHECK_FALSE(weaponsrule::FlashDue(full, 0.0, 5, 15.0, 5));
    // No flash grenades on the rule: never.
    weaponsrule::FlashClock none;
    CHECK_FALSE(weaponsrule::FlashDue(none, 100.0, 0, 0.0, 0));
}

TEST_CASE("weapons_rule.h: the arena's card and the stage's end in the menu fonts", "[wesker_test]") {
    weaponsrule::Terms knife;
    knife.rule = weaponsrule::Rule::Knife;
    knife.title = "Wesker's Test";
    knife.perk = "Wesker's Approval";
    knife.flash_every = 15.0;
    knife.flash_most = 5;
    weaponsrule::FlashClock clock;
    clock.started = true;
    clock.owed = 6.0;
    const contract::Card card = weaponsrule::Live(knife, clock, 1);
    CHECK(card.head == "WESKERS TEST");
    CHECK(card.goal == "KNIFE AND FLASHES ONLY");
    CHECK(card.pay == "WESKERS APPROVAL");
    CHECK(card.status == "NEXT FLASH 0:09");
    CHECK(card.target == 150);
    CHECK(card.progress == 60);
    CHECK(weaponsrule::Live(knife, clock, 5).status == "FLASH GRENADES FULL");
    CHECK(weaponsrule::Live(knife, clock, 5).target == 0);

    weaponsrule::Terms handguns;
    handguns.rule = weaponsrule::Rule::Handguns;
    handguns.title = "Wesker's Test";
    handguns.naira = 8000;
    const contract::Card h = weaponsrule::Live(handguns, {}, 0);
    CHECK(h.goal == "HANDGUNS ONLY");
    CHECK(h.pay == "+" + NairaText(8000));
    CHECK(h.status == "YOUR GUNS COME BACK AT THE CLEAR");
    CHECK(contract::Live(contract::Terms{"no_hit"}, 0, 0).head == "CONTRACT");  // the contract's own card unchanged

    const weaponsrule::End passed = weaponsrule::Settle(knife, true);
    CHECK(passed.label == "WESKERS TEST PASSED");
    CHECK(passed.sub == "Knife and flash grenades only. Your guns are back. Weskers Approval is yours.");
    const auto line = weaponsrule::ClearLine(passed);
    CHECK(line.value == "DONE");
    const weaponsrule::End paid = weaponsrule::Settle(handguns, true);
    CHECK(paid.naira == 8000);
    CHECK(weaponsrule::ClearLine(paid).number == 8000);
    CHECK(weaponsrule::ClearLine(paid).naira);
    const weaponsrule::End failed = weaponsrule::Settle(handguns, false);
    CHECK(failed.label == "WESKERS TEST FAILED");
    CHECK(failed.naira == 0);
    CHECK(weaponsrule::ClearLine(failed).value == "FAILED");
    for (const std::string& s : {card.head, card.goal, card.status, passed.label, passed.sub, failed.sub}) {
        CHECK(s.find('\'') == std::string::npos);
        CHECK((s.find(':') == std::string::npos || s == card.status));  // the HUD's clock has its colon
    }
    // Online (Terms::kept, 2026-12-22): the guns never left the bag, so nothing says they come back.
    weaponsrule::Terms keptHand = handguns;
    keptHand.kept = true;
    CHECK(weaponsrule::Live(keptHand, {}, 0).status == "YOUR OTHER GUNS STAY IN THE BAG");
    weaponsrule::Terms keptKnife = knife;
    keptKnife.kept = true;
    CHECK(weaponsrule::Live(keptKnife, clock, 1).status == "NEXT FLASH 0:09");  // the flash clock as solo's
    CHECK(weaponsrule::Settle(keptKnife, true).sub == "Knife and flash grenades only. Weskers Approval is yours.");
    CHECK(weaponsrule::Settle(keptHand, true).sub == "Handguns only.");
    CHECK(weaponsrule::Settle(keptHand, false).sub == "The arena was ended early. No prize.");
    CHECK(weaponsrule::Settle(keptHand, true).label == "WESKERS TEST PASSED");
    for (const std::string& s : {weaponsrule::Live(keptHand, {}, 0).status, weaponsrule::Settle(keptHand, false).sub})
        CHECK(s.find('\'') == std::string::npos);
}
