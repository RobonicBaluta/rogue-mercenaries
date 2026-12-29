// The WARDROBE out of the SHOP (wardrobe_menus.h; desk card wardrobe-out-of-the-shop, the user's answers on the Wardrobe out of
// the shop workshop, 2026-12-29, https://claude.ai/artifact/GojpLsbhDCd3V9Biji8Ybx): a locker in tabs, its slots on the left with
// how many looks fit each, only the open slot's looks beside them (pinned, the worn one, then the newest), NEW until seen, the
// D-pad between the slots and the squares, the order looks were had in, and the three saved outfits.
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/intermission_layout.h"
#include "../adapters/re5/src/shop_layout.h"
#include "../adapters/re5/src/wardrobe_menus.h"

using namespace rmre5;

namespace {

wardrobe::Slot SlotOf(const std::string& id, const std::string& tab, const std::string& kind, const std::string& name) {
    wardrobe::Slot s;
    s.id = id;
    s.tab = tab;
    s.kind = kind;
    s.name = name;
    return s;
}

wardrobe::Look LookOf(const std::string& slot, const std::string& key, std::int64_t order, bool worn = false, bool fresh = false) {
    wardrobe::Look l;
    l.slot = slot;
    l.good.item.key = key;
    l.good.item.label = key;
    l.good.owned = true;
    l.good.equipped = worn;
    l.good.fresh = fresh;
    l.order = order;
    return l;
}

std::vector<std::string> Keys(const wardrobe::Result& r) {
    std::vector<std::string> out;
    for (const nativemenu::Item& i : r.items) out.push_back(i.key);
    return out;
}

wardrobe::Inputs Locker() {
    wardrobe::Inputs in;
    in.tabs = {wardrobe::kNameCard, wardrobe::kGuns, wardrobe::kTaunts, wardrobe::kHeard, wardrobe::kOutfits};
    in.slots.push_back(SlotOf(wardrobe::kBackground, wardrobe::kNameCard, "BACKGROUND", "HAZARD STRIPES"));
    in.slots.push_back(SlotOf(wardrobe::kTitle, wardrobe::kNameCard, "TITLE", "EXTERMINATOR"));
    // TAUNTS: two slots of one list.
    for (int n = 0; n < 2; ++n) {
        wardrobe::Slot s = SlotOf(wardrobe::kTauntSlot + std::to_string(n), wardrobe::kTaunts, n == 0 ? "UP" : "RIGHT", "OWN TAUNT");
        s.list = "taunts";
        in.slots.push_back(std::move(s));
    }
    in.looks.push_back(LookOf(wardrobe::kTitle, "wear/t-old", 1));
    in.looks.push_back(LookOf(wardrobe::kTitle, "wear/t-worn", 2, true));
    in.looks.push_back(LookOf(wardrobe::kTitle, "wear/t-new", 5, false, true));
    in.looks.push_back(LookOf(wardrobe::kTitle, "wear/t-mid", 3));
    in.looks.push_back(LookOf(wardrobe::kBackground, "wear/plate", 4, true));
    wardrobe::Look none = LookOf(wardrobe::kBackground, "wear/-no-banner", 0);
    none.good.counted = false;
    none.last = true;
    in.looks.push_back(none);
    in.looks.push_back(LookOf("taunts", "taunt/a", 6, false, true));
    in.looks.push_back(LookOf("taunts", "taunt/b", 7));
    return in;
}

}  // namespace

TEST_CASE("The WARDROBE: a tab's slots on the left with how many fit, the open slot's looks beside them", "[wardrobe]") {
    wardrobe::Inputs in = Locker();
    in.tab = wardrobe::kNameCard;
    in.open = wardrobe::kTitle;
    const wardrobe::Result r = wardrobe::Build(in);
    // Only the tabs with a slot, in order; how many each holds (TAUNTS' shared list counted once); a dot while one is NEW.
    REQUIRE(r.shelf.tabs.size() == 2);
    CHECK(r.shelf.tabs[0].name == wardrobe::kNameCard);
    CHECK(r.shelf.tabs[0].held == 5);  // NO BANNER YET is no look
    CHECK(r.shelf.tabs[0].fresh);
    CHECK(r.shelf.tabs[1].name == wardrobe::kTaunts);
    CHECK(r.shelf.tabs[1].held == 2);
    CHECK(r.shelf.tabs[1].fresh);
    CHECK(r.shelf.locker);
    CHECK(r.tab == wardrobe::kNameCard);
    CHECK(r.open == wardrobe::kTitle);
    CHECK(r.shelf.open == 1);
    // The slots: "TITLE · 4" over what is in it, NEW counted.
    REQUIRE(r.shelf.strip.size() == 2);
    CHECK(r.shelf.strip[0].kind == "BACKGROUND \xC2\xB7 1");
    CHECK(r.shelf.strip[1].kind == "TITLE \xC2\xB7 4");
    CHECK(r.shelf.strip[1].name == "EXTERMINATOR");
    CHECK(r.shelf.strip[1].fresh == 1);
    CHECK(r.shelf.strip[0].fresh == 0);
    // The items: the slots' rows, then the open slot's looks: the worn one, then the newest.
    CHECK(Keys(r) == std::vector<std::string>{"wslot/background", "wslot/title", "wear/t-worn", "wear/t-new", "wear/t-mid", "wear/t-old"});
    CHECK(r.looks == std::vector<int>{-1, -1, 1, 2, 3, 0});
    CHECK(r.items[1].detail == "Open");
    CHECK(r.items[2].category == wardrobe::kNameCard);
    // The chips: the worn one WEARING, a new one NEW.
    REQUIRE(r.shelf.squares.size() == 4);
    CHECK(r.shelf.squares[0].chip == "WEARING");
    CHECK(r.shelf.squares[1].chip == "NEW");
    CHECK(r.shelf.squares[2].chip.empty());
    // Every tab's NEW, for the main menu's row.
    CHECK(r.fresh == 2);
}

TEST_CASE("The WARDROBE: the open slot and tab fall back, NO BANNER YET last, pinned first", "[wardrobe]") {
    wardrobe::Inputs in = Locker();
    in.tab = "GONE";
    in.open = "nowhere";
    wardrobe::Result r = wardrobe::Build(in);
    CHECK(r.tab == wardrobe::kNameCard);
    CHECK(r.open == wardrobe::kBackground);
    CHECK(Keys(r) == std::vector<std::string>{"wslot/background", "wslot/title", "wear/plate", "wear/-no-banner"});
    // A slot of another tab: that tab's first slot.
    in.tab = wardrobe::kTaunts;
    in.open = wardrobe::kTitle;
    r = wardrobe::Build(in);
    CHECK(r.open == "taunt:0");
    // Both taunt slots open the same list.
    CHECK(Keys(r) == std::vector<std::string>{"wslot/taunt:0", "wslot/taunt:1", "taunt/b", "taunt/a"});
    CHECK(r.shelf.strip[0].kind == "UP \xC2\xB7 2");
    // Their shared list's NEW on the first of them only.
    CHECK(r.shelf.strip[0].fresh == 1);
    CHECK(r.shelf.strip[1].fresh == 0);
    in.open = "taunt:1";
    CHECK(Keys(wardrobe::Build(in)) == std::vector<std::string>{"wslot/taunt:0", "wslot/taunt:1", "taunt/b", "taunt/a"});
    // A worn one that is NEW stays WEARING (worn is what it says).
    in.looks[6].good.equipped = true;
    r = wardrobe::Build(in);
    CHECK(Keys(r)[2] == "taunt/a");
    CHECK(r.shelf.squares[0].chip == "WEARING");
    // Pinned (OUTFITS' PUT IT ON): before the worn one; a slot that does not count says only its kind.
    wardrobe::Inputs o;
    o.tabs = {wardrobe::kOutfits};
    wardrobe::Slot s = SlotOf("outfit:0", wardrobe::kOutfits, "OUTFIT 1", "EMPTY");
    s.counts = false;
    o.slots.push_back(s);
    o.looks.push_back(LookOf("outfit:0", "outfit/piece/0/0", 0, true));
    wardrobe::Look save = LookOf("outfit:0", "outfit/save/0", 0);
    save.pinned = true;
    save.good.counted = false;
    o.looks.push_back(save);
    r = wardrobe::Build(o);
    CHECK(Keys(r) == std::vector<std::string>{"wslot/outfit:0", "outfit/save/0", "outfit/piece/0/0"});
    CHECK(r.shelf.strip[0].kind == "OUTFIT 1");
    CHECK(r.shelf.tabs[0].held == -1);  // a tab of slots that don't count: no number on it
}

TEST_CASE("The WARDROBE: a slot with nothing in it says where looks come from; no slots at all", "[wardrobe]") {
    wardrobe::Inputs in;
    in.tabs = {wardrobe::kNameCard};
    in.slots.push_back(SlotOf(wardrobe::kIcon, wardrobe::kNameCard, "ICON", "NONE"));
    in.empty = "Nothing for this slot yet.";
    wardrobe::Result r = wardrobe::Build(in);
    CHECK(Keys(r) == std::vector<std::string>{"wslot/icon"});
    CHECK(r.shelf.squares.empty());
    CHECK(r.shelf.empty == "Nothing for this slot yet.");
    CHECK(r.shelf.strip[0].kind == "ICON \xC2\xB7 0");
    in.slots.clear();
    r = wardrobe::Build(in);
    CHECK(r.items.empty());
    CHECK(r.shelf.tabs.empty());
    CHECK(r.shelf.empty == "Nothing for this slot yet.");
}

TEST_CASE("The WARDROBE's keys and the order looks were had in", "[wardrobe]") {
    CHECK(wardrobe::SlotKey("gun:4") == "wslot/gun:4");
    CHECK(wardrobe::SlotOfKey("wslot/gun:4") == "gun:4");
    CHECK(wardrobe::SlotOfKey("wear/x").empty());
    CHECK(wardrobe::NumberAfter("taunt:2", wardrobe::kTauntSlot) == 2);
    CHECK(wardrobe::NumberAfter("outfit/on/1", wardrobe::kPutOnKey) == 1);
    CHECK(wardrobe::NumberAfter("taunt:", wardrobe::kTauntSlot) == -1);
    CHECK(wardrobe::NumberAfter("clear", wardrobe::kTauntSlot) == -1);
    std::vector<std::string> had = {"a", "b"};
    CHECK_FALSE(wardrobe::AddHad(had, {"b", "a", ""}));
    CHECK(wardrobe::AddHad(had, {"c", "a", "d", "c"}));
    CHECK(had == std::vector<std::string>{"a", "b", "c", "d"});
    const auto order = wardrobe::OrderOf(had);
    CHECK(order.at("a") == 1);
    CHECK(order.at("d") == 4);
    CHECK(order.count("e") == 0);
}

TEST_CASE("The WARDROBE's outfits: saved and read back, anything else none", "[wardrobe]") {
    wardrobe::Outfits outfits{};
    wardrobe::Outfit& o = outfits[1];
    o.saved = true;
    o.name = "EXTERMINATOR";
    o.plate = "plate-a";
    o.title = "ach-x-title";
    o.colour = "c-red";
    o.finishes = {"fin-m92"};
    o.drops = {7, 12};
    o.taunts = {"own", "", "pose-test", ""};
    o.clear = "random";
    o.season = true;
    const std::string text = wardrobe::OutfitsJson(outfits);
    const wardrobe::Outfits back = wardrobe::ParseOutfits(text);
    CHECK_FALSE(back[0].saved);
    CHECK(back[1] == o);
    CHECK_FALSE(back[2].saved);
    CHECK_FALSE(wardrobe::ParseOutfits("not json")[1].saved);
    CHECK_FALSE(wardrobe::ParseOutfits("{\"outfits\": 3}")[0].saved);
    // A piece of the wrong kind is left out; the rest stands.
    const wardrobe::Outfits odd = wardrobe::ParseOutfits("{\"outfits\": [{\"title\": 5, \"plate\": \"p\", \"drops\": [\"x\", 3]}]}");
    CHECK(odd[0].saved);
    CHECK(odd[0].title.empty());
    CHECK(odd[0].plate == "p");
    CHECK(odd[0].drops == std::vector<std::int64_t>{3});
    CHECK_FALSE(odd[0].season);  // saved before the season was known: its season pieces stay as they are
}

TEST_CASE("The WARDROBE's locker: the D-pad between the slots and the squares, three across", "[wardrobe][layout]") {
    nativemenu::ShopShelf shelf;
    shelf.locker = true;
    shelf.strip.resize(4);
    shelf.squares.resize(7);
    shelf.open = 2;
    shelf.tabs.resize(5);
    const auto s = shoplayout::Make(intermissionlayout::Make(false, 0, false), 0, false, shelf);
    CHECK(s.locker);
    CHECK(s.columns == shoplayout::kLockerColumns);
    // The slots a column at the left, the squares between them and the cursor's.
    REQUIRE(s.slots.size() == 4);
    CHECK(s.slots[0].right <= s.grid.left);
    CHECK(s.slots[1].top > s.slots[0].top);
    CHECK(s.grid.right < s.side.left);
    CHECK(s.tabs.Height() > 0.0f);
    REQUIRE(s.lines.size() == 3);  // 3 + 3 + 1
    using D = shoplayout::Direction;
    const int strip = 4;
    // Up and down the slots; right into the first square; left stays.
    CHECK(shoplayout::Step(s, 0, D::Down) == 1);
    CHECK(shoplayout::Step(s, 3, D::Down) == 3);
    CHECK(shoplayout::Step(s, 0, D::Up) == 0);
    CHECK(shoplayout::Step(s, 1, D::Right) == strip);
    CHECK(shoplayout::Step(s, 1, D::Left) == 1);
    // Left from a line's first square: back to the open slot; along a line otherwise.
    CHECK(shoplayout::Step(s, strip + 0, D::Left) == 2);
    CHECK(shoplayout::Step(s, strip + 3, D::Left) == 2);
    CHECK(shoplayout::Step(s, strip + 2, D::Left) == strip + 1);
    // Up from the first line stays among the squares; down the lines, three across.
    CHECK(shoplayout::Step(s, strip + 1, D::Up) == strip + 1);
    CHECK(shoplayout::Step(s, strip + 1, D::Down) == strip + 4);
    CHECK(shoplayout::Step(s, strip + 5, D::Down) == strip + 6);
    // The pointer: a slot, a square.
    const auto slot = s.slots[3];
    CHECK(shoplayout::ItemAt(s, 0, (slot.left + slot.right) * 0.5f, (slot.top + slot.bottom) * 0.5f) == 3);
    const auto sq = s.Square(4, 0);
    CHECK(shoplayout::ItemAt(s, 0, (sq.left + sq.right) * 0.5f, (sq.top + sq.bottom) * 0.5f) == strip + 4);
    // No squares: right stays on the slot.
    nativemenu::ShopShelf bare = shelf;
    bare.squares.clear();
    const auto b = shoplayout::Make(intermissionlayout::Make(false, 0, false), 0, false, bare);
    CHECK(shoplayout::Step(b, 1, D::Right) == 1);
}
