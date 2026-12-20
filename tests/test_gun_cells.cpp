// Guns on the cells the hand reaches (gun_cells.h; the user's answers on "Weapons where your hand is", 2026-12-20,
// https://claude.ai/artifact/68Ac1973CsvaxLxQ1p33H5): the bag a run starts with, what comes in later, what the player moved
// themselves, the bag made again by a new match or a stop's weapons rule, the device and the setting.
#include <catch_amalgamated.hpp>

#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "../adapters/re5/src/gun_cells.h"

using namespace rmre5::guncells;

namespace {

constexpr std::uint32_t kM92f = 0x0102, kM3 = 0x0116, kMp5 = 0x0113, kM29 = 0x010B, kS75 = 0x0105, kAk = 0x0112;
constexpr std::uint32_t kGrenade = 0x0106, kFlash = 0x0108, kMine = 0x010A;
constexpr std::uint32_t kAmmo = 0x0201, kShells = 0x0203, kHerb = 0x0305;

Kind KindOf(std::uint32_t item) {
    if (item == kGrenade || item == kFlash || item == kMine) return Kind::Throw;
    return (item >> 8) == 1 ? Kind::Gun : Kind::Other;
}

// A player's bag as the game keeps it: cells 1 to 9 as they are written on the keys, 0 empty. Records are numbered as made.
struct Bag {
    std::map<int, std::pair<std::uint32_t, std::uintptr_t>> cells;
    std::uintptr_t made = 100;
    Book book;
    Look look;
    std::set<std::uint32_t> away;

    Bag() = default;
    Bag(std::initializer_list<std::uint32_t> items) {
        int cell = 1;
        for (const std::uint32_t item : items) {
            if (item != 0) cells[cell] = {item, made++};
            ++cell;
        }
    }
    // The game's own filing: the first empty cell.
    int Get(std::uint32_t item) {
        for (int c = 1; c <= kCells; ++c) {
            if (cells.count(c) == 0) {
                cells[c] = {item, made++};
                return c;
            }
        }
        return 0;
    }
    void Move(int from, int to) {
        const auto a = cells.at(from);
        cells.erase(from);
        if (cells.count(to) != 0) cells[from] = cells.at(to);
        cells[to] = a;
    }
    std::vector<Seen> See() const {
        std::vector<Seen> seen;
        for (const auto& [cell, what] : cells) seen.push_back({what.second, what.first, KindOf(what.first), cell - 1});
        return seen;
    }
    bool Watch() {
        const bool moved = book.Update(See(), look, [this](std::uint32_t item) { return away.count(item) != 0; });
        look = {};
        return moved;
    }
    void Write(const std::vector<int>& to) {
        REQUIRE(Sound(book, to));
        std::map<int, std::pair<std::uint32_t, std::uintptr_t>> next;
        for (std::size_t i = 0; i < to.size(); ++i) {
            const Known& k = book.things[i];
            if (!k.away) next[to[i] + 1] = {k.item, k.record};
        }
        REQUIRE(next.size() == cells.size());  // nothing lost
        cells = next;
        book.Placed(to);
    }
    void Start(Hands hands, std::uint32_t held = 0) {
        Watch();
        std::uintptr_t record = 0;
        for (const auto& [cell, what] : cells) if (held != 0 && what.first == held) record = what.second;
        Write(StartLayout(book, record, hands));
    }
    void Place(Hands hands) {
        Watch();
        Write(PlaceFresh(book, hands));
    }
    // Comes in, and finds its place.
    int Take(std::uint32_t item, Hands hands) {
        Watch();
        Get(item);
        Place(hands);
        return CellOf(item);
    }
    int CellOf(std::uint32_t item) const {
        for (const auto& [cell, what] : cells) if (what.first == item) return cell;
        return 0;
    }
    std::vector<std::uint32_t> All() const {
        std::vector<std::uint32_t> out(kCells, 0);
        for (const auto& [cell, what] : cells) out[static_cast<std::size_t>(cell - 1)] = what.first;
        return out;
    }
    // A new match makes every record again, each in its cell.
    void NewMatch() {
        for (auto& [cell, what] : cells) what.second = made++;
        look.rebuilt = true;
    }
};
using Items = std::vector<std::uint32_t>;

}  // namespace

TEST_CASE("Gun cells: the bag a run starts with has its guns on the four cells of the hand", "[gun-cells]") {
    SECTION("a controller: the D-pad's up first, ammo off its cells") {
        Bag bag{kM92f, kAmmo, kHerb};
        bag.Start(Hands::Pad, kM92f);
        CHECK(bag.CellOf(kM92f) == 2);
        CHECK(bag.CellOf(kAmmo) == 1);
        CHECK(bag.CellOf(kHerb) == 3);
    }
    SECTION("a keyboard: key 1 first, ammo past key 4") {
        Bag bag{kAmmo, kHerb, 0, kM92f};
        bag.Start(Hands::Keys, kM92f);
        CHECK(bag.All() == Items{kM92f, 0, 0, 0, 0, kAmmo, kHerb, 0, 0});
    }
    SECTION("the gun in the hands first, the others as they came, the thrown on what is free") {
        Bag bag{kM3, kShells, kM92f, kGrenade, kMp5, kAmmo};
        bag.Start(Hands::Pad, kM92f);
        CHECK(bag.CellOf(kM92f) == 2);
        CHECK(bag.CellOf(kM3) == 4);
        CHECK(bag.CellOf(kMp5) == 6);
        CHECK(bag.CellOf(kGrenade) == 8);
        CHECK_FALSE(OnFour(Hands::Pad, bag.CellOf(kShells) - 1));
        CHECK_FALSE(OnFour(Hands::Pad, bag.CellOf(kAmmo) - 1));
    }
    SECTION("five guns: the fifth off the four and out of the middle; the grenades have none of the four") {
        Bag bag{kM92f, kGrenade, kM3, kMp5, kM29, kS75};
        bag.Start(Hands::Keys, kM92f);
        CHECK(bag.All()[0] == kM92f);
        for (const std::uint32_t gun : {kM3, kMp5, kM29}) CHECK(bag.CellOf(gun) <= 4);
        CHECK(bag.CellOf(kS75) == 6);
        CHECK(bag.CellOf(kGrenade) > 4);
    }
    SECTION("a full bag: every thing still in a cell of its own") {
        Bag bag{kAmmo, kAmmo, kShells, kHerb, kHerb, kHerb, kAmmo, kShells, kM92f};
        bag.Start(Hands::Pad, kM92f);
        CHECK(bag.cells.size() == 9);
        CHECK(bag.CellOf(kM92f) == 2);
    }
    SECTION("laid out again as the rest of the start comes in: what is placed keeps its place") {
        Bag bag{kM92f, kAmmo};
        bag.Start(Hands::Pad, kM92f);
        bag.Get(kMp5);  // a supply perk's, a moment later
        bag.Get(kShells);
        bag.Start(Hands::Pad, kM92f);
        CHECK(bag.CellOf(kM92f) == 2);
        CHECK(bag.CellOf(kMp5) == 4);
        // The costume's gun goes (a build of its own weapons only): the one that stays moves up.
        bag.cells.erase(2);
        bag.Start(Hands::Pad, kMp5);
        CHECK(bag.CellOf(kMp5) == 2);
        CHECK(bag.CellOf(kAmmo) == 1);
    }
}

TEST_CASE("Gun cells: a gun that comes in later takes a free one of the four, in their order", "[gun-cells]") {
    Bag bag{kM92f, kAmmo};
    SECTION("a controller") {
        bag.Start(Hands::Pad, kM92f);  // ammo 1, gun 2
        CHECK(bag.Take(kHerb, Hands::Pad) == 3);
        CHECK(bag.Take(kMp5, Hands::Pad) == 4);
        CHECK(bag.Take(kM3, Hands::Pad) == 6);
        CHECK(bag.Take(kM29, Hands::Pad) == 8);
        CHECK(bag.CellOf(kM92f) == 2);
        // A fifth: where the game puts it, but not in the middle while another is free (cells 5, 7 and 9 are).
        CHECK(bag.Take(kS75, Hands::Pad) == 7);
        CHECK(bag.Take(kAk, Hands::Pad) == 9);
    }
    SECTION("ammo and healing never move for it, and stay where the game files them") {
        bag.Start(Hands::Keys, kM92f);  // gun 1, ammo 6
        CHECK(bag.Take(kHerb, Hands::Keys) == 2);
        CHECK(bag.Take(kShells, Hands::Keys) == 3);
        CHECK(bag.Take(kMp5, Hands::Keys) == 4);
        CHECK(bag.Take(kM3, Hands::Keys) == 7);  // the game's first free is the middle
        CHECK(bag.CellOf(kHerb) == 2);
        CHECK(bag.CellOf(kShells) == 3);
        CHECK(bag.CellOf(kAmmo) == 6);
    }
    SECTION("one sold: the next gun takes its button, the others keep theirs") {
        bag.Start(Hands::Pad, kM92f);
        bag.Take(kMp5, Hands::Pad);
        bag.Take(kM3, Hands::Pad);
        bag.cells.erase(4);
        bag.Place(Hands::Pad);
        CHECK(bag.CellOf(kM3) == 6);
        CHECK(bag.Take(kM29, Hands::Pad) == 4);
    }
}

TEST_CASE("Gun cells: what is thrown takes what the guns leave free and steps aside for a fourth gun", "[gun-cells]") {
    Bag bag{kM92f, kAmmo};
    bag.Start(Hands::Pad, kM92f);
    bag.Take(kMp5, Hands::Pad);
    bag.Take(kM3, Hands::Pad);
    CHECK(bag.Take(kGrenade, Hands::Pad) == 8);
    SECTION("the fourth gun gets its button, the grenades the cell it came in") {
        CHECK(bag.Take(kM29, Hands::Pad) == 8);
        CHECK(bag.CellOf(kGrenade) == 3);
        CHECK(bag.CellOf(kAmmo) == 1);
        // Another kind of them finds none free.
        CHECK(bag.Take(kFlash, Hands::Pad) == 5);
    }
    SECTION("put there by hand, they stay and the gun goes elsewhere") {
        bag.Move(8, 9);
        CHECK(bag.Watch());
        bag.Move(9, 8);
        CHECK(bag.Watch());
        CHECK(bag.Take(kM29, Hands::Pad) == 3);
        CHECK(bag.CellOf(kGrenade) == 8);
    }
    SECTION("ammo on one of the four does not step aside, and the grenades do before it") {
        bag.Move(1, 4);  // by hand: the ammo to the MP5's cell, the MP5 to cell 1
        CHECK(bag.Take(kM29, Hands::Pad) == 8);
        CHECK(bag.CellOf(kAmmo) == 4);
        CHECK(bag.CellOf(kMp5) == 1);
    }
}

TEST_CASE("Gun cells: several things at once: guns first, then what is thrown", "[gun-cells]") {
    Bag bag{kM92f, kAmmo};
    bag.Start(Hands::Pad, kM92f);
    bag.Watch();
    bag.Get(kGrenade);
    bag.Get(kMp5);
    bag.Get(kM3);
    bag.Place(Hands::Pad);
    CHECK(bag.CellOf(kMp5) == 4);
    CHECK(bag.CellOf(kM3) == 6);
    CHECK(bag.CellOf(kGrenade) == 8);
}

TEST_CASE("Gun cells: another device moves nothing that is there; new guns follow it", "[gun-cells]") {
    Bag bag{kM92f, kAmmo};
    bag.Start(Hands::Pad, kM92f);
    bag.Take(kMp5, Hands::Pad);
    const auto before = bag.All();
    bag.Place(Hands::Keys);
    CHECK(bag.All() == before);
    CHECK(bag.Take(kM3, Hands::Keys) == 3);  // 1 ammo, 2 and 4 the pad's guns
    CHECK(bag.CellOf(kM92f) == 2);
    CHECK(bag.CellOf(kMp5) == 4);
}

TEST_CASE("Gun cells: what the player moved stays where they put it", "[gun-cells]") {
    Bag bag{kM92f, kAmmo};
    bag.Start(Hands::Pad, kM92f);
    bag.Take(kMp5, Hands::Pad);
    bag.Move(4, 9);
    CHECK(bag.Watch());
    bag.Place(Hands::Pad);
    CHECK(bag.CellOf(kMp5) == 9);
    CHECK(bag.Take(kM3, Hands::Pad) == 4);
    SECTION("in the next match too") {
        bag.NewMatch();
        bag.Place(Hands::Pad);
        CHECK(bag.CellOf(kMp5) == 9);
        CHECK(bag.CellOf(kM3) == 4);
    }
    SECTION("out of the storage into a cell they pressed") {
        bag.Watch();
        bag.cells[7] = {kM29, 900};
        bag.look.hand[6] = true;
        bag.Place(Hands::Pad);
        CHECK(bag.CellOf(kM29) == 7);
        // And without a cell pressed it is a gun that came in.
        bag.cells.erase(7);
        CHECK(bag.Take(kM29, Hands::Pad) == 6);
    }
    SECTION("a gun still waiting for its place, moved by hand: that is its place") {
        bag.Watch();
        const int at = bag.Get(kM29);
        bag.Watch();
        CHECK(bag.book.Waiting());
        bag.Move(at, 7);
        CHECK(bag.Watch());
        CHECK_FALSE(bag.book.Waiting());
        bag.Place(Hands::Pad);
        CHECK(bag.CellOf(kM29) == 7);
    }
    SECTION("RE5's own item box: what moved or came there is theirs, the rest as it was") {
        bag.Watch();
        bag.Move(4, 1);  // the M3 to cell 1, the ammo to 4
        bag.Get(kM29);   // bought there
        const auto after = bag.All();
        for (auto& [cell, what] : bag.cells) what.second = bag.made++;
        bag.look.rebuilt = bag.look.byHand = true;
        bag.Place(Hands::Pad);
        CHECK(bag.All() == after);
    }
}

TEST_CASE("Gun cells: a new match moves nothing; what came in between the arenas finds its place there", "[gun-cells]") {
    Bag bag{kM92f, kAmmo};
    bag.Start(Hands::Keys, kM92f);
    bag.Take(kMp5, Hands::Keys);
    const auto before = bag.All();
    bag.NewMatch();
    bag.Place(Hands::Keys);
    CHECK(bag.All() == before);
    SECTION("seen before the stage changed, not placed yet") {
        const int came = bag.Get(kM3);
        bag.Watch();
        CHECK(came == 3);
        bag.Move(3, 8);  // the layout of the new match has it elsewhere
        bag.NewMatch();
        bag.Place(Hands::Keys);
        CHECK(bag.CellOf(kM3) == 3);
    }
    SECTION("never seen before the stage changed") {
        bag.cells[9] = {kM3, 901};
        bag.NewMatch();
        bag.Place(Hands::Keys);
        CHECK(bag.CellOf(kM3) == 3);
    }
    SECTION("a record of the new match at an old one's address is no hand's move") {
        std::swap(bag.cells[1].second, bag.cells[2].second);
        bag.look.rebuilt = true;
        CHECK_FALSE(bag.Watch());
        CHECK(bag.All() == before);
    }
}

TEST_CASE("Gun cells: a run taken up again keeps its bag; grenades in it still step aside", "[gun-cells]") {
    Bag bag{kM92f, kMp5, kGrenade, kM3, kAmmo};
    bag.look.rebuilt = bag.look.adopt = true;
    const auto before = bag.All();
    bag.Place(Hands::Keys);
    CHECK(bag.All() == before);
    CHECK(bag.Take(kM29, Hands::Keys) == 3);
    CHECK(bag.CellOf(kGrenade) == 6);
}

TEST_CASE("Gun cells: guns a stop's weapons rule took come back to their own cells", "[gun-cells]") {
    Bag bag{kM92f, kAmmo};
    bag.Start(Hands::Pad, kM92f);
    bag.Take(kMp5, Hands::Pad);
    // The rule holds both; its flash grenade comes to the first one's button meanwhile.
    bag.Watch();
    bag.away = {kM92f, kMp5};
    bag.cells.erase(2);
    bag.cells.erase(4);
    CHECK(bag.Take(kFlash, Hands::Pad) == 2);
    CHECK(bag.book.things.size() == 4);
    // Given back as weapons_rule.h's PlanReturn does: to its own cell when free, else the first free one.
    bag.away.clear();
    bag.cells[3] = {kM92f, 910};
    bag.cells[4] = {kMp5, 911};
    bag.look.rebuilt = true;
    bag.Place(Hands::Pad);
    CHECK(bag.CellOf(kM92f) == 2);
    CHECK(bag.CellOf(kMp5) == 4);
    CHECK(bag.CellOf(kFlash) == 3);
    CHECK(bag.CellOf(kAmmo) == 1);
}

TEST_CASE("Gun cells: the cell of a gun a stop's rule has is kept for it", "[gun-cells]") {
    // Handguns only: the rifle on cell 2 and the shotgun on 4 are away till the arena's end.
    Bag bag{0, kS75, 0, kM3, kHerb, kM92f, 0, kGrenade};
    bag.Watch();
    for (Known& k : bag.book.things) k.fresh = false;
    bag.away = {kS75, kM3};
    bag.cells.erase(2);
    bag.cells.erase(4);
    // A handgun out of a chest: the grenades step aside for it, not the rifle's cell.
    CHECK(bag.Take(kMp5, Hands::Pad) == 8);
    CHECK(bag.CellOf(kGrenade) == 1);
    // Another: none of the four is free, and the cell it came in is the rifle's: to one that is nobody's.
    const int at = bag.Take(kAk, Hands::Pad);
    CHECK(at == 3);
    // A flash grenade may have the rifle's until then.
    CHECK(bag.Take(kFlash, Hands::Pad) == 2);
    // The arena's end (weapons_rule.h's PlanReturn: to its own cell when free, else the first free one): each on its own.
    bag.away.clear();
    bag.cells[7] = {kS75, 910};
    bag.cells[4] = {kM3, 911};
    bag.look.rebuilt = true;
    bag.Place(Hands::Pad);
    CHECK(bag.CellOf(kFlash) == 7);
    CHECK(bag.CellOf(kS75) == 2);
    CHECK(bag.CellOf(kM3) == 4);
    CHECK(bag.CellOf(kMp5) == 8);
    CHECK(bag.CellOf(kAk) == 3);
}

TEST_CASE("Gun cells: a saved run keeps which things the player put where themselves", "[gun-cells]") {
    Bag bag{kM92f, 0, 0, 0, 0, 0, 0, kGrenade, kAmmo};
    bag.Start(Hands::Pad, kM92f);
    REQUIRE(bag.CellOf(kGrenade) == 4);
    bag.Watch();
    CHECK(bag.book.OwnCells() == 0);
    bag.Move(4, 8);
    bag.Move(2, 5);
    REQUIRE(bag.Watch());
    const unsigned own = bag.book.OwnCells();
    CHECK(own == ((1u << 7) | (1u << 4)));
    // CONTINUE RUN: a new book, the bag as it was left.
    bag.book = {};
    bag.NewMatch();
    bag.look.adopt = true;
    bag.look.kept = own;
    CHECK_FALSE(bag.Watch());
    CHECK(bag.book.OwnCells() == own);
    CHECK_FALSE(bag.book.Waiting());
    CHECK(bag.Take(kM3, Hands::Pad) == 2);
    CHECK(bag.Take(kMp5, Hands::Pad) == 4);
    CHECK(bag.Take(kS75, Hands::Pad) == 6);
    (void)bag.Take(kM29, Hands::Pad);
    CHECK(bag.CellOf(kGrenade) == 8);  // theirs: no gun takes it
    CHECK(bag.CellOf(kM92f) == 5);
    // A mask that names an empty cell, or one past the bag, says nothing.
    Bag other{kM92f};
    other.look.kept = 0xFFFFFFFEu;
    (void)other.Watch();
    CHECK(other.book.OwnCells() == 0);
}

TEST_CASE("Gun cells: a start still coming in keeps its order when the player changes guns", "[gun-cells]") {
    Bag bag{kM92f, kM3};
    bag.Start(Hands::Pad, kM92f);
    REQUIRE(bag.CellOf(kM92f) == 2);
    REQUIRE(bag.CellOf(kM3) == 4);
    const auto recordOf = [&](std::uint32_t item) { return bag.cells.at(bag.CellOf(item)).second; };
    std::uintptr_t first = recordOf(kM92f);
    const auto again = [&](std::uint32_t held) {
        bag.Watch();
        first = FirstInHand(bag.book, recordOf(held), first);
        bag.Write(StartLayout(bag.book, first, Hands::Pad));
    };
    // The shotgun in the hands now, ammo picked up: no gun moves.
    bag.Get(kShells);
    again(kM3);
    CHECK(bag.CellOf(kM92f) == 2);
    CHECK(bag.CellOf(kM3) == 4);
    // The build's own gun comes in and is drawn: it is the one in the hands at the start.
    bag.Get(kS75);
    again(kS75);
    CHECK(bag.CellOf(kS75) == 2);
    CHECK(bag.CellOf(kM92f) == 4);
    CHECK(bag.CellOf(kM3) == 6);
    // Not laid out yet: the one in the hands, whatever it is. The knife in them (a record of no cell): the first stays.
    CHECK(FirstInHand(bag.book, recordOf(kM3), 0) == recordOf(kM3));
    CHECK(FirstInHand(bag.book, 12345, first) == first);
}

TEST_CASE("Gun cells: a supply perk's gun in place of the costume's takes the first cell with the hands", "[gun-cells]") {
    // Western Gunslinger with Shotgun Licence (the second read's case): the M29 and the perk's handgun come in, the hands take
    // the perk's some ticks later, and the costume's goes.
    for (const Hands hands : {Hands::Pad, Hands::Keys}) {
        const auto four = Four(hands);
        Bag bag{kM92f, kAmmo};
        const auto recordOf = [&](std::uint32_t item) { return bag.cells.at(bag.CellOf(item)).second; };
        std::uintptr_t first = 0;
        const auto lay = [&](std::uint32_t held) {
            bag.Watch();
            first = FirstInHand(bag.book, recordOf(held), first);
            bag.Write(StartLayout(bag.book, first, hands));
        };
        bag.Get(kM29);
        bag.Get(kMp5);
        lay(kM92f);
        CHECK(bag.CellOf(kM92f) == four[0] + 1);
        // The controller: the handgun came in on cell 4, the D-pad's left, and keeps it; the keyboard: both by their cells.
        CHECK(bag.CellOf(kM29) == four[hands == Hands::Pad ? 2 : 1] + 1);
        CHECK(bag.CellOf(kMp5) == four[hands == Hands::Pad ? 1 : 2] + 1);
        bag.cells.erase(bag.CellOf(kM92f));
        lay(kMp5);
        CHECK(bag.CellOf(kMp5) == four[0] + 1);
        CHECK(bag.CellOf(kM29) == four[1] + 1);
        CHECK(bag.CellOf(kAmmo) != 0);
        // And stays first when the player changes to the other.
        bag.Get(kShells);
        lay(kM29);
        CHECK(bag.CellOf(kMp5) == four[0] + 1);
    }
}

TEST_CASE("Gun cells: GUNS GO TO on OFF places nothing, then or when it is put back on", "[gun-cells]") {
    Bag bag{kM92f, kAmmo};
    bag.look.adopt = true;
    bag.Watch();
    const int came = bag.Get(kMp5);
    bag.look.adopt = true;
    bag.Watch();
    CHECK_FALSE(bag.book.Waiting());
    bag.Place(Hands::Pad);
    CHECK(bag.CellOf(kMp5) == came);
}

TEST_CASE("Gun cells: two records in one cell: the bag is left as it is", "[gun-cells]") {
    Book book;
    const std::vector<Seen> seen = {{1, kM92f, Kind::Gun, 0}, {2, kAmmo, Kind::Other, 0}, {3, kMp5, Kind::Gun, 4}};
    (void)book.Update(seen, {}, [](std::uint32_t) { return false; });
    CHECK(StartLayout(book, 1, Hands::Pad) == std::vector<int>{0, 0, 4});
    CHECK(PlaceFresh(book, Hands::Pad) == std::vector<int>{0, 0, 4});
}

TEST_CASE("Gun cells: the cell the game keeps of the hands goes along", "[gun-cells]") {
    Bag bag{kM92f, kAmmo, kHerb};
    bag.Watch();
    const auto was = CellsOf(bag.book);
    const auto to = StartLayout(bag.book, bag.cells.at(1).second, Hands::Pad);
    CHECK(WentTo(bag.book, was, to, 0) == 1);  // the gun's: cell 1 is cell 2 now
    CHECK(WentTo(bag.book, was, to, 1) == 0);
    CHECK(WentTo(bag.book, was, to, 2) == 2);
    CHECK(WentTo(bag.book, was, to, 5) == 5);  // an empty one
    CHECK(WentTo(bag.book, was, to, 9) == 9);  // the knife's
}

TEST_CASE("Gun cells: whatever comes, goes and is moved, no thing is lost and only what may move does", "[gun-cells]") {
    const std::vector<std::uint32_t> items = {kM92f, kM3, kMp5, kM29, kS75, kAk, kGrenade, kFlash, kMine, kAmmo, kShells, kHerb};
    std::mt19937 dice(20261220);
    for (int run = 0; run < 400; ++run) {
        Bag bag;
        for (std::size_t i = dice() % 9; i > 0; --i) {
            const std::uint32_t item = items[dice() % items.size()];
            if (bag.CellOf(item) == 0) bag.Get(item);
        }
        bag.Start(dice() % 2 ? Hands::Pad : Hands::Keys, kM92f);
        for (int step = 0; step < 40; ++step) {
            const Hands hands = dice() % 2 ? Hands::Pad : Hands::Keys;
            bag.Place(hands);
            const unsigned what = dice() % 10;
            if (what < 5) {
                const std::uint32_t item = items[dice() % items.size()];
                if (bag.CellOf(item) != 0) continue;
                const auto before = bag.cells;
                if (bag.Get(item) == 0) continue;
                bag.Place(hands);
                for (const auto& [cell, held] : before) {
                    if (KindOf(held.first) != Kind::Throw) CHECK(bag.CellOf(held.first) == cell);
                }
            } else if (what < 7 && !bag.cells.empty()) {
                bag.cells.erase(std::next(bag.cells.begin(), dice() % bag.cells.size()));
            } else if (what < 9 && !bag.cells.empty()) {
                const int from = std::next(bag.cells.begin(), dice() % bag.cells.size())->first;
                const int to = 1 + static_cast<int>(dice() % 9);
                if (from == to) continue;
                const std::uint32_t item = bag.cells.at(from).first;
                bag.Move(from, to);
                bag.Place(hands);
                CHECK(bag.CellOf(item) == to);
            } else {
                bag.NewMatch();
                const auto before = bag.All();
                bag.Place(hands);
                CHECK(bag.All() == before);
            }
        }
    }
}

TEST_CASE("Gun cells: the device is what was pressed last, the pad before anything is when there is one", "[gun-cells]") {
    Device d;
    CHECK(HandsOf(d, true) == Hands::Pad);
    CHECK(HandsOf(d, false) == Hands::Keys);
    d.keyAt = 5.0;
    CHECK(HandsOf(d, true) == Hands::Keys);
    d.padAt = 6.0;
    CHECK(HandsOf(d, false) == Hands::Pad);
    CHECK(HandsFor(kAuto, Hands::Keys) == Hands::Keys);
    CHECK(HandsFor(kController, Hands::Keys) == Hands::Pad);
    CHECK(HandsFor(kKeyboard, Hands::Pad) == Hands::Keys);
}

TEST_CASE("Gun cells: the cells wait while the hands are on a gun or an item", "[gun-cells]") {
    for (const char* busy : {"cPlAction_pl_act_weapon_change", "cPlAction_pl_act_weapon_reload", "cPlAction_pl_act_weapon_ready_loop",
                             "cPlAction_pl_act_knife_attack", "cPlAction_pl_act_attack_knife_flying", "cPlAction_pl_act_item_use_my_first",
                             "cPlAction_pl_act_coop_treat", "cPlAction_pl_act_wall_stick_t_ready"}) {
        CAPTURE(busy);
        CHECK(HandsBusy(busy));
    }
    for (const char* calm : {"", "cPlAction_pl_act_wait", "cPlAction_pl_act_run", "cPlAction_pl_act_ready_wait_front",
                             "cPlAction_pl_act_relax", "cPlAction_pl_act_damage_common"}) {
        CAPTURE(calm);
        CHECK_FALSE(HandsBusy(calm));
    }
}

TEST_CASE("Gun cells: GUNS GO TO in the settings file and on its row", "[gun-cells][menu]") {
    CHECK(kDefault == kAuto);
    std::set<std::string> values, keys;
    for (int mode = 0; mode < kModes; ++mode) {
        CHECK(FromKey(Key(mode), kOff - mode) == mode);
        values.insert(Value(mode));
        keys.insert(Key(mode));
        const std::string help = Help(mode);
        CHECK(std::count(help.begin(), help.end(), '\n') == 1);  // two lines, as the others
    }
    CHECK(values == std::set<std::string>{"AUTO", "CONTROLLER", "KEYBOARD", "OFF"});
    CHECK(keys.size() == 4);
    CHECK(FromKey("", kDefault) == kAuto);       // a file from 0.3.9i or before
    CHECK(FromKey("pad", kKeyboard) == kKeyboard);  // not a word of ours: as it was
    CHECK(Clamp(-1) == kAuto);
    CHECK(Clamp(4) == kAuto);
}
