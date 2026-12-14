// Charms (CharmDef), the grenade and ammo build fields, and the supply perks' guns against the
// starting gun (the Perk Workshop's picks, 2026-11-24).

#include <algorithm>
#include <filesystem>
#include <string_view>
#include <vector>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/made_pictures.h"
#include "rm/characters.h"
#include "test_support.h"

using namespace rm;
using nlohmann::json;

namespace {

// A charm's picture ships as a file of the mod's, or is one the adapter makes when the game runs from the player's own
// item pictures (made_pictures.h; its parts ship).
bool PictureShips(const std::string& picture) {
    if (const auto* m = rmre5::made::Find(picture)) return std::filesystem::exists(test::ConfigDir() / "charms" / std::string(m->parts));
    return std::filesystem::exists(test::ConfigDir() / "charms" / picture);
}

// An icon ships as configs/icons/<icon>.png.
bool IconShips(const std::string& icon) { return !icon.empty() && std::filesystem::exists(test::ConfigDir() / "icons" / (icon + ".png")); }

const json kCard = {{"id", "fidelity_card"}, {"name", "Fidelity Card"}, {"game_item", "0x0419"},
                    {"picture", "fidelity_card.png"}, {"chest_weapon_every", 3}, {"chest_weapon_rarity", "rare"}};
const json kVirus = {{"id", "uroboros_virus"}, {"name", "Uroboros Virus"}, {"game_item", "0x0422"},
                     {"kill_stack_stats", {{"damage", 0.05}, {"defense", 0.04}, {"crit", 0.02}, {"move_speed", 0.03}}},
                     {"kill_stack_max", 3}, {"stacks_end_on_hit", true}};
const json kGrapple = {{"id", "grapple_gun"}, {"name", "Grapple Gun"}, {"game_item", "0x0423"}, {"breaks_grabs", true},
                       {"special", {{"kind", "flip"}, {"name", "Flip"}, {"cooldown_seconds", 5.0}, {"duration_seconds", 0.6}, {"power", 300}}}};

// Alpha's second skin plays `build`; the economy's chests hold no weapon or item of their own, and
// the pistol, a second handgun and the shotgun have game items.
ContentSources Sources(const json& build, const json& extra_perks = json::array()) {
    return test::EditFixture([&](json& perks, json& weapons, json& characters, json&, json& economy) {
        for (json& w : weapons["weapons"]) {
            if (w["id"] == "pistol") w["game_item"] = 0x0102;
            if (w["id"] == "shotgun") w["game_item"] = 0x0104;
        }
        weapons["weapons"].push_back(json{{"id", "machine_pistol"}, {"name", "Machine Pistol"}, {"category", "handgun"}, {"game_item", 0x011E}});
        characters["characters"][0]["skins"] = json::array({
            json{{"id", "alpha_base"}, {"name", "Base"}, {"costume_index", 0}},
            json{{"id", "alpha_build"}, {"name", "Build"}, {"costume_index", 1}, {"build", build}},
        });
        for (const json& p : extra_perks) perks["perks"].push_back(p);
        economy["chests"] = {{"item_chance", 0.0}, {"weapon_chance", 0.0}};
    });
}

std::vector<std::string> LoadErrors(const json& build) {
    const auto loaded = Content::LoadFromStrings(Sources(build));
    for (const std::string& e : loaded.errors) UNSCOPED_INFO("got: " << e);
    return loaded.errors;
}

bool HasError(const std::vector<std::string>& errors, std::string_view needle) {
    return std::any_of(errors.begin(), errors.end(), [&](const std::string& e) { return e.find(needle) != std::string::npos; });
}

bool Granted(const RunController& rc, std::int64_t item, std::string_view source) {
    const auto& grants = rc.state().item_grants;
    return std::any_of(grants.begin(), grants.end(), [&](const ItemGrant& g) { return g.game_item == item && g.source == source; });
}

const WeaponInstance* Held(const RunController& rc, std::string_view base) {
    for (const WeaponInstance& w : rc.state().weapons) {
        if (w.base_id == base) return &w;
    }
    return nullptr;
}

KillEvent Kill(const char* id, double now) {
    KillEvent k;
    k.now = now;
    k.by_player = true;
    k.enemy_id = id;
    return k;
}

}  // namespace

TEST_CASE("charms are checked when loaded and handed over when the run starts", "[charms]") {
    CHECK(LoadErrors(json{{"charms", {kCard, kVirus, kGrapple}}}).empty());
    json notTreasure = kCard;
    notTreasure["game_item"] = 0x0102;
    CHECK(HasError(LoadErrors(json{{"charms", {notTreasure}}}), "must be a treasure"));
    json noMax = kVirus;
    noMax.erase("kill_stack_max");
    CHECK(HasError(LoadErrors(json{{"charms", {noMax}}}), "need a kill_stack_max"));
    json badStat = kVirus;
    badStat["kill_stack_stats"] = {{"heal", 0.1}};
    CHECK(HasError(LoadErrors(json{{"charms", {badStat}}}), "is not damage, defense, crit or move_speed"));
    json badRarity = kCard;
    badRarity["chest_weapon_rarity"] = "shiny";
    CHECK(HasError(LoadErrors(json{{"charms", {badRarity}}}), "is not a rarity"));

    test::Harness h(test::Load(Sources(json{{"charms", {kCard, kGrapple}}})));
    REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
    CHECK(Granted(h.rc, 0x0419, "charm:fidelity_card"));
    CHECK(Granted(h.rc, 0x0423, "charm:grapple_gun"));
    // The grapple gun's flip fills the empty special slot, and names its charm.
    CHECK(h.rc.state().character.build.special.kind == "flip");
    CHECK(h.rc.state().character.build.special_charm == "grapple_gun");
}

TEST_CASE("the Fidelity Card's every third chest holds a weapon of at least its rarity, while it is carried", "[charms]") {
    test::Harness h(test::Load(Sources(json{{"charms", {kCard}}})));
    REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    // Not carried: chests hold no weapon (the fixture's chests have none of their own) and are not counted.
    for (int i = 0; i < 3; ++i) {
        const auto chest = h.rc.OpenChest(1.0 + i);
        REQUIRE(chest.ok());
        CHECK(chest->weapon_id.empty());
    }
    CHECK(h.rc.state().charm_chests == 0);
    h.rc.SetCarriedCharms({"fidelity_card"});
    CHECK(h.rc.CharmCarried("fidelity_card"));
    for (int i = 1; i <= 6; ++i) {
        INFO("chest " << i << " while carried");
        const auto chest = h.rc.OpenChest(10.0 + i);
        REQUIRE(chest.ok());
        if (i % 3 != 0) {
            CHECK(chest->weapon_id.empty());
            CHECK(chest->charm.empty());
            continue;
        }
        REQUIRE_FALSE(chest->weapon_id.empty());
        CHECK(chest->charm == "Fidelity Card");
        const WeaponInstance* w = Held(h.rc, chest->weapon_id);
        REQUIRE(w != nullptr);
        CHECK(static_cast<int>(w->rarity) >= static_cast<int>(Rarity::Rare));
        CHECK(chest->weapon_rarity == std::string(RarityName(w->rarity)));  // the chest card's border (the QoL Ideas workshop)
    }
}

TEST_CASE("the Uroboros Virus stacks with kills while carried, adds its stats, and a hit taken clears them", "[charms]") {
    test::Harness h(test::Load(Sources(json{{"charms", {kVirus}}})));
    REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    HitContext shot;
    shot.now = 1.0;
    shot.weapon_id = "pistol";
    const double plain = h.rc.ComputeOutgoingMultiplier(shot).breakdown.build_bonus;

    h.rc.OnEnemyKilled(Kill("a", 1.0));  // not carried: nothing
    CHECK(h.rc.CharmStacks() == 0);
    h.rc.SetCarriedCharms({"uroboros_virus"});
    for (int i = 0; i < 5; ++i) h.rc.OnEnemyKilled(Kill(("k" + std::to_string(i)).c_str(), 2.0 + i));
    CHECK(h.rc.CharmStacks() == 3);  // its most
    const RunStats s = h.rc.CharmStats();
    CHECK(s.damage == Catch::Approx(0.15));
    CHECK(s.defense == Catch::Approx(0.12));
    CHECK(s.crit == Catch::Approx(0.06));
    CHECK(s.move_speed == Catch::Approx(0.09));
    CHECK(h.rc.ComputeOutgoingMultiplier(shot).breakdown.build_bonus == Catch::Approx(plain + 0.15));

    // Put down, it adds nothing (the stacks wait); carried again, they count again.
    h.rc.SetCarriedCharms({});
    CHECK(h.rc.CharmStats().damage == 0.0);
    h.rc.SetCarriedCharms({"uroboros_virus"});
    CHECK(h.rc.CharmStats().damage == Catch::Approx(0.15));

    DamageEvent nick;
    nick.now = 9.0;
    nick.amount = 0.0;  // no damage: they stay
    h.rc.OnPlayerDamaged(nick);
    CHECK(h.rc.CharmStacks() == 3);
    nick.amount = 50.0;
    nick.hp_before = 1000.0;
    nick.hp_after = 950.0;
    nick.hp_max = 1000.0;
    h.rc.OnPlayerDamaged(nick);
    CHECK(h.rc.CharmStacks() == 0);
    CHECK(h.rc.CharmStats().damage == 0.0);
}

// 2026-11-30 (the user: "Wesker virus progress gets reset then continuing online match"): the stacks go on with the run's
// resume point, as everything else of the player's does.
TEST_CASE("the Uroboros Virus's stacks go on with a resumed run", "[charms]") {
    test::TempDir dir("virus-resume");
    ProfileStore store(dir.path() / "profile.json");
    const auto content = test::Load(Sources(json{{"charms", {kVirus}}}));
    int stacks = 0;
    {
        test::Harness h(content, {}, Capabilities::All(), &store);
        REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
        h.rc.SetCarriedCharms({"uroboros_virus"});
        test::ClearArena(h.rc, 0.0);
        stacks = h.rc.CharmStacks();
        REQUIRE(stacks > 0);
        REQUIRE(h.rc.ContinueToRewards().ok());
        REQUIRE(h.rc.ChooseReward(0).ok());
        REQUIRE(h.rc.LeaveShop().ok());
        REQUIRE(h.rc.ChooseRoute(0).ok());
        REQUIRE(h.rc.SaveResumePoint("{}").ok());
    }
    test::Harness h(content, store.Load().profile, Capabilities::All(), &store);
    REQUIRE(h.rc.CanResumeRun());
    REQUIRE(h.rc.ResumeRun().ok());
    CHECK(h.rc.CharmStacks() == stacks);
}

TEST_CASE("a charm's special and grab escape work only while it is carried", "[charms]") {
    test::Harness h(test::Load(Sources(json{{"charms", {kGrapple}}})));
    REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    CHECK_FALSE(h.rc.BreaksGrabs());
    CHECK(h.rc.UseSpecial(1.0).code == ErrorCode::NotEligible);
    h.rc.SetCarriedCharms({"grapple_gun"});
    CHECK(h.rc.BreaksGrabs());
    REQUIRE(h.rc.UseSpecial(2.0).ok());
    CHECK(h.rc.Invulnerable(2.5));  // a flip is untouchable for its duration, as a dash is
    CHECK_FALSE(h.rc.Invulnerable(2.7));

    // A build's own special stays on LB+RB; the charm's takes the free LB+R3 (the Character Skills workshop's R2, 2026-12-10:
    // Ada's Assassin's Mark on LB+RB, her Grapple Gun's Flip on LB+R3), usable only while the charm is carried.
    const json dash = {{"special", {{"kind", "dash"}, {"name", "Dash"}, {"cooldown_seconds", 3.0}}}, {"charms", {kGrapple}}};
    test::Harness w(test::Load(Sources(dash)));
    REQUIRE(w.rc.StartRun("alpha", 3, "alpha_build").ok());
    REQUIRE(w.rc.BeginArena(0.0).ok());
    CHECK(w.rc.state().character.build.special.kind == "dash");
    CHECK(w.rc.state().character.build.special_2.kind == "flip");
    CHECK(w.rc.state().character.build.special_charm_slot == 1);
    CHECK(w.rc.UseSpecial(1.0, 1.0, 1).code == ErrorCode::NotEligible);  // not carried
    REQUIRE(w.rc.UseSpecial(1.0).ok());  // the dash is its own
    w.rc.SetCarriedCharms({"grapple_gun"});
    CHECK(w.rc.UseSpecial(2.0, 1.0, 1).ok());
}

TEST_CASE("a supply perk's gun takes the place of the starting gun of its kind, better", "[charms]") {
    const json spare = {{"id", "spare_gun"}, {"name", "Spare Gun"}, {"category", "supply"}, {"rarity", "common"},
                        {"effects", {{{"kind", "item_on_start"}, {"game_item", 0x011E}, {"amount", 1}}}}};
    const json same = {{"id", "same_gun"}, {"name", "Same Gun"}, {"category", "supply"}, {"rarity", "common"},
                       {"effects", {{{"kind", "item_on_start"}, {"game_item", 0x0102}, {"amount", 1}}}}};
    const json other = {{"id", "other_gun"}, {"name", "Other Gun"}, {"category", "supply"}, {"rarity", "common"},
                        {"effects", {{{"kind", "item_on_start"}, {"game_item", 0x0104}, {"amount", 1}}}}};

    SECTION("another gun of the kind: it replaces the starting gun, rare") {
        test::Harness h(test::Load(Sources(json{{"summary", "none"}}, json::array({spare}))));
        REQUIRE(h.rc.EquipPerk("alpha", "spare_gun").ok());
        REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
        REQUIRE(h.rc.SwapStartingWeapon("pistol").ok());
        CHECK(h.rc.StartingGunReplacedBy() == "machine_pistol");
        CHECK(Held(h.rc, "pistol") == nullptr);
        REQUIRE(Held(h.rc, "machine_pistol") != nullptr);
        CHECK(Held(h.rc, "machine_pistol")->rarity == Rarity::Rare);
        CHECK(h.rc.state().loadout.weapon_id == "machine_pistol");
    }
    SECTION("an expert of the kind gets it epic") {
        test::Harness h(test::Load(Sources(json{{"category_damage", {{"handgun", 0.25}}}}, json::array({spare}))));
        REQUIRE(h.rc.EquipPerk("alpha", "spare_gun").ok());
        REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
        REQUIRE(h.rc.SwapStartingWeapon("pistol").ok());
        REQUIRE(Held(h.rc, "machine_pistol") != nullptr);
        CHECK(Held(h.rc, "machine_pistol")->rarity == Rarity::Epic);
    }
    SECTION("the starting gun itself: it only becomes the better one") {
        test::Harness h(test::Load(Sources(json{{"summary", "none"}}, json::array({same}))));
        REQUIRE(h.rc.EquipPerk("alpha", "same_gun").ok());
        REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
        REQUIRE(h.rc.SwapStartingWeapon("pistol").ok());
        CHECK(h.rc.StartingGunReplacedBy().empty());
        REQUIRE(Held(h.rc, "pistol") != nullptr);
        CHECK(Held(h.rc, "pistol")->rarity == Rarity::Rare);
    }
    SECTION("another kind: both stay as they were") {
        test::Harness h(test::Load(Sources(json{{"summary", "none"}}, json::array({other}))));
        REQUIRE(h.rc.EquipPerk("alpha", "other_gun").ok());
        REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
        REQUIRE(h.rc.SwapStartingWeapon("pistol").ok());
        CHECK(h.rc.StartingGunReplacedBy().empty());
        REQUIRE(Held(h.rc, "pistol") != nullptr);
        REQUIRE(Held(h.rc, "shotgun") != nullptr);
        CHECK(Held(h.rc, "shotgun")->rarity == Rarity::Common);
    }
    SECTION("a gun the build cannot use comes as a usable one of its kind, or not at all") {
        const json onlyPistol = {{"usable_weapons", {{"ids", {"pistol"}}}}};
        test::Harness h(test::Load(Sources(onlyPistol, json::array({spare, other}))));
        REQUIRE(h.rc.EquipPerk("alpha", "spare_gun").ok());
        REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
        CHECK(Granted(h.rc, 0x0102, "spare_gun"));        // its own handgun in the machine pistol's place
        CHECK_FALSE(Granted(h.rc, 0x011E, "spare_gun"));
        test::Harness o(test::Load(Sources(onlyPistol, json::array({spare, other}))));
        REQUIRE(o.rc.EquipPerk("alpha", "other_gun").ok());
        REQUIRE(o.rc.StartRun("alpha", 3, "alpha_build").ok());
        CHECK_FALSE(Granted(o.rc, 0x0104, "other_gun"));  // no usable shotgun: nothing of that perk
        CHECK(Held(o.rc, "shotgun") == nullptr);
        // At the first arena the starting gun stays: the perk's gun is the build's usable one (the pistol itself, which only
        // becomes the better one), never the machine pistol the build cannot hold in its place.
        REQUIRE(h.rc.SwapStartingWeapon("pistol").ok());
        CHECK(h.rc.StartingGunReplacedBy().empty());
        CHECK(h.rc.state().loadout.weapon_id == "pistol");
        CHECK(Held(h.rc, "machine_pistol") == nullptr);
        REQUIRE(Held(h.rc, "pistol") != nullptr);
        CHECK(Held(h.rc, "pistol")->rarity == Rarity::Rare);
    }
    // RE4 Wesker's rare Lightning Hawk was Hand Cannon's gun too (MrPatriot, 2026-12-08: "Both S.T.A.R.S. and RE4 Weskers are
    // given no magnum"): the build's own gun of another kind than the starting gun only becomes the better one, the starting
    // gun staying.
    SECTION("the build's own gun of another kind: it only becomes the better one") {
        const json ownShotgun = {{"starting_weapon", "shotgun"}, {"starting_weapon_rarity", "uncommon"}};
        test::Harness h(test::Load(Sources(ownShotgun, json::array({other}))));
        REQUIRE(h.rc.EquipPerk("alpha", "other_gun").ok());
        REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
        REQUIRE(Held(h.rc, "shotgun") != nullptr);
        CHECK(Held(h.rc, "shotgun")->rarity == Rarity::Uncommon);
        const std::string own = Held(h.rc, "shotgun")->instance_id;
        REQUIRE(h.rc.SwapStartingWeapon("pistol").ok());
        CHECK(h.rc.StartingGunReplacedBy().empty());
        CHECK(h.rc.state().loadout.weapon_id == "pistol");
        REQUIRE(Held(h.rc, "pistol") != nullptr);
        REQUIRE(Held(h.rc, "shotgun") != nullptr);
        CHECK(Held(h.rc, "shotgun")->rarity == Rarity::Rare);
        CHECK(Held(h.rc, "shotgun")->instance_id == own);
        const json expert = {{"starting_weapon", "shotgun"}, {"starting_weapon_rarity", "uncommon"}, {"category_damage", {{"shotgun", 0.3}}}};
        test::Harness e(test::Load(Sources(expert, json::array({other}))));
        REQUIRE(e.rc.EquipPerk("alpha", "other_gun").ok());
        REQUIRE(e.rc.StartRun("alpha", 3, "alpha_build").ok());
        REQUIRE(e.rc.SwapStartingWeapon("pistol").ok());
        REQUIRE(Held(e.rc, "shotgun") != nullptr);
        CHECK(Held(e.rc, "shotgun")->rarity == Rarity::Epic);
        CHECK(Held(e.rc, "pistol") != nullptr);
    }
}

TEST_CASE("a perk's grenade, ammo and charm fields add into the run's build", "[charms]") {
    SkinBuild build;
    build.grenade_damage = 0.2;
    SkinBuild pouch;
    pouch.grenade_damage = 0.5;
    pouch.grenade_blast_m = 2.0;
    pouch.grenade_blast_fraction = 0.5;
    pouch.cluster_bomblets = 4;
    pouch.cluster_damage_fraction = 0.6;
    pouch.cluster_radius_m = 2.5;
    pouch.incendiary_burns = true;
    pouch.flash_masked = true;
    pouch.flash_extra_seconds = 2.0;
    pouch.empty_ammo_regen["handgun"] = AmmoRegen{6.0, 10};
    CharmDef card;
    card.id = "fidelity_card";
    pouch.charms.push_back(card);
    ApplyPerkBuild(build, pouch);
    ApplyPerkBuild(build, pouch);  // a charm comes once
    CHECK(build.grenade_damage == Catch::Approx(1.2));
    CHECK(build.grenade_blast_m == Catch::Approx(2.0));
    CHECK(build.cluster_bomblets == 4);
    CHECK(build.cluster_radius_m == Catch::Approx(2.5));
    CHECK(build.incendiary_burns);
    CHECK(build.flash_masked);
    CHECK(build.flash_extra_seconds == Catch::Approx(2.0));
    REQUIRE(build.empty_ammo_regen.count("handgun") == 1);
    CHECK(build.empty_ammo_regen.at("handgun").rounds == 10);
    CHECK(build.charms.size() == 1);
}

TEST_CASE("the shipped picks: the charms, the pouches, Scavenger's rounds and the Ammo Belt", "[charms]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const auto charmOf = [](const SkinBuild& b, std::string_view id) -> const CharmDef* {
        for (const CharmDef& c : b.charms) {
            if (c.id == id) return &c;
        }
        return nullptr;
    };
    // Night Shopper's Fidelity Card.
    const SkinDef* clubbin = FindSkin(*r.content->FindCharacter("sheva"), "sheva_clubbin");
    REQUIRE(clubbin != nullptr);
    const CharmDef* card = charmOf(clubbin->build, "fidelity_card");
    REQUIRE(card != nullptr);
    CHECK(card->game_item == 0x0419);
    CHECK(card->chest_weapon_every == 3);
    CHECK(card->chest_weapon_rarity == "rare");
    // Firestarter is Perfection: the Uroboros Virus, no grenades.
    const PerkDef* perfection = r.content->FindPerk("wesker_firestarter");
    REQUIRE(perfection != nullptr);
    CHECK(perfection->name == "Perfection");
    CHECK(perfection->effects.empty());
    REQUIRE(perfection->build.has_value());
    const CharmDef* virus = charmOf(*perfection->build, "uroboros_virus");
    REQUIRE(virus != nullptr);
    CHECK(virus->kill_stack_max == 30);
    CHECK(virus->stacks_end_on_hit);
    CHECK(perfection->rarity == Rarity::Epic);  // not common, though it is his own trait
    // At 30, Midnight Wesker turns on a button of its own (the user, 2026-11-30, option A: hold LB, then L3): 25 s (the
    // user, 2026-11-24: "it should have more time, is too little for him"), the virus spent on it in place of a
    // cooldown, and its own moves on seven buttons ("the LB combo option with the face buttons when he's in uroboros
    // form for extra attacks"), END IT among them ("end it early stays").
    CHECK(virus->transform.skin == "wesker_midnight");
    CHECK(virus->transform.slot == 2);
    CHECK(virus->transform.spends_stacks);
    CHECK(virus->TransformStacks() == 30);
    CHECK(virus->transform.special.kind == "transform");
    CHECK(virus->transform.special.duration_seconds == Catch::Approx(25.0));
    CHECK(virus->transform.special.cooldown_seconds == Catch::Approx(0.0));
    CHECK(virus->transform.cinematic_seconds < virus->transform.special.duration_seconds);
    CHECK(virus->transform.cinematic_seconds > 0.0);
    CHECK_FALSE(virus->transform.attack.Any());
    REQUIRE(virus->transform.moves.size() == 7);
    // The Uroboros Wesker Oomph workshop (2026-12-10): the leap on RB where the surge was, the arm dance on Y where the
    // tornado was, a finisher at CHAIN x3; his kills add half a second each, up to 40 s from its start; his hits grow from
    // arena 5 and do half again on the big ones.
    const char* const kinds[kFormSlots] = {"leap", "eruption", "end", "lash", "javelin", "slam", "arm_dance"};
    for (int b = 0; b < kFormSlots; ++b) {
        const FormMove* m = virus->transform.MoveOn(b);
        REQUIRE(m != nullptr);
        CHECK(m->move.kind == kinds[b]);
        CHECK(IconShips(m->move.icon));
        CHECK(m->move.needs_chain == (b == 6 ? 3 : 0));
    }
    CHECK(virus->transform.MoveOn(2)->move.duration_seconds > 0.0);  // the end's own length
    CHECK(virus->transform.EndingSeconds() == Catch::Approx(virus->transform.MoveOn(2)->move.duration_seconds));
    CHECK(virus->transform.kill_seconds == Catch::Approx(0.5));
    CHECK(virus->transform.longest_seconds == Catch::Approx(40.0));
    CHECK(virus->transform.damage_grows);
    CHECK(virus->transform.big_damage == Catch::Approx(0.5));
    const SkinDef* midnight = FindSkin(*r.content->FindCharacter("wesker"), "wesker_midnight");
    REQUIRE(midnight != nullptr);
    CHECK(midnight->build.special_2.kind == "burst");
    // Their recharges start when the move ends (the user, 2026-11-30: "weird cooldowns for skills taking into account the
    // animations"): 2 s after the dash-strike's 1.5 s, 5 s after the kick's 1.1 s.
    CHECK(midnight->build.special.cooldown_seconds == Catch::Approx(2.0));
    CHECK(midnight->build.special_2.cooldown_seconds == Catch::Approx(5.0));
    // Squad Tactics' cluster grenades and its grenade every 8 kills.
    const PerkDef* squad = r.content->FindPerk("josh_squad_tactics");
    REQUIRE(squad != nullptr);
    REQUIRE(squad->build.has_value());
    CHECK(squad->build->cluster_bomblets == 4);
    CHECK(std::any_of(squad->effects.begin(), squad->effects.end(), [](const EffectDef& e) {
        return e.kind == EffectKind::ItemOnKill && e.params.game_item == 0x0106 && e.params.every_kills == 8;
    }));
    // Scavenger's rounds: the bigger the gun, the longer the wait and the fewer the rounds.
    const PerkDef* scav = r.content->FindPerk("sheva_scavenger");
    REQUIRE(scav != nullptr);
    REQUIRE(scav->build.has_value());
    const auto& regen = scav->build->empty_ammo_regen;
    REQUIRE(regen.count("handgun") == 1);
    REQUIRE(regen.count("magnum") == 1);
    CHECK(regen.at("handgun").seconds < regen.at("magnum").seconds);
    CHECK(regen.at("handgun").rounds > regen.at("magnum").rounds);
    // The Grapple Gun: a charm with the flip, no heal penalty, no grab escape without it.
    const PerkDef* grapple = r.content->FindPerk("ada_grapple");
    REQUIRE(grapple != nullptr);
    REQUIRE(grapple->build.has_value());
    CHECK(grapple->build->heal_mult == Catch::Approx(1.0));
    CHECK_FALSE(grapple->build->break_grabs);
    const CharmDef* gun = charmOf(*grapple->build, "grapple_gun");
    REQUIRE(gun != nullptr);
    CHECK(gun->breaks_grabs);
    CHECK(gun->special.kind == "flip");
    // The pouches.
    const PerkDef* hand = r.content->FindPerk("supply_grenades");
    const PerkDef* flash = r.content->FindPerk("supply_flash");
    const PerkDef* fire = r.content->FindPerk("supply_incendiary");
    REQUIRE((hand && hand->build && flash && flash->build && fire && fire->build));
    CHECK(hand->build->grenade_damage == Catch::Approx(0.5));
    CHECK(hand->build->grenade_blast_m == Catch::Approx(2.0));
    CHECK(flash->build->flash_masked);
    CHECK(flash->build->flash_extra_seconds > 0.0);
    CHECK(fire->build->incendiary_burns);
    // Every charm's picture ships, the size of an item's picture.
    for (const auto* b : {&clubbin->build, &*perfection->build, &*grapple->build}) {
        for (const CharmDef& c : b->charms) {
            INFO(c.id);
            CHECK(PictureShips(c.picture));
        }
    }
}

namespace {

// The virus with a transformation on alpha's build skin: 3 stacks, 10 s, 60 s after it, a 1 s scene.
json VirusWithTransform() {
    json virus = kVirus;
    virus["transform"] = {{"skin", "alpha_build"}, {"slot", 1}, {"cinematic_seconds", 1.0},
                          {"special", {{"kind", "transform"}, {"name", "Uroboros"}, {"icon", "syringe"}, {"cooldown_seconds", 60.0},
                                       {"duration_seconds", 10.0}, {"power", 500}}},
                          {"attack", {{"kind", "uroboros_strike"}, {"name", "Strike"}, {"cooldown_seconds", 2.0}, {"power", 600}}}};
    return virus;
}

// The same with its own button (2) and moves (FormMove): spent on turning, a lash on 3, a javelin on 4 (2 s after), a
// surge on 0 (2 s after) and an end on 2 (1 s long).
json VirusWithForm() {
    json virus = VirusWithTransform();
    virus["transform"].erase("attack");
    virus["transform"]["slot"] = 2;
    virus["transform"]["spends_stacks"] = true;
    virus["transform"]["special"]["cooldown_seconds"] = 0.0;
    virus["transform"]["moves"] = json::array({
        {{"slot", 3}, {"kind", "lash"}, {"name", "Lash"}, {"icon", "fist"}, {"cooldown_seconds", 0.0}, {"power", 1400}},
        {{"slot", 4}, {"kind", "javelin"}, {"name", "Javelin"}, {"cooldown_seconds", 2.0}, {"power", 2100}},
        {{"slot", 0}, {"kind", "surge"}, {"name", "Surge"}, {"cooldown_seconds", 2.0}, {"power", 600}},
        {{"slot", 2}, {"kind", "end"}, {"name", "End It"}, {"duration_seconds", 1.0}}});
    return virus;
}

json TransformBuild(const json& virus) {
    return {{"charms", {virus}},
            {"special", {{"kind", "dash"}, {"name", "Dash"}, {"cooldown_seconds", 3.0}, {"power", 5}}},
            {"special_2", {{"kind", "burst"}, {"name", "Burst"}, {"cooldown_seconds", 7.0}, {"power", 300}}}};
}

}  // namespace

TEST_CASE("a charm's transformation is checked when loaded", "[charms]") {
    CHECK(LoadErrors(TransformBuild(VirusWithTransform())).empty());
    json wrongKind = VirusWithTransform();
    wrongKind["transform"]["special"]["kind"] = "burst";
    CHECK(HasError(LoadErrors(TransformBuild(wrongKind)), "must be 'transform' here"));
    json noLength = VirusWithTransform();
    noLength["transform"]["special"].erase("duration_seconds");
    CHECK(HasError(LoadErrors(TransformBuild(noLength)), "needs duration_seconds"));
    json longScene = VirusWithTransform();
    longScene["transform"]["cinematic_seconds"] = 6.0;
    longScene["transform"]["special"]["duration_seconds"] = 5.0;
    CHECK(HasError(LoadErrors(TransformBuild(longScene)), "shorter than the transformation"));
    json tooMany = VirusWithTransform();
    tooMany["transform"]["stacks"] = 5;  // the charm stacks to 3
    CHECK(HasError(LoadErrors(TransformBuild(tooMany)), "above the charm's kill_stack_max"));
    json noStacks = VirusWithTransform();
    noStacks.erase("kill_stack_stats");
    noStacks.erase("kill_stack_max");
    CHECK(HasError(LoadErrors(TransformBuild(noStacks)), "needs its kill stacks"));
    // A build's own special may not be one.
    json build = TransformBuild(kVirus);
    build["special"]["kind"] = "transform";
    CHECK(HasError(LoadErrors(build), "unknown special kind"));
    // Its own moves (FormMove): known kinds, one a button, buttons 0..6, an end with its length, not with an attack.
    CHECK(LoadErrors(TransformBuild(VirusWithForm())).empty());
    json unknownMove = VirusWithForm();
    unknownMove["transform"]["moves"][0]["kind"] = "dash";
    CHECK(HasError(LoadErrors(TransformBuild(unknownMove)), "unknown move kind"));
    json twice = VirusWithForm();
    twice["transform"]["moves"][1]["slot"] = 3;
    CHECK(HasError(LoadErrors(TransformBuild(twice)), "two moves on button 3"));
    json farButton = VirusWithForm();
    farButton["transform"]["moves"][0]["slot"] = 7;
    CHECK_FALSE(LoadErrors(TransformBuild(farButton)).empty());
    json endless = VirusWithForm();
    endless["transform"]["moves"][3].erase("duration_seconds");
    CHECK(HasError(LoadErrors(TransformBuild(endless)), "an end move needs duration_seconds"));
    json both = VirusWithForm();
    both["transform"]["attack"] = VirusWithTransform()["transform"]["attack"];
    CHECK(HasError(LoadErrors(TransformBuild(both)), "'moves' or an 'attack'"));
    json slotted = TransformBuild(kVirus);
    slotted["special"]["slot"] = 1;
    CHECK(HasError(LoadErrors(slotted), "belongs to a transformation's moves"));
    // The Uroboros Wesker Oomph workshop's (2026-12-10): the arm dance and the leap, a finisher's chain on a form move only,
    // kills' seconds, its longest (not under its own length), its growth and its big hits.
    json oomph = VirusWithForm();
    oomph["transform"]["moves"][0]["kind"] = "arm_dance";
    oomph["transform"]["moves"][0]["needs_chain"] = 3;
    oomph["transform"]["moves"][2]["kind"] = "leap";
    oomph["transform"]["kill_seconds"] = 0.5;
    oomph["transform"]["longest_seconds"] = 40.0;
    oomph["transform"]["damage_grows"] = true;
    oomph["transform"]["big_damage"] = 0.5;
    CHECK(LoadErrors(TransformBuild(oomph)).empty());
    json chainedEnd = oomph;
    chainedEnd["transform"]["moves"][3]["needs_chain"] = 2;
    CHECK(HasError(LoadErrors(TransformBuild(chainedEnd)), "an end move needs no chain"));
    json chainedDash = TransformBuild(kVirus);
    chainedDash["special"]["needs_chain"] = 3;
    CHECK(HasError(LoadErrors(chainedDash), "'needs_chain' belongs to a transformation's moves"));
    json longChain = oomph;
    longChain["transform"]["moves"][0]["needs_chain"] = 11;
    CHECK_FALSE(LoadErrors(TransformBuild(longChain)).empty());
    json shortest = oomph;
    shortest["transform"]["longest_seconds"] = 5.0;  // under its own 10 s
    CHECK(HasError(LoadErrors(TransformBuild(shortest)), "longest_seconds must be at least"));
    json greedy = oomph;
    greedy["transform"]["kill_seconds"] = 11.0;
    CHECK(HasError(LoadErrors(TransformBuild(greedy)), "kill_seconds"));
    json huge = oomph;
    huge["transform"]["big_damage"] = 6.0;
    CHECK(HasError(LoadErrors(TransformBuild(huge)), "big_damage"));
}

TEST_CASE("a recharge starts when its move ends: the whole of it while the move plays, a fallback without the end", "[charms]") {
    test::Harness h(test::Load(Sources(TransformBuild(kVirus))));
    REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    // The dash (3 s), its move 1.5 s long: active and its whole recharge ahead until it ends.
    REQUIRE(h.rc.UseSpecial(1.0, 1.0, 0, 1.5).ok());
    SpecialState s = h.rc.Special(1.2, 0);
    CHECK(s.active);
    CHECK_FALSE(s.ready);
    CHECK(s.cooldown_left == Catch::Approx(3.0));
    CHECK(h.rc.UseSpecial(1.3, 1.0, 0).code == ErrorCode::NotEligible);  // still plays
    // Over sooner than thought (at 2.0): the recharge from there, ready at 5.0.
    h.rc.SpecialMoveOver(2.0, 0, false);
    s = h.rc.Special(2.1, 0);
    CHECK_FALSE(s.active);
    CHECK(s.cooldown_left == Catch::Approx(2.9));
    CHECK_FALSE(h.rc.Special(4.9, 0).ready);
    CHECK(h.rc.Special(5.05, 0).ready);
    // Never said over: the estimate's end, then the recharge (ready at 5.1 + 1.5 + 3).
    REQUIRE(h.rc.UseSpecial(5.1, 1.0, 0, 1.5).ok());
    CHECK(h.rc.Special(6.0, 0).active);
    CHECK_FALSE(h.rc.Special(6.7, 0).active);
    CHECK_FALSE(h.rc.Special(9.5, 0).ready);
    CHECK(h.rc.Special(9.7, 0).ready);
    // A late "over" for a move long done changes nothing; another button's is its own.
    h.rc.SpecialMoveOver(9.8, 0, false);
    CHECK(h.rc.Special(9.8, 0).ready);
    CHECK(h.rc.UseSpecial(9.8, 1.0, 0, -1.0).code == ErrorCode::InvalidArgument);
    CHECK(h.rc.UseSpecial(9.8, 1.0, 7).code == ErrorCode::InvalidArgument);
}

TEST_CASE("a transformation on its own button: spent on turning, its moves on every button, END IT's seconds back", "[charms]") {
    test::Harness h(test::Load(Sources(TransformBuild(VirusWithForm()))));
    REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    h.rc.SetCarriedCharms({"uroboros_virus"});
    // Its button shows it from the start, not ready, with the stacks it has and needs; the burst keeps its own.
    SpecialState u = h.rc.Special(0.5, 2);
    CHECK(u.kind == "transform");
    CHECK_FALSE(u.ready);
    CHECK(u.stacks == 0);
    CHECK(u.stacks_needed == 3);
    CHECK(h.rc.UseSpecial(0.5, 1.0, 2).code == ErrorCode::NotEligible);
    CHECK(h.rc.Special(0.5, 3).kind.empty());  // the form's buttons are nothing yet
    for (int i = 0; i < 3; ++i) h.rc.OnEnemyKilled(Kill(("k" + std::to_string(i)).c_str(), 1.0 + i * 0.1));
    REQUIRE(h.rc.CharmStacks() == 3);
    CHECK(h.rc.Special(1.5, 1).kind == "burst");  // at its stacks too
    u = h.rc.Special(1.5, 2);
    CHECK(u.ready);
    CHECK(u.stacks == 3);
    REQUIRE(h.rc.UseSpecial(2.0, 1.0, 2).ok());
    CHECK(h.rc.Transformed(2.0));
    CHECK(h.rc.CharmStacks() == 0);  // spent
    // No stacks while it lasts.
    h.rc.OnEnemyKilled(Kill("during", 2.5));
    CHECK(h.rc.CharmStacks() == 0);
    // Its moves after the scene (1 s), each on its button; a button without one is nothing; the dash's record untouched.
    CHECK_FALSE(h.rc.Special(2.5, 3).ready);
    CHECK(h.rc.Special(3.1, 3).kind == "lash");
    CHECK(h.rc.Special(3.1, 3).ready);
    CHECK(h.rc.Special(3.1, 0).kind == "surge");
    CHECK(h.rc.Special(3.1, 2).kind == "end");
    CHECK(h.rc.Special(3.1, 1).kind.empty());
    CHECK(h.rc.UseSpecial(3.1, 1.0, 1).code == ErrorCode::NotEligible);
    // The javelin: 1.5 s of move, its 2 s after it ends.
    REQUIRE(h.rc.UseSpecial(3.1, 1.0, 4, 1.5).ok());
    CHECK(h.rc.Special(3.5, 4).active);
    CHECK(h.rc.Special(3.5, 4).cooldown_left == Catch::Approx(2.0));
    h.rc.SpecialMoveOver(4.0, 4, true);
    CHECK_FALSE(h.rc.Special(5.9, 4).ready);
    CHECK(h.rc.Special(6.05, 4).ready);
    // The lash has none: again as soon as it is over.
    REQUIRE(h.rc.UseSpecial(6.1, 1.0, 3, 1.0).ok());
    h.rc.SpecialMoveOver(6.8, 3, true);
    CHECK(h.rc.Special(6.8, 3).ready);
    REQUIRE(h.rc.UseSpecial(6.9, 1.0, 0, 0.5).ok());  // a surge
    CHECK(h.rc.state().specials[0].uses == 0);
    // END IT at 9.0 (it would last to 12.0, its end 1 s): over at 10.0, the 2 whole seconds before the end back as stacks.
    REQUIRE(h.rc.UseSpecial(9.0, 1.0, 2).ok());
    CHECK(h.rc.CharmStacks() == 2);
    CHECK(h.rc.TransformedLeft(9.0) == Catch::Approx(1.0));
    CHECK(h.rc.Transformed(9.9));
    CHECK(h.rc.Invulnerable(9.9));
    CHECK(h.rc.UseSpecial(9.5, 1.0, 2).code == ErrorCode::NotEligible);  // already ending
    CHECK_FALSE(h.rc.Transformed(10.1));
    CHECK_FALSE(h.rc.Invulnerable(10.1));
    // Himself again: the dash, and the button shows it, short of its stacks; one more kill and it is ready.
    CHECK(h.rc.Special(10.5, 0).kind == "dash");
    CHECK_FALSE(h.rc.Special(10.5, 2).ready);
    h.rc.OnEnemyKilled(Kill("after", 10.6));
    CHECK(h.rc.CharmStacks() == 3);
    CHECK(h.rc.Special(10.7, 2).ready);
}

TEST_CASE("an online guest's transformation held on the host's seat: its stacks as the guest says, none until it ends", "[charms]") {
    test::Harness h(test::Load(Sources(TransformBuild(VirusWithForm()))));
    REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    h.rc.SetCarriedCharms({"uroboros_virus"});
    for (int i = 0; i < 3; ++i) h.rc.OnEnemyKilled(Kill(("k" + std::to_string(i)).c_str(), 1.0 + i * 0.1));
    REQUIRE(h.rc.CharmStacks() == 3);
    h.rc.MirrorTransformation(0, 30.0);
    CHECK(h.rc.CharmStacks() == 0);
    h.rc.OnEnemyKilled(Kill("held", 5.0));
    CHECK(h.rc.CharmStacks() == 0);
    h.rc.MirrorTransformation(2, 12.0);  // its END IT: 2 back, over at 12
    CHECK(h.rc.CharmStacks() == 2);
    h.rc.OnEnemyKilled(Kill("still", 11.0));
    CHECK(h.rc.CharmStacks() == 2);
    h.rc.OnEnemyKilled(Kill("after", 12.5));
    CHECK(h.rc.CharmStacks() == 3);
}

// The Uroboros Wesker Oomph workshop (2026-12-10, "kills feed it"): each kill in the form adds kill_seconds, up to
// longest_seconds from its start; none once its end has begun; an online guest's mirrored form the same on the host.
TEST_CASE("his kills add to the form's time, up to its longest, never during its end", "[charms]") {
    json virus = VirusWithForm();  // 10 s from its start, its end 1 s long
    virus["transform"]["kill_seconds"] = 0.5;
    virus["transform"]["longest_seconds"] = 12.0;
    test::Harness h(test::Load(Sources(TransformBuild(virus))));
    REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    h.rc.SetCarriedCharms({"uroboros_virus"});
    for (int i = 0; i < 3; ++i) h.rc.OnEnemyKilled(Kill(("k" + std::to_string(i)).c_str(), 1.0 + i * 0.1));
    REQUIRE(h.rc.UseSpecial(2.0, 1.0, 2).ok());  // over at 12.0, at most 14.0
    REQUIRE(h.rc.TransformedLeft(3.0) == Catch::Approx(9.0));
    h.rc.OnEnemyKilled(Kill("first", 3.0));
    CHECK(h.rc.TransformedLeft(3.0) == Catch::Approx(9.5));
    CHECK(h.rc.Invulnerable(12.3));  // untouchable to its new end
    for (int i = 0; i < 6; ++i) h.rc.OnEnemyKilled(Kill(("more" + std::to_string(i)).c_str(), 4.0 + i * 0.1));
    CHECK(h.rc.TransformedLeft(5.0) == Catch::Approx(9.0));  // 14.0: its longest
    CHECK(h.rc.FeedTransformation(5.0, 1) == Catch::Approx(0.0));
    CHECK(h.rc.Transformed(13.9));
    CHECK(h.rc.Invulnerable(13.9));
    CHECK(h.rc.CharmStacks() == 0);  // no stacks while it lasts, as before
    // END IT at 6.0: over at 7.0; a kill in its end adds nothing.
    REQUIRE(h.rc.UseSpecial(6.0, 1.0, 2).ok());
    h.rc.OnEnemyKilled(Kill("ending", 6.5));
    CHECK(h.rc.TransformedLeft(6.5) == Catch::Approx(0.5));
    CHECK_FALSE(h.rc.Transformed(7.1));
    // Himself again: kills are stacks, not seconds.
    CHECK(h.rc.FeedTransformation(7.5, 1) == Catch::Approx(0.0));
}

// The second read (2026-12-10): a pause keeps the form's longest (its start moves with it); END IT gives back only the
// form's own seconds as virus, not those its kills added; and the form ends with its arena (kill seconds can outlast it).
TEST_CASE("a fed form: a pause keeps its longest, END IT gives back only its own seconds, it ends with its arena", "[charms]") {
    json virus = VirusWithForm();  // 10 s from its start, its end 1 s long
    virus["transform"]["kill_seconds"] = 0.5;
    virus["transform"]["longest_seconds"] = 12.0;
    const auto turned = [&](test::Harness& h) {
        REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
        REQUIRE(h.rc.BeginArena(0.0).ok());
        h.rc.SetCarriedCharms({"uroboros_virus"});
        for (int i = 0; i < 3; ++i) h.rc.OnEnemyKilled(Kill(("k" + std::to_string(i)).c_str(), 1.0 + i * 0.1));
        REQUIRE(h.rc.UseSpecial(2.0, 1.0, 2).ok());  // over at 12.0, at most 14.0
    };
    {
        // Paused 5 s at 8.0: over at 17.0, and its kills still stretch it 2 s more, to 19.0.
        test::Harness h(test::Load(Sources(TransformBuild(virus))));
        turned(h);
        h.rc.PauseClocks(8.0, 5.0);
        CHECK(h.rc.TransformedLeft(8.5) == Catch::Approx(8.5));
        for (int i = 0; i < 6; ++i) h.rc.OnEnemyKilled(Kill(("p" + std::to_string(i)).c_str(), 9.0 + i * 0.01));
        CHECK(h.rc.TransformedLeft(9.5) == Catch::Approx(9.5));
    }
    {
        // Fed to 14.0, END IT at 10.0: 4 s left, but only 2 its own (to 12.0): 1 whole second before its 1 s end comes back.
        test::Harness h(test::Load(Sources(TransformBuild(virus))));
        turned(h);
        for (int i = 0; i < 4; ++i) h.rc.OnEnemyKilled(Kill(("f" + std::to_string(i)).c_str(), 4.0 + i * 0.1));
        REQUIRE(h.rc.TransformedLeft(10.0) == Catch::Approx(4.0));
        REQUIRE(h.rc.CharmStacks() == 0);
        REQUIRE(h.rc.UseSpecial(10.0, 1.0, 2).ok());
        CHECK(h.rc.CharmStacks() == 1);
    }
    {
        // Fed past the arena's last kill: the arena's end ends it; the next arena begins without it.
        test::Harness h(test::Load(Sources(TransformBuild(virus))));
        turned(h);
        test::KillN(h.rc, h.rc.RemainingEnemies(), 4.0);
        REQUIRE(h.rc.IsArenaComplete());
        REQUIRE(h.rc.CompleteArena(5.0).ok());
        REQUIRE(h.rc.ContinueToRewards().ok());
        REQUIRE(h.rc.ChooseReward(0).ok());
        REQUIRE(h.rc.LeaveShop().ok());
        REQUIRE(h.rc.ChooseRoute(0).ok());
        REQUIRE(h.rc.BeginArena(6.0).ok());
        h.rc.SetCarriedCharms({"uroboros_virus"});
        CHECK_FALSE(h.rc.Transformed(6.5));
        CHECK_FALSE(h.rc.Invulnerable(6.5));
        CHECK(h.rc.FeedTransformation(6.5, 1) == Catch::Approx(0.0));
    }
    {
        // An online guest's shadow: its arena over at 5.0, the next one on at 6.0: the form is over too.
        test::Harness h(test::Load(Sources(TransformBuild(virus))));
        turned(h);
        REQUIRE(h.rc.MirrorOnlineArena(1, false, 5.0).ok());
        REQUIRE(h.rc.MirrorOnlineArena(2, true, 6.0).ok());
        CHECK_FALSE(h.rc.Transformed(6.5));
        CHECK(h.rc.FeedTransformation(6.5, 1) == Catch::Approx(0.0));
    }
}

TEST_CASE("a form without kill_seconds keeps its length; a mirrored one is fed on the host's seat", "[charms]") {
    {
        test::Harness h(test::Load(Sources(TransformBuild(VirusWithForm()))));
        REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
        REQUIRE(h.rc.BeginArena(0.0).ok());
        h.rc.SetCarriedCharms({"uroboros_virus"});
        for (int i = 0; i < 3; ++i) h.rc.OnEnemyKilled(Kill(("k" + std::to_string(i)).c_str(), 1.0 + i * 0.1));
        REQUIRE(h.rc.UseSpecial(2.0, 1.0, 2).ok());
        h.rc.OnEnemyKilled(Kill("first", 3.0));
        CHECK(h.rc.TransformedLeft(3.0) == Catch::Approx(9.0));
    }
    json virus = VirusWithForm();
    virus["transform"]["kill_seconds"] = 0.5;
    virus["transform"]["longest_seconds"] = 12.0;
    test::Harness h(test::Load(Sources(TransformBuild(virus))));
    REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    h.rc.SetCarriedCharms({"uroboros_virus"});
    // The guest turned at 20.0 (over at 30.0): the host holds its stacks to then, and its kills feed it to 32.0.
    h.rc.MirrorTransformation(0, 30.0, 20.0);
    CHECK(h.rc.FeedTransformation(21.0, 1) == Catch::Approx(0.5));
    CHECK(h.rc.state().stacks_held_until == Catch::Approx(30.5));
    CHECK(h.rc.FeedTransformation(21.5, 10) == Catch::Approx(1.5));
    CHECK(h.rc.state().stacks_held_until == Catch::Approx(32.0));
    // Its END IT (over at 25.0, its start kept): nothing in its end, nothing after it.
    h.rc.MirrorTransformation(2, 25.0);
    CHECK(h.rc.FeedTransformation(24.5, 1) == Catch::Approx(0.0));
    CHECK(h.rc.FeedTransformation(26.0, 1) == Catch::Approx(0.0));
    CHECK_FALSE(h.rc.Transformed(21.0));  // the guest's, not the host's own
}

// "Damage grows" (the same workshop): his form's hits grow as the enemies get tougher, from the ladder's growth arena.
TEST_CASE("the form's hits grow with the ladder's arenas when damage_grows says so", "[charms]") {
    const auto sources = [](bool grows) {
        json virus = VirusWithForm();
        if (grows) virus["transform"]["damage_grows"] = true;
        ContentSources src = Sources(TransformBuild(virus));
        src.maps = R"({"schema_version": 1, "maps": [
          {"id": "a1", "name": "Arena One", "stage": 1, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
          {"id": "lair", "name": "Lair", "stage": 200, "points": [[0, 0, 0]], "boss": {"class": "uEm40", "name": "Beast", "hp": 5000}}]})";
        json eco = json::parse(src.economy);
        eco["ladder"] = {{"enabled", true},
                         {"lengths", {{{"id", "long"}, {"name", "Long"}, {"arenas", 6}, {"easy_boss", 200}}}},
                         {"growth_from_arena", 3},
                         {"toughness_per_arena", 0.05}};
        src.economy = eco.dump();
        return src;
    };
    for (const bool grows : {true, false}) {
        INFO("damage_grows " << grows);
        test::Harness h(test::Load(sources(grows)));
        REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
        double t = 0.0;
        std::vector<double> scales;
        for (int arena = 1; arena <= 4; ++arena) {
            h.rc.SetMapStage(-1);
            REQUIRE(h.rc.BeginArena(t).ok());
            h.rc.SetCarriedCharms({"uroboros_virus"});
            REQUIRE(h.rc.state().arena_index == arena);
            scales.push_back(h.rc.FormDamageScale());
            if (arena == 4) break;
            test::KillN(h.rc, h.rc.RemainingEnemies(), t + 1.0);
            REQUIRE(h.rc.IsArenaComplete());
            REQUIRE(h.rc.CompleteArena(t + 30.0).ok());
            REQUIRE(h.rc.ContinueToRewards().ok());
            REQUIRE(h.rc.ChooseReward(0).ok());
            REQUIRE(h.rc.LeaveShop().ok());
            REQUIRE(h.rc.ChooseRoute(0).ok());
            t += 100.0;
        }
        const std::vector<double> expected = grows ? std::vector<double>{1.0, 1.0, 1.05, 1.10} : std::vector<double>{1.0, 1.0, 1.0, 1.0};
        REQUIRE(scales.size() == expected.size());
        for (std::size_t i = 0; i < scales.size(); ++i) CHECK(scales[i] == Catch::Approx(expected[i]));
    }
}

TEST_CASE("at its stacks the burst button transforms: untouchable, no reaction, grabs broken, the other button strikes", "[charms]") {
    test::Harness h(test::Load(Sources(TransformBuild(VirusWithTransform()))));
    REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    // Not carried, or short of its stacks: the burst.
    for (int i = 0; i < 3; ++i) h.rc.OnEnemyKilled(Kill(("a" + std::to_string(i)).c_str(), 0.5 + i * 0.1));
    CHECK_FALSE(h.rc.TransformReady(1.0));
    CHECK(h.rc.Special(1.0, 1).kind == "burst");
    h.rc.SetCarriedCharms({"uroboros_virus"});
    h.rc.OnEnemyKilled(Kill("b0", 1.1));
    h.rc.OnEnemyKilled(Kill("b1", 1.2));
    CHECK(h.rc.CharmStacks() == 2);
    CHECK_FALSE(h.rc.TransformReady(1.5));
    CHECK(h.rc.Special(1.5, 1).kind == "burst");
    h.rc.OnEnemyKilled(Kill("b2", 1.6));
    REQUIRE(h.rc.CharmStacks() == 3);

    // At 3: the burst button shows and does the transformation; the other button is still the dash.
    CHECK(h.rc.TransformReady(2.0));
    const SpecialState ready = h.rc.Special(2.0, 1);
    CHECK(ready.kind == "transform");
    CHECK(ready.name == "Uroboros");
    CHECK(ready.ready);
    CHECK(h.rc.Special(2.0, 0).kind == "dash");
    CHECK_FALSE(h.rc.BreaksGrabs(2.0));
    REQUIRE(h.rc.UseSpecial(2.0, 1.0, 1).ok());
    CHECK(h.rc.Transformed(2.0));
    CHECK(h.rc.TransformedLeft(2.0) == Catch::Approx(10.0));

    // Untouchable without a reaction, and every grab broken, for its 10 s.
    IncomingContext hit;
    hit.now = 5.0;
    hit.amount = 200.0;
    hit.hp = 1000.0;
    hit.hp_max = 1000.0;
    const IncomingResult taken = h.rc.ComputeIncoming(hit);
    CHECK(taken.multiplier == 0.0);
    CHECK(taken.no_reaction);
    CHECK(h.rc.BreaksGrabs(5.0));
    CHECK(h.rc.CharmStacks() == 3);  // no damage taken: the stacks stay

    // The other button strikes once the scene is over (1 s), on its own cooldown; the burst button bursts.
    CHECK(h.rc.Special(2.5, 0).kind == "uroboros_strike");
    CHECK_FALSE(h.rc.Special(2.5, 0).ready);  // still the scene
    REQUIRE(h.rc.Special(3.1, 0).ready);
    REQUIRE(h.rc.UseSpecial(3.1, 1.0, 0).ok());
    CHECK(h.rc.UseSpecial(4.0, 1.0, 0).code == ErrorCode::NotEligible);  // its 2 s
    CHECK(h.rc.UseSpecial(5.2, 1.0, 0).ok());
    CHECK(h.rc.Special(5.2, 1).kind == "burst");
    CHECK(h.rc.UseSpecial(5.3, 1.0, 1).ok());  // a burst while transformed
    CHECK(h.rc.state().specials[0].uses == 0);  // the dash's own cooldown untouched by the strikes

    // Over at 12 s: hits hurt and react again, the dash is back, and the burst button bursts while it cools down.
    CHECK_FALSE(h.rc.Transformed(12.1));
    hit.now = 12.5;
    const IncomingResult after = h.rc.ComputeIncoming(hit);
    CHECK(after.multiplier > 0.0);
    CHECK_FALSE(after.no_reaction);
    CHECK(h.rc.Special(12.5, 0).kind == "dash");
    CHECK_FALSE(h.rc.BreaksGrabs(12.5));
    CHECK_FALSE(h.rc.TransformReady(40.0));  // 60 s from its end (12 s)
    CHECK(h.rc.Special(40.0, 1).kind == "burst");
    CHECK(h.rc.TransformReady(72.5));
    CHECK(h.rc.Special(72.5, 1).kind == "transform");
}

// The game's pause (2026-12-08, MrPatriot's report "Claire Biker Charge Problem": the cooldowns ran on in the pause menu; the
// user: every ability): the form lasts its 10 s of play, its scene, its strike's and its own recharge wait with it.
TEST_CASE("a pause stops a transformation's length, its scene and its recharges", "[charms]") {
    test::Harness h(test::Load(Sources(TransformBuild(VirusWithTransform()))));
    REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    h.rc.SetCarriedCharms({"uroboros_virus"});
    for (int i = 0; i < 3; ++i) h.rc.OnEnemyKilled(Kill(("k" + std::to_string(i)).c_str(), 1.0 + i * 0.1));
    REQUIRE(h.rc.TransformReady(2.0));
    REQUIRE(h.rc.UseSpecial(2.0, 1.0, 1).ok());  // until 12, its scene until 3, again 60 s after its end
    h.rc.PauseClocks(32.5, 30.0);                 // paused from 2.5, in its scene, to 32.5
    CHECK(h.rc.TransformedLeft(32.5) == Catch::Approx(9.5));
    CHECK(h.rc.Transformed(41.9));
    CHECK_FALSE(h.rc.Transformed(42.1));
    CHECK_FALSE(h.rc.Special(32.9, 0).ready);  // the strike once the scene is over: 33
    CHECK(h.rc.Special(33.1, 0).ready);
    IncomingContext hit;
    hit.now = 41.5;
    hit.amount = 200.0;
    hit.hp = 1000.0;
    hit.hp_max = 1000.0;
    CHECK(h.rc.ComputeIncoming(hit).multiplier == 0.0);  // still untouchable
    CHECK_FALSE(h.rc.TransformReady(101.9));
    CHECK(h.rc.TransformReady(102.1));
}

TEST_CASE("a transformation is the skin's own and ends with the arena", "[charms]") {
    json other = VirusWithTransform();
    other["transform"]["skin"] = "alpha_base";  // another skin's
    {
        test::Harness h(test::Load(Sources(TransformBuild(other))));
        REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
        REQUIRE(h.rc.BeginArena(0.0).ok());
        h.rc.SetCarriedCharms({"uroboros_virus"});
        for (int i = 0; i < 3; ++i) h.rc.OnEnemyKilled(Kill(("k" + std::to_string(i)).c_str(), 0.5 + i * 0.1));
        CHECK(h.rc.TransformCharm() == nullptr);
        CHECK_FALSE(h.rc.TransformReady(1.0));
        CHECK(h.rc.Special(1.0, 1).kind == "burst");
    }
    test::Harness h(test::Load(Sources(TransformBuild(VirusWithTransform()))));
    REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    h.rc.SetCarriedCharms({"uroboros_virus"});
    for (int i = 0; i < 3; ++i) h.rc.OnEnemyKilled(Kill(("k" + std::to_string(i)).c_str(), 0.5 + i * 0.1));
    REQUIRE(h.rc.UseSpecial(1.0, 1.0, 1).ok());
    REQUIRE(h.rc.Transformed(2.0));
    // The arena's end ends it.
    test::KillN(h.rc, h.rc.RemainingEnemies(), 2.0);
    REQUIRE(h.rc.IsArenaComplete());
    REQUIRE(h.rc.CompleteArena(3.0).ok());
    CHECK(h.rc.phase() != Phase::ArenaActive);
    CHECK_FALSE(h.rc.Transformed(3.5));
}

TEST_CASE("a crafting charm makes the next of its items every so many kills while carried", "[charms]") {
    const json tool = {{"id", "reloading_tool"}, {"name", "Reloading Tool"}, {"game_item", "0x0424"}, {"craft_every_kills", 2},
                       {"craft_items", {"0x020E", "0x0207", "0x0208"}}, {"craft_amount", 2}};
    CHECK(LoadErrors(json{{"charms", {tool}}}).empty());
    json lonely = tool;
    lonely.erase("craft_items");
    CHECK(HasError(LoadErrors(json{{"charms", {lonely}}}), "go together"));
    json bad = tool;
    bad["craft_items"] = {"0x70000"};
    CHECK(HasError(LoadErrors(json{{"charms", {bad}}}), "is not a game item"));

    test::Harness h(test::Load(Sources(json{{"charms", {tool}}})));
    REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    (void)h.rc.ConsumeItemGrants();  // the charm itself
    h.rc.OnEnemyKilled(Kill("a", 1.0));
    h.rc.OnEnemyKilled(Kill("b", 1.1));
    CHECK(h.rc.ConsumeItemGrants().empty());  // not carried
    h.rc.SetCarriedCharms({"reloading_tool"});
    std::vector<std::int64_t> made;
    for (int i = 0; i < 8; ++i) {
        h.rc.OnEnemyKilled(Kill(("k" + std::to_string(i)).c_str(), 2.0 + i));
        for (const ItemGrant& g : h.rc.ConsumeItemGrants()) {
            CHECK(g.count == 2);
            CHECK(g.source == "charm:reloading_tool");
            made.push_back(g.game_item);
        }
    }
    CHECK(made == std::vector<std::int64_t>{0x020E, 0x0207, 0x0208, 0x020E});  // in turn, every second kill
}

TEST_CASE("a perfect dodge: untouchable without a reaction, then sure crits for the next shots", "[charms]") {
    const json build = {{"special", {{"kind", "perfect_dodge"}, {"name", "Perfect Dodge"}, {"cooldown_seconds", 4.0},
                                     {"duration_seconds", 0.7}, {"power", 3}}}};
    CHECK(LoadErrors(build).empty());
    test::Harness h(test::Load(Sources(build)));
    REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.UseSpecial(1.0).ok());
    IncomingContext hit;
    hit.now = 1.5;
    hit.amount = 100.0;
    hit.hp = 1000.0;
    hit.hp_max = 1000.0;
    const IncomingResult dodged = h.rc.ComputeIncoming(hit);
    CHECK(dodged.multiplier == 0.0);
    CHECK(dodged.no_reaction);
    hit.now = 1.8;
    CHECK_FALSE(h.rc.ComputeIncoming(hit).no_reaction);
    CHECK(h.rc.UseSpecial(3.0).code == ErrorCode::NotEligible);  // its 4 s

    // The adapter grants the sure crits when a blow was coming.
    h.rc.GrantSureCrits(3);
    CHECK(h.rc.SureCrits() == 3);
    HitContext shot;
    shot.now = 2.0;
    shot.weapon_id = "pistol";
    shot.base_damage = 100.0;
    HitContext kick = shot;
    kick.is_melee = true;
    CHECK_FALSE(h.rc.ComputeOutgoingMultiplier(kick).crit);  // a kick is no shot
    for (int i = 0; i < 3; ++i) CHECK(h.rc.ComputeOutgoingMultiplier(shot).crit);
    CHECK(h.rc.SureCrits() == 0);
    int crits = 0;
    for (int i = 0; i < 20; ++i) crits += h.rc.ComputeOutgoingMultiplier(shot).crit ? 1 : 0;
    CHECK(crits < 20);  // its own chance again
}

TEST_CASE("a build's kill refill and headshot refunds are checked; the refill comes by its chance", "[charms]") {
    CHECK(LoadErrors(json{{"kill_refill", {{"chance", 0.3}, {"fraction", 0.34}}}, {"headshot_refund", {{"rifle", 1.0}}}}).empty());
    CHECK(HasError(LoadErrors(json{{"kill_refill", {{"chance", 0.3}}}}), "kill_refill"));
    CHECK(HasError(LoadErrors(json{{"headshot_refund", {{"bazooka", 1.0}}}}), "unknown weapon category"));
    CHECK(HasError(LoadErrors(json{{"headshot_refund", {{"rifle", 0.0}}}}), "must be a chance"));
    {
        test::Harness h(test::Load(Sources(json{{"kill_refill", {{"chance", 1.0}, {"fraction", 0.34}}}})));
        REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
        REQUIRE(h.rc.BeginArena(0.0).ok());
        CHECK(h.rc.OnEnemyKilled(Kill("a", 1.0)).refill_fraction == Catch::Approx(0.34));
    }
    test::Harness h(test::Load(Sources(json{{"kill_refill", {{"chance", 0.3}, {"fraction", 0.34}}}})));
    REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    int refills = 0;
    for (int i = 0; i < 40; ++i) refills += h.rc.OnEnemyKilled(Kill(("k" + std::to_string(i)).c_str(), 1.0 + i)).refill_fraction > 0.0 ? 1 : 0;
    CHECK(refills > 3);
    CHECK(refills < 25);
}

TEST_CASE("a build's elements only on its categories: the other guns keep their own", "[charms]") {
    CHECK(HasError(LoadErrors(json{{"gun_elements_categories", {"rifle"}}}), "needs gun_elements"));
    CHECK(HasError(LoadErrors(json{{"gun_elements", {"cryo"}}, {"gun_elements_categories", {"bazooka"}}}), "unknown weapon category"));
    test::Harness h(test::Load(Sources(json{{"gun_elements", {"cryo"}}, {"gun_elements_categories", {"shotgun"}}})));
    REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
    CHECK(h.rc.BuildElements("shotgun").size() == 1);
    CHECK(h.rc.BuildElements("pistol").empty());
    CHECK(h.rc.BuildElements().size() == 1);  // the build's own, whatever the gun
}

TEST_CASE("the reworked builds as shipped: Classic Jill, Scavenger, Separate Ways, Hound Wolf and Winter", "[charms]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const SkinDef* classic = FindSkin(*r.content->FindCharacter("jill"), "jill_classic");
    REQUIRE(classic != nullptr);
    CHECK(classic->build.special.kind == "perfect_dodge");
    CHECK(classic->build.special.power == Catch::Approx(3.0));
    CHECK(classic->build.gun_elements.empty());  // no three elements on every gun
    REQUIRE(classic->build.charms.size() == 1);
    const CharmDef& tool = classic->build.charms.front();
    CHECK(tool.id == "reloading_tool");
    CHECK(tool.craft_items == std::vector<std::int64_t>{0x020E, 0x0207, 0x0208});
    CHECK(PictureShips(tool.picture));
    const PerkDef* scav = r.content->FindPerk("sheva_scavenger");
    REQUIRE((scav != nullptr && scav->build.has_value()));
    CHECK_FALSE(scav->build->drops_as_held_ammo);
    CHECK(scav->build->kill_refill_chance > 0.0);
    CHECK(scav->build->kill_refill_fraction < 1.0);  // not completely
    CHECK_FALSE(scav->build->empty_ammo_regen.empty());  // kept
    const SkinDef* hound = FindSkin(*r.content->FindCharacter("sheva"), "sheva_hound_wolf");
    const SkinDef* winter = FindSkin(*r.content->FindCharacter("rebecca"), "rebecca_winter");
    REQUIRE((hound != nullptr && winter != nullptr));
    CHECK(hound->build.gun_elements_categories == std::vector<std::string>{"flamethrower", "launcher"});
    CHECK(winter->build.gun_elements_categories == std::vector<std::string>{"rifle", "handgun"});
}

// BonesKel on Discord (2026-12-14, "HUNK's 4th Survivor Trait Misbehavior"): Fourth Survivor's refills came unseen, so the
// adapter shows a card for each, titled by whose refill it is: the build's own (its name) or a perk's that took it over.
TEST_CASE("a kill refill knows whose it is: the build's own, or the perk's that took it over", "[charms]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const SkinDef* fourth = FindSkin(*r.content->FindCharacter("hunk"), "hunk_re2r");
    const PerkDef* scav = r.content->FindPerk("sheva_scavenger");
    REQUIRE((fourth != nullptr && scav != nullptr && scav->build.has_value()));
    CHECK(fourth->build.name == "Fourth Survivor");
    CHECK(fourth->build.kill_refill_source.empty());  // the build's own: its card says its name
    CHECK(scav->build->kill_refill_source == scav->name);
    // A perk with the bigger chance takes the refill over, and its name with it.
    SkinBuild taken = fourth->build;
    ApplyPerkBuild(taken, *scav->build);
    CHECK(taken.kill_refill_chance == Catch::Approx(scav->build->kill_refill_chance));
    CHECK(taken.kill_refill_source == "Scavenger");
    // A smaller chance leaves the build's own refill, and its name, alone.
    SkinBuild weak;
    weak.kill_refill_chance = 0.1;
    weak.kill_refill_fraction = 0.5;
    weak.kill_refill_source = "Weak";
    SkinBuild kept = fourth->build;
    ApplyPerkBuild(kept, weak);
    CHECK(kept.kill_refill_chance == Catch::Approx(0.25));
    CHECK(kept.kill_refill_source.empty());
}

