// MrPatriot's perks (Discord #suggestions "Perk Ideas:", 2026-12-11; the Perk ideas workshop, 2026-12-14: "run-only perks
// found at the ? stops", his names kept): Lazy Killer's chain ("6 s, as written"), The Merchant's sales ("we can make a perk
// that sells stuff at 75%"; every other sale stays the half), Dog Whisperer's beasts ("x1.5 on every beast") and Unionized's
// bosses and champions, each a x1.5 of its own beside the other damage perks. The loader's checks, the shipped four, and the online pools
// (Lazy Killer and The Merchant stay solo and split screen).
#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "rm/shop.h"
#include "rm/stops.h"
#include "test_support.h"

using namespace rm;

namespace {

nlohmann::json Perk(const char* id, nlohmann::json effect) {
    return {{"id", id}, {"name", id}, {"category", "support"}, {"rarity", "common"}, {"run_only", true},
            {"effects", nlohmann::json::array({std::move(effect)})}};
}

// The fixture with the four perks as run-only perks (a tester's grant takes them when it asks: DevGrantPerk's run_only, as
// the game's "grant <id>" does) and a price for a recovery item no list names.
ContentSources Sources() {
    return test::EditFixture([](nlohmann::json& perks, nlohmann::json&, nlohmann::json&, nlohmann::json&, nlohmann::json& eco) {
        perks["perks"].push_back(Perk("lazy", {{"kind", "chain_seconds"}, {"value", 6}}));
        perks["perks"].push_back(Perk("merchant", {{"kind", "sale_fraction"}, {"value", 0.75}}));
        perks["perks"].push_back(Perk("dogs", {{"kind", "outgoing_damage_mult"}, {"value", 0.5},
                                               {"condition", {{"type", "target_class"}, {"classes", {"uEm30", "uEm0b", "uEm0c"}}}}}));
        perks["perks"].push_back(Perk("union", {{"kind", "outgoing_damage_mult"}, {"value", 0.5}, {"condition", {{"type", "target_boss"}}}}));
        eco["shop"]["unlisted_sale"] = 40;
    });
}

KillOutcome Kill(RunController& rc, double t) {
    KillEvent k;
    k.now = t;
    k.by_player = true;
    k.target_hp_max = 600.0;
    return rc.OnEnemyKilled(k);
}

std::shared_ptr<const Content> Shipped() {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : r.errors) UNSCOPED_INFO(e);
    REQUIRE(r.ok());
    return r.content;
}

// Loads the fixture with one more perk and returns the loader's errors, joined.
std::string LoadErrors(nlohmann::json perk) {
    const ContentSources src = test::EditFixture([&perk](nlohmann::json& perks, nlohmann::json&, nlohmann::json&, nlohmann::json&,
                                                         nlohmann::json&) { perks["perks"].push_back(perk); });
    const ContentLoadResult r = Content::LoadFromStrings(src);
    std::string all;
    for (const std::string& e : r.errors) all += e + "\n";
    return all;
}

}  // namespace

TEST_CASE("Lazy Killer: a kill keeps the chain going 6 seconds, the window its killer's", "[perks][perk_ideas]") {
    test::Harness h(test::Load(Sources()));
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.content().economy().rating.score.enabled);
    REQUIRE(h.rc.Snapshot(0.0).budget >= 5);  // every kill below scores
    CHECK(h.rc.ChainSeconds() == Catch::Approx(3.5));
    // Without it a kill 5 s after the last starts a new chain.
    CHECK(Kill(h.rc, 10.0).score_chain == 1);
    CHECK(Kill(h.rc, 15.0).score_chain == 1);
    CHECK_FALSE(h.rc.DevGrantPerk("lazy").ok());  // a stop's alone, unless the tester asks
    REQUIRE(h.rc.DevGrantPerk("lazy", true).ok());
    CHECK(h.rc.ChainSeconds() == Catch::Approx(6.0));
    // The kill at 15 s opened 3.5 s (before the perk): 5 s later is still too late.
    CHECK(Kill(h.rc, 20.0).score_chain == 1);
    // That one opened 6 s: 5.5 s later the chain goes on, and the HUD shows it until 6 s have passed.
    CHECK(Kill(h.rc, 25.5).score_chain == 2);
    CHECK(h.rc.Snapshot(31.0).score_chain == 2);
    CHECK(h.rc.Snapshot(31.6).score_chain == 0);
    CHECK(Kill(h.rc, 32.0).score_chain == 1);
}

TEST_CASE("Lazy Killer is its holder's: split screen's other player keeps 3.5 seconds", "[perks][perk_ideas]") {
    test::Harness h(test::Load(Sources()));
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    REQUIRE(h.rc.AddSeat("beta", "").ok());
    REQUIRE(h.rc.ActivateSeat(1).ok());
    REQUIRE(h.rc.DevGrantPerk("lazy", true).ok());
    REQUIRE(h.rc.ActivateSeat(0).ok());
    CHECK(h.rc.ChainSeconds() == Catch::Approx(3.5));
    CHECK(h.rc.ChainSeconds(0) == Catch::Approx(3.5));
    CHECK(h.rc.ChainSeconds(1) == Catch::Approx(6.0));
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.ActivateSeat(1).ok());
    CHECK(Kill(h.rc, 10.0).score_chain == 1);  // player 2's kill opens 6 s
    REQUIRE(h.rc.ActivateSeat(0).ok());
    CHECK(Kill(h.rc, 15.0).score_chain == 2);  // the team's chain goes on
    CHECK(Kill(h.rc, 19.0).score_chain == 1);  // player 1's opened 3.5 s
}

TEST_CASE("The Merchant: selling pays three quarters, everything else the half", "[perks][perk_ideas]") {
    test::Harness h(test::Load(Sources()));
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    CHECK(h.rc.SaleShare() == Catch::Approx(0.5));
    // A spray (20 Naira) pays 10; three grenades of a bundle of two at 10 pay 30 / 4 = 7; two green herbs no list names pay
    // the economy's unlisted_sale each.
    CHECK(h.rc.SaleValue(772, 1) == 10);
    CHECK(h.rc.SaleValue(262, 3) == 7);
    CHECK(h.rc.SaleValue(773, 2) == 80);
    CHECK(h.rc.SaleValue(0x0102, 1) == 0);  // nothing the shop prices
    REQUIRE(h.rc.DevGrantPerk("merchant", true).ok());
    CHECK(h.rc.SaleShare() == Catch::Approx(0.75));
    CHECK(h.rc.SaleValue(772, 1) == 15);
    CHECK(h.rc.SaleValue(262, 3) == 11);   // 15 x 0.75 = 11.25
    CHECK(h.rc.SaleValue(773, 2) == 120);  // the unlisted 40 is the half of 80: three quarters of it is 60
    CHECK(h.rc.SaleValue(0x0102, 1) == 0);
}

TEST_CASE("Selling at the half pays what it always did, guns and items", "[perks][perk_ideas]") {
    const auto content = Shipped();
    const EconomyConfig& eco = content->economy();
    std::vector<std::int64_t> guns;
    for (const WeaponBaseDef& w : content->weapons()) {
        if (w.game_item <= 0 || std::find(guns.begin(), guns.end(), w.game_item) != guns.end()) continue;
        guns.push_back(w.game_item);
        for (Rarity r : {Rarity::Common, Rarity::Uncommon, Rarity::Rare, Rarity::Epic, Rarity::Legendary}) {
            const WeaponBaseDef* first = nullptr;
            for (const WeaponBaseDef& b : content->weapons()) {
                if (b.game_item == w.game_item) {
                    first = &b;
                    break;
                }
            }
            INFO(w.id);
            CHECK(ItemSaleValue(*content, w.game_item, 1, r) == WeaponPrice(eco, first, r) / 2);
            CHECK(ItemSaleValue(*content, w.game_item, 1, r, 0.75) == WeaponPrice(eco, first, r) * 3 / 4);
        }
    }
    int items = 0;
    for (const EquipmentDef& e : content->loadouts().equipment) {
        if (e.game_item < 0 || e.price <= 0 || std::find(guns.begin(), guns.end(), e.game_item) != guns.end()) continue;
        const auto first = std::find_if(content->loadouts().equipment.begin(), content->loadouts().equipment.end(),
                                        [&e](const EquipmentDef& x) { return x.game_item == e.game_item && x.price > 0; });
        const std::int64_t bundle = std::max<std::int64_t>(1, first->bundle);
        for (std::int64_t count : {1, 2, 3, 7, 30}) {
            INFO(e.id << " x" << count);
            CHECK(ItemSaleValue(*content, e.game_item, count, Rarity::Common) == first->price * count / (2 * bundle));
            CHECK(ItemSaleValue(*content, e.game_item, count, Rarity::Common, 0.75) == first->price * count * 3 / (4 * bundle));
        }
        ++items;
    }
    CHECK(items > 5);
    for (const ItemValueDef& v : content->loadouts().values) {
        if (std::find(guns.begin(), guns.end(), v.game_item) != guns.end()) continue;
        if (std::any_of(content->loadouts().equipment.begin(), content->loadouts().equipment.end(),
                        [&v](const EquipmentDef& e) { return e.game_item == v.game_item && e.price > 0; })) {
            continue;
        }
        INFO(v.name);
        CHECK(ItemSaleValue(*content, v.game_item, 3, Rarity::Common) == v.price * 3 / 2);
    }
    CHECK(SalePart(101.0, 0.5) == 50);
    CHECK(SalePart(0.0, 0.75) == 0);
    CHECK(SalePart(100.0, 0.0) == 0);
}

TEST_CASE("Dog Whisperer and Unionized: 50 percent more on beasts and on bosses", "[perks][perk_ideas]") {
    test::Harness h(test::Load(Sources()));
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    HitContext majini;
    majini.now = 1.0;
    majini.base_damage = 100.0;
    majini.target_class = "uEm10";
    HitContext dog = majini;
    dog.target_class = "uEm30";
    HitContext bug = majini;
    bug.target_class = "uEm0c";
    HitContext boss = majini;
    boss.target_is_boss = true;
    HitContext onlineBoss = majini;  // the host's boss or champion online: a boss for the perks only
    onlineBoss.target_is_boss_for_perks = true;
    HitContext unknown = majini;
    unknown.target_class.clear();

    const double plain = h.rc.ComputeOutgoingMultiplier(majini).multiplier;
    const double bossPlain = h.rc.ComputeOutgoingMultiplier(boss).multiplier;
    CHECK(h.rc.ComputeOutgoingMultiplier(dog).multiplier == Catch::Approx(plain));
    CHECK(h.rc.TargetDamageMult("uEm30", false) == 1.0);

    REQUIRE(h.rc.DevGrantPerk("dogs", true).ok());
    CHECK(h.rc.ComputeOutgoingMultiplier(dog).multiplier == Catch::Approx(plain * 1.5));
    CHECK(h.rc.ComputeOutgoingMultiplier(bug).multiplier == Catch::Approx(plain * 1.5));
    CHECK(h.rc.ComputeOutgoingMultiplier(majini).multiplier == Catch::Approx(plain));
    CHECK(h.rc.ComputeOutgoingMultiplier(unknown).multiplier == Catch::Approx(plain));
    CHECK(h.rc.ComputeOutgoingMultiplier(boss).multiplier == Catch::Approx(bossPlain));
    // A thrown grenade's (the adapter's PerkTargetGrenadeHit).
    CHECK(h.rc.TargetDamageMult("uEm0b", false) == Catch::Approx(1.5));
    CHECK(h.rc.TargetDamageMult("uEm10", false) == 1.0);
    CHECK(h.rc.TargetDamageMult("", false) == 1.0);

    REQUIRE(h.rc.DevGrantPerk("union", true).ok());
    CHECK(h.rc.ComputeOutgoingMultiplier(boss).multiplier == Catch::Approx(bossPlain * 1.5));
    CHECK(h.rc.ComputeOutgoingMultiplier(onlineBoss).multiplier == Catch::Approx(plain * 1.5));
    CHECK(h.rc.ComputeOutgoingMultiplier(majini).multiplier == Catch::Approx(plain));
    CHECK(h.rc.TargetDamageMult("uEm10", true) == Catch::Approx(1.5));
    CHECK(h.rc.TargetDamageMult("uEm30", true) == Catch::Approx(2.25));  // a dog boss: both
    HitContext dogBoss = dog;
    dogBoss.target_is_boss = true;
    CHECK(h.rc.ComputeOutgoingMultiplier(dogBoss).multiplier == Catch::Approx(bossPlain * 2.25));

    // x1.5 whatever else the player has: beside a +10 percent perk a dog takes 1.1 x 1.5, not 1.6.
    REQUIRE(h.rc.DevGrantPerk("dmg_up").ok());
    const double up = h.rc.ComputeOutgoingMultiplier(majini).multiplier;
    CHECK(up == Catch::Approx(plain * 1.1));
    CHECK(h.rc.ComputeOutgoingMultiplier(dog).multiplier == Catch::Approx(up * 1.5));
    CHECK(h.rc.ComputeOutgoingMultiplier(dog).breakdown.target_mult == Catch::Approx(1.5));
}

TEST_CASE("The loader checks the new perks' kinds and conditions", "[perks][perk_ideas]") {
    CHECK(LoadErrors(Perk("x", {{"kind", "chain_seconds"}, {"value", 6}})).empty());
    CHECK(LoadErrors(Perk("x", {{"kind", "chain_seconds"}})).find("missing required parameter 'value'") != std::string::npos);
    CHECK(LoadErrors(Perk("x", {{"kind", "chain_seconds"}, {"value", 0.1}})).find("field 'value' = 0.1 must be in") != std::string::npos);
    CHECK_FALSE(LoadErrors(Perk("x", {{"kind", "sale_fraction"}, {"value", 1.5}})).empty());
    CHECK_FALSE(LoadErrors(Perk("x", {{"kind", "sale_fraction"}, {"value", 0}})).empty());
    CHECK(LoadErrors(Perk("x", {{"kind", "outgoing_damage_mult"}, {"value", 0.5}, {"condition", {{"type", "target_class"}}}}))
              .find("needs 'classes'") != std::string::npos);
    CHECK(LoadErrors(Perk("x", {{"kind", "outgoing_damage_mult"}, {"value", 0.5},
                                {"condition", {{"type", "target_class"}, {"classes", nlohmann::json::array()}}}}))
              .find("needs 'classes'") != std::string::npos);
    CHECK(LoadErrors(Perk("x", {{"kind", "outgoing_damage_mult"}, {"value", 0.5},
                                {"condition", {{"type", "target_class"}, {"category", "handgun"}, {"classes", {"uEm30"}}}}}))
              .find("not a parameter of condition") != std::string::npos);
    CHECK(LoadErrors(Perk("x", {{"kind", "incoming_damage_mult"}, {"value", 0.5}, {"condition", {{"type", "target_boss"}}}}))
              .find("not supported") != std::string::npos);
    CHECK(LoadErrors(Perk("x", {{"kind", "outgoing_damage_mult"}, {"value", 0.5}, {"condition", "target_boss"}})).empty());
}

TEST_CASE("MrPatriot's four perks ship as run-only finds, all four in online pools", "[perks][perk_ideas]") {
    const auto content = Shipped();
    const PerkDef* lazy = content->FindPerk("stop_lazy_killer");
    const PerkDef* merchant = content->FindPerk("stop_merchant");
    const PerkDef* dogs = content->FindPerk("stop_dog_whisperer");
    const PerkDef* unionized = content->FindPerk("stop_unionized");
    REQUIRE(lazy != nullptr);
    REQUIRE(merchant != nullptr);
    REQUIRE(dogs != nullptr);
    REQUIRE(unionized != nullptr);
    CHECK(lazy->name == "Lazy Killer");
    CHECK(merchant->name == "The Merchant");
    CHECK(dogs->name == "Dog Whisperer");
    CHECK(unionized->name == "Unionized");
    for (const PerkDef* p : {lazy, merchant, dogs, unionized}) {
        INFO(p->id);
        CHECK(p->run_only);
        CHECK_FALSE(p->stop_prize);  // found at random, as the other stop perks
        REQUIRE(p->effects.size() == 1);
        CHECK(std::filesystem::exists(test::ConfigDir() / "icons" / (p->icon + ".png")));
    }
    CHECK(lazy->effects[0].kind == EffectKind::ChainSeconds);
    CHECK(lazy->effects[0].params.value == Catch::Approx(6.0));
    CHECK(merchant->effects[0].kind == EffectKind::SaleFraction);
    CHECK(merchant->effects[0].params.value == Catch::Approx(0.75));
    CHECK(dogs->effects[0].condition == ConditionKind::TargetClass);
    CHECK(dogs->effects[0].target_classes == std::vector<std::string>{"uEm30", "uEm0b", "uEm0c"});
    CHECK(dogs->effects[0].params.value == Catch::Approx(0.5));
    CHECK(unionized->effects[0].condition == ConditionKind::TargetBoss);
    CHECK(unionized->effects[0].params.value == Catch::Approx(0.5));
    // Lazy Killer and The Merchant online since 2026-12-28 (Online: the next batch, R): each player's own chain window and sale
    // price on the host's run (test_online_perk_ideas.cpp).
    CHECK(PerkWorksOnline(*lazy));
    CHECK(PerkWorksOnline(*merchant));
    CHECK(PerkWorksOnline(*dogs));
    CHECK(PerkWorksOnline(*unionized));
}
