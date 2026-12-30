// The Credits crate's menus (crate_menus.h; desk card shop, the user's answers on the Credits Shop and Crate workshop,
// 2026-12-27, https://claude.ai/artifact/EhZnJ218uo6oJDpfo2M9Dh): the SHOP's LOOKS tab (the crate with its odds and what's
// inside, a free crate first, OPEN 5 on X, the poses bought then worn), the WARDROBE's crate finishes (worn first, rarest,
// newest; a band a gun; X twice scraps), the reel (a lane a crate, landing on what was drawn) and the opening's rows.
#include <algorithm>
#include <fstream>
#include <numeric>
#include <sstream>
#include <string>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/crate_menus.h"
#include "../adapters/re5/src/shop_shelf.h"
#include "rm/crates.h"
#include "rm/profile.h"
#include "rm/rng.h"
#include "test_support.h"

using namespace rmre5;
using rm::crates::Catalogue;

namespace {

Catalogue Shipped() {
    std::ifstream in(rm::test::ConfigDir() / "crates.json", std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    std::string error;
    const auto c = rm::crates::LoadCatalogue(s.str(), &error);
    INFO(error);
    REQUIRE(c.has_value());
    return *c;
}

const shopshelf::Good* Find(const std::vector<shopshelf::Good>& goods, const std::string& key) {
    const auto it = std::find_if(goods.begin(), goods.end(), [&](const shopshelf::Good& g) { return g.item.key == key; });
    return it == goods.end() ? nullptr : &*it;
}

rm::CrateDrop Drop(std::int64_t serial, const std::string& gun, const std::string& finish, int pattern, int wear) {
    rm::CrateDrop d;
    d.serial = serial;
    d.crate = "field";
    d.gun = gun;
    d.finish = finish;
    d.pattern = pattern;
    d.wear = wear;
    d.at = "2026-12-28";
    return d;
}

}  // namespace

TEST_CASE("crate menus: the LOOKS tab's crate: its price, its odds, what's inside, a free crate first, OPEN 5", "[crates][crate-menus]") {
    const Catalogue cat = Shipped();
    cratemenus::LooksInputs in;
    in.cat = &cat;
    in.credits = 12000;
    in.now = "2026-12-28T12:00:00Z";
    const auto goods = cratemenus::LooksGoods(in);
    const shopshelf::Good* crate = Find(goods, "crate/field");
    REQUIRE(crate != nullptr);
    CHECK(crate->tab == "LOOKS");
    CHECK(crate->item.icon == "field_case");
    CHECK(crate->kind == "CRATES");
    CHECK(crate->price == 5000);
    CHECK_FALSE(crate->counted);  // bought again and again: not in the tab's count
    CHECK(crate->square.action == "Open");
    CHECK(crate->square.x == "Open 5");
    CHECK(crate->square.listTitle == "WHAT'S INSIDE");
    // The odds, always shown: five rarities, adding up to 100.
    REQUIRE(crate->square.facts.size() == 5);
    double sum = 0.0;
    for (const auto& f : crate->square.facts) sum += f.bar * 100.0;
    CHECK(sum == Catch::Approx(100.0).margin(0.01));
    CHECK(crate->square.facts.back().label == "LEGENDARY");
    // What's inside: rarest first (Molten, the crate's one Legendary, at the top).
    REQUIRE_FALSE(crate->square.songs.empty());
    CHECK(crate->square.songs.front().rfind("LEGENDARY", 0) == 0);
    CHECK(crate->square.songs.front().find("MOLTEN") != std::string::npos);
    CHECK(crate->item.help.find("5,000") != std::string::npos);

    SECTION("a free crate: A opens it for nothing, before any Credits") {
        in.free = 2;
        const auto free = cratemenus::LooksGoods(in);
        const shopshelf::Good* c = Find(free, "crate/field");
        REQUIRE(c != nullptr);
        CHECK(c->price == 0);
        CHECK(c->square.chip == "FREE");
        CHECK(c->square.action == "Open free");
        CHECK(c->square.price == "FREE (2)");
    }
    SECTION("short of Credits: the help says by how much") {
        in.credits = 1200;
        const auto poor = cratemenus::LooksGoods(in);
        CHECK(Find(poor, "crate/field")->item.help.find("Short by 3,800") != std::string::npos);
    }
    SECTION("the unlocked package: opened for show, nothing paid") {
        in.show = true;
        const auto show = cratemenus::LooksGoods(in);
        const shopshelf::Good* c = Find(show, "crate/field");
        CHECK(c->price == 0);
        CHECK(c->item.help.find("nothing is kept") != std::string::npos);
    }
}

TEST_CASE("crate menus: the LOOKS tab's taunts: the seven for sale bought, then set up in the WARDROBE; the Taunt Crate", "[crates][crate-menus][taunts]") {
    const Catalogue cat = Shipped();
    REQUIRE_FALSE(cat.poses.empty());
    const rm::crates::Pose& pose = cat.poses.front();
    REQUIRE(pose.Sold());
    const std::string key = cratemenus::kPoseKey + pose.id;
    cratemenus::LooksInputs in;
    in.cat = &cat;
    in.credits = 100000;
    in.now = "2026-12-28T12:00:00Z";
    {
        const auto goods = cratemenus::LooksGoods(in);
        const shopshelf::Good* g = Find(goods, key);
        REQUIRE(g != nullptr);
        CHECK(g->kind == "TAUNTS");
        CHECK(g->counted);
        CHECK_FALSE(g->owned);
        CHECK(g->price == pose.price);
        CHECK(g->square.action == "Buy");
        CHECK(g->square.pin);  // X pins it as the goal
        CHECK(g->square.line == "TAUNT");
        for (const rm::crates::Pose& p : cat.poses) CHECK((Find(goods, cratemenus::kPoseKey + p.id) != nullptr) == p.Sold());  // the crate's: not sold
        const shopshelf::Good* crate = Find(goods, "crate/taunts");
        REQUIRE(crate != nullptr);
        CHECK(crate->item.icon == "taunt_case");
        CHECK(crate->square.who.find("20 taunts, 20 still to find") != std::string::npos);
        CHECK(crate->square.action == "Open");
        CHECK(crate->square.x == "Open 5");
    }
    in.poses.insert(pose.id);
    {
        const auto goods = cratemenus::LooksGoods(in);
        const shopshelf::Good* g = Find(goods, key);
        CHECK(g->owned);
        CHECK(g->price == -1);
        CHECK(g->square.action == "Open in WARDROBE");  // set up in the WARDROBE, which A opens on it
        CHECK(g->square.chip == "IN WARDROBE");
        CHECK(g->item.help.find("WARDROBE's TAUNTS") != std::string::npos);
        CHECK_FALSE(g->square.pin);
    }
    // The tab's count: the taunts for sale (the crates are never owned).
    shopshelf::Inputs shelf;
    shelf.goods = cratemenus::LooksGoods(in);
    shelf.tabs = {"LOOKS"};
    shelf.tab = "LOOKS";
    shelf.credits = in.credits;
    const shopshelf::Result r = shopshelf::Build(shelf);
    REQUIRE(r.shelf.tabs.size() == 1);
    CHECK(r.shelf.tabs[0].total == 7);
    CHECK(r.shelf.tabs[0].owned == 1);
    // Every taunt of the Taunt Crate owned: ALL YOURS, nothing to open; four left: no OPEN 5.
    const rm::crates::Crate& tc = *cat.FindCrate("taunts");
    for (std::size_t i = 0; i + 4 < tc.taunts.size(); ++i) in.poses.insert(tc.taunts[i]);
    CHECK(Find(cratemenus::LooksGoods(in), "crate/taunts")->square.x.empty());
    for (const std::string& t : tc.taunts) in.poses.insert(t);
    const auto all = cratemenus::LooksGoods(in);
    const shopshelf::Good* done = Find(all, "crate/taunts");
    REQUIRE(done != nullptr);
    CHECK(done->square.chip == "ALL YOURS");
    CHECK(done->square.action.empty());
}

TEST_CASE("crate menus: the WARDROBE's TAUNTS: the set's four slots, the stage clear's pick, the taunts owned", "[crates][crate-menus][taunts]") {
    const Catalogue cat = Shipped();
    cratemenus::TauntInputs in;
    in.cat = &cat;
    in.set = {"own", "pose-wag", "", ""};
    in.picked = 2;
    in.owned = {"pose-wag", "pose-jill"};
    const auto goods = cratemenus::TauntGoods(in);
    const shopshelf::Good* up = Find(goods, "tslot/0");
    const shopshelf::Good* right = Find(goods, "tslot/1");
    const shopshelf::Good* down = Find(goods, "tslot/2");
    REQUIRE(up != nullptr);
    REQUIRE(right != nullptr);
    REQUIRE(down != nullptr);
    CHECK(up->item.label == "OWN TAUNT");
    CHECK(up->square.chip == "TAP");
    CHECK(right->item.label == "NO, NO, NO");
    CHECK(right->square.x == "Empty");
    CHECK(down->item.label == "EMPTY");
    CHECK(down->square.chip == "PICKED");
    CHECK(down->square.x.empty());
    CHECK(up->square.wheel == std::vector<std::string>{"OWN TAUNT", "NO, NO, NO", "", ""});
    CHECK(up->tab == shopshelf::kWardrobe);
    CHECK(up->kind == "TAUNTS");
    const shopshelf::Good* clear = Find(goods, "tclear");
    REQUIRE(clear != nullptr);
    CHECK(clear->item.label == "OWN TAUNT");
    CHECK(clear->square.action == "Change");
    // YOUR TAUNTS: OWN TAUNT and the two owned, nothing else; A puts one in the picked slot.
    CHECK(Find(goods, "taunt/own") != nullptr);
    const shopshelf::Good* jill = Find(goods, "taunt/pose-jill");
    REQUIRE(jill != nullptr);
    CHECK(jill->square.action == "Into DOWN");
    CHECK(Find(goods, "taunt/pose-wag")->square.chip == "IN SET: RIGHT");
    CHECK(Find(goods, "taunt/pose-chin") == nullptr);
    CHECK(goods.size() == 4 + 1 + 3);
    in.clear = "random";
    CHECK(Find(cratemenus::TauntGoods(in), "tclear")->item.label == "RANDOM FROM MY SET");
    // NEW by the taunt's id (rm::CratesRecord::unseen keeps ids), not its key.
    in.fresh = {"pose-jill"};
    CHECK(Find(cratemenus::TauntGoods(in), "taunt/pose-jill")->fresh);
    CHECK_FALSE(Find(cratemenus::TauntGoods(in), "taunt/pose-wag")->fresh);
}

TEST_CASE("crate menus: the WARDROBE's STAGE CLEAR choices: your own, RANDOM FROM MY SET, each taunt owned", "[crates][crate-menus][taunts]") {
    const Catalogue cat = Shipped();
    cratemenus::TauntInputs in;
    in.cat = &cat;
    in.owned = {"pose-wag"};
    in.fresh = {"pose-wag"};
    auto goods = cratemenus::ClearGoods(in);
    REQUIRE(goods.size() == 3);
    CHECK(goods[0].item.key == "tpick/own");
    CHECK(goods[0].item.label == "OWN TAUNT");
    CHECK(goods[0].equipped);  // none picked: your own
    CHECK(goods[0].square.action.empty());
    CHECK(goods[1].item.key == "tpick/random");
    CHECK(goods[1].item.label == "RANDOM FROM MY SET");
    CHECK(goods[1].square.action == "Play it");
    CHECK(goods[2].item.key == "tpick/pose-wag");
    CHECK(goods[2].item.label == "NO, NO, NO");
    for (const shopshelf::Good& g : goods) {
        CHECK_FALSE(g.counted);  // counted (and NEW) once, in YOUR TAUNTS
        CHECK_FALSE(g.fresh);
    }
    in.clear = "pose-wag";
    in.noteKey = "tpick/pose-wag";
    in.note = "AT THE STAGE CLEAR: NO, NO, NO.";
    goods = cratemenus::ClearGoods(in);
    CHECK_FALSE(goods[0].equipped);
    CHECK(goods[2].equipped);
    CHECK(goods[2].item.help.rfind("AT THE STAGE CLEAR: NO, NO, NO.\n", 0) == 0);
    // The unlocked package: every taunt.
    in.show = true;
    CHECK(cratemenus::ClearGoods(in).size() == 2 + cat.poses.size());
}

TEST_CASE("crate menus: the WARDROBE's crate finishes: worn first, then the rarest, the newest; a band a gun; X twice scraps",
          "[crates][crate-menus]") {
    const Catalogue cat = Shipped();
    rm::CratesRecord rec;
    rec.drops = {Drop(1, "m92f", "olive", 12, 0), Drop(2, "m92f", "molten", 999, 2), Drop(3, "m92f", "olive", 400, 1),
                 Drop(4, "ak74", "desert", 7, 1)};
    rec.worn["m92f"] = 3;
    cratemenus::DropInputs in;
    in.cat = &cat;
    in.rec = &rec;
    in.fresh = {"d4"};
    const auto goods = cratemenus::DropGoods(in);
    REQUIRE(goods.size() == 4);
    // The catalogue's gun order (M92F first), and on it: worn, then rarest (Molten), then the newest.
    CHECK(goods[0].item.key == "drop/3");
    CHECK(goods[1].item.key == "drop/2");
    CHECK(goods[2].item.key == "drop/1");
    CHECK(goods[3].item.key == "drop/4");
    CHECK(goods[0].equipped);
    CHECK(goods[0].square.chip == "WEARING");
    CHECK(goods[0].square.action == "Take off");
    CHECK(goods[0].square.x.empty());  // the one worn is not scrapped
    CHECK(goods[1].square.x == "Scrap");
    CHECK(goods[1].band == "M92F");
    CHECK(goods[3].band == "AK-74");
    CHECK(goods[1].kind == "FINISHES");
    CHECK(goods[1].tab == shopshelf::kWardrobe);
    CHECK(goods[1].square.line == "BATTERED #0999");
    CHECK(goods[1].square.rarity == (cratemenus::RarityArgb(rm::Rarity::Legendary) & 0xFFFFFFu));
    CHECK(goods[1].item.namedGun == cratemenus::PictureKey("m92f", "molten", 999, 2));
    CHECK(goods[3].fresh);
    CHECK_FALSE(goods[1].fresh);
    CHECK(goods[1].item.help.find("X twice scraps it for 1,250") != std::string::npos);  // a quarter of 5,000
    in.armed = 2;
    CHECK(cratemenus::DropGoods(in)[1].square.x == "Scrap: sure?");
}

TEST_CASE("crate menus: the reel lands on what was drawn, a lane a crate, the same each time", "[crates][crate-menus]") {
    const Catalogue cat = Shipped();
    const rm::crates::Crate& crate = *cat.FindCrate("field");
    rm::Rng rng(77);
    std::vector<rm::crates::Draw> draws;
    for (int i = 0; i < 5; ++i) draws.push_back(rm::crates::DrawOne(cat, crate, {}, rng));
    const nativemenu::Roulette one = cratemenus::Wheel(cat, crate, {draws[0]}, 41u);
    CHECK(one.Lanes() == 1);
    CHECK(one.crate == "FIELD CRATE");
    REQUIRE(one.reel.size() == static_cast<std::size_t>(cratemenus::kCards));
    REQUIRE(one.reelStop == cratemenus::kStop);
    const nativemenu::Roulette::Card& stop = one.reel[static_cast<std::size_t>(one.reelStop)];
    const nativemenu::Roulette::Card want = cratemenus::CardOf(cat, draws[0].what, draws[0].pattern, draws[0].wear);
    CHECK(stop.label == want.label);
    CHECK(stop.sub == want.sub);
    CHECK(stop.argb == cratemenus::RarityArgb(draws[0].what.rarity));
    // The same reel each time the screen is built (a refresh does not shuffle it).
    const nativemenu::Roulette again = cratemenus::Wheel(cat, crate, {draws[0]}, 41u);
    for (std::size_t i = 0; i < one.reel.size(); ++i) CHECK(again.reel[i].label == one.reel[i].label);
    // OPEN 5: five lanes, each landing on its own draw.
    const nativemenu::Roulette five = cratemenus::Wheel(cat, crate, draws, 43u);
    CHECK(five.Lanes() == 5);
    REQUIRE(five.moreReels.size() == 4);
    REQUIRE(five.moreStops.size() == 4);
    for (std::size_t k = 1; k < draws.size(); ++k) {
        const auto& lane = five.moreReels[k - 1];
        const auto& card = lane[static_cast<std::size_t>(five.moreStops[k - 1])];
        CHECK(card.label == cratemenus::CardOf(cat, draws[k].what, draws[k].pattern, draws[k].wear).label);
    }
    // A finish's card is its gun's picture, painted as the drop is.
    for (const rm::crates::Draw& d : draws) {
        const nativemenu::Roulette::Card card = cratemenus::CardOf(cat, d.what, d.pattern, d.wear);
        if (d.what.look) {
            CHECK(card.gameItem == 0);
            CHECK_FALSE(card.icon.empty());
        } else {
            CHECK(card.gameItem == cat.FindGun(d.what.gun)->item);
            CHECK(card.namedGun == cratemenus::PictureKey(d.what.gun, d.what.finish, d.pattern, d.wear));
        }
    }
}

TEST_CASE("crate menus: one and five show the closed case until the last landing, then offer a fresh case", "[crates][crate-menus]") {
    const Catalogue cat = Shipped();
    rm::Rng rng(77);
    for (const std::string id : {"field", "taunts"}) {
        const auto* crate = cat.FindCrate(id);
        REQUIRE(crate != nullptr);
        const std::string closed = id == "field" ? "field_case" : "taunt_case";
        for (const int count : {1, 5}) {
            CAPTURE(id, count);
            cratemenus::OpenedInputs in;
            in.cat = &cat;
            in.crate = crate;
            for (int i = 0; i < count; ++i) in.draws.push_back(rm::crates::DrawOne(cat, *crate, {}, rng));
            const auto wheel = cratemenus::Wheel(cat, *crate, in.draws, 41u);
            REQUIRE(wheel.Lanes() == count);
            CHECK(wheel.crateArt.Icon(false) == closed);
            CHECK(wheel.crateArt.Icon(true) == closed + "_open");
            const auto rows = cratemenus::OpenedItems(in);
            REQUIRE(rows.size() == in.draws.size() + 3);
            const auto again = rows.size() - 3;
            CHECK(rows[again].key == cratemenus::kAgainKey);
            CHECK(rows[again].icon == closed);
            CHECK(rows[again + 1].key == cratemenus::kFiveKey);
            CHECK(rows[again + 1].icon == closed);
        }
    }
    rm::crates::Crate other;
    other.id = "future";
    CHECK(cratemenus::ShopIcon(other) == "box");
    CHECK(cratemenus::ArtFor(other).Icon(false).empty());
    CHECK(cratemenus::ArtFor(other).Icon(true).empty());
    CHECK(nativemenu::Roulette{}.crateArt.closed.empty());
}

TEST_CASE("crate menus: the opening's rows: what it gave, OPEN ANOTHER, OPEN FIVE, BACK", "[crates][crate-menus]") {
    const Catalogue cat = Shipped();
    const rm::crates::Crate& crate = *cat.FindCrate("field");
    rm::Rng rng(5);
    cratemenus::OpenedInputs in;
    in.cat = &cat;
    in.crate = &crate;
    in.draws = {rm::crates::DrawOne(cat, crate, {}, rng), rm::crates::DrawOne(cat, crate, {}, rng)};
    in.drops = {in.draws[0].what.look ? 0 : 1, in.draws[1].what.look ? 0 : 2};
    in.credits = 7000;
    const auto items = cratemenus::OpenedItems(in);
    REQUIRE(items.size() == 5);
    CHECK(items[0].key == "opened/won/0");
    CHECK(items[1].key == "opened/won/1");
    CHECK(items[2].key == cratemenus::kAgainKey);
    CHECK(items[3].key == cratemenus::kFiveKey);
    CHECK(items[4].key == cratemenus::kBackKey);
    CHECK_FALSE(items[2].locked);  // 7,000: one more
    CHECK(items[3].locked);        // not five
    CHECK(items[3].help.find("Short by 18,000") != std::string::npos);
    for (int k = 0; k < 2; ++k) CHECK(items[static_cast<std::size_t>(k)].detail == cratemenus::RarityWord(in.draws[static_cast<std::size_t>(k)].what.rarity));
    SECTION("free crates: the next ones first") {
        in.free = 3;
        const auto free = cratemenus::OpenedItems(in);
        CHECK(free[2].detail == "FREE");
        CHECK(free[3].detail == "10,000 CREDITS");  // three free, two paid
        CHECK(free[3].locked);                       // 7,000 of it
        in.credits = 10000;
        CHECK_FALSE(cratemenus::OpenedItems(in)[3].locked);
    }
    SECTION("the unlocked package: shown only") {
        in.show = true;
        in.credits = 0;
        const auto show = cratemenus::OpenedItems(in);
        CHECK_FALSE(show[2].locked);
        CHECK_FALSE(show[3].locked);
        CHECK(show[0].help.find("Shown only") != std::string::npos);
    }
}
