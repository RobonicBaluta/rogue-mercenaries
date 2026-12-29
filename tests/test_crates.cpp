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
    });
    std::string error;
    const auto c = LoadCatalogue(text, &error);
    INFO(error);
    REQUIRE(c.has_value());
    return *c;
}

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

TEST_CASE("poses: bought once for their price and worn at once; A takes one off for the character's own taunt", "[crates]") {
    const Catalogue cat = WithPose();
    const Pose* pose = cat.FindPose("pose-test");
    REQUIRE(pose != nullptr);
    CHECK(pose->index == 0x29);
    Profile p = Rich(7000);
    CHECK(BuyPose(cat, p, "pose-test").code() == ErrorCode::InsufficientFunds);
    CHECK(PoseWorn(cat, p, false).empty());
    REQUIRE(p.credits.Credit("bank:x", 1000) == TxResult::Applied);
    const auto bought = BuyPose(cat, p, "pose-test");
    REQUIRE(bought.ok());
    CHECK(*bought == 7500);
    CHECK(p.credits.balance() == 500);
    CHECK(PoseWorn(cat, p, false) == "pose-test");
    CHECK(BuyPose(cat, p, "pose-test").code() == ErrorCode::AlreadyUnlocked);
    CHECK_FALSE(*WearPose(cat, p, "pose-test", false));
    CHECK(PoseWorn(cat, p, false).empty());
    CHECK(*WearPose(cat, p, "pose-test", false));
    Profile other = Rich(0);
    CHECK(WearPose(cat, other, "pose-test", false).code() == ErrorCode::Locked);
    CHECK(*WearPose(cat, other, "pose-test", true));  // the unlocked package
    CHECK(PoseWorn(cat, other, true) == "pose-test");
    CHECK(PoseWorn(cat, other, false).empty());
}

TEST_CASE("a pose's archive: its list copied from the game's archive under the mod's own path; the shipped six", "[crates]") {
    const Catalogue cat = WithPose();
    const Pose& pose = *cat.FindPose("pose-test");
    constexpr std::uint32_t kList = 0x76820D81, kTexture = 0x241F5DEB;
    const fx::Bytes list{'L', 'M', 'T', 0, 1, 2, 3, 4, 5, 6, 7};
    const fx::Bytes game = fx::WriteArchive({fx::ArcEntry{"pawn\\em\\em80\\model\\em8000_BM", kTexture, fx::Bytes(64, 7)},
                                             fx::ArcEntry{pose.list, kList, list}});
    REQUIRE_FALSE(game.empty());
    const auto built = BuildPoseArchive(game, pose);
    REQUIRE(built.has_value());
    CHECK(PoseListPath("pose-test") == "pawn\\pl\\rm\\pose\\test");
    CHECK(PoseArchiveName("pose-test") == "rmPose_test");
    CHECK(PoseListPath("pose-two-words") == "pawn\\pl\\rm\\pose\\two_words");
    const auto copied = fx::ReadArchiveEntry(*built, PoseListPath(pose.id), kList);
    REQUIRE(copied.has_value());
    CHECK(*copied == list);
    CHECK_FALSE(fx::ReadArchiveEntry(*built, pose.list, kList).has_value());  // only under its own path
    CHECK_FALSE(fx::ReadArchiveEntry(*built, "pawn\\em\\em80\\model\\em8000_BM", kTexture).has_value());  // nothing else
    const fx::Bytes without = fx::WriteArchive({fx::ArcEntry{"pawn\\em\\em80\\motion\\em80_pl", kList, list}});
    CHECK_FALSE(BuildPoseArchive(without, pose).has_value());
    CHECK_FALSE(BuildPoseArchive(fx::Bytes{1, 2, 3}, pose).has_value());

    // The shipped poses (checked offline on every playable model, 96 to 100% of their body joints): four taunts and two unused
    // motions of the players' own lists, a boss's two; each within the stage clear's five seconds.
    const Catalogue shipped = RealCatalogue();
    REQUIRE(shipped.poses.size() == 7);
    std::set<std::string> paths;
    for (const Pose& p : shipped.poses) {
        INFO(p.id);
        CHECK(p.price >= 7500);
        CHECK(p.seconds <= 4.0f);
        CHECK(PoseListPath(p.id).size() < 64);
        CHECK(paths.insert(PoseListPath(p.id)).second);
        CHECK(p.list.rfind("pawn\\", 0) == 0);
    }
    CHECK(shipped.FindPose("pose-wesker")->index == 0xBC);
    CHECK(shipped.FindPose("pose-dust")->index == 0xBB);  // his Clean Dust (the Wesker and Uroboros Wesker workshop, 2026-12-28)
    CHECK(shipped.FindPose("pose-beckon")->archive == "uEm84");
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
    p.crates.poses = {"pose-wesker"};
    p.crates.pose = "pose-wesker";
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
