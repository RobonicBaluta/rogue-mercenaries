// The Credits crate (rm/crates.h; desk card shop, the user's answers on the Credits Shop and Crate workshop, 2026-12-27,
// https://claude.ai/artifact/EhZnJ218uo6oJDpfo2M9Dh): configs/crates.json read with its checks, what the first crate holds
// and its odds, one draw, every drop its own (pattern and wear), the price and the free crates, scrapping, wearing one a gun,
// name looks once, poses, the partner's wire, the save, and the paint's new patterns and wear.
#include <algorithm>
#include <cstdio>
#include <functional>
#include <cmath>
#include <fstream>
#include <map>
#include <utility>
#include <set>
#include <sstream>
#include <string>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "rm/crates.h"
#include "rm/effects.h"
#include "rm/gun_finish.h"
#include "rm/profile.h"
#include "rm/rng.h"
#include "rm/season.h"
#include "test_support.h"

using namespace rm;
using namespace rm::crates;

namespace {

std::string CratesText() {
    std::ifstream in(test::ConfigDir() / "crates.json", std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

Catalogue RealCatalogue() {
    std::string error;
    const auto c = LoadCatalogue(CratesText(), &error);
    INFO(error);
    REQUIRE(c.has_value());
    return *c;
}

// crates.json with one edit, to show each check bites.
std::string Edited(const std::function<void(nlohmann::json&)>& edit) {
    nlohmann::json j = nlohmann::json::parse(CratesText());
    edit(j);
    return j.dump();
}

// The shipped catalogue with one pose of its own (the tests' own: the shipped poses may change).
Catalogue WithPose() {
    const std::string text = Edited([](nlohmann::json& j) {
        j["poses"] = nlohmann::json::array({{{"id", "pose-test"}, {"name", "Test Pose"}, {"price", 7500}, {"archive", "uEm80"},
                                             {"list", "pawn\\em\\em80\\motion\\em80"}, {"index", 0x29}, {"seconds", 2.0}}});
        nlohmann::json crates = nlohmann::json::array();  // the crates of the shipped taunts go with them
        for (const auto& c : j["crates"])
            if (!c.contains("taunts")) crates.push_back(c);
        j["crates"] = crates;
    });
    std::string error;
    const auto c = LoadCatalogue(text, &error);
    INFO(error);
    REQUIRE(c.has_value());
    return *c;
}

// A taunt's id must fit the partner's message (the adapter's taunt_set.h: 24 bytes, zero padded).
constexpr std::size_t tauntset_id_limit() { return 24; }

Profile Rich(std::int64_t credits) {
    Profile p;
    p.credits = Ledger(credits);
    return p;
}

constexpr const char* kToday = "2026-12-28";
constexpr const char* kNow = "2026-12-28T12:00:00Z";

}  // namespace

TEST_CASE("crates.json: the first crate is the workshop's: 6 finishes on 8 guns, Molten on two, 14 name looks, 5,000", "[crates]") {
    const Catalogue cat = RealCatalogue();
    const Crate* field = cat.FindCrate("field");
    REQUIRE(field != nullptr);
    CHECK(field->price == 5000);           // prices "steep"
    CHECK(cat.scrap == Catch::Approx(0.25));  // a quarter of the crate's price
    CHECK(cat.patterns == 1000);
    const std::vector<Entry> all = Contents(cat, *field);
    CHECK(all.size() == 64);
    std::map<std::string, int> perFinish;
    int looks = 0;
    for (const Entry& c : all) {
        if (c.look) ++looks;
        else ++perFinish[c.finish];
    }
    CHECK(looks == 14);
    for (const char* f : {"olive", "worn", "desert", "urban", "bone", "heat"}) CHECK(perFinish[f] == 8);
    CHECK(perFinish["molten"] == 2);
    // The legendaries are Molten alone (crate only), on the M92F and the Lightning Hawk.
    for (const Entry& c : all) {
        if (c.rarity == Rarity::Legendary) {
            CHECK(c.finish == "molten");
            CHECK((c.gun == "m92f" || c.gun == "lhawk"));
        }
    }
    // The odds shown: 55, 27, 12, 5, 1.
    const auto chances = Chances(cat, *field);
    CHECK(chances[0] == Catch::Approx(55.0));
    CHECK(chances[1] == Catch::Approx(27.0));
    CHECK(chances[2] == Catch::Approx(12.0));
    CHECK(chances[3] == Catch::Approx(5.0));
    CHECK(chances[4] == Catch::Approx(1.0));
    // A plain set of name looks: two plates, four colours, four badges, four titles; no metal, shine or banner.
    std::map<season::Kind, int> kinds;
    for (const Look& l : cat.looks) {
        ++kinds[l.item.kind];
        CHECK(l.item.metal == 0);
        CHECK_FALSE(l.item.shine);
        CHECK(l.item.picture.empty());
        CHECK(IsLookId(l.item.id));
    }
    CHECK(kinds[season::Kind::Plate] == 2);
    CHECK(kinds[season::Kind::Colour] == 4);
    CHECK(kinds[season::Kind::Badge] == 4);
    CHECK(kinds[season::Kind::Title] == 4);
    // The season keeps its own finishes: none of its ids here.
    for (const Finish& f : cat.finishes)
        for (const char* season : {"gold", "chrome", "nightops", "arctic", "uroboros"}) CHECK(f.id != season);
    // Each gun's model is its game item's (wpNN, NN its low byte).
    for (const Gun& g : cat.guns) {
        char want[8];
        std::snprintf(want, sizeof want, "wp%02x", static_cast<unsigned>(g.item & 0xFF));
        CHECK(g.model == want);
    }
}

TEST_CASE("crates.json's checks bite", "[crates]") {
    const auto bad = [](const std::function<void(nlohmann::json&)>& edit) {
        std::string error;
        const auto c = LoadCatalogue(Edited(edit), &error);
        INFO(error);
        return !c.has_value() && !error.empty();
    };
    CHECK(bad([](nlohmann::json& j) { j["finishes"][0]["rarity"] = "mythic"; }));
    CHECK(bad([](nlohmann::json& j) { j["finishes"][0]["pattern"] = "polka"; }));
    CHECK(bad([](nlohmann::json& j) { j["finishes"][0]["id"] = "a-b"; }));  // a drop's key splits at '-'
    CHECK(bad([](nlohmann::json& j) { j["finishes"][1]["id"] = j["finishes"][0]["id"]; }));
    CHECK(bad([](nlohmann::json& j) { j["finishes"][2]["ramp"] = nlohmann::json::array({{0.5, "#000000"}, {0.2, "#ffffff"}}); }));
    CHECK(bad([](nlohmann::json& j) { j["finishes"][6]["guns"] = nlohmann::json::array({"nogun"}); }));
    CHECK(bad([](nlohmann::json& j) { j["looks"][0]["id"] = "plate-sand"; }));  // not cr-
    CHECK(bad([](nlohmann::json& j) { j["looks"][0]["kind"] = "finish"; }));
    CHECK(bad([](nlohmann::json& j) { j["crates"][0]["price"] = 0; }));
    CHECK(bad([](nlohmann::json& j) { j["crates"][0]["looks"].push_back("cr-nothing"); }));
    CHECK(bad([](nlohmann::json& j) { j["crates"][0]["from"] = "soon"; }));
    CHECK(bad([](nlohmann::json& j) { j["odds"] = {{"common", 0}, {"uncommon", 0}, {"rare", 0}, {"epic", 0}, {"legendary", 0}}; }));
    CHECK(bad([](nlohmann::json& j) { j["guns"][0]["model"] = "pl00"; }));
    CHECK(bad([](nlohmann::json& j) { j["crates"] = nlohmann::json::array(); }));
    CHECK(bad([](nlohmann::json& j) {
        j["poses"] = nlohmann::json::array({{{"id", "p"}, {"name", "P"}, {"price", 100}, {"archive", "a"}, {"list", "l"}, {"index", 300}}});
    }));
}

TEST_CASE("a draw: the odds, a pattern 1 to 1,000 and a wear by their weights", "[crates]") {
    const Catalogue cat = RealCatalogue();
    const Crate& field = *cat.FindCrate("field");
    Rng rng(20261227);
    std::array<int, kRarities> rarity{};
    std::array<int, kWears> wear{};
    int finishes = 0, low = 0, high = 0;
    std::set<int> patterns;
    constexpr int kDraws = 200000;
    const StringSet none;
    for (int i = 0; i < kDraws; ++i) {
        const Draw d = DrawOne(cat, field, none, rng);
        ++rarity[static_cast<std::size_t>(d.what.rarity)];
        if (d.what.look) {
            CHECK(d.pattern == 0);
            continue;
        }
        ++finishes;
        REQUIRE(d.pattern >= 1);
        REQUIRE(d.pattern <= 1000);
        patterns.insert(d.pattern);
        low += d.pattern <= 500 ? 1 : 0;
        high += d.pattern > 500 ? 1 : 0;
        ++wear[static_cast<std::size_t>(d.wear)];
    }
    const double odds[kRarities] = {0.55, 0.27, 0.12, 0.05, 0.01};
    for (int r = 0; r < kRarities; ++r) CHECK(rarity[static_cast<std::size_t>(r)] / double(kDraws) == Catch::Approx(odds[r]).margin(0.005));
    CHECK(patterns.size() == 1000);
    CHECK(std::abs(low - high) < finishes / 50);
    CHECK(wear[0] / double(finishes) == Catch::Approx(0.20).margin(0.01));
    CHECK(wear[1] / double(finishes) == Catch::Approx(0.50).margin(0.01));
    CHECK(wear[2] / double(finishes) == Catch::Approx(0.30).margin(0.01));
}

TEST_CASE("a name look comes once: owned ones are left out of the draw", "[crates]") {
    const Catalogue cat = RealCatalogue();
    const Crate& field = *cat.FindCrate("field");
    StringSet owned(field.looks.begin(), field.looks.end());
    Rng rng(7);
    for (int i = 0; i < 20000; ++i) CHECK_FALSE(DrawOne(cat, field, owned, rng).what.look);
    // OPEN 5 never gives one look twice in the same five.
    Profile p = Rich(10'000'000);
    for (int i = 0; i < 300; ++i) {
        const auto opened = Open(cat, p, "field", 5, static_cast<std::uint64_t>(i), kToday, kNow, false);
        REQUIRE(opened.ok());
        std::set<std::string> seen;
        for (const Draw& d : opened->draws)
            if (d.what.look) CHECK(seen.insert(d.what.item).second);
    }
    // ... and over all of them, each look once: the profile owns each at most once, and all 14 after 300 x 5.
    CHECK(p.crates.looks.size() == 14);
}

TEST_CASE("opening: 5,000 a crate, a free crate first, OPEN 5, nothing when short, the unlocked package's for show", "[crates]") {
    const Catalogue cat = RealCatalogue();
    Profile p = Rich(12'000);
    auto one = Open(cat, p, "field", 1, 1, kToday, kNow, false);
    REQUIRE(one.ok());
    CHECK(one->spent == 5000);
    CHECK(p.credits.balance() == 7000);
    CHECK(p.credits.Contains("crate:1"));
    CHECK(p.crates.opened == 1);
    REQUIRE(one->draws.size() == 1);
    if (!one->draws[0].what.look) {
        REQUIRE(p.crates.drops.size() == 1);
        const CrateDrop& d = p.crates.drops[0];
        CHECK(d.serial == 1);
        CHECK(d.crate == "field");
        CHECK(d.at == kToday);
        CHECK(p.crates.unseen.count("d1") == 1);  // NEW until looked at
        CHECK(one->drops[0] == 1);
    }
    // OPEN 5 at 7,000: refused, nothing changes.
    const auto five = Open(cat, p, "field", 5, 2, kToday, kNow, false);
    CHECK_FALSE(five.ok());
    CHECK(five.code() == ErrorCode::InsufficientFunds);
    CHECK(p.credits.balance() == 7000);
    CHECK(p.crates.opened == 1);
    // Two free crates: OPEN 5 spends them, and Credits for the other three (15,000: refused at 7,000; given 20,000 more).
    CHECK(GiveFree(p, FreeReason::Marathon, "run_0007"));
    CHECK(GiveFree(p, FreeReason::Career, "car-kills:2"));
    CHECK(p.crates.free == 2);
    CHECK_FALSE(Open(cat, p, "field", 5, 3, kToday, kNow, false).ok());
    CHECK(p.crates.free == 2);
    REQUIRE(p.credits.Credit("bank:run_0008", 20'000) == TxResult::Applied);
    const auto opened = Open(cat, p, "field", 5, 4, kToday, kNow, false);
    REQUIRE(opened.ok());
    CHECK(opened->free_used == 2);
    CHECK(opened->spent == 15'000);
    CHECK(p.credits.balance() == 12'000);
    CHECK(p.crates.free == 0);
    CHECK(p.crates.opened == 6);
    CHECK(p.credits.Contains("crate:2"));
    // A free crate alone costs nothing.
    CHECK(GiveFree(p, FreeReason::Week, IsoWeek(kToday)));
    const auto free = Open(cat, p, "field", 1, 5, kToday, kNow, false);
    REQUIRE(free.ok());
    CHECK(free->spent == 0);
    CHECK(free->free_used == 1);
    CHECK(p.credits.balance() == 12'000);
    // For show (the unlocked package): draws, and the profile untouched.
    Profile shown = Rich(0);
    const auto show = Open(cat, shown, "field", 5, 6, kToday, kNow, true);
    REQUIRE(show.ok());
    CHECK(show->draws.size() == 5);
    CHECK(shown.crates == CratesRecord{});
    CHECK(shown.credits.balance() == 0);
    // An unknown crate, one not on sale yet.
    CHECK(Open(cat, p, "nothing", 1, 7, kToday, kNow, false).code() == ErrorCode::UnknownId);
    Catalogue later = cat;
    later.crates[0].from = "2027-03-01T00:00:00Z";
    CHECK(Open(later, p, "field", 1, 8, kToday, kNow, false).code() == ErrorCode::Locked);
}

TEST_CASE("every drop its own: its pattern and wear paint it, the same drop alike on every PC", "[crates]") {
    const Catalogue cat = RealCatalogue();
    const Finish& desert = *cat.FindFinish("desert");
    const gunfinish::Paint a = DropPaint(desert, 412, 0);
    const gunfinish::Paint b = DropPaint(desert, 413, 0);
    const gunfinish::Paint again = DropPaint(desert, 412, 0);
    CHECK(a.seed != b.seed);
    CHECK(a.seed == again.seed);
    CHECK(a.seed != desert.paint.seed);
    CHECK(DropPaint(desert, 412, 0).wear == 0.0f);
    CHECK(DropPaint(desert, 412, 1).wear == Catch::Approx(0.5f));
    CHECK(DropPaint(desert, 412, 2).wear == Catch::Approx(1.0f));
    // Two patterns of one finish differ somewhere on the texture.
    int differ = 0;
    for (int i = 0; i < 64; ++i)
        for (int k = 0; k < 64; ++k)
            if (std::abs(gunfinish::PatternAt(a, i / 64.0f, k / 64.0f) - gunfinish::PatternAt(b, i / 64.0f, k / 64.0f)) > 0.05f) ++differ;
    CHECK(differ > 500);
    // Its model's id: the finish, the pattern and the wear ("fwp1ddesert-412-1"; a long one goes to a hashed folder).
    CHECK(DropFinishKey("desert", 412, 1) == "desert-412-1");
    CHECK(gunfinish::FinishId("wp1d", DropFinishKey("desert", 412, 1)) == "fwp1ddesert-412-1");
    CrateDrop drop;
    drop.gun = "ak74";
    drop.finish = "desert";
    CHECK(DropName(cat, drop) == "DESERT AK-74");
    CHECK(PatternText(87) == "#0087");
    CHECK(PatternText(1000) == "#1000");
}

TEST_CASE("scrap: a quarter of the crate's price, never the one worn", "[crates]") {
    const Catalogue cat = RealCatalogue();
    Profile p = Rich(0);
    CrateDrop d;
    d.serial = 5;
    d.crate = "field";
    d.gun = "m92f";
    d.finish = "olive";
    p.crates.drops.push_back(d);
    d.serial = 6;
    p.crates.drops.push_back(d);
    p.crates.next_serial = 7;
    p.crates.unseen = {"d5", "d6"};
    CHECK(ScrapValue(cat, p.crates.drops[0]) == 1250);
    // Worn: refused.
    REQUIRE(WearDrop(cat, p, 5).ok());
    CHECK(Scrap(cat, p, 5).code() == ErrorCode::NotEligible);
    const auto scrapped = Scrap(cat, p, 6);
    REQUIRE(scrapped.ok());
    CHECK(*scrapped == 1250);
    CHECK(p.credits.balance() == 1250);
    CHECK(p.credits.Contains("scrap:6"));
    CHECK(FindDrop(p, 6) == nullptr);
    CHECK(p.crates.unseen.count("d6") == 0);
    CHECK(Scrap(cat, p, 6).code() == ErrorCode::UnknownId);
}

TEST_CASE("wearing: one drop a gun, A again takes it off; a name look a slot", "[crates]") {
    const Catalogue cat = RealCatalogue();
    Profile p = Rich(0);
    for (std::int64_t s = 1; s <= 3; ++s) {
        CrateDrop d;
        d.serial = s;
        d.crate = "field";
        d.gun = s < 3 ? "ak74" : "m92f";
        d.finish = s == 1 ? "desert" : "olive";
        d.pattern = static_cast<int>(s * 100);
        p.crates.drops.push_back(d);
    }
    CHECK(*WearDrop(cat, p, 1));
    CHECK(WornOn(p, "ak74")->serial == 1);
    CHECK(*WearDrop(cat, p, 2));  // in place of the one on the AK-74
    CHECK(WornOn(p, "ak74")->serial == 2);
    CHECK(*WearDrop(cat, p, 3));
    CHECK(WornOn(p, "m92f")->serial == 3);
    CHECK_FALSE(*WearDrop(cat, p, 3));
    CHECK(WornOn(p, "m92f") == nullptr);
    CHECK(TakeOffGun(p, "ak74"));
    CHECK(WornOn(p, "ak74") == nullptr);
    CHECK(WearDrop(cat, p, 99).code() == ErrorCode::UnknownId);
    // Name looks: only owned ones (any with `everything`), one a slot, again takes it off.
    CHECK_FALSE(WearLook(cat, p, "cr-title-lucky", false).has_value());
    p.crates.looks = {"cr-title-lucky", "cr-title-scavenger", "cr-colour-rust"};
    CHECK(WearLook(cat, p, "cr-title-lucky", false) == season::Kind::Title);
    CHECK(WornLooks(cat, p, false).title == "cr-title-lucky");
    CHECK(WearLook(cat, p, "cr-title-scavenger", false) == season::Kind::Title);
    CHECK(WornLooks(cat, p, false).title == "cr-title-scavenger");
    CHECK(WearLook(cat, p, "cr-colour-rust", false) == season::Kind::Colour);
    CHECK(WearLook(cat, p, "cr-colour-rust", false) == season::Kind::Colour);
    CHECK(WornLooks(cat, p, false).colour.empty());
    CHECK(WearLook(cat, p, "cr-badge-cup", true) == season::Kind::Badge);
    CHECK(WornLooks(cat, p, false).badge.empty());  // not owned: shown only with everything
    CHECK(WornLooks(cat, p, true).badge == "cr-badge-cup");
    // They draw as the season's: their items join its catalogue.
    season::Catalogue sc;
    AddTo(sc, cat);
    REQUIRE(sc.Find("cr-plate-hazard") != nullptr);
    CHECK(sc.Find("cr-plate-hazard")->kind == season::Kind::Plate);
    CHECK(sc.Find("cr-plate-hazard")->style == "stripes");
    CHECK(sc.Find("cr-plate-hazard")->hidden);
}

TEST_CASE("taunts: one for sale bought once into the set's first empty slot; the set's four slots; the clear's pick", "[crates][taunts]") {
    const Catalogue cat = WithPose();
    const Pose* pose = cat.FindPose("pose-test");
    REQUIRE(pose != nullptr);
    CHECK(pose->index == 0x29);
    CHECK(pose->Sold());
    Profile p = Rich(7000);
    // A new profile: OWN TAUNT on top, the rest empty; the clear plays the character's own.
    CHECK(WornTaunts(cat, p, false) == TauntSet{kOwnTaunt, "", "", ""});
    CHECK(TapSlot(WornTaunts(cat, p, false)) == 0);
    CHECK(PoseWorn(cat, p, false).empty());
    CHECK(BuyPose(cat, p, "pose-test").code() == ErrorCode::InsufficientFunds);
    REQUIRE(p.credits.Credit("bank:x", 1000) == TxResult::Applied);
    const auto bought = BuyPose(cat, p, "pose-test");
    REQUIRE(bought.ok());
    CHECK(*bought == 7500);
    CHECK(p.credits.balance() == 500);
    CHECK(p.crates.unseen.count("pose-test") == 1);  // NEW in the WARDROBE's TAUNTS until the cursor rests on it
    CHECK(WornTaunts(cat, p, false) == TauntSet{kOwnTaunt, "pose-test", "", ""});  // RIGHT: the first empty one
    CHECK(TauntsIn(WornTaunts(cat, p, false)) == 2);
    CHECK(BuyPose(cat, p, "pose-test").code() == ErrorCode::AlreadyUnlocked);
    // A taunt is in one slot at most: put on top, it leaves RIGHT; OWN TAUNT moves the same way.
    REQUIRE(SetTauntSlot(cat, p, 0, "pose-test", false).ok());
    CHECK(WornTaunts(cat, p, false) == TauntSet{"pose-test", "", "", ""});
    REQUIRE(SetTauntSlot(cat, p, 3, kOwnTaunt, false).ok());
    CHECK(WornTaunts(cat, p, false) == TauntSet{"pose-test", "", "", kOwnTaunt});
    CHECK(SetTauntSlot(cat, p, 4, kOwnTaunt, false).code == ErrorCode::InvalidArgument);
    CHECK(SetTauntSlot(cat, p, 1, "pose-none", false).code == ErrorCode::UnknownId);
    CHECK(ClearTauntSlot(p, 0));
    CHECK_FALSE(ClearTauntSlot(p, 0));
    CHECK(TapSlot(WornTaunts(cat, p, false)) == 3);  // the first one with a taunt, round from UP
    CHECK(ClearTauntSlot(p, 3));
    CHECK(TapSlot(WornTaunts(cat, p, false)) == -1);
    // The clear: own, RANDOM FROM MY SET (drawn from the set; OWN TAUNT drawn or an empty set: own), a taunt owned.
    REQUIRE(SetClearPose(cat, p, "pose-test", false).ok());
    CHECK(PoseWorn(cat, p, false) == "pose-test");
    CHECK(ClearPoseFor(cat, p, false, 1) == "pose-test");
    REQUIRE(SetClearPose(cat, p, kRandomPose, false).ok());
    CHECK(ClearPick(cat, p, false) == kRandomPose);
    CHECK(PoseWorn(cat, p, false).empty());
    CHECK(ClearPoseFor(cat, p, false, 7).empty());  // an empty set
    REQUIRE(SetTauntSlot(cat, p, 2, "pose-test", false).ok());
    for (std::uint64_t seed = 0; seed < 8; ++seed) CHECK(ClearPoseFor(cat, p, false, seed) == "pose-test");
    REQUIRE(SetClearPose(cat, p, "", false).ok());
    CHECK(ClearPick(cat, p, false).empty());
    // Not owned: refused, except with everything (the unlocked package).
    Profile other = Rich(0);
    CHECK(SetTauntSlot(cat, other, 1, "pose-test", false).code == ErrorCode::Locked);
    CHECK(SetClearPose(cat, other, "pose-test", false).code == ErrorCode::Locked);
    REQUIRE(SetTauntSlot(cat, other, 1, "pose-test", true).ok());
    CHECK(WornTaunts(cat, other, true)[1] == "pose-test");
    CHECK(WornTaunts(cat, other, false)[1].empty());
    CHECK(std::string(SlotName(0)) == "UP");
    CHECK(std::string(SlotName(3)) == "LEFT");
}

TEST_CASE("the Taunt Crate: never one owned, a rarity with nothing left skipped, all twenty in at most twenty crates", "[crates][taunts]") {
    const Catalogue cat = RealCatalogue();
    const Crate* crate = cat.FindCrate("taunts");
    REQUIRE(crate != nullptr);
    CHECK(crate->OnlyNew());
    CHECK(crate->taunts.size() == 20);
    for (const std::string& id : crate->taunts) {
        INFO(id);
        REQUIRE(cat.FindPose(id) != nullptr);
        CHECK_FALSE(cat.FindPose(id)->Sold());  // the crate's alone (t-sell "crate")
    }
    Profile p = Rich(crate->price * 25);
    CHECK(NewLeft(cat, *crate, p.crates.looks, p.crates.poses) == 20);
    CHECK(NewLeft(cat, *cat.FindCrate("field"), p.crates.looks, p.crates.poses) == -1);  // finishes: never runs out
    std::set<std::string> got;
    int opened = 0;
    for (std::uint64_t seed = 1; NewLeft(cat, *crate, p.crates.looks, p.crates.poses) > 0; ++seed) {
        const auto o = Open(cat, p, "taunts", 1, seed, kToday, kNow, false);
        REQUIRE(o.ok());
        ++opened;
        REQUIRE(o->draws.size() == 1);
        CHECK(o->draws[0].what.taunt);
        CHECK(got.insert(o->draws[0].what.item).second);  // never one owned
    }
    CHECK(opened == 20);
    CHECK(p.crates.poses.size() == 20);
    // The set's empty slots took the first three; the rest wait in the WARDROBE.
    CHECK(TauntsIn(WornTaunts(cat, p, false)) == 4);
    // All owned: it opens no more (and nothing is taken).
    const std::int64_t before = p.credits.balance();
    const auto again = Open(cat, p, "taunts", 1, 99, kToday, kNow, false);
    CHECK(again.code() == ErrorCode::NotEligible);
    CHECK(p.credits.balance() == before);
    // OPEN 5 with fewer than five left: refused.
    Profile q = Rich(crate->price * 10);
    for (std::size_t i = 0; i < 17; ++i) q.crates.poses.insert(crate->taunts[i]);
    CHECK(NewLeft(cat, *crate, q.crates.looks, q.crates.poses) == 3);
    CHECK(Open(cat, q, "taunts", 5, 3, kToday, kNow, false).code() == ErrorCode::NotEligible);
    const auto three = Open(cat, q, "taunts", 1, 3, kToday, kNow, false);
    REQUIRE(three.ok());
    CHECK(q.crates.poses.size() == 18);
    // The unlocked package's for show: draws, keeps nothing.
    Profile show = Rich(0);
    const auto shown = Open(cat, show, "taunts", 5, 5, kToday, kNow, true);
    REQUIRE(shown.ok());
    CHECK(shown->draws.size() == 5);
    CHECK(show.crates.poses.empty());
    // Owning every taunt (the achievement's count).
    Profile all;
    for (const Pose& pose : cat.poses) all.crates.poses.insert(pose.id);
    CHECK(TauntsOwned(cat, all) == std::pair<int, int>(27, 27));
    CHECK(TauntsOwned(cat, show).first == 0);
}

TEST_CASE("a taunt's archive: its list copied from the game's archive under the mod's own path, one a list; the shipped 27", "[crates][taunts]") {
    const Catalogue cat = WithPose();
    const Pose& pose = *cat.FindPose("pose-test");
    constexpr std::uint32_t kList = 0x76820D81, kTexture = 0x241F5DEB;
    const fx::Bytes list{'L', 'M', 'T', 0, 1, 2, 3, 4, 5, 6, 7};
    const fx::Bytes game = fx::WriteArchive({fx::ArcEntry{"pawn\\em\\em80\\model\\em8000_BM", kTexture, fx::Bytes(64, 7)},
                                             fx::ArcEntry{pose.list, kList, list}});
    REQUIRE_FALSE(game.empty());
    const auto built = BuildPoseArchive(game, pose);
    REQUIRE(built.has_value());
    CHECK(PoseListPath(pose) == "pawn\\pl\\rm\\pose\\uem80_em80");
    CHECK(PoseArchiveName(pose) == "rmPose_uem80_em80");
    const auto copied = fx::ReadArchiveEntry(*built, PoseListPath(pose), kList);
    REQUIRE(copied.has_value());
    CHECK(*copied == list);
    CHECK_FALSE(fx::ReadArchiveEntry(*built, pose.list, kList).has_value());  // only under its own path
    CHECK_FALSE(fx::ReadArchiveEntry(*built, "pawn\\em\\em80\\model\\em8000_BM", kTexture).has_value());  // nothing else
    const fx::Bytes without = fx::WriteArchive({fx::ArcEntry{"pawn\\em\\em80\\motion\\em80_pl", kList, list}});
    CHECK_FALSE(BuildPoseArchive(without, pose).has_value());
    CHECK_FALSE(BuildPoseArchive(fx::Bytes{1, 2, 3}, pose).has_value());

    // The shipped taunts: the seven for sale (four taunts and two unused motions of the players' own lists, a boss's two), the
    // Taunt Crate's twenty (checked offline on every playable model: the boss Wesker's seven, the six characters' own, seven
    // idles). One archive a list: taunts of one list share it, two lists never.
    const Catalogue shipped = RealCatalogue();
    REQUIRE(shipped.poses.size() == 27);
    std::map<std::string, std::string> byPath;
    int sold = 0;
    for (const Pose& p : shipped.poses) {
        INFO(p.id);
        if (p.Sold()) {
            ++sold;
            CHECK(p.price >= 7500);
        }
        CHECK(p.seconds <= 10.0f);
        CHECK(p.id.size() < tauntset_id_limit());
        CHECK(PoseListPath(p).size() < 64);
        const auto [it, fresh] = byPath.emplace(PoseListPath(p), p.archive + "|" + p.list);
        if (!fresh) CHECK(it->second == p.archive + "|" + p.list);
        CHECK(p.list.rfind("pawn\\", 0) == 0);
    }
    CHECK(sold == 7);
    CHECK(shipped.FindPose("pose-wesker")->index == 0xBC);
    CHECK(shipped.FindPose("pose-dust")->index == 0xBB);  // his Clean Dust (the Wesker and Uroboros Wesker workshop, 2026-12-28)
    CHECK(shipped.FindPose("pose-beckon")->archive == "uEm84");
    CHECK(PoseArchiveName(*shipped.FindPose("pose-wag")) == PoseArchiveName(*shipped.FindPose("pose-turnback")));
    CHECK(PoseArchiveName(*shipped.FindPose("pose-wag")) != PoseArchiveName(*shipped.FindPose("pose-kick")));
    CHECK(shipped.FindPose("pose-glasses")->start > 4.0f);  // a cut of a long idle
    CHECK(shipped.FindPose("pose-josh")->list == "pawn\\pl\\pl00\\motion\\pl04action");  // his own chest thump, not Chris's
}

TEST_CASE("free crates: once each, the ISO week of a daily", "[crates]") {
    Profile p;
    CHECK(GiveFree(p, FreeReason::Marathon, "run_0001"));
    CHECK_FALSE(GiveFree(p, FreeReason::Marathon, "run_0001"));
    CHECK(GiveFree(p, FreeReason::Week, IsoWeek("2026-12-28")));
    CHECK_FALSE(GiveFree(p, FreeReason::Week, IsoWeek("2027-01-03")));  // the same week
    CHECK(GiveFree(p, FreeReason::Week, IsoWeek("2027-01-04")));
    CHECK_FALSE(GiveFree(p, FreeReason::Career, ""));
    CHECK(p.crates.free == 3);
    CHECK(IsoWeek("2026-12-28") == "2026-W53");
    CHECK(IsoWeek("2027-01-03") == "2026-W53");
    CHECK(IsoWeek("2027-01-04") == "2027-W01");
    CHECK(IsoWeek("2024-12-30") == "2025-W01");
    CHECK(IsoWeek("2026-01-01") == "2026-W01");
    CHECK(IsoWeek("2021-01-03") == "2020-W53");
    CHECK(IsoWeek("soon").empty());
}

TEST_CASE("the partner's wire: drops worn and the pose, one a gun, within its limit; an older field skipped", "[crates]") {
    Worn w;
    w.drops = {{"m92f", "molten", 7, 0}, {"ak74", "desert", 412, 1}, {"m92f", "olive", 3, 2}};
    w.pose = "pose-wesker";
    const std::string wire = WornWire(w);
    CHECK(wire == "d=m92f.molten.7.0,ak74.desert.412.1;o=pose-wesker");
    Worn back;
    REQUIRE(ParseWornWire(wire, &back));
    REQUIRE(back.drops.size() == 2);
    CHECK(back.drops[1].pattern == 412);
    CHECK(back.drops[1].wear == 1);
    CHECK(back.pose == "pose-wesker");
    // A later field is skipped; a part without a key is refused; a bad drop is left out.
    CHECK(ParseWornWire("d=m92f.bone.5.2;z=later", &back));
    CHECK(back.drops.size() == 1);
    REQUIRE(ParseWornWire("d=m92f.bone.5.2;sk=a.b,c;o=pose-jill", &back));  // a longer key too
    CHECK(back.drops.size() == 1);
    CHECK(back.pose == "pose-jill");
    CHECK_FALSE(ParseWornWire("junk", &back));
    REQUIRE(ParseWornWire("d=m92f.bone.x.2,ak74.bone.5.9,lhawk.heat.12.1", &back));
    REQUIRE(back.drops.size() == 1);
    CHECK(back.drops[0].gun == "lhawk");
    // Never over its limit: as many guns as fit.
    Worn many;
    for (int i = 0; i < 40; ++i) many.drops.push_back({"gun" + std::to_string(i), "molten", 999999, 2});
    CHECK(WornWire(many).size() <= kWireMax);
    CHECK(WornWire(Worn{}).empty());
    // What this catalogue doesn't know goes.
    const Catalogue cat = RealCatalogue();
    Worn odd;
    odd.drops = {{"m92f", "gold", 1, 0}, {"nogun", "olive", 1, 0}, {"ak74", "olive", 1, 0}};
    odd.pose = "pose-none";
    const Worn known = Known(cat, odd);
    REQUIRE(known.drops.size() == 1);
    CHECK(known.drops[0].gun == "ak74");
    CHECK(known.pose.empty());
    // The taunts' set (the Taunts workshop): "t=" and its four slots; none when OWN TAUNT alone is on top; an unknown one left out.
    Worn set;
    set.taunts = {kOwnTaunt, "pose-wag", "", "pose-jill"};
    set.pose = "pose-wag";
    CHECK(WornWire(set) == "o=pose-wag;t=own,pose-wag,,pose-jill");
    Worn setBack;
    REQUIRE(ParseWornWire(WornWire(set), &setBack));
    CHECK(setBack.taunts == set.taunts);
    Worn plain;
    plain.taunts = {kOwnTaunt, "", "", ""};
    CHECK(WornWire(plain).empty());
    Worn odd2;
    odd2.taunts = {"pose-none", kOwnTaunt, "pose-wag", ""};
    CHECK(Known(cat, odd2).taunts == TauntSet{"", kOwnTaunt, "pose-wag", ""});
    // An older wire (no set) reads with none; a longer set's extra slot is skipped.
    REQUIRE(ParseWornWire("o=pose-jill", &setBack));
    CHECK(setBack.taunts == TauntSet{});
    REQUIRE(ParseWornWire("t=a,b,c,d,e", &setBack));
    CHECK(setBack.taunts == TauntSet{"a", "b", "c", "d"});
    // Never over its limit with the set: the drops give way.
    many.taunts = {"pose-turnback", "pose-dusthands", "pose-afteryou", "pose-ponytail"};
    many.pose = "pose-dusthands";
    const std::string full = WornWire(many);
    CHECK(full.size() <= kWireMax);
    CHECK(full.find(";t=pose-turnback,pose-dusthands,pose-afteryou,pose-ponytail") != std::string::npos);
}

TEST_CASE("the profile keeps the crates: drops, looks, what is worn, poses, the free crates; older profiles have none", "[crates]") {
    Profile p = Rich(1234);
    CrateDrop d;
    d.serial = 3;
    d.crate = "field";
    d.gun = "ak74";
    d.finish = "desert";
    d.pattern = 412;
    d.wear = 1;
    d.at = "2026-12-28";
    p.crates.drops.push_back(d);
    p.crates.next_serial = 4;
    p.crates.opened = 9;
    p.crates.looks = {"cr-title-lucky"};
    p.crates.worn["ak74"] = 3;
    p.crates.title = "cr-title-lucky";
    p.crates.poses = {"pose-wesker", "pose-wag"};
    p.crates.pose = "random";
    p.crates.taunts = {"pose-wag", "own", "", "pose-wesker"};
    p.crates.free = 2;
    p.crates.free_given = {"week:2026-W53", "marathon:run_0001"};
    p.crates.unseen = {"d3"};
    const auto parsed = ParseProfile(SerializeProfile(p));
    REQUIRE(parsed.ok());
    CHECK(parsed->profile.crates == p.crates);
    // A profile without crates: none, and none written.
    const Profile plain = Rich(10);
    const std::string text = SerializeProfile(plain);
    CHECK(text.find("\"crates\"") == std::string::npos);
    REQUIRE(ParseProfile(text).ok());
    CHECK(ParseProfile(text)->profile.crates == CratesRecord{});
    // A profile from before the set: OWN TAUNT on top, the pose it wore at the clear beside it (and still at the clear).
    {
        Profile old = Rich(10);
        old.crates.poses = {"pose-jill"};
        old.crates.pose = "pose-jill";
        nlohmann::json oj = nlohmann::json::parse(SerializeProfile(old));
        oj["crates"].erase("taunts");
        oj.erase("checksum");
        const std::string body = oj.dump();
        char hex[17];
        std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(Fnv1a64(body)));
        oj["checksum"] = std::string("fnv1a64:") + hex;
        const auto back = ParseProfile(oj.dump());
        REQUIRE(back.ok());
        CHECK(back->profile.crates.taunts == std::array<std::string, 4>{"own", "pose-jill", "", ""});
        CHECK(back->profile.crates.pose == "pose-jill");
    }
    // A drop that doesn't read is refused with the file.
    const auto resealed = [](nlohmann::json j) {
        j.erase("checksum");
        const std::string body = j.dump();
        char hex[17];
        std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(Fnv1a64(body)));
        j["checksum"] = std::string("fnv1a64:") + hex;
        return j.dump();
    };
    nlohmann::json j = nlohmann::json::parse(SerializeProfile(p));
    REQUIRE(ParseProfile(resealed(j)).ok());  // resealed as it is: it reads
    j["crates"]["drops"][0].erase("pattern");
    const auto broken = ParseProfile(resealed(j));
    CHECK_FALSE(broken.ok());
    CHECK(broken.status().message.find("crates.drops") != std::string::npos);
}

TEST_CASE("the paint's new patterns: stripes in bands, worn over the gun's own, and wear showing the gun through", "[gun-finish][crates]") {
    CHECK(gunfinish::PatternOf("worn") == gunfinish::Pattern::Worn);
    CHECK(gunfinish::PatternOf("stripes") == gunfinish::Pattern::Stripes);
    const Catalogue cat = RealCatalogue();
    const gunfinish::Paint heat = DropPaint(*cat.FindFinish("heat"), 1, 0);
    // Stripes: the ramp's two colours in steps (orange, then black), about half each.
    int orange = 0, black = 0;
    for (int i = 0; i < 100; ++i) {
        for (int k = 0; k < 100; ++k) {
            const float t = gunfinish::PatternAt(heat, i / 100.0f, k / 100.0f);
            REQUIRE(t >= 0.0f);
            REQUIRE(t < 1.0f);
            const dxt::Rgba c = gunfinish::RampAt(heat, t);
            if (c.r > 200) ++orange;
            else if (c.r < 60) ++black;
        }
    }
    CHECK(orange + black == 10000);
    CHECK(std::abs(orange - black) < 1500);
    // Worn: the coat's colour where its noise is high, the gun's own elsewhere.
    const gunfinish::Paint worn = DropPaint(*cat.FindFinish("worn"), 1, 0);
    const dxt::Rgba steel{120, 120, 125, 255};
    const gunfinish::Levels levels{0.2f, 0.8f};
    int coat = 0, own = 0;
    for (int i = 0; i < 80; ++i) {
        for (int k = 0; k < 80; ++k) {
            const dxt::Rgba c = gunfinish::PaintTexel(worn, steel, levels, i / 80.0f, k / 80.0f);
            if (c.r > c.b + 20) ++coat;
            else if (std::abs(int(c.r) - int(c.b)) < 12) ++own;
        }
    }
    CHECK(coat > 800);
    CHECK(own > 800);
    // Wear: none when mint; battered shows the gun through more than field; where it shows, the texel is the gun's own.
    const Finish& olive = *cat.FindFinish("olive");
    const auto through = [&](int wear) {
        const gunfinish::Paint p = DropPaint(olive, 77, wear);
        int n = 0;
        for (int i = 0; i < 100; ++i)
            for (int k = 0; k < 100; ++k) n += gunfinish::WearAt(p, i / 100.0f, k / 100.0f) >= 1.0f ? 1 : 0;
        return n;
    };
    const int mint = through(0), field = through(1), battered = through(2);
    CHECK(mint == 0);
    CHECK(field > 300);
    CHECK(battered > field * 3 / 2);
    CHECK(battered < 8000);
    const gunfinish::Paint b = DropPaint(olive, 77, 2);
    for (int i = 0; i < 100; ++i) {
        const float u = i / 100.0f;
        if (gunfinish::WearAt(b, u, 0.5f) >= 1.0f) {
            const dxt::Rgba c = gunfinish::PaintTexel(b, steel, levels, u, 0.5f);
            CHECK(std::abs(int(c.r) - int(steel.r)) <= 1);
            CHECK(std::abs(int(c.b) - int(steel.b)) <= 1);
            break;
        }
    }
}
