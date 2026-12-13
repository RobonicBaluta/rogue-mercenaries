#include <catch_amalgamated.hpp>

#include <set>
#include <string>
#include <vector>

#include "../adapters/re5/src/intermission_layout.h"
#include "../adapters/re5/src/intermission_navigation.h"
#include "../adapters/re5/src/perk_layout.h"
#include "../adapters/re5/src/perk_picker.h"

// PERKS as a screen of its own again (the user's answers on the Easier perk picking workshop, 2026-12-13, desk
// easier-perk-picking): the three slots and the skin's build, a slot's list with the ones owned first, A's words (wear, take
// off, buy and wear), EMPTY and the first empty slot, IN PLACE OF, NEW, the main menu's PERKS row, and the cards' layout.

using namespace rmre5;
using perkpicker::Perk;

namespace {

Perk P(const std::string& id, const std::string& slot, bool own, bool owned, std::int64_t price, bool worn = false) {
    Perk p;
    p.id = id;
    p.name = id;
    p.slot = slot;
    p.icon = "medal";
    p.text = "Chris. Does " + id + ".";
    p.own = own;
    p.owned = owned;
    p.price = price;
    p.worn = worn;
    return p;
}

// Chris as the workshop drew him: 6 of his 15 owned, Iron Grip, Ammo Belt and Field Medic worn.
perkpicker::Inputs Chris() {
    perkpicker::Inputs in;
    in.who = "Chris Redfield";
    in.shortName = "Chris";
    in.portrait = 3;
    in.credits = 1240;
    Perk veteran = P("Veteran", "STYLE", true, true, 0);
    veteran.trait = true;
    in.perks = {veteran,
                P("Pocket", "STYLE", true, false, 120),
                P("Puncher", "STYLE", true, false, 150),
                P("Grip", "STYLE", true, true, 200, true),
                P("Licence", "SUPPLY", true, false, 150),
                P("GPouch", "SUPPLY", false, false, 60),
                P("FPouch", "SUPPLY", false, false, 50),
                P("FirePouch", "SUPPLY", false, false, 70),
                P("Medkit", "SUPPLY", false, true, 80),
                P("Belt", "SUPPLY", false, true, 40, true),
                P("Wind", "SUPPORT", false, false, 250),
                P("Stand", "SUPPORT", false, true, 120),
                P("Shield", "SUPPORT", false, false, 120),
                P("Medic", "SUPPORT", false, true, 100, true),
                P("Sweep", "SUPPORT", false, false, 90)};
    in.skin = true;
    in.skinName = "Safari";
    in.skinIcon = "star";
    in.skinLine = "Shotguns hit harder.";
    return in;
}

std::vector<std::string> Labels(const perkpicker::Screen& s) {
    std::vector<std::string> out;
    for (const auto& item : s.items) out.push_back(item.label);
    return out;
}

}  // namespace

TEST_CASE("PERKS shows the three slots and the skin's build, opening on the first empty slot", "[perks]") {
    perkpicker::Inputs in = Chris();
    perkpicker::Screen s = perkpicker::Slots(in);
    REQUIRE(s.items.size() == 4);
    REQUIRE(s.picker.cards.size() == 4);
    CHECK(Labels(s) == std::vector<std::string>{"GRIP", "BELT", "MEDIC", "SAFARI"});
    CHECK(s.picker.cards[0].kind == "STYLE");
    CHECK(s.picker.cards[1].kind == "SUPPLY");
    CHECK(s.picker.cards[3].kind == "SKIN");
    CHECK(s.picker.cards[0].tag == "4 TO CHOOSE");
    CHECK(s.picker.cards[1].tag == "6 TO CHOOSE");
    CHECK(s.picker.cards[2].tag == "5 TO CHOOSE");
    CHECK(s.picker.cards[0].line == "Does Grip.");  // the character's name in front goes
    CHECK(s.picker.cards[0].action == "Choose");
    CHECK(s.picker.cards[3].action == "Skins");
    CHECK(s.items[3].key == perkpicker::kSkinKey);
    CHECK(s.picker.who == "CHRIS REDFIELD");
    CHECK(s.picker.portrait == 3);
    CHECK(s.focus == perkpicker::SlotKey("STYLE"));  // nothing empty: the first
    CHECK(s.picker.line == "YOUR THREE PERKS AND YOUR SKIN'S BUILD");

    // SUPPORT taken off: EMPTY, and PERKS opens on it.
    for (Perk& p : in.perks) {
        if (p.id == "Medic") p.worn = false;
    }
    s = perkpicker::Slots(in);
    CHECK(s.items[2].label == "EMPTY");
    CHECK(s.picker.cards[2].empty);
    CHECK_FALSE(s.picker.cards[1].empty);
    CHECK(s.focus == perkpicker::SlotKey("SUPPORT"));
    CHECK(s.picker.line == "1 EMPTY SLOT");
    CHECK(perkpicker::EmptySlots(in) == 1);
    // No skin build: no SKIN card.
    in.skin = false;
    CHECK(perkpicker::Slots(in).items.size() == 3);
}

TEST_CASE("PERKS with no character chosen offers CHARACTERS", "[perks]") {
    perkpicker::Inputs in;
    const perkpicker::Screen s = perkpicker::Slots(in);
    REQUIRE(s.items.size() == 1);
    CHECK(s.items[0].key == perkpicker::kCharactersKey);
    CHECK(perkpicker::RowDetail(in).empty());
    CHECK(perkpicker::EmptySlots(in) == 0);
}

TEST_CASE("A slot's list: the ones owned first, then the cheapest to buy", "[perks]") {
    const perkpicker::Inputs in = Chris();
    const perkpicker::Screen style = perkpicker::List(in, "STYLE");
    CHECK(Labels(style) == std::vector<std::string>{"VETERAN", "GRIP", "POCKET", "PUNCHER"});
    // SUPPLY: owned first (the character's own before everyone's; Chris owns no own supply perk), then 40.. by price.
    const perkpicker::Screen supply = perkpicker::List(in, "SUPPLY");
    CHECK(Labels(supply) == std::vector<std::string>{"MEDKIT", "BELT", "FPOUCH", "GPOUCH", "FIREPOUCH", "LICENCE"});
    CHECK(supply.focus == perkpicker::PerkKey("Belt"));  // on the one worn
    CHECK(supply.picker.line == "SUPPLY: 6 TO CHOOSE");
    // The character's own before everyone's among the owned.
    std::vector<Perk> mixed = {P("Everyone", "SUPPLY", false, true, 40), P("Mine", "SUPPLY", true, true, 150)};
    const auto order = perkpicker::SlotPerks(mixed, "SUPPLY");
    REQUIRE(order.size() == 2);
    CHECK(order[0]->id == "Mine");
}

TEST_CASE("A slot's list says what A does: wear, take off, buy and wear", "[perks]") {
    perkpicker::Inputs in = Chris();
    const perkpicker::Screen supply = perkpicker::List(in, "SUPPLY");
    const auto& medkit = supply.picker.cards[0];
    const auto& belt = supply.picker.cards[1];
    const auto& flash = supply.picker.cards[2];
    const auto& licence = supply.picker.cards[5];
    CHECK(medkit.action == "Wear");
    CHECK(medkit.instead == "IN PLACE OF BELT");
    CHECK(medkit.tag.empty());
    CHECK_FALSE(medkit.dim);
    CHECK(belt.worn);
    CHECK(belt.tag == "WEARING");
    CHECK(belt.action == "Take off");
    CHECK(belt.instead.empty());
    CHECK(flash.dim);
    CHECK(flash.action == "Buy and wear");
    CHECK(flash.price == 50);
    CHECK(flash.tag == "50 CREDITS");
    CHECK(flash.afford);
    CHECK(licence.who == "Chris's own SUPPLY perk");
    CHECK(flash.who == "A SUPPLY perk for everyone");
    CHECK(supply.items[2].help.find("A buys it for 50 Credits and wears it in place of BELT.") != std::string::npos);
    // Too dear: A does nothing and the row says how much is short.
    in.credits = 100;
    const perkpicker::Screen poor = perkpicker::List(in, "SUPPLY");
    CHECK_FALSE(poor.picker.cards[5].afford);
    CHECK(poor.picker.cards[5].action.empty());
    CHECK(poor.items[5].help.find("50 Credits more than you have") != std::string::npos);
    CHECK(poor.items[5].locked);
    // The trait worn in STYLE: A does nothing on it; another worn there gives it back when taken off.
    for (Perk& p : in.perks) {
        if (p.id == "Grip") p.worn = false;
        if (p.id == "Veteran") p.worn = true;
    }
    const perkpicker::Screen style = perkpicker::List(in, "STYLE");
    CHECK(style.picker.cards[0].worn);
    CHECK(style.picker.cards[0].action.empty());
    for (Perk& p : in.perks) {
        if (p.id == "Grip") p.worn = true;
        if (p.id == "Veteran") p.worn = false;
    }
    const perkpicker::Screen grip = perkpicker::List(in, "STYLE");
    CHECK(grip.picker.cards[1].action == "Take off");
    CHECK(grip.items[1].help.find("VETERAN, Chris's trait, comes back.") != std::string::npos);
}

TEST_CASE("A perk worn but not owned (its price came later) is taken off, never bought again", "[perks]") {
    perkpicker::Inputs in = Chris();
    in.credits = 10;
    for (Perk& p : in.perks) {
        if (p.id == "Belt") p.owned = false;  // worn, its unlock gone
    }
    const perkpicker::Screen supply = perkpicker::List(in, "SUPPLY");
    std::size_t at = supply.items.size();
    for (std::size_t i = 0; i < supply.items.size(); ++i) {
        if (supply.items[i].key == perkpicker::PerkKey("Belt")) at = i;
    }
    REQUIRE(at < supply.items.size());
    CHECK(supply.picker.cards[at].tag == "WEARING");
    CHECK(supply.picker.cards[at].action == "Take off");
    CHECK_FALSE(supply.items[at].locked);  // A reaches its Decide, which takes it off (mod.cpp DecidePerkList)
    CHECK(supply.focus == perkpicker::PerkKey("Belt"));
}

TEST_CASE("A character chosen from PERKS' CHOOSE A CHARACTER brings the cursor to the first empty slot", "[perks]") {
    // The Play menu keeps the focus key of a screen pushed (native_menu.cpp), and a rebuild without it goes to the focus.
    nativemenu::Screen before;
    const perkpicker::Screen none = perkpicker::Slots(perkpicker::Inputs{});
    before.items = none.items;
    before.focus = none.focus;
    CHECK(before.focus == perkpicker::kCharactersKey);
    CHECK(intermissionnav::RestoreCursor(before, 0, before.focus) == 0);

    perkpicker::Inputs in = Chris();
    for (Perk& p : in.perks) {
        if (p.id == "Medic" || p.id == "Belt") p.worn = false;
    }
    const perkpicker::Screen slots = perkpicker::Slots(in);
    nativemenu::Screen after;
    after.items = slots.items;
    after.focus = slots.focus;
    CHECK(intermissionnav::RestoreCursor(after, 0, perkpicker::kCharactersKey) == 1);  // SUPPLY, the first empty
    CHECK(intermissionnav::RestoreCursor(after, 0, std::string()) == 0);               // other screens: as they were
    CHECK(intermissionnav::RestoreCursor(after, 2, "gone") == 2);
}

TEST_CASE("The main menu's PERKS row names the three worn", "[perks]") {
    perkpicker::Inputs in = Chris();
    CHECK(perkpicker::RowDetail(in) == "GRIP \xC2\xB7 BELT \xC2\xB7 MEDIC");
    for (Perk& p : in.perks) {
        if (p.id == "Belt") p.worn = false;
    }
    CHECK(perkpicker::RowDetail(in) == "GRIP \xC2\xB7 EMPTY \xC2\xB7 MEDIC");
}

TEST_CASE("NEW: a perk added or bought since its slot was looked at", "[perks]") {
    std::set<std::string> seen = {perkpicker::SeenKey("a", false), perkpicker::SeenKey("b", true)};
    CHECK_FALSE(perkpicker::Fresh(seen, "a", false));  // seen while still to buy
    CHECK(perkpicker::Fresh(seen, "a", true));         // bought since: NEW
    CHECK_FALSE(perkpicker::Fresh(seen, "b", true));
    CHECK_FALSE(perkpicker::Fresh(seen, "b", false));  // seen owned (a profile reset): not NEW
    CHECK(perkpicker::Fresh(seen, "c", false));        // added by an update
    // The slots' cards count them.
    perkpicker::Inputs in = Chris();
    for (Perk& p : in.perks) p.fresh = p.id == "Wind" || p.id == "Sweep" || p.id == "Pocket";
    const perkpicker::Screen s = perkpicker::Slots(in);
    CHECK(s.picker.cards[0].fresh == "NEW");
    CHECK(s.picker.cards[1].fresh.empty());
    CHECK(s.picker.cards[2].fresh == "2 NEW");
    CHECK(perkpicker::List(in, "SUPPORT").picker.cards[2].fresh == "NEW");  // Sweep, third by price after the owned two
}

TEST_CASE("The effect line drops the character's name in front", "[perks]") {
    CHECK(perkpicker::EffectLine("Chris. Clearing an arena restocks a first aid spray.") == "Clearing an arena restocks a first aid spray.");
    CHECK(perkpicker::EffectLine("HUNK. A hand grenade every 6 kills.") == "A hand grenade every 6 kills.");
    CHECK(perkpicker::EffectLine("Chris starts with an Ithaca M37 and 12 shells.") == "Chris starts with an Ithaca M37 and 12 shells.");
    CHECK(perkpicker::EffectLine("Every kind of ammo stacks 50 percent higher.") == "Every kind of ammo stacks 50 percent higher.");
}

TEST_CASE("PERKS' cards: a slot's six fit whole on a full screen at every MENU TEXT size", "[perks][layout]") {
    for (int size = 0; size <= 2; ++size) {
        const auto base = intermissionlayout::Make(false, size, false);
        const auto list = perklayout::Make(base, size, false, 6, false);
        CHECK(list.rows == 6);
        CHECK(list.Card(5).bottom <= list.cards.bottom + 0.5f);
        CHECK(list.cardH >= list.nameSize + list.lineSize);
        const auto slots = perklayout::Make(base, size, false, 4, true);
        CHECK(slots.rows == 4);
        CHECK(slots.Lines() == 2);  // the slots' cards: what it does on two lines
        CHECK(slots.side.left > slots.cards.right);
    }
    // Split screen's half: fewer show; the cursor's always does.
    const auto half = perklayout::Make(intermissionlayout::Make(true, 0, false), 0, true, 6, false);
    CHECK(half.rows < 6);
    CHECK(half.rows >= 3);
    int first = 0;
    for (int cursor = 0; cursor < 6; ++cursor) {
        first = perklayout::FirstRow(first, cursor, half);
        CHECK(cursor >= first);
        CHECK(cursor < first + half.rows);
    }
    CHECK(perklayout::FirstRow(first, 0, half) == 0);
    // The pointer: a card's middle is its item; the face is none.
    const auto full = perklayout::Make(intermissionlayout::Make(false, 0, false), 0, false, 5, false);
    const auto r = full.Card(2);
    CHECK(perklayout::ItemAt(full, 0, (r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f) == 2);
    CHECK(perklayout::ItemAt(full, 1, (r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f) == 3);
    CHECK(perklayout::ItemAt(full, 0, full.face.left + 2.0f, full.face.top + 2.0f) == -1);
}
