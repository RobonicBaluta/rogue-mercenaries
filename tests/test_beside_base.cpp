// A unique beside its base gun (the Next Plan's first card; the user, 2026-12-01: "it should be its own gun"; research/beside.md):
// the run holds one gun of each base and of each unique, so the M92F and the Red9 go together, each its own gun; hits and
// kills name which of the two they came from; a sold or lost one leaves alone; the offers bring a unique beside its base; the
// grid keeps two records of one item when they are two of the run's guns. Online runs keep one of each base.
#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "rm/inventory_plan.h"
#include "rm/rewards.h"
#include "test_support.h"

using namespace rm;
using nlohmann::json;

namespace {

// The fixture with Sting (a pistol's unique, 25 percent less damage, a kill loads two back) and Hammer (a shotgun's), each
// offered by `chance`.
ContentSources Sources(double chance) {
    return test::EditFixture([chance](json&, json& weapons, json&, json&, json& economy) {
        // Game items, as the shipped guns have them (the inventory places and checks guns by them).
        for (json& w : weapons["weapons"]) {
            if (w["id"] == "pistol") w["game_item"] = 0x0102;
            if (w["id"] == "shotgun") w["game_item"] = 0x0103;
        }
        weapons["named"] = json::array(
            {{{"id", "sting"}, {"name", "Sting"}, {"base", "pistol"}, {"description", "A kill loads two back."}, {"reload_on_kill", 2},
              {"damage_pct", -25}},
             {{"id", "hammer"}, {"name", "Hammer"}, {"base", "shotgun"}, {"description", "Every hit knocks down."}, {"knockdown", true}}});
        economy["rewards"]["named"] = {{"boss", chance}, {"champion", chance}, {"other", chance}};
    });
}

// The adapter's grid, by gun: each gun given its record, and whatever the test takes away.
struct GunPort final : InventoryPort {
    std::vector<std::string> given;  // the guns GiveWeapon placed, in order
    std::set<std::string> held;      // the guns whose record the grid holds
    int Give(std::int64_t, int count, std::string_view) override { return count; }
    int GiveWeapon(const WeaponInstance& w, std::int64_t, std::string_view) override {
        given.push_back(w.instance_id);
        held.insert(w.instance_id);
        return 1;
    }
    std::optional<bool> Holds(std::int64_t, int) override { return true; }
    std::optional<bool> HoldsWeapon(const WeaponInstance& w, std::int64_t, int) override { return held.count(w.instance_id) > 0; }
};

const WeaponInstance* Named(const RunState& s, std::string_view id) {
    for (const WeaponInstance& w : s.weapons) {
        if (w.named_id == id) return &w;
    }
    return nullptr;
}
const WeaponInstance* Plain(const RunState& s, std::string_view base) {
    for (const WeaponInstance& w : s.weapons) {
        if (w.base_id == base && w.named_id.empty()) return &w;
    }
    return nullptr;
}
int OfBase(const RunState& s, std::string_view base) {
    return static_cast<int>(std::count_if(s.weapons.begin(), s.weapons.end(), [base](const WeaponInstance& w) { return w.base_id == base; }));
}

WeaponInstance MakeNamed(const Content& c, const char* id, const char* instance) {
    Rng rng(1);
    const NamedWeaponDef* n = c.FindNamedWeapon(id);
    REQUIRE(n != nullptr);
    return MakeNamedWeapon(rng, c, Capabilities::All(), *n, instance);
}

// A run of alpha's holding a plain pistol (w_p) and Sting (w_s) beside it.
void StartBeside(test::Harness& h) {
    REQUIRE(h.rc.StartRun("alpha", 11).ok());
    REQUIRE(h.rc.DevGrantWeapon(MakeStartingWeapon("pistol", "w_p")).ok());
    REQUIRE(h.rc.DevGrantWeapon(MakeNamed(h.rc.content(), "sting", "w_s")).ok());
}

}  // namespace

TEST_CASE("a unique joins the run beside its base gun: one gun of each base and of each unique", "[beside]") {
    test::Harness h(test::Load(Sources(0.0)));
    StartBeside(h);
    REQUIRE(h.rc.GunsBesideBase());
    CHECK(OfBase(h.rc.state(), "pistol") == 2);
    REQUIRE(Plain(h.rc.state(), "pistol") != nullptr);
    CHECK(Plain(h.rc.state(), "pistol")->instance_id == "w_p");
    REQUIRE(Named(h.rc.state(), "sting") != nullptr);
    CHECK(Named(h.rc.state(), "sting")->instance_id == "w_s");
    // Another Sting takes the first's place, another plain pistol the plain one's: still two.
    REQUIRE(h.rc.DevGrantWeapon(MakeNamed(h.rc.content(), "sting", "w_s2")).ok());
    REQUIRE(h.rc.DevGrantWeapon(MakeStartingWeapon("pistol", "w_p2")).ok());
    CHECK(OfBase(h.rc.state(), "pistol") == 2);
    CHECK(Named(h.rc.state(), "sting")->instance_id == "w_s2");
    CHECK(Plain(h.rc.state(), "pistol")->instance_id == "w_p2");
}

TEST_CASE("online a unique still takes its base gun's place (each machine's grid is its own)", "[beside][online]") {
    RunControllerOptions options;
    options.capabilities = Capabilities::All();
    options.online = true;
    RunController rc(test::Load(Sources(0.0)), Profile{}, options);
    REQUIRE(rc.StartRun("alpha", 11).ok());
    CHECK_FALSE(rc.GunsBesideBase());
    REQUIRE(rc.DevGrantWeapon(MakeStartingWeapon("pistol", "w_p")).ok());
    REQUIRE(rc.DevGrantWeapon(MakeNamed(rc.content(), "sting", "w_s")).ok());
    CHECK(OfBase(rc.state(), "pistol") == 1);
    CHECK(Named(rc.state(), "sting") != nullptr);
}

TEST_CASE("a hit and a kill play the gun they name: the unique's own stats, or the plain one's", "[beside]") {
    test::Harness h(test::Load(Sources(0.0)));
    StartBeside(h);
    REQUIRE(h.rc.BeginArena(1.0).ok());
    HitContext hit;
    hit.now = 2.0;
    hit.base_damage = 100.0;
    hit.weapon_id = "pistol";
    hit.is_melee = false;
    hit.weapon_instance_id = "w_s";
    CHECK(h.rc.ComputeOutgoingMultiplier(hit).breakdown.weapon_instance_id == "w_s");
    hit.weapon_instance_id = "w_p";
    CHECK(h.rc.ComputeOutgoingMultiplier(hit).breakdown.weapon_instance_id == "w_p");
    // Not named: the base's plain gun (as an adapter that cannot tell the two apart).
    hit.weapon_instance_id.reset();
    CHECK(h.rc.ComputeOutgoingMultiplier(hit).breakdown.weapon_instance_id == "w_p");
    // Sting's kill reload only for a kill with Sting.
    KillEvent kill;
    kill.now = 3.0;
    kill.by_player = true;
    kill.weapon_id = "pistol";
    kill.weapon_instance_id = "w_s";
    kill.enemy_id = "e1";
    CHECK(h.rc.OnEnemyKilled(kill).refill_rounds == 2);
    kill.weapon_instance_id = "w_p";
    kill.enemy_id = "e2";
    kill.now = 4.0;
    CHECK(h.rc.OnEnemyKilled(kill).refill_rounds == 0);
}

TEST_CASE("a sold gun of the two leaves alone: the one named, else the plain one", "[beside]") {
    const auto content = test::Load(Sources(0.0));
    const std::int64_t pistol = content->FindWeapon("pistol")->game_item;
    {
        test::Harness h(content);
        StartBeside(h);
        REQUIRE(h.rc.DropWeapon(pistol, "sold", "w_s").ok());
        CHECK(Named(h.rc.state(), "sting") == nullptr);
        CHECK(Plain(h.rc.state(), "pistol") != nullptr);
    }
    {
        test::Harness h(content);
        StartBeside(h);
        REQUIRE(h.rc.DropWeapon(pistol, "sold").ok());
        CHECK(Plain(h.rc.state(), "pistol") == nullptr);
        CHECK(Named(h.rc.state(), "sting") != nullptr);
    }
}

TEST_CASE("a gun of the two the grid no longer holds leaves the run; the other stays", "[beside]") {
    test::Harness h(test::Load(Sources(0.0)));
    GunPort port;
    h.rc.SetInventory(&port);
    StartBeside(h);
    for (const WeaponInstance& w : h.rc.state().weapons) port.held.insert(w.instance_id);
    port.held.erase("w_s");  // stored away and sold, say
    test::ClearArena(h.rc, 0.0);
    CHECK(Named(h.rc.state(), "sting") == nullptr);
    CHECK(Plain(h.rc.state(), "pistol") != nullptr);
}

TEST_CASE("a unique is offered beside its base gun the run holds, never one the run holds", "[beside]") {
    // Alpha starts with a pistol or a shotgun: with every offer holding a unique, the one of its own gun's base comes too.
    bool besideOffered = false;
    for (std::uint64_t seed = 1; seed <= 40 && !besideOffered; ++seed) {
        test::Harness h(test::Load(Sources(1.0)));
        REQUIRE(h.rc.StartRun("alpha", seed).ok());
        const std::string started = h.rc.state().loadout.weapon_id;
        test::ClearArena(h.rc, 0.0);
        REQUIRE(h.rc.ContinueToRewards().ok());
        for (const RewardChoice& c : h.rc.state().reward_offer) {
            if (c.weapon.named_id.empty()) continue;
            CHECK(Named(h.rc.state(), c.weapon.named_id) == nullptr);
            if (c.weapon.base_id == started) besideOffered = true;
        }
    }
    CHECK(besideOffered);
    // Holding Sting, no offer holds Sting again.
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        test::Harness h(test::Load(Sources(1.0)));
        REQUIRE(h.rc.StartRun("alpha", seed).ok());
        REQUIRE(h.rc.DevGrantWeapon(MakeNamed(h.rc.content(), "sting", "w_s")).ok());
        test::ClearArena(h.rc, 0.0);
        REQUIRE(h.rc.ContinueToRewards().ok());
        for (const RewardChoice& c : h.rc.state().reward_offer) CHECK(c.weapon.named_id != "sting");
    }
}

TEST_CASE("the offers count a base as held only by its plain gun once uniques go beside it", "[beside]") {
    const auto content = test::Load(Sources(0.0));
    std::vector<WeaponInstance> owned = {MakeNamed(*content, "sting", "w_s")};
    OfferContext ctx;
    ctx.content = content.get();
    ctx.owned_weapons = &owned;
    CHECK(OwnsBase(ctx, "pistol"));  // one of each base
    ctx.beside = true;
    CHECK_FALSE(OwnsBase(ctx, "pistol"));  // Sting alone: a plain pistol can still come
    CHECK(OwnsNamed(ctx, "sting"));
    CHECK_FALSE(OwnsNamed(ctx, "hammer"));
    owned.push_back(MakeStartingWeapon("pistol", "w_p"));
    CHECK(OwnsBase(ctx, "pistol"));
}

TEST_CASE("a reward of a unique places its own record: the port is told which gun", "[beside]") {
    bool chosen = false;
    for (std::uint64_t seed = 1; seed <= 40 && !chosen; ++seed) {
        test::Harness run(test::Load(Sources(1.0)));
        GunPort p;
        run.rc.SetInventory(&p);
        REQUIRE(run.rc.StartRun("alpha", seed).ok());
        for (const WeaponInstance& w : run.rc.state().weapons) p.held.insert(w.instance_id);
        const std::string started = run.rc.state().loadout.weapon_id;
        test::ClearArena(run.rc, 0.0);
        REQUIRE(run.rc.ContinueToRewards().ok());
        const auto& offer = run.rc.state().reward_offer;
        const auto it = std::find_if(offer.begin(), offer.end(),
                                     [&](const RewardChoice& c) { return !c.weapon.named_id.empty() && c.weapon.base_id == started; });
        if (it == offer.end()) continue;
        const std::string instance = it->weapon.instance_id, named = it->weapon.named_id;
        REQUIRE(run.rc.ChooseReward(static_cast<std::size_t>(it - offer.begin())).ok());
        REQUIRE_FALSE(p.given.empty());
        CHECK(p.given.back() == instance);
        CHECK(OfBase(run.rc.state(), started) == 2);
        REQUIRE(Named(run.rc.state(), named) != nullptr);
        CHECK(Named(run.rc.state(), named)->instance_id == instance);
        chosen = true;
    }
    CHECK(chosen);
}

TEST_CASE("the grid keeps two records of one gun when they are two of the run's guns", "[beside][inventory]") {
    constexpr std::uint32_t kPistol = 0x0102, kAmmo = 0x0201;
    const auto gun = [](const char* id, int rounds) { return WantedCell{kPistol, rounds, true, id}; };
    SECTION("a new stage's loadout: the costume's pistol takes one cell, the other is made") {
        std::vector<GridRecord> records = {GridRecord{0, kPistol, 0, 15, true}};
        GridLayout layout{};
        layout[0] = gun("w_p", 15);
        layout[3] = gun("w_s", 10);
        layout[1] = WantedCell{kAmmo, 30, false};
        const GridPlan plan = PlanGrid(records, layout);
        CHECK(plan.surplus.empty());
        CHECK(plan.clear.empty());
        REQUIRE(plan.create.size() == 2);
        const bool madeSting = std::any_of(plan.create.begin(), plan.create.end(),
                                           [](const auto& c) { return c.first == 3 && c.second.gun == "w_s"; });
        CHECK(madeSting);
    }
    SECTION("tagged records go to their own guns' cells") {
        std::vector<GridRecord> records = {GridRecord{0, kPistol, 0, 9, false, "w_s"}, GridRecord{1, kPistol, 4, 15, true, "w_p"}};
        GridLayout layout{};
        layout[0] = gun("w_p", 15);
        layout[4] = gun("w_s", 9);
        const GridPlan plan = PlanGrid(records, layout);
        CHECK(plan.create.empty());
        CHECK(plan.clear.empty());
        // The held plain pistol (handle 1) goes to cell 0 and Sting (handle 0) to cell 4.
        CHECK(std::find(plan.move.begin(), plan.move.end(), std::pair<int, int>{1, 0}) != plan.move.end());
        CHECK(std::find(plan.move.begin(), plan.move.end(), std::pair<int, int>{0, 4}) != plan.move.end());
    }
    SECTION("two cells of the same gun: the second still goes to the storage") {
        GridLayout layout{};
        layout[0] = gun("w_p", 15);
        layout[2] = gun("w_p", 15);
        const GridPlan plan = PlanGrid({}, layout);
        CHECK(plan.surplus.size() == 1);
        CHECK(plan.create.size() == 1);
    }
    SECTION("untagged cells of one gun: one of each, as before") {
        GridLayout layout{};
        layout[0] = WantedCell{kPistol, 15, true};
        layout[2] = WantedCell{kPistol, 15, true};
        const GridPlan plan = PlanGrid({}, layout);
        CHECK(plan.surplus.size() == 1);
    }
}
