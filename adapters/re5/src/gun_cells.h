#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Guns on the cells the hand reaches (the user, 2026-12-20: "can you choose where it goes? like if you are on controller
// prioritize weapons on 2 4 6 8 and if you are playing keyboard prioritize 1 2 3 4? not only online, in general"; their
// answers on https://claude.ai/artifact/68Ac1973CsvaxLxQ1p33H5, the same day). The D-pad reaches four of the bag's nine cells
// (up, left, right, down: 2, 4, 6, 8); a keyboard has a key for each, 1 to 4 the closest. The game files a new thing in the
// first empty cell, whatever the player holds.
//   "take into account the guns on spawn, that's the most important": the bag a run starts with is laid out once: guns on the
//   four, the one in the hands first; then what is thrown on those still free; ammo and the rest around them (StartLayout).
//   "only into a free cell": a gun that comes in later takes one of the four only while it is free, in their order; ammo and
//   healing never move for it. What is thrown takes what the guns leave free and steps aside for a gun (PlaceFresh).
//   What the player put somewhere by hand stays there, and a gun keeps its cell until it is sold or moved.
//   "only new guns follow": another pad or the keyboard picked up moves nothing that is there already.
// MOD SETTINGS > GUNS GO TO: AUTO (what the player pressed last), CONTROLLER, KEYBOARD or OFF (as the game files them).
// Pure: the adapter reads the records and the devices and writes the cells (gun_cells_drive.inc).
namespace rmre5::guncells {

inline constexpr int kCells = 9;  // 0..8 are the game's 1 to 9
inline constexpr int kMiddle = 4;

// ---- the setting (<data>\menu_settings.json "guns_go_to") ----
enum Mode : int { kAuto = 0, kController = 1, kKeyboard = 2, kOff = 3 };
inline constexpr int kModes = 4;
inline constexpr int kDefault = kAuto;

/// A mode from anything read from a file: out of range is the default.
inline int Clamp(int mode) { return mode >= kAuto && mode < kModes ? mode : kDefault; }

/// The row's value as MOD SETTINGS shows it.
inline const char* Value(int mode) {
    switch (Clamp(mode)) {
        case kController: return "CONTROLLER";
        case kKeyboard: return "KEYBOARD";
        case kOff: return "OFF";
        default: return "AUTO";
    }
}

/// menu_settings.json's word for it.
inline const char* Key(int mode) {
    switch (Clamp(mode)) {
        case kController: return "controller";
        case kKeyboard: return "keyboard";
        case kOff: return "off";
        default: return "auto";
    }
}

/// menu_settings.json's word back; anything else (none: a file from 0.3.9i or before) is `fallback`.
inline int FromKey(const std::string& key, int fallback) {
    if (key == "auto") return kAuto;
    if (key == "controller") return kController;
    if (key == "keyboard") return kKeyboard;
    if (key == "off") return kOff;
    return Clamp(fallback);
}

/// The row's help (two lines, as MOD SETTINGS' others).
inline const char* Help(int mode) {
    switch (Clamp(mode)) {
        case kController: return "New guns go to the D-pad's cells, 2, 4, 6 and 8,\nwhile they are free.";
        case kKeyboard: return "New guns go to the cells of keys 1 to 4,\nwhile they are free.";
        case kOff: return "New guns go to the first empty cell,\nas the game has it.";
        default: return "New guns go to the D-pad's cells on a controller,\nto keys 1 to 4 on a keyboard: what you pressed last.";
    }
}

// ---- what the player has in their hands ----
enum class Hands { Pad, Keys };

/// What each player pressed last, and when (seconds; below zero: never).
struct Device {
    double padAt = -1.0;
    double keyAt = -1.0;
};
/// Nothing pressed yet: the pad when one is connected, else the keyboard (as the screens' button prompts start).
inline Hands HandsOf(const Device& d, bool padConnected) {
    if (d.padAt < 0.0 && d.keyAt < 0.0) return padConnected ? Hands::Pad : Hands::Keys;
    return d.padAt >= d.keyAt ? Hands::Pad : Hands::Keys;
}
/// The setting over it. OFF places nothing: the caller never asks.
inline Hands HandsFor(int mode, Hands device) {
    return Clamp(mode) == kController ? Hands::Pad : Clamp(mode) == kKeyboard ? Hands::Keys : device;
}
inline const char* HandsName(Hands h) { return h == Hands::Pad ? "controller" : "keyboard"; }

/// The four cells the hand reaches, in the order guns take them: the D-pad's up, left, right, down; keys 1 to 4.
inline constexpr std::array<int, 4> Four(Hands h) {
    return h == Hands::Pad ? std::array<int, 4>{1, 3, 5, 7} : std::array<int, 4>{0, 1, 2, 3};
}
/// The other five, the middle last: RE5 opens the bag on it, and players keep their healing there.
inline constexpr std::array<int, 5> Rest(Hands h) {
    return h == Hands::Pad ? std::array<int, 5>{0, 2, 6, 8, kMiddle} : std::array<int, 5>{5, 6, 7, 8, kMiddle};
}
inline bool OnFour(Hands h, int cell) {
    const auto four = Four(h);
    return std::find(four.begin(), four.end(), cell) != four.end();
}

// ---- the bag ----
enum class Kind { Gun, Throw, Other };

/// A record of the player's grid as it is now.
struct Seen {
    std::uintptr_t record = 0;
    std::uint32_t item = 0;
    Kind kind = Kind::Other;
    int cell = -1;
};

/// A thing of the bag as it was last seen.
struct Known {
    std::uintptr_t record = 0;
    std::uint32_t item = 0;
    Kind kind = Kind::Other;
    int cell = -1;
    bool byHand = false;  // the player put it there: it stays
    bool fresh = false;   // it came in and has no place yet
    bool away = false;    // out of the bag for now (a stop's weapons rule has it), its cell the one it left
    int back = -1;        // a gun that came back to another cell than its own: the one it had
};

/// How the bag is looked at.
struct Look {
    bool rebuilt = false;  // its records were made again (a new match, a layout): known by item and cell, not by record
    bool byHand = false;   // what changed is the player's doing (RE5's own item box)
    bool adopt = false;    // all that is there has its place (a run taken up again, GUNS GO TO on OFF)
    std::array<bool, kCells> hand{};  // the cells the player just put something in (ORGANIZE, out of the storage)
    unsigned kept = 0;     // a run taken up again: the cells whose things the player had put there themselves (OwnCells)
};

/// What a player's bag holds, kept from look to look, over the matches of a run.
struct Book {
    std::vector<Known> things;

    /// The bag as it is now. `heldAway(item)`: whether something gone from it comes back (a stop's weapons rule). True when
    /// the player moved something themselves.
    template <class HeldAway>
    bool Update(const std::vector<Seen>& now, const Look& look, HeldAway&& heldAway) {
        std::vector<Known> next(now.size());
        std::vector<bool> matched(now.size(), false), used(things.size(), false);
        bool moved = false;
        const auto match = [&](auto&& same, auto&& take) {
            for (std::size_t i = 0; i < now.size(); ++i) {
                if (matched[i]) continue;
                for (std::size_t k = 0; k < things.size(); ++k) {
                    if (used[k] || things[k].item != now[i].item || !same(things[k], now[i])) continue;
                    used[k] = matched[i] = true;
                    next[i] = things[k];
                    take(next[i], now[i]);
                    next[i].record = now[i].record;
                    next[i].kind = now[i].kind;
                    next[i].cell = now[i].cell;
                    next[i].away = false;
                    break;
                }
            }
        };
        const auto hand = [&](Known& k) {
            k.byHand = moved = true;
            k.fresh = false;
            k.back = -1;
        };
        if (!look.rebuilt) {
            match([](const Known& k, const Seen& s) { return !k.away && k.record == s.record; },
                  [&](Known& k, const Seen& s) { if (k.cell != s.cell) hand(k); });
        }
        match([](const Known& k, const Seen& s) { return k.cell == s.cell; }, [](Known&, const Seen&) {});
        match([](const Known&, const Seen&) { return true; }, [&](Known& k, const Seen& s) {
            if (look.byHand) hand(k);
            else if (s.kind == Kind::Gun && k.back < 0 && !k.fresh) k.back = k.cell;
        });
        for (std::size_t i = 0; i < now.size(); ++i) {
            if (matched[i]) continue;
            next[i] = Known{now[i].record, now[i].item, now[i].kind, now[i].cell};
            next[i].byHand = look.byHand;
            next[i].fresh = !look.byHand && now[i].kind != Kind::Other;
        }
        for (Known& k : next) {
            if (k.cell >= 0 && k.cell < kCells && look.hand[static_cast<std::size_t>(k.cell)]) hand(k);
        }
        if (look.adopt) {
            for (Known& k : next) {
                k.fresh = false;
                k.back = -1;
            }
        }
        for (Known& k : next) {
            if (k.cell >= 0 && k.cell < kCells && (look.kept >> k.cell & 1u) != 0) k.byHand = true;
        }
        for (std::size_t k = 0; k < things.size(); ++k) {
            if (used[k] || !heldAway(things[k].item)) continue;
            things[k].away = true;
            things[k].record = 0;
            next.push_back(things[k]);
        }
        things = std::move(next);
        return moved;
    }

    /// The cells whose things the player put there themselves, a bit each: what a saved run keeps of the book.
    [[nodiscard]] unsigned OwnCells() const {
        unsigned cells = 0;
        for (const Known& k : things) {
            if (k.byHand && k.cell >= 0 && k.cell < kCells) cells |= 1u << k.cell;
        }
        return cells;
    }

    /// Whether anything waits for a place.
    [[nodiscard]] bool Waiting() const {
        return std::any_of(things.begin(), things.end(), [](const Known& k) { return !k.away && (k.fresh || k.back >= 0); });
    }

    /// The cells as they are now: nothing waits any more.
    void Placed(const std::vector<int>& cells) {
        for (std::size_t i = 0; i < things.size() && i < cells.size(); ++i) {
            if (things[i].away) continue;
            things[i].cell = cells[i];
            things[i].fresh = false;
            things[i].back = -1;
        }
    }
};

/// Where each of the book's things stands (the ones away keep the cell they left and take no room).
inline std::vector<int> CellsOf(const Book& book) {
    std::vector<int> cells;
    cells.reserve(book.things.size());
    for (const Known& k : book.things) cells.push_back(k.cell);
    return cells;
}

/// The thing at `cell` by `cells`, -1 for none.
inline int At(const Book& book, const std::vector<int>& cells, int cell) {
    for (std::size_t i = 0; i < cells.size(); ++i) {
        if (!book.things[i].away && cells[i] == cell) return static_cast<int>(i);
    }
    return -1;
}

/// Each thing in a cell of the grid of its own: a bag that is not (two records in one cell) is left as it is.
inline bool Sound(const Book& book, const std::vector<int>& cells) {
    std::array<bool, kCells> taken{};
    if (cells.size() != book.things.size()) return false;
    for (std::size_t i = 0; i < cells.size(); ++i) {
        if (book.things[i].away) continue;
        const int c = cells[i];
        if (c < 0 || c >= kCells || taken[static_cast<std::size_t>(c)]) return false;
        taken[static_cast<std::size_t>(c)] = true;
    }
    return true;
}

/// The bag a run starts with: the guns on the four, the one in the hands (`held`, its record) first, the others as they
/// came; what is thrown on those of the four still free; the rest around them, where it is when that is not one of the four.
/// Nothing is ever left out. While more still comes in it is laid out again: then those that have their cell keep their order
/// whatever the player changed to meanwhile (FirstInHand). The new cell of each thing.
inline std::vector<int> StartLayout(const Book& book, std::uintptr_t held, Hands hands) {
    const std::vector<int> was = CellsOf(book);
    if (!Sound(book, was)) return was;
    const auto four = Four(hands);
    const auto rest = Rest(hands);
    std::vector<int> cells(was.size(), -1);
    std::array<bool, kCells> taken{};
    const auto put = [&](std::size_t i, int cell) {
        cells[i] = cell;
        taken[static_cast<std::size_t>(cell)] = true;
    };
    // The order they are in: the one in the hands, the four's in their order, then by cell.
    const auto rank = [&](std::size_t i) {
        if (held != 0 && book.things[i].record == held) return -1;
        const auto it = std::find(four.begin(), four.end(), was[i]);
        return it != four.end() ? static_cast<int>(it - four.begin()) : static_cast<int>(four.size()) + was[i];
    };
    std::size_t next = 0;
    for (const Kind kind : {Kind::Gun, Kind::Throw}) {
        std::vector<std::size_t> order;
        for (std::size_t i = 0; i < was.size(); ++i) {
            if (!book.things[i].away && book.things[i].kind == kind) order.push_back(i);
        }
        std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return rank(a) < rank(b); });
        for (const std::size_t i : order) {
            if (next < four.size()) put(i, four[next++]);
        }
    }
    for (std::size_t i = 0; i < was.size(); ++i) {
        if (book.things[i].away) cells[i] = was[i];
        else if (cells[i] < 0 && !OnFour(hands, was[i]) && !(was[i] == kMiddle && book.things[i].kind == Kind::Gun)) put(i, was[i]);
    }
    for (std::size_t i = 0; i < was.size(); ++i) {
        if (cells[i] >= 0) continue;
        for (const int c : rest) {
            if (cells[i] < 0 && !taken[static_cast<std::size_t>(c)]) put(i, c);
        }
        for (const int c : four) {
            if (cells[i] < 0 && !taken[static_cast<std::size_t>(c)]) put(i, c);
        }
    }
    return Sound(book, cells) ? cells : was;
}

/// The record StartLayout puts first: the one in the hands. Laid out before with `first` there (0: not yet), that one stays
/// first while it is in the bag, unless the one in the hands just came in: a supply perk's gun takes the costume's place once
/// the costume's is gone, some ticks after it came.
inline std::uintptr_t FirstInHand(const Book& book, std::uintptr_t held, std::uintptr_t first) {
    const auto known = [&](std::uintptr_t record) {
        return std::find_if(book.things.begin(), book.things.end(), [&](const Known& k) { return !k.away && k.record == record; });
    };
    if (first == 0 || known(first) == book.things.end()) return held;
    const auto in = known(held);
    return in != book.things.end() && in->fresh ? held : first;
}

/// What came in since goes to its place. A gun: back to the cell it had, when it had one; else the first free one of the
/// four; else that of the first thrown thing there that the player did not put there, which takes the cell the gun came in;
/// else it stays where it came, out of the middle when there is another free cell. Then what is thrown: the first free one
/// of the four, else it stays. Nothing else moves. The cell of a gun that is away is no other gun's: it comes back there (what
/// is thrown may have it until then, and steps aside). The new cell of each thing.
inline std::vector<int> PlaceFresh(const Book& book, Hands hands) {
    const std::vector<int> was = CellsOf(book);
    if (!Sound(book, was)) return was;
    std::vector<int> cells = was;
    const auto four = Four(hands);
    const auto mayMove = [&](int i) {
        const Known& k = book.things[static_cast<std::size_t>(i)];
        return k.kind == Kind::Throw && !k.byHand;
    };
    const auto open = [&](int cell, std::size_t self) {
        const int at = At(book, cells, cell);
        return at < 0 || at == static_cast<int>(self);
    };
    const auto waited = [&](int cell) {
        return std::any_of(book.things.begin(), book.things.end(), [&](const Known& k) { return k.away && k.cell == cell; });
    };
    const auto free = [&](int cell, std::size_t self) { return open(cell, self) && !waited(cell); };
    // `cell` for the gun, what is thrown there to the gun's own. False when it is another's.
    const auto take = [&](std::size_t gun, int cell) {
        if (open(cell, gun)) {
            cells[gun] = cell;
            return true;
        }
        const int at = At(book, cells, cell);
        if (!mayMove(at)) return false;
        std::swap(cells[gun], cells[static_cast<std::size_t>(at)]);
        return true;
    };
    const auto inOrder = [&](auto&& wants) {
        std::vector<std::size_t> order;
        for (std::size_t i = 0; i < was.size(); ++i) {
            if (!book.things[i].away && wants(book.things[i])) order.push_back(i);
        }
        std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return was[a] < was[b]; });
        return order;
    };
    std::vector<std::size_t> guns;
    for (const std::size_t i : inOrder([](const Known& k) { return k.kind == Kind::Gun && k.back >= 0; })) {
        if (!take(i, book.things[i].back)) guns.push_back(i);
    }
    for (const std::size_t i : inOrder([](const Known& k) { return k.kind == Kind::Gun && k.back < 0 && k.fresh; })) guns.push_back(i);
    for (const std::size_t gun : guns) {
        if (book.things[gun].byHand) continue;  // its own cell is gone: it stays where it came back
        const auto first = std::find_if(four.begin(), four.end(), [&](int c) { return free(c, gun); });
        if (first != four.end()) {
            cells[gun] = *first;
            continue;
        }
        if (std::any_of(four.begin(), four.end(), [&](int c) { return !waited(c) && take(gun, c); })) continue;
        if (cells[gun] != kMiddle && !waited(cells[gun])) continue;
        for (const int c : Rest(hands)) {
            if (free(c, gun)) {
                cells[gun] = c;
                break;
            }
        }
    }
    for (const std::size_t i : inOrder([](const Known& k) { return k.kind == Kind::Throw && k.fresh; })) {
        // One a gun just put aside has its cell already.
        if (cells[i] != was[i]) continue;
        const auto first = std::find_if(four.begin(), four.end(), [&](int c) { return open(c, i); });
        if (first != four.end()) cells[i] = *first;
    }
    return Sound(book, cells) ? cells : was;
}

/// Where a cell's thing went (the cell the game keeps of what is in the hands), from the cells before and after.
inline int WentTo(const Book& book, const std::vector<int>& before, const std::vector<int>& after, int cell) {
    const int at = At(book, before, cell);
    return at < 0 || static_cast<std::size_t>(at) >= after.size() ? cell : after[static_cast<std::size_t>(at)];
}

/// Whether an action of the player's has its hands on a gun or an item: the game keeps a cell of its own in some of them
/// until their middle (the weapon change, the knife), so the cells wait.
inline bool HandsBusy(const std::string& action) {
    for (const char* word : {"weapon", "knife", "item", "treat", "_t_ready", "_f_ready", "gunemp"}) {
        if (action.find(word) != std::string::npos) return true;
    }
    return false;
}

}  // namespace rmre5::guncells
