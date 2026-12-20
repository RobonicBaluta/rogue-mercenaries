#pragma once

// What your partner sees of you, the guns (desk online-2, the Online: Next Moves workshop's o-looks, 2026-12-20: "Your
// partner's copy of you carrying your real guns, not your costume's own, and your gun looks on their screen when they have
// the pack").
//
// Each PC has a copy of the other player (uPlayer, control +0x2DA8 == 2) whose grid the game builds from the costume's table
// when the stage loads (add-player 0x007E9A50 -> 0x00C92D60): the costume's own loadout. The game's own stream of that player
// (0x00C65450) says only which cell is in the hands (4 bits), and the copy takes whatever its own grid holds there
// (0x00B73B50). The mod's online bags (the agreed start, rewards, the shop, crates) change each PC's own grid only, so the
// partner saw the costume's guns all run ("HUNK as Chris S.T.A.R.S.", 2026-12-10: "Still open: the partner's copy holds the
// costume's guns").
//
// The game has the message for it: co-op message 0x11 (sent by 0x00C64EB0 on the player's network part, *(player+0x2F30),
// -> 0x00792E70 -> 0x0078BB80; the give sends it for the giver's cell) carries one cell of the sender's grid: its item, count,
// state (+0x1C) and nine level bytes (+0x20..+0x28). The receiving PC's 0x0078BC90 writes it into its copy of the sender: no
// item clears the cell's record (and its gun), the same item takes the count, another item makes the record anew with the
// levels (0x00C4B480) and its gun with it. So each PC sends its own player's nine cells: the whole grid a little after an
// arena begins and again a few times (the partner's copy may stand later than ours), a cell as soon as it holds another item,
// and every cell every ten seconds (a lost message, a count). A gun's new levels alone (a refine) do not reach a record that
// stands (the receiver keeps them): they do not show. No wire of the mod's own: both PCs' games already speak it.
//
// On the receiving PC two things the game leaves undone: a new gun made in the cell the copy's hands hold is not put in the
// hands (the stream moves the hands only when the cell changes), and a record made again in the place of the copy's back gun
// would be taken for it (research/re5-engine-map.md "The back gun"; the mod clears that cache for its own player). CopyWatch
// says when to put the hands' cell in the hands again and when to clear the cache. No engine here, so the tests run it.
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

namespace rmre5::online_grid_mirror {

inline constexpr int kCells = 9;  // the grid; the knife's and the hands' cells are the costume's on both PCs
inline constexpr std::array<double, 3> kEarlyPasses{2.0, 6.0, 12.0};  // seconds into the arena: the whole grid
inline constexpr double kPassEvery = 10.0;                            // then every cell this often
inline constexpr double kSettle = 0.25;  // a cell that holds another gun is sent once it has stood this long

/// One cell of a player's grid as message 0x11 carries it (0x0078BB80): its item (0 for none), count, state (+0x1C: 1 in the
/// hands, 2 the last gun, 3 held out in a give) and nine level bytes.
struct Cell {
    std::uint16_t item = 0;
    std::int16_t count = 0;
    std::uint8_t state = 0;
    std::array<std::uint8_t, 9> levels{};
    bool operator==(const Cell&) const = default;
};
using Grid = std::array<Cell, kCells>;

/// What makes the partner's copy of a cell another thing: its item. A count or a state alone does not (the game's stream moves
/// the copy's hands; the passes carry the counts), nor a gun's levels (the receiver keeps a standing record's own).
inline bool SameThing(const Cell& a, const Cell& b) { return a.item == b.item; }

/// The sending side, one a PC (its own player). Due() says which cells to send now; Sent() records one the game took.
struct Sender {
    int generation = -1;  // the match's (a new arena's stage starts over)
    double startedAt = 0.0;
    Grid sent{};
    std::array<bool, kCells> known{};             // sent at least once this arena
    std::array<double, kCells> differsSince{};    // when the cell first held another thing than the one sent (< 0: the same)
    std::size_t passes = 0;
    double nextPass = 0.0;

    std::vector<int> Due(int gen, const Grid& now, double t) {
        if (gen != generation) {
            *this = Sender{};
            generation = gen;
            startedAt = t;
            nextPass = t + kEarlyPasses[0];
            differsSince.fill(-1.0);
        }
        std::vector<int> out;
        if (t >= nextPass) {
            ++passes;
            nextPass = passes < kEarlyPasses.size() ? startedAt + kEarlyPasses[passes] : t + kPassEvery;
            for (int c = 0; c < kCells; ++c) out.push_back(c);
            return out;
        }
        if (passes == 0) return out;  // before the first pass the partner's copy may not stand yet: the pass carries it all
        for (int c = 0; c < kCells; ++c) {
            const auto i = static_cast<std::size_t>(c);
            if (known[i] && SameThing(now[i], sent[i])) {
                differsSince[i] = -1.0;
                continue;
            }
            if (differsSince[i] < 0.0) differsSince[i] = t;
            if (t - differsSince[i] >= kSettle) out.push_back(c);
        }
        return out;
    }

    void Sent(int cell, const Cell& c) {
        if (cell < 0 || cell >= kCells) return;
        const auto i = static_cast<std::size_t>(cell);
        sent[i] = c;
        known[i] = true;
        differsSince[i] = -1.0;
    }
};

/// The game's receiving side of message 0x11 (0x0078BC90) on a grid, as the tests' partner: no item clears the cell, the same
/// item takes the count, another item makes the record anew with the sender's levels; the state is the sender's.
inline void ApplyNative(Grid& copy, int cell, const Cell& m) {
    if (cell < 0 || cell >= kCells) return;
    Cell& c = copy[static_cast<std::size_t>(cell)];
    if (m.item == 0) {
        c = Cell{};
        return;
    }
    if (c.item == m.item) {
        c.count = m.count;
        c.state = m.state;
        return;
    }
    c = m;
}

/// The partner's copy on this PC, read each tick: each record of its inventory (address, item; invalid records left out), the
/// cell its hands hold (+0x2DD8) and that cell's record, and its back-gun cache (+0x484).
struct CopyView {
    std::map<std::uintptr_t, std::uint16_t> records;  // record -> its item
    int handsCell = -1;
    std::uintptr_t handsRecord = 0;
    std::uintptr_t backCache = 0;
};

struct CopyActions {
    bool equipAgain = false;      // put handsCell in the copy's hands again (0x00B73B50 (cell, 0), as the stream does)
    bool clearBackCache = false;  // the cache names a record made again (or gone): 0
    bool operator==(const CopyActions&) const = default;
};

/// The receiving side's watch of the copy (one a PC). The first look of a match only learns.
struct CopyWatch {
    int generation = -1;
    CopyView last;

    CopyActions Observe(int gen, const CopyView& now) {
        CopyActions a;
        if (gen != generation) {
            generation = gen;
            last = now;
            return a;
        }
        const auto itemOf = [](const CopyView& v, std::uintptr_t record) -> int {
            const auto it = v.records.find(record);
            return it == v.records.end() ? -1 : it->second;
        };
        // The cell in the hands holds another item than a tick ago while the hands stayed on it: the game made its record anew.
        if (now.handsCell >= 0 && now.handsCell == last.handsCell && now.handsRecord != 0) {
            const int before = last.handsRecord ? itemOf(last, last.handsRecord) : -1;
            const int after = itemOf(now, now.handsRecord);
            if (after > 0 && (now.handsRecord != last.handsRecord || after != before)) a.equipAgain = true;
        }
        // The back-gun cache names a record that is gone or holds another item than it did.
        if (now.backCache != 0) {
            const int after = itemOf(now, now.backCache);
            const int before = itemOf(last, now.backCache);
            if (after <= 0 || (before > 0 && before != after)) a.clearBackCache = true;
        }
        last = now;
        if (a.clearBackCache) last.backCache = 0;
        return a;
    }
};

}  // namespace rmre5::online_grid_mirror
