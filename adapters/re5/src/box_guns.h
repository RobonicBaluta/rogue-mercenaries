// Which of the run's guns each gun record is after the game's item box screen (mod.cpp TakeRunFromSave), the grid's and the
// storage's (a tester, Discord 1584656777176289382, "Missing RPG and striker", 2026-12-21).
//
// A unique beside its base gun (research/beside.md) shares its game item with the plain one: their Striker and a plain Jail
// Breaker from a chest were both 0117. The screen shows both with the Jail Breaker's picture; they put the Striker in the
// storage (21:15:52, "0117 x14 @+38C0") and the storage kept only the item, its rounds and its levels. Its record was
// forgotten, and the next one of the item to come out would have been the plain gun (the plain one first). Later the plain
// one went in too: two 0117 in the storage, either of them "the Striker".
//
// Now each storage record keeps the gun it is (mod.cpp RunInBox::stashGuns), and when the screen closes each gun record,
// grid or storage, is matched to a gun record the screen opened with: the screen can move records but never changes one
// (no Buy, no Upgrade there), so a record whose rounds and levels are as they were on its side (the grid's or the storage's,
// each its own layout of the levels) is that gun; a record that changed side is the one of the other side with its rounds.
// Pure, tested in tests/test_box_guns.cpp.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace rmre5::boxguns {

struct Record {
    bool grid = false;      // a record of the grid (else of the storage)
    int place = -1;         // its index there: the grid's record (the cell it had when the screen opened), the storage's
    std::uint32_t item = 0; // the record's item (RecordItemId)
    int count = 0;          // its rounds
    std::array<std::uint32_t, 2> levels{};  // as its side keeps them (the grid's words, the storage's bytes 4..11)
    std::string gun;        // the run's gun it was (the records the screen opened with; "" none known)
    bool partner = false;   // given to the partner in the screen (a storage record of `after` with no levels): it moved,
                            // from the grid or the storage, so it is never taken for a record that stayed where it was
};

namespace detail {

inline bool SameSideSame(const Record& a, const Record& b) {
    return !a.partner && !b.partner && a.grid == b.grid && a.item == b.item && a.count == b.count && a.levels == b.levels;
}
inline bool OtherSide(const Record& a, const Record& b) { return a.partner || b.partner || a.grid != b.grid; }

}  // namespace detail

// The gun each record of `after` is (in its order; "" none known): the record of `before` it was. In order, each `before`
// record once: the same record where it was (side, place, item, rounds and levels); the same record moved on its side; one
// of the other side of the item and its rounds (a gun moved between the grid and the storage keeps its rounds, not its
// levels' layout); one of the other side of the item; last, one of its side of the item (a record whose levels a
// screen changed after all). A record changed on its own side is never matched to what it was while another fits: a
// gun swapped in from the storage takes the grid record of the one it replaced.
inline std::vector<std::string> Match(const std::vector<Record>& before, const std::vector<Record>& after) {
    std::vector<std::string> out(after.size());
    std::vector<bool> used(before.size(), false), done(after.size(), false);
    const auto pass = [&](auto fits) {
        for (std::size_t a = 0; a < after.size(); ++a) {
            if (done[a]) continue;
            for (std::size_t b = 0; b < before.size(); ++b) {
                if (used[b] || !fits(before[b], after[a])) continue;
                used[b] = true;
                done[a] = true;
                out[a] = before[b].gun;
                break;
            }
        }
    };
    pass([](const Record& b, const Record& a) { return detail::SameSideSame(b, a) && b.place == a.place; });
    pass([](const Record& b, const Record& a) { return detail::SameSideSame(b, a); });
    pass([](const Record& b, const Record& a) { return detail::OtherSide(b, a) && b.item == a.item && b.count == a.count; });
    pass([](const Record& b, const Record& a) { return detail::OtherSide(b, a) && b.item == a.item; });
    pass([](const Record& b, const Record& a) { return b.item == a.item; });
    return out;
}

// A storage record's levels (its bytes 4..11) as two words, the way Record keeps them.
inline std::array<std::uint32_t, 2> StorageLevels(const std::array<std::uint8_t, 12>& r) {
    const auto word = [&r](std::size_t at) {
        return static_cast<std::uint32_t>(r[at]) | static_cast<std::uint32_t>(r[at + 1]) << 8 | static_cast<std::uint32_t>(r[at + 2]) << 16 |
               static_cast<std::uint32_t>(r[at + 3]) << 24;
    };
    return {word(4), word(8)};
}

// A gun's levels back from the storage: each level byte the higher of the record's and the run's (`known`). The storage
// keeps fewer of them (their Striker's 01010100 came back 00010100 there: its fire speed level gone), and nothing in the
// screen can raise or lower one (no Upgrade there), so the run's never go down by a trip through it.
inline std::array<std::uint32_t, 2> HigherLevels(const std::array<std::uint32_t, 2>& record, const std::array<std::uint32_t, 2>& known) {
    std::array<std::uint32_t, 2> out{};
    for (std::size_t w = 0; w < out.size(); ++w) {
        for (int shift = 0; shift < 32; shift += 8) {
            const std::uint32_t a = (record[w] >> shift) & 0xFFu, b = (known[w] >> shift) & 0xFFu;
            out[w] |= (a > b ? a : b) << shift;
        }
    }
    return out;
}

}  // namespace rmre5::boxguns
