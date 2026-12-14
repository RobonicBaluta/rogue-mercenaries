#include <catch_amalgamated.hpp>

#include <string>
#include <vector>

#include "../adapters/re5/src/gun_stock.h"
#include "../adapters/re5/src/season_menus.h"
#include "../adapters/re5/src/shop_layout.h"
#include "../adapters/re5/src/shop_shelf.h"

// The main menu SHOP as a shelf (the user's Shop Rework answers, 2026-12-12, desk shop-rework): its tabs and counts, its filters,
// the order the user picked ("what you can afford, cheapest first; then too dear; then owned"), the PERKS tab's sections
// ("Yours first, then the rest"), the chips, the kept order after a buy, the layout's D-pad and a gun's numbers.

using namespace rmre5;
using shopshelf::Good;

namespace {

Good Gun(const std::string& id, const std::string& kind, std::int64_t price, bool owned = false) {
    Good g;
    g.item.key = "weapon/" + id;
    g.item.label = id;
    g.tab = shopshelf::kGuns;
    g.kind = kind;
    g.owned = owned;
    g.price = owned ? -1 : price;
    return g;
}

Good Perk(const std::string& id, const std::string& slot, const std::string& character, std::int64_t price, bool owned = false) {
    Good g;
    g.item.key = "perk/" + id;
    g.item.label = id;
    g.tab = shopshelf::kPerks;
    g.kind = slot;
    g.character = character;
    g.owned = owned;
    g.price = owned ? -1 : price;
    return g;
}

std::vector<std::string> Keys(const shopshelf::Result& r) {
    std::vector<std::string> keys;
    for (const auto& item : r.items) keys.push_back(item.key);
    return keys;
}

shopshelf::Inputs Base() {
    shopshelf::Inputs in;
    in.tabs = {shopshelf::kGuns, shopshelf::kPerks, shopshelf::kMusic, shopshelf::kSeason, shopshelf::kWardrobe};
    in.characters = {{"chris", "CHRIS REDFIELD", "CHRIS", 3}, {"sheva", "SHEVA ALOMAR", "SHEVA", 7}, {"wesker", "ALBERT WESKER", "WESKER", 11}};
    in.kindOrder = {"HANDGUNS", "SHOTGUNS", "MAGNUMS", "STYLE", "SUPPLY", "SUPPORT"};
    in.credits = 1000;
    return in;
}

}  // namespace

TEST_CASE("The SHOP lists what can be bought first, cheapest first; then what is too dear; then what is owned", "[shop][shelf]") {
    shopshelf::Inputs in = Base();
    in.tab = shopshelf::kGuns;
    in.goods = {Gun("owned_a", "HANDGUNS", 300, true), Gun("dear", "MAGNUMS", 5000), Gun("cheap", "HANDGUNS", 200), Gun("mid", "SHOTGUNS", 900),
                Gun("dearer", "MAGNUMS", 9000), Gun("owned_b", "SHOTGUNS", 100, true)};
    const auto r = shopshelf::Build(in);
    CHECK(Keys(r) == std::vector<std::string>{"weapon/cheap", "weapon/mid", "weapon/dear", "weapon/dearer", "weapon/owned_a", "weapon/owned_b"});
    // Too dear: dimmed (afford false); owned: no price, so never dim.
    CHECK(r.shelf.squares[0].afford);
    CHECK_FALSE(r.shelf.squares[2].afford);
    CHECK(r.shelf.squares[4].afford);
    CHECK(r.shelf.squares[4].chip == "OWNED");
    // Every square's item is in its tab.
    for (const auto& item : r.items) CHECK(item.category == shopshelf::kGuns);
    // The tab counts what is owned of what it lists.
    CHECK(r.shelf.tabs[0].owned == 2);
    CHECK(r.shelf.tabs[0].total == 6);
}

TEST_CASE("The SHOP's filters: ALL, the tab's kinds in order, a face for each character with perks of their own", "[shop][shelf]") {
    shopshelf::Inputs in = Base();
    in.tab = shopshelf::kGuns;
    in.goods = {Gun("a", "MAGNUMS", 100), Gun("b", "HANDGUNS", 100), Gun("c", "MAGNUMS", 100)};
    auto r = shopshelf::Build(in);
    CHECK(r.filterIds == std::vector<std::string>{"ALL", "HANDGUNS", "MAGNUMS"});
    REQUIRE(r.shelf.filters.size() == 3);
    CHECK(r.shelf.filters[1].name == "HANDGUNS");
    CHECK(r.filter == "ALL");
    in.filter = "MAGNUMS";
    r = shopshelf::Build(in);
    CHECK(r.filter == "MAGNUMS");
    CHECK(Keys(r) == std::vector<std::string>{"weapon/a", "weapon/c"});
    // LT and RT go round.
    CHECK(shopshelf::StepFilter(r, 1) == "ALL");
    CHECK(shopshelf::StepFilter(r, -1) == "HANDGUNS");
    // A filter that is gone: ALL.
    in.filter = "RIFLES";
    CHECK(shopshelf::Build(in).filter == "ALL");
    // One kind alone: no filters (nothing to choose).
    in.goods = {Gun("a", "MAGNUMS", 100), Gun("c", "MAGNUMS", 100)};
    in.filter.clear();
    r = shopshelf::Build(in);
    CHECK(r.shelf.filters.empty());
    CHECK(r.filterIds.empty());
    CHECK(shopshelf::StepFilter(r, 1) == "ALL");
    // A filter with nothing: its words say how to change it.
    in.goods.clear();
    CHECK(shopshelf::Build(in).shelf.empty == "Nothing in this tab yet.");
    // LB and RB go round the tabs.
    in.tab = shopshelf::kGuns;
    r = shopshelf::Build(in);
    CHECK(shopshelf::StepTab(in, r, -1) == shopshelf::kWardrobe);
    CHECK(shopshelf::StepTab(in, r, 1) == shopshelf::kPerks);
}

TEST_CASE("The PERKS tab: the character played's first, then everyone's, then the others' dimmed, each with its face", "[shop][shelf]") {
    shopshelf::Inputs in = Base();
    in.tab = shopshelf::kPerks;
    in.me = "sheva";
    in.goods = {Perk("chris_style", "STYLE", "chris", 500), Perk("everyone_support", "SUPPORT", "", 300),
                Perk("sheva_style", "STYLE", "sheva", 800), Perk("sheva_supply", "SUPPLY", "sheva", 0, true),
                Perk("wesker_style", "STYLE", "wesker", 200)};
    in.goods[3].equipped = true;
    auto r = shopshelf::Build(in);
    CHECK(Keys(r) == std::vector<std::string>{"perk/sheva_style", "perk/sheva_supply", "perk/everyone_support", "perk/wesker_style",
                                              "perk/chris_style"});
    CHECK(r.shelf.squares[0].section == "SHEVA ALOMAR, WHO YOU PLAY");
    CHECK(r.shelf.squares[0].sectionFace == 7);
    CHECK(r.shelf.squares[1].section.empty());
    CHECK(r.shelf.squares[1].chip == "EQUIPPED");  // EQUIPPED before OWNED
    CHECK(r.shelf.squares[2].section == "EVERYONE'S");
    CHECK(r.shelf.squares[3].section == "OTHER CHARACTERS'");
    CHECK(r.shelf.squares[3].dim);
    CHECK(r.shelf.squares[3].face == 11);       // another's perk: its character's face
    CHECK(r.shelf.squares[0].face < 0);          // the one played's: no face on each square
    // The filters: ALL, the slots, then a face for each character with perks of their own.
    CHECK(r.filterIds == std::vector<std::string>{"ALL", "STYLE", "SUPPLY", "SUPPORT", "char:chris", "char:sheva", "char:wesker"});
    CHECK(r.shelf.filters[4].portrait == 3);
    // A character's filter: theirs (dimmed when not the one played), then everyone's.
    in.filter = "char:chris";
    r = shopshelf::Build(in);
    CHECK(Keys(r) == std::vector<std::string>{"perk/chris_style", "perk/everyone_support"});
    CHECK(r.shelf.squares[0].section == "CHRIS REDFIELD");
    CHECK(r.shelf.squares[0].dim);
    CHECK(r.shelf.squares[1].section == "EVERYONE'S");
    CHECK_FALSE(r.shelf.squares[1].dim);
    in.filter = "char:sheva";
    r = shopshelf::Build(in);
    CHECK(r.shelf.squares[0].section == "SHEVA ALOMAR, WHO YOU PLAY");
    CHECK_FALSE(r.shelf.squares[0].dim);
    // Nobody chosen: no section of their own; the others' are each character's, not dimmed.
    in.me.clear();
    in.filter.clear();
    r = shopshelf::Build(in);
    CHECK(r.shelf.squares[0].section == "EVERYONE'S");
    CHECK(r.shelf.squares[1].section == "EACH CHARACTER'S");
    CHECK_FALSE(r.shelf.squares[1].dim);
}

TEST_CASE("The SHOP's chips and counts: NEW before OWNED, a chip the caller gave stays, contracts first and uncounted", "[shop][shelf]") {
    shopshelf::Inputs in = Base();
    in.tab = shopshelf::kSeason;
    in.bounty = 50;
    Good contract;
    contract.item.key = "contract/1";
    contract.tab = shopshelf::kSeason;
    contract.info = true;
    Good plate;
    plate.item.key = "season/plate";
    plate.tab = shopshelf::kSeason;
    plate.kind = "PLATES";
    plate.price = 40;
    plate.bounty = true;
    plate.fresh = true;
    Good badge = plate;
    badge.item.key = "season/badge";
    badge.kind = "BADGES";
    badge.price = 30;
    badge.fresh = false;
    badge.square.chip = "GOAL";
    Good soon = plate;
    soon.item.key = "season/soon";
    soon.price = 10;
    soon.fresh = false;
    soon.soon = true;
    Good worn;
    worn.item.key = "wear/x";
    worn.tab = shopshelf::kWardrobe;
    worn.kind = "PLATES";
    worn.owned = true;
    in.goods = {plate, soon, contract, badge, worn};
    auto r = shopshelf::Build(in);
    // The contract first, the SEASON's two sections; on sale: cheapest that can be bought, then the drop not on sale yet.
    CHECK(Keys(r) == std::vector<std::string>{"contract/1", "season/badge", "season/plate", "season/soon"});
    CHECK(r.shelf.squares[0].section == "THIS WEEK'S CONTRACTS");
    CHECK(r.shelf.squares[1].section == "ON SALE");
    CHECK(r.shelf.squares[1].chip == "GOAL");
    CHECK(r.shelf.squares[2].chip == "NEW");
    CHECK_FALSE(r.shelf.squares[3].afford);  // not on sale yet: dimmed
    CHECK(r.shelf.tabs[3].total == 3);
    CHECK(r.shelf.tabs[3].fresh);
    CHECK(r.shelf.tabs[4].total == 0);  // the WARDROBE: no count
    // A filter shows no contracts.
    in.filter = "PLATES";
    r = shopshelf::Build(in);
    CHECK(Keys(r) == std::vector<std::string>{"season/plate", "season/soon"});
    CHECK(r.shelf.squares[0].section.empty());
    // BOUNTY unknown: nothing BOUNTY buys can be afforded.
    in.bounty = -1;
    CHECK_FALSE(shopshelf::Affords(plate, 1000000, in.bounty));
}

TEST_CASE("The WARDROBE's BACKGROUNDS: BANNERS first, then PLATES; NO BANNER YET under its filter alone", "[shop][shelf]") {
    // The user, 2026-12-14 (the Enemy issues workshop): "Wardrobe has no banner section"; q2 C "Banners first, inside
    // Backgrounds", q3 C "Only the ones you have" (none: NO BANNER YET).
    shopshelf::Inputs in = Base();
    in.tab = shopshelf::kWardrobe;
    in.kindOrder = {"BACKGROUNDS", "TITLES"};
    in.bandOrder = {"BANNERS", "PLATES"};
    const auto wear = [](const std::string& id, const std::string& kind, const std::string& band) {
        Good g;
        g.item.key = "wear/" + id;
        g.tab = shopshelf::kWardrobe;
        g.kind = kind;
        g.band = band;
        g.owned = true;
        return g;
    };
    Good none = wear("-no-banner", "BACKGROUNDS", "BANNERS");
    none.owned = false;
    none.filterOnly = true;
    in.goods = {wear("heat", "BACKGROUNDS", "PLATES"), wear("ghost", "TITLES", ""), wear("perfect", "BACKGROUNDS", "BANNERS"),
                wear("dust", "BACKGROUNDS", "PLATES")};
    in.filter = "BACKGROUNDS";
    auto r = shopshelf::Build(in);
    CHECK(Keys(r) == std::vector<std::string>{"wear/perfect", "wear/heat", "wear/dust"});
    CHECK(r.shelf.squares[0].section == "BANNERS");
    CHECK(r.shelf.squares[1].section == "PLATES");
    CHECK(r.shelf.squares[2].section.empty());
    // ALL: one section, as before.
    in.filter = shopshelf::kAll;
    r = shopshelf::Build(in);
    CHECK(r.items.size() == 4);
    for (const auto& sq : r.shelf.squares) CHECK(sq.section.empty());
    // No banner had: the band says so under BACKGROUNDS, and nothing extra under ALL.
    in.goods = {wear("heat", "BACKGROUNDS", "PLATES"), wear("ghost", "TITLES", ""), none};
    r = shopshelf::Build(in);
    CHECK(Keys(r) == std::vector<std::string>{"wear/heat", "wear/ghost"});
    in.filter = "BACKGROUNDS";
    r = shopshelf::Build(in);
    REQUIRE(Keys(r) == std::vector<std::string>{"wear/-no-banner", "wear/heat"});
    CHECK(r.shelf.squares[0].section == "BANNERS");
    CHECK(r.shelf.squares[1].section == "PLATES");
    CHECK(r.shelf.squares[0].dim);  // the note faded
    CHECK_FALSE(r.shelf.squares[1].dim);
    // BACKGROUNDS the only kind (no filter row): shown as its filter, band and NO BANNER YET included.
    in.goods = {wear("heat", "BACKGROUNDS", "PLATES"), none};
    in.filter = shopshelf::kAll;
    r = shopshelf::Build(in);
    CHECK(r.shelf.filters.empty());
    REQUIRE(Keys(r) == std::vector<std::string>{"wear/-no-banner", "wear/heat"});
    CHECK(r.shelf.squares[0].section == "BANNERS");
    CHECK(r.shelf.squares[1].section == "PLATES");
}

TEST_CASE("A buy keeps the SHOP's order: the bought square stays where it was", "[shop][shelf]") {
    shopshelf::Inputs in = Base();
    in.tab = shopshelf::kGuns;
    in.credits = 1000;
    in.goods = {Gun("a", "HANDGUNS", 300), Gun("b", "HANDGUNS", 600), Gun("c", "HANDGUNS", 900)};
    const auto before = shopshelf::Build(in);
    CHECK(Keys(before) == std::vector<std::string>{"weapon/a", "weapon/b", "weapon/c"});
    // "b" bought: 400 left; without the order kept it would go last and "c" would go before... the order holds.
    in.order = Keys(before);
    in.goods[1].owned = true;
    in.goods[1].price = -1;
    in.credits = 400;
    const auto after = shopshelf::Build(in);
    CHECK(Keys(after) == Keys(before));
    CHECK(after.shelf.squares[1].chip == "OWNED");
    CHECK_FALSE(after.shelf.squares[2].afford);
    // Without it: the usual order.
    in.order.clear();
    CHECK(Keys(shopshelf::Build(in)) == std::vector<std::string>{"weapon/a", "weapon/c", "weapon/b"});
    // A key the order lacks (a season answer come later): after the rest.
    in.order = {"weapon/c", "weapon/a"};
    CHECK(Keys(shopshelf::Build(in)) == std::vector<std::string>{"weapon/c", "weapon/a", "weapon/b"});
}

TEST_CASE("The shelf's layout: sections on lines of their own, the D-pad between the strip and the squares", "[shop][shelf][layout]") {
    nativemenu::ShopShelf shelf;
    shelf.strip.resize(5);
    shelf.squares.resize(7);
    shelf.squares[0].section = "SHEVA ALOMAR, WHO YOU PLAY";
    shelf.squares[2].section = "EVERYONE'S";
    shelf.filters.push_back({"ALL", -1});
    const auto lines = shoplayout::Arrange(shelf);
    // header, [0 1], header, [2 3 4 5], [6]
    REQUIRE(lines.size() == 5);
    CHECK(lines[0].header == 0);
    CHECK((lines[1].first == 0 && lines[1].count == 2));
    CHECK(lines[2].header == 2);
    CHECK((lines[3].first == 2 && lines[3].count == 4));
    CHECK((lines[4].first == 6 && lines[4].count == 1));
    const auto s = shoplayout::Make(intermissionlayout::Make(false, 0, false), 0, false, shelf);
    CHECK(s.strip.Height() > 0.0f);
    CHECK(s.filters.Height() > 0.0f);
    CHECK(s.grid.right < s.side.left);
    using D = shoplayout::Direction;
    const int strip = 5;
    // Along the strip; down from its first slot: the first square; from its last: the line's last.
    CHECK(shoplayout::Step(s, 0, D::Right) == 1);
    CHECK(shoplayout::Step(s, 0, D::Down) == strip + 0);
    CHECK(shoplayout::Step(s, 4, D::Down) == strip + 1);
    // Up from the first line: the strip's slot nearest that column.
    CHECK(shoplayout::Step(s, strip + 0, D::Up) == 0);
    CHECK(shoplayout::Step(s, strip + 1, D::Up) == 1);
    // Down over a header: the next line of squares, same column (or its last).
    CHECK(shoplayout::Step(s, strip + 1, D::Down) == strip + 3);
    CHECK(shoplayout::Step(s, strip + 5, D::Down) == strip + 6);
    CHECK(shoplayout::Step(s, strip + 6, D::Up) == strip + 2);
    // Right goes on to the next line's first.
    CHECK(shoplayout::Step(s, strip + 1, D::Right) == strip + 2);
    CHECK(shoplayout::Step(s, strip + 6, D::Right) == strip + 6);
    // The first line shown keeps the cursor's header with it.
    CHECK(shoplayout::FirstLine(0, strip + 2, s) <= 2);
    CHECK(s.LineShown(shoplayout::FirstLine(4, strip + 6, s), shoplayout::FirstLine(4, strip + 6, s)));
    // The pointer: a slot, then a square.
    const auto slot = s.slots[2];
    CHECK(shoplayout::ItemAt(s, 0, (slot.left + slot.right) * 0.5f, (slot.top + slot.bottom) * 0.5f) == 2);
    const auto sq = s.Square(0, 0);
    CHECK(shoplayout::ItemAt(s, 0, (sq.left + sq.right) * 0.5f, (sq.top + sq.bottom) * 0.5f) == strip);
    // The tabs share the row between LB and RB; the filters from LT's room.
    const auto tabs = shoplayout::TabBoxes(s, 5);
    REQUIRE(tabs.size() == 5);
    CHECK(tabs[0].left > s.tabs.left);
    CHECK(tabs[4].right < s.tabs.right);
    CHECK(shoplayout::TabAt(s, 5, (tabs[3].left + tabs[3].right) * 0.5f, (tabs[3].top + tabs[3].bottom) * 0.5f) == 3);
}

TEST_CASE("A gun's numbers from the game's level tables: as it comes, at its top, its bars", "[shop][guns]") {
    gunstock::Raw raw;
    // The M92F as the dump reads it: 150, 170, 190 power; 10, 15 rounds; 26 frames a shot. A level it lacks reads 1.0.
    raw.power = {150.0f, 170.0f, 190.0f, 1.0f};
    raw.rounds = {10, 15, 15, 0};
    raw.fire = 26.0f;
    const gunstock::Numbers n = gunstock::FromRaw(raw);
    CHECK(n.power == 150);
    CHECK(n.powerTop == 190);
    CHECK(n.rounds == 10);
    CHECK(n.roundsTop == 15);
    CHECK(n.fire == 26.0f);
    CHECK(gunstock::FireWord(n.fire) == "QUICK");
    const auto bars = gunstock::Bars(n);
    CHECK(bars[0] > 0.05f);
    CHECK(bars[0] < 0.5f);
    CHECK(bars[2] > 0.0f);
    const auto facts = gunstock::Facts(n);
    REQUIRE(facts.size() == 3);
    CHECK(facts[0].value == "150");
    CHECK(gunstock::TopFacts(n).size() == 2);
    // A launcher and a bolt rifle: no power in the table, no rate (900 frames is not a rate).
    gunstock::Raw launcher;
    launcher.power = {1.0f, 1.0f};
    launcher.rounds = {1, 1};
    launcher.fire = 900.0f;
    const gunstock::Numbers l = gunstock::FromRaw(launcher);
    CHECK(l.power == 0);
    CHECK(l.rounds == 0);
    CHECK(l.fire == 0.0f);
    CHECK(gunstock::Bars(l) == std::array<float, 3>{-1.0f, -1.0f, -1.0f});
    CHECK(gunstock::Facts(l)[0].value == "-");
    // A magnum's power past a thousand reads with its comma.
    gunstock::Raw hawk;
    hawk.power = {1400.0f};
    CHECK(gunstock::Facts(gunstock::FromRaw(hawk))[0].value == "1,400");
}

TEST_CASE("The season's rows carry their kind for the SHOP's filters", "[shop][season]") {
    using rm::season::Kind;
    CHECK(std::string(seasonmenus::KindFilter(Kind::Finish)) == "FINISHES");
    CHECK(std::string(seasonmenus::KindFilter(Kind::Plate)) == "BACKGROUNDS");  // plates and banners (the Achievement Looks)
    CHECK(std::string(seasonmenus::KindFilter(Kind::Badge)) == "ICONS");
    // The WARDROBE's bands inside BACKGROUNDS (2026-12-14, "Banners first, inside Backgrounds").
    rm::season::Item look;
    look.kind = Kind::Plate;
    CHECK(seasonmenus::WardrobeBand(look) == "PLATES");
    look.picture = "perfect";
    CHECK(seasonmenus::WardrobeBand(look) == "BANNERS");
    look.kind = Kind::Badge;
    CHECK(seasonmenus::WardrobeBand(look).empty());
    CHECK(std::string(seasonmenus::KindFilter(Kind::Colour)) == "COLOURS");
    // No season known: one row saying why, a note (no kind: listed first, under ALL alone).
    seasonmenus::ShopInputs in;
    const auto parts = seasonmenus::SeasonShopItems(in);
    REQUIRE(parts.items.size() == 1);
    REQUIRE(parts.kinds.size() == 1);
    CHECK(parts.kinds[0].empty());
}
