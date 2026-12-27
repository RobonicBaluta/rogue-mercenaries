// The named guns (weapons.json "named"; the user's round-1 pick on the Content Roadmap, 2026-11-30: "Named legendaries ...
// each with a trait"): the content and its checks, a named gun made from its base, its name, the offer that holds one
// (mostly after a boss or a champion), never one the run holds, its kill reload and its place in a resume.
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "rm/rewards.h"
#include "rm/run_resume.h"
#include "test_support.h"

using namespace rm;
using nlohmann::json;

namespace {

// The fixture with two named guns: Sting (a pistol: a kill loads two back, Executioner Rounds, 25 percent less damage) and
// Hammer (a shotgun: knocks down); every reward offer `chance` of one.
ContentSources NamedSources(double chance) {
    return test::EditFixture([chance](json&, json& weapons, json&, json&, json& economy) {
        weapons["named"] = json::array(
            {{{"id", "sting"}, {"name", "Sting"}, {"base", "pistol"}, {"description", "A kill loads two back."}, {"reload_on_kill", 2},
              {"uniques", {"executioner_rounds"}}, {"damage_pct", -25}},
             {{"id", "hammer"}, {"name", "Hammer"}, {"base", "shotgun"}, {"description", "Every hit knocks down."}, {"knockdown", true},
              {"reload_on_kill", 1}}});
        economy["rewards"]["named"] = {{"boss", chance}, {"champion", chance}, {"other", chance}};
    });
}

// The run's named gun `id` (it may sit beside a plain gun of its base).
const WeaponInstance* HeldNamed(const RunState& s, std::string_view id) {
    for (const WeaponInstance& w : s.weapons) {
        if (w.named_id == id) return &w;
    }
    return nullptr;
}

// The run's first reward offer, after its first arena.
const std::vector<RewardChoice>& FirstOffer(test::Harness& h) {
    test::ClearArena(h.rc, 0.0);
    REQUIRE(h.rc.ContinueToRewards().ok());
    return h.rc.state().reward_offer;
}

}  // namespace

TEST_CASE("the shipped named guns load, each on a gun of the list", "[named]") {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : shipped.errors) UNSCOPED_INFO(e);
    REQUIRE(shipped.ok());
    const Content& c = *shipped.content;
    // The eight, and the pack of the user's Weapon Workshop picks (2026-12-01), each with a weapon mod's look.
    REQUIRE(c.named_weapons().size() == 19);
    int pack = 0;
    for (const NamedWeaponDef& n : c.named_weapons()) {
        INFO(n.id);
        CHECK(c.FindWeapon(n.base) != nullptr);
        CHECK_FALSE(n.description.empty());
        CHECK(n.rarity == Rarity::Legendary);
        REQUIRE(n.mod.has_value());
        CHECK(n.mod->url.rfind("https://www.nexusmods.com/residentevil5goldedition/mods/", 0) == 0);
        // The file to get on its page, with its version (2026-12-01: "people download the incorrect version of mods").
        CHECK_FALSE(n.mod->download.empty());
        REQUIRE(n.mod->files.size() == 1);
        CHECK(n.mod->files[0].name.rfind("uWp", 0) == 0);
        pack += n.needs_mod ? 1 : 0;
    }
    CHECK(pack == 11);
    for (const char* id : {"red9", "broken_butterfly", "striker", "killer7", "blacktail", "chicago_typewriter", "longshot", "thunderclap"}) {
        INFO(id);
        CHECK_FALSE(c.FindNamedWeapon(id)->needs_mod);  // the eight come without their mod too
    }
    CHECK(c.FindNamedWeapon("blacktail")->uniques == std::vector<std::string>{"bloodthirst"});
    CHECK(c.FindNamedWeapon("chicago_typewriter")->infinite_ammo);
    CHECK(c.FindNamedWeapon("longshot")->pierce_count == 6);
    CHECK(c.economy().rewards.named.boss > c.economy().rewards.named.other);
}

TEST_CASE("the content refuses a named gun on an unknown gun, a pierce without its share, a lower rarity", "[named]") {
    const auto with = [](json named) {
        return Content::LoadFromStrings(test::EditFixture([&named](json&, json& weapons, json&, json&, json&) {
            weapons["named"] = json::array({named});
        }));
    };
    CHECK(with({{"id", "x"}, {"name", "X"}, {"base", "pistol"}, {"description", "Fine."}}).ok());
    CHECK_FALSE(with({{"id", "x"}, {"name", "X"}, {"base", "laser"}, {"description", "No such gun."}}).ok());
    CHECK_FALSE(with({{"id", "x"}, {"name", "X"}, {"base", "pistol"}, {"description", "D."}, {"pierce_count", 2}}).ok());
    CHECK_FALSE(with({{"id", "x"}, {"name", "X"}, {"base", "pistol"}, {"description", "D."}, {"rarity", "rare"}}).ok());
    CHECK_FALSE(with({{"id", "x"}, {"name", "X"}, {"base", "pistol"}, {"description", "D."}, {"uniques", {"nothing"}}}).ok());
    CHECK_FALSE(with({{"id", "x"}, {"name", "X"}, {"base", "pistol"}, {"description", "D."}, {"bomblets", 4}}).ok());
}

TEST_CASE("a named gun is its base's legendary roll with its name, its uniques once and its own damage", "[named]") {
    const auto content = test::Load(NamedSources(0.0));
    const NamedWeaponDef* sting = content->FindNamedWeapon("sting");
    REQUIRE(sting != nullptr);
    Rng rng(7);
    const WeaponInstance w = MakeNamedWeapon(rng, *content, Capabilities::All(), *sting, "w1");
    CHECK(w.base_id == "pistol");
    CHECK(w.named_id == "sting");
    CHECK(w.rarity == Rarity::Legendary);
    CHECK(std::count_if(w.affixes.begin(), w.affixes.end(), [](const Affix& a) { return a.unique_id == "executioner_rounds"; }) == 1);
    CHECK(std::any_of(w.affixes.begin(), w.affixes.end(), [](const Affix& a) { return a.kind == AffixKind::DamagePct && a.value == -25.0; }));
    CHECK(NamedOf(*content, w) == sting);
    CHECK(WeaponDisplayName(*content, w) == "Sting");
    WeaponInstance plain = w;
    plain.named_id.clear();
    CHECK(NamedOf(*content, plain) == nullptr);
    CHECK(WeaponDisplayName(*content, plain) == "Pistol");
    Affix less;
    less.kind = AffixKind::DamagePct;
    less.value = -25.0;
    CHECK(DescribeAffix(less) == "-25% damage");
}

TEST_CASE("a reward offer holds a named gun by its chance, never one the run holds", "[named]") {
    test::Harness h(test::Load(NamedSources(1.0)));
    REQUIRE(h.rc.StartRun("alpha", 11).ok());
    const auto& offer = FirstOffer(h);
    const auto named = std::find_if(offer.begin(), offer.end(), [](const RewardChoice& c) { return !c.weapon.named_id.empty(); });
    REQUIRE(named != offer.end());
    CHECK(named->kind == RewardKind::Weapon);
    CHECK(named->rarity == Rarity::Legendary);
    // A named gun of the gun the run started with comes beside it (test_beside_base.cpp); never one the run holds.
    CHECK(std::none_of(h.rc.state().weapons.begin(), h.rc.state().weapons.end(),
                       [&](const WeaponInstance& w) { return w.named_id == named->weapon.named_id; }));
    // Its name in the views.
    const RunSnapshot snap = h.rc.Snapshot(1.0);
    const bool titled = std::any_of(snap.reward_offers.begin(), snap.reward_offers.end(), [](const OfferView& o) {
        return o.title.rfind("Sting", 0) == 0 || o.title.rfind("Hammer", 0) == 0;
    });
    CHECK(titled);
}

TEST_CASE("without a chance no named gun, and the offer is the same as before named guns", "[named]") {
    test::Harness with(test::Load(NamedSources(0.0)));
    test::Harness without(test::LoadFixture());
    REQUIRE(with.rc.StartRun("alpha", 5).ok());
    REQUIRE(without.rc.StartRun("alpha", 5).ok());
    const auto& a = FirstOffer(with);
    const auto& b = FirstOffer(without);
    REQUIRE(a.size() == b.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        CHECK(a[i].kind == b[i].kind);
        CHECK(a[i].weapon.base_id == b[i].weapon.base_id);
        CHECK(a[i].weapon.named_id.empty());
        CHECK(a[i].perk_id == b[i].perk_id);
    }
}

TEST_CASE("online runs never offer one", "[named][online]") {
    RunControllerOptions options;
    options.capabilities = Capabilities::All();
    options.named_guns = false;
    RunController rc(test::Load(NamedSources(1.0)), Profile{}, options);
    REQUIRE(rc.StartRun("alpha", 11).ok());
    test::ClearArena(rc, 0.0);
    REQUIRE(rc.ContinueToRewards().ok());
    for (const RewardChoice& c : rc.state().reward_offer) CHECK(c.weapon.named_id.empty());
}

TEST_CASE("a named gun chosen: its kill reload, and its name kept through a resume", "[named]") {
    test::Harness h(test::Load(NamedSources(1.0)));
    REQUIRE(h.rc.StartRun("alpha", 11).ok());
    const std::string started = h.rc.state().loadout.weapon_id;
    const auto& offer = FirstOffer(h);
    const auto it = std::find_if(offer.begin(), offer.end(), [](const RewardChoice& c) { return !c.weapon.named_id.empty(); });
    REQUIRE(it != offer.end());
    const std::string base = it->weapon.base_id, id = it->weapon.named_id;
    const NamedWeaponDef* def = h.rc.content().FindNamedWeapon(id);
    REQUIRE(def != nullptr);
    REQUIRE(h.rc.ChooseReward(static_cast<std::size_t>(it - offer.begin())).ok());
    const WeaponInstance* held = HeldNamed(h.rc.state(), id);
    REQUIRE(held != nullptr);
    CHECK(held->base_id == base);
    const std::string instance = held->instance_id;
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    REQUIRE(h.rc.SaveResumePoint("{}").ok());
    // Its name in the resume point.
    RunState parsed;
    REQUIRE(ParseRunResume(h.rc.profile().active_run->resume, parsed).ok());
    const WeaponInstance* kept = HeldNamed(parsed, id);
    REQUIRE(kept != nullptr);
    CHECK(kept->base_id == base);
    // A kill with it loads its rounds back; a kill with the gun the run started with does not.
    REQUIRE(h.rc.BeginArena(10.0).ok());
    KillEvent kill;
    kill.now = 11.0;
    kill.by_player = true;
    kill.weapon_id = base;
    kill.weapon_instance_id = instance;  // the named one (a plain gun of its base may be beside it)
    kill.enemy_id = "e1";
    CHECK(h.rc.OnEnemyKilled(kill).refill_rounds == def->reload_on_kill);
    CHECK(def->reload_on_kill > 0);
    kill.weapon_id = started;
    kill.weapon_instance_id.reset();
    kill.enemy_id = "e2";
    kill.now = 12.0;
    CHECK(h.rc.OnEnemyKilled(kill).refill_rounds == 0);
}

// The pack (the user's Weapon Workshop picks, 2026-12-01: "if they don't have the mods, they can't have them, the mod shouldn't
// break without them either, just have less weapons and uniques without new models").
namespace {
json PackGun(const char* id, const char* base, bool needsMod) {
    json gun = {{"id", id}, {"name", id}, {"base", base}, {"description", "A look of its own."}, {"needs_mod", needsMod},
                {"mod", {{"name", "A Pack"}, {"url", "https://www.nexusmods.com/residentevil5goldedition/mods/1"},
                         {"files", json::array({{{"name", "uWp02.arc"}, {"size", 100}}})}}}};
    return gun;
}
}  // namespace

TEST_CASE("a pack unique is offered only once its mod's files are found; a named gun with a look comes either way", "[named]") {
    const auto offered = [](bool installed, bool needsMod) {
        test::Harness h(test::Load(test::EditFixture([needsMod](json&, json& weapons, json&, json&, json& economy) {
            weapons["named"] = json::array({PackGun("pack_pistol", "pistol", needsMod), PackGun("pack_shotgun", "shotgun", needsMod)});
            economy["rewards"]["named"] = {{"boss", 1.0}, {"champion", 1.0}, {"other", 1.0}};
        })));
        if (installed) h.rc.SetInstalledModWeapons({"pack_pistol", "pack_shotgun"});
        REQUIRE(h.rc.StartRun("alpha", 11).ok());
        const auto& offer = FirstOffer(h);
        return std::any_of(offer.begin(), offer.end(), [](const RewardChoice& c) { return !c.weapon.named_id.empty(); });
    };
    CHECK_FALSE(offered(false, true));  // the pack without its mod: never
    CHECK(offered(true, true));         // with it
    CHECK(offered(false, false));       // a named gun whose mod is only its look: either way
}

TEST_CASE("a named gun's own stats take the place of its roll's of the same kind", "[named]") {
    const auto content = test::Load(test::EditFixture([](json&, json& weapons, json&, json&, json&) {
        weapons["named"] = json::array({{{"id", "keen"}, {"name", "Keen"}, {"base", "pistol"}, {"description", "Sharp."},
                                         {"affixes", json::array({{{"kind", "crit_chance"}, {"value", 0.25}}})}}});
    }));
    const NamedWeaponDef* keen = content->FindNamedWeapon("keen");
    REQUIRE(keen != nullptr);
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        Rng rng(seed);
        const WeaponInstance w = MakeNamedWeapon(rng, *content, Capabilities::All(), *keen, "w1");
        INFO(seed);
        CHECK(std::count_if(w.affixes.begin(), w.affixes.end(), [](const Affix& a) { return a.kind == AffixKind::CritChance; }) == 1);
        CHECK(std::any_of(w.affixes.begin(), w.affixes.end(), [](const Affix& a) { return a.kind == AffixKind::CritChance && a.value == 0.25; }));
    }
}

TEST_CASE("the content refuses a pack unique without its mod, a damage affix, a gun's look with folders", "[named]") {
    const auto with = [](json named) {
        return Content::LoadFromStrings(test::EditFixture([&named](json&, json& weapons, json&, json&, json&) {
            weapons["named"] = json::array({named});
        }));
    };
    CHECK(with(PackGun("ok", "pistol", true)).ok());
    json noMod = PackGun("x", "pistol", true);
    noMod.erase("mod");
    CHECK_FALSE(with(noMod).ok());
    json damage = PackGun("x", "pistol", false);
    damage["affixes"] = json::array({{{"kind", "damage_pct"}, {"value", 10}}});
    CHECK_FALSE(with(damage).ok());
    json folders = PackGun("x", "pistol", false);
    folders["mod"]["folders"] = json::array({"sound/bgm"});
    CHECK_FALSE(with(folders).ok());
    json badPage = PackGun("x", "pistol", false);
    badPage["mod"]["url"] = "https://example.com/gun";
    CHECK_FALSE(with(badPage).ok());
}

// Each mod gun's own picture (the user, 2026-12-01: "the mod guns need to have their own icons ... in the same manner as the
// base game"): its pack's own item picture sheet (RE4 VR's, REVelations') or a render of its model in configs/guns, a
// 102x102 picture like the game's cuts. A sheet gun ships its cut of its pack's sheet in configs/guns too (the user,
// 2026-12-27: "Chicago typewritter doesn't have the correct icon, I still see the AK-47 one"): Rogue Launcher hands out a
// pack's gun archives only, never its ShopResource.arc, and without the sheet it wore its base gun's picture.
TEST_CASE("every mod gun has a picture of its own: its pack's sheet or a 102x102 render in configs/guns", "[named]") {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    int sheets = 0, renders = 0;
    for (const NamedWeaponDef& n : shipped.content->named_weapons()) {
        INFO(n.id);
        REQUIRE(n.mod.has_value());
        if (n.mod->portrait.has_value()) {
            ++sheets;
            CHECK(n.mod->portrait->file == "ShopResource.arc");
            CHECK(n.mod->portrait->entry == "id\\jpn\\cockpit\\cp05_360_NOMIP_BM");
            const std::string& url = n.mod->url;
            CHECK((url.ends_with("/196") || url.ends_with("/1206")));  // the packs that bring their own sheet
        } else {
            ++renders;
        }
        // Every one has its picture in configs/guns: a sheet gun's for a pack that came without its sheet.
        CHECK(n.picture == n.id + ".png");
        // A PNG, its IHDR's width and height (big-endian, bytes 16 to 23) the item picture's 102 x 102, with alpha (colour
        // type 6 at byte 25).
        std::ifstream in(test::ConfigDir() / "guns" / n.picture, std::ios::binary);
        REQUIRE(in.good());
        std::vector<unsigned char> head(26);
        in.read(reinterpret_cast<char*>(head.data()), static_cast<std::streamsize>(head.size()));
        REQUIRE(in.gcount() == 26);
        CHECK(head[1] == 'P');
        CHECK(head[2] == 'N');
        CHECK(head[3] == 'G');
        const auto be32 = [&](std::size_t at) { return (head[at] << 24) | (head[at + 1] << 16) | (head[at + 2] << 8) | head[at + 3]; };
        CHECK(be32(16) == 102);
        CHECK(be32(20) == 102);
        CHECK(head[25] == 6);
    }
    // The Chicago Typewriter wears RE4 VR's Thompson since 2026-12-02 (the user: "the weapon model was the UMP45? not the
    // thompson"): its pack's sheet (and its cut of it in configs/guns), no render.
    CHECK(sheets == 10);
    CHECK(renders == 9);
}

TEST_CASE("the content takes a gun's picture as a file name of configs/guns and its pack's sheet as {file, entry}", "[named]") {
    const auto with = [](json named) {
        return Content::LoadFromStrings(test::EditFixture([&named](json&, json& weapons, json&, json&, json&) {
            weapons["named"] = json::array({named});
        }));
    };
    json rendered = PackGun("x", "pistol", true);
    rendered["picture"] = "x.png";
    CHECK(with(rendered).ok());
    json sheet = PackGun("x", "pistol", true);
    sheet["mod"]["portrait"] = {{"file", "ShopResource.arc"}, {"entry", "id\\jpn\\cockpit\\cp05_360_NOMIP_BM"}};
    CHECK(with(sheet).ok());
    for (const char* bad : {"x.jpg", "guns/x.png", "..\\x.png", "c:x.png"}) {
        INFO(bad);
        json b = rendered;
        b["picture"] = bad;
        CHECK_FALSE(with(b).ok());
    }
    json noMod = rendered;
    noMod.erase("mod");
    noMod["needs_mod"] = false;
    CHECK_FALSE(with(noMod).ok());  // a picture is its mod's look's
    json image = sheet;
    image["mod"]["portrait"] = {{"file", "gun.png"}};  // an image, not the sheet's entry
    CHECK_FALSE(with(image).ok());
    json cropped = sheet;
    cropped["mod"]["portrait"]["crop"] = json::array({0, 0, 102, 102});  // the base gun's cut is taken, not a crop
    CHECK_FALSE(with(cropped).ok());
}

// A player's own gun (the Next Plan's Part 2, step 1: mods\Custom\<folder>\gun.json): in the content as a named gun, never
// offered by chance yet; the tester's TEST WEAPON hands it, and any named gun, with its stats.
TEST_CASE("a player's own gun is never offered by chance; the tester hands it and the named guns", "[named]") {
    // On both of the fixture's guns (a run starts with one of them, whose named guns are never offered).
    const auto sources = test::EditFixture([](json&, json& weapons, json&, json&, json& economy) {
        weapons["named"] = json::array(
            {{{"id", "custom_test"}, {"name", "Test Gun"}, {"base", "pistol"}, {"description", "My own."}, {"custom", true},
              {"magazine", 5}, {"picture", "picture.png"}},
             {{"id", "custom_boom"}, {"name", "Boom"}, {"base", "shotgun"}, {"description", "My own too."}, {"custom", true}},
             {{"id", "sting"}, {"name", "Sting"}, {"base", "pistol"}, {"description", "A kill loads two back."}, {"reload_on_kill", 2}},
             {{"id", "hammer"}, {"name", "Hammer"}, {"base", "shotgun"}, {"description", "Every hit knocks down."}, {"knockdown", true}}});
        economy["rewards"]["named"] = {{"boss", 1.0}, {"champion", 1.0}, {"other", 1.0}};
    });
    const ContentLoadResult loaded = Content::LoadFromStrings(sources);
    for (const std::string& e : loaded.errors) UNSCOPED_INFO(e);
    REQUIRE(loaded.ok());
    CHECK(loaded.content->FindNamedWeapon("custom_test")->custom);
    // By chance (every offer one): Sting and Hammer, never the player's own, over many runs.
    int named = 0;
    for (std::uint64_t seed = 1; seed <= 30; ++seed) {
        test::Harness h(loaded.content);
        REQUIRE(h.rc.StartRun("alpha", seed).ok());
        for (const RewardChoice& c : FirstOffer(h)) {
            CHECK(c.weapon.named_id.rfind("custom_", 0) != 0);
            named += c.weapon.named_id == "sting" || c.weapon.named_id == "hammer" ? 1 : 0;
        }
    }
    CHECK(named > 0);  // the chance works: only the player's own are left out
}

TEST_CASE("the tester's TEST WEAPON hands a named gun or a player's own with its stats", "[named][builds]") {
    const auto sources = test::EditFixture([](json&, json& weapons, json& characters, json&, json&) {
        characters["characters"].push_back(json{{"id", "tester"}, {"name", "Tester"}, {"tester_only", true}, {"starting_weapons", {"pistol"}}});
        for (json& w : weapons["weapons"]) {  // the tester takes game weapons only
            if (w["id"] == "pistol") w["game_item"] = 0x0102;
            if (w["id"] == "shotgun") w["game_item"] = 0x0104;
        }
        weapons["named"] = json::array(
            {{{"id", "custom_test"}, {"name", "Test Gun"}, {"base", "pistol"}, {"description", "My own."}, {"custom", true},
              {"magazine", 5}},
             {{"id", "hammer"}, {"name", "Hammer"}, {"base", "shotgun"}, {"description", "Every hit knocks down."}, {"knockdown", true}}});
    });
    const ContentLoadResult loaded = Content::LoadFromStrings(sources);
    for (const std::string& e : loaded.errors) UNSCOPED_INFO(e);
    REQUIRE(loaded.ok());
    test::Harness h(loaded.content);
    h.rc.SetTesterCharacters(true);
    REQUIRE(h.rc.StartRun("tester", 2).ok());
    REQUIRE(h.rc.TesterSetWeapon("pistol", "custom_test").ok());
    REQUIRE(h.rc.state().weapons.size() == 1);
    const WeaponInstance own = h.rc.state().weapons.front();
    CHECK(own.base_id == "pistol");
    CHECK(own.named_id == "custom_test");
    CHECK(own.rarity == Rarity::Legendary);
    // Picked again: the same gun, kept; the plain pistol is another one.
    REQUIRE(h.rc.TesterSetWeapon("pistol", "custom_test").ok());
    CHECK(h.rc.state().weapons.front().instance_id == own.instance_id);
    REQUIRE(h.rc.TesterSetWeapon("pistol").ok());
    CHECK(h.rc.state().weapons.front().named_id.empty());
    REQUIRE(h.rc.TesterSetWeapon("shotgun", "hammer").ok());
    CHECK(h.rc.state().weapons.front().named_id == "hammer");
    // A named gun on another gun, or none of that name: refused, the gun kept.
    CHECK_FALSE(h.rc.TesterSetWeapon("pistol", "hammer").ok());
    CHECK_FALSE(h.rc.TesterSetWeapon("pistol", "nothing").ok());
    CHECK(h.rc.state().weapons.front().named_id == "hammer");
}
