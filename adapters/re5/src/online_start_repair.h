#pragma once

// The online start's repair (the Online: The Next Level workshop, N4 "repair", 2026-12-10: "The host's copy of each bag
// wins: a difference sets the guest's bag to the agreed one (or the agreed copy to what's really there), arena 1 starts, and
// a small line says what changed ... Both logs keep the difference, so I still fix its cause."). Here without the game: what
// differs between the agreed copy of a bag and the bag, the log's line and the player's line for it, the notes a guest's
// readback carries for what it set back, and the closest bag a game can take when the agreed copy is refused.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "online_inventory_codec.h"
#include "online_inventory_plan.h"

namespace rmre5::online_start_repair {

using online_inventory::Cell;
using online_inventory::Inventory;
using online_inventory::kCells;

struct Change {
    std::uint8_t cell = 0;
    Cell agreed{};           // the agreed copy's cell: the host's
    Cell found{};            // the bag's cell
    bool foundCount = true;  // false: the partner's note named the item it found there, not how many
};
enum class Kind {
    SetBack,         // this machine's bag differed from the agreed copy and was set back to it
    Kept,            // this machine's game did not take the agreed copy: the agreed copy is now what the bag holds
    PartnerSetBack,  // the host: the guest's bag differed and the guest set it back (its readback's notes)
    PartnerKept,     // the host: the guest's bag stays as its game took it (its readback), and the host's copy follows it
};
struct Repair {
    Kind kind = Kind::SetBack;
    std::vector<Change> changes;
};
inline bool Partner(Kind kind) { return kind == Kind::PartnerSetBack || kind == Kind::PartnerKept; }

inline std::vector<Change> Differences(const Inventory& agreed, const Inventory& found) {
    std::vector<Change> changes;
    for (std::size_t i = 0; i < kCells; ++i)
        if (agreed[i] != found[i]) changes.push_back({static_cast<std::uint8_t>(i), agreed[i], found[i], true});
    return changes;
}

// A guest's readback (snapshot revision 2) names what it set back, so the host's log keeps the difference too: for each
// cell, the count found of the agreed item there, or the item found instead (0: nothing). The first difference stays.
inline online_inventory::CellNotes NotesFor(const std::vector<Change>& changes, online_inventory::CellNotes notes = {}) {
    for (const auto& change : changes) {
        auto& note = notes[change.cell];
        if (note.kind != online_inventory::CellNote::kNone) continue;
        if (change.agreed.item && change.found.item == change.agreed.item) note = {online_inventory::CellNote::kCount, change.found.count};
        else note = {online_inventory::CellNote::kItem, change.found.item};
    }
    return notes;
}
inline std::vector<Change> FromNotes(const Inventory& agreed, const online_inventory::CellNotes& notes) {
    std::vector<Change> changes;
    for (std::size_t i = 0; i < kCells; ++i) {
        const auto& note = notes[i];
        if (note.kind == online_inventory::CellNote::kNone) continue;
        Change change{static_cast<std::uint8_t>(i), agreed[i], {}, true};
        if (note.kind == online_inventory::CellNote::kCount) {
            change.found = agreed[i];
            change.found.count = note.value;
        } else {
            change.found.item = note.value;
            change.foundCount = note.value == 0;
        }
        changes.push_back(change);
    }
    return changes;
}

// The log's line: which bag, what happened, and each cell (counted from 1, as the plan's log lines count them) with its
// item and both counts.
inline std::string LogText(const Repair& repair) {
    std::string text;
    switch (repair.kind) {
        case Kind::SetBack: text = "this machine's bag differed from the agreed copy and was set back to it:"; break;
        case Kind::Kept: text = "this machine's game did not keep the agreed copy; the agreed copy is now the bag:"; break;
        case Kind::PartnerSetBack: text = "the guest's bag differed from the host's copy and the guest set it back:"; break;
        case Kind::PartnerKept: text = "the guest's bag stays as its game took it; the host's copy follows it:"; break;
    }
    for (std::size_t n = 0; n < repair.changes.size(); ++n) {
        const auto& c = repair.changes[n];
        char one[96];
        if (c.agreed.item == c.found.item && c.foundCount)
            std::snprintf(one, sizeof(one), "%s cell %d %04X: agreed x%u, bag x%u%s", n ? ";" : "", c.cell + 1,
                          static_cast<unsigned>(c.agreed.item), static_cast<unsigned>(c.agreed.count),
                          static_cast<unsigned>(c.found.count), c.agreed.equipped != c.found.equipped ? " (in hand differs)" : "");
        else if (c.foundCount)
            std::snprintf(one, sizeof(one), "%s cell %d: agreed %04X x%u, bag %04X x%u", n ? ";" : "", c.cell + 1,
                          static_cast<unsigned>(c.agreed.item), static_cast<unsigned>(c.agreed.count),
                          static_cast<unsigned>(c.found.item), static_cast<unsigned>(c.found.count));
        else
            std::snprintf(one, sizeof(one), "%s cell %d: agreed %04X x%u, bag %04X (its count not sent)", n ? ";" : "", c.cell + 1,
                          static_cast<unsigned>(c.agreed.item), static_cast<unsigned>(c.agreed.count), static_cast<unsigned>(c.found.item));
        text += one;
    }
    return text;
}

// The player's line for a repair of their own bag ("your arrows: 35 → 30, as the host has them"), each item by its name and
// its whole count before and after; empty for the partner's. The game's font has no arrow sign: "->".
inline std::string PlayerLine(const Repair& repair, bool host, const std::function<std::string(std::uint16_t)>& name) {
    if (Partner(repair.kind) || repair.changes.empty()) return {};
    struct Total { std::uint16_t item; long found; long agreed; };
    std::vector<Total> totals;
    const auto add = [&](std::uint16_t item, long found, long agreed) {
        if (!item) return;
        auto it = std::find_if(totals.begin(), totals.end(), [item](const Total& t) { return t.item == item; });
        if (it == totals.end()) totals.push_back({item, found, agreed});
        else { it->found += found; it->agreed += agreed; }
    };
    for (const auto& c : repair.changes) {
        add(c.found.item, c.found.count, 0);
        add(c.agreed.item, 0, c.agreed.count);
    }
    // SetBack: the bag went from what was found to the agreed copy. Kept: the agreed copy gave way to what the bag holds.
    const bool setBack = repair.kind == Kind::SetBack;
    std::vector<std::pair<std::string, std::string>> parts;  // the item's name, "before -> after"
    for (const auto& t : totals) {
        const long from = setBack ? t.found : t.agreed, to = setBack ? t.agreed : t.found;
        if (from == to) continue;
        const std::string label = name ? name(t.item) : std::string();
        char counts[40];
        std::snprintf(counts, sizeof(counts), "%ld -> %ld", from, to);
        parts.push_back({label.empty() ? "an item" : label, counts});
    }
    const bool one = parts.size() == 1;
    const std::string suffix = setBack ? (host ? ", as the start agreed." : one ? ", as the host has it." : ", as the host has them.")
                                       : (one ? ", as your game took it." : ", as your game took them.");
    if (parts.empty()) return std::string("Your bag's cells were laid out again") + (setBack ? (host ? ", as the start agreed." : ", as the host has them.") : ", as your game took them.");
    if (one) return "Your " + parts[0].first + ": " + parts[0].second + suffix;
    std::string line = "Your bag:";
    for (std::size_t i = 0; i < parts.size(); ++i) line += (i ? ", " : " ") + parts[i].first + " " + parts[i].second;
    return line + suffix;
}

namespace detail {
inline std::optional<online_inventory::ItemRule> RuleOf(online_inventory::FindItemRule lookup, void* context, std::uint16_t item) {
    return lookup && item ? lookup(context, item) : std::nullopt;
}
// PlanInventory's AmbiguousStack: a create of an item beside a stack of it below its rule's size. The create's count goes
// onto that stack (as far as its record takes it), and the create goes unless the stack is then full.
inline bool FoldAmbiguous(const Inventory& current, Inventory& s, online_inventory::FindItemRule lookup, void* context,
                          const std::array<int, kCells>& sizes) {
    Inventory state = current;
    for (std::size_t i = 0; i < kCells; ++i) {
        if (current[i].item && current[i].item != s[i].item) state[i] = {};
        else if (s[i].item && s[i].item == current[i].item) state[i] = s[i];
    }
    for (std::size_t i = 0; i < kCells; ++i) {
        if (!s[i].item || s[i].item == current[i].item) continue;
        const auto rule = RuleOf(lookup, context, s[i].item);
        const int full = rule ? rule->maxCount : 0;
        for (std::size_t j = 0; j < kCells; ++j) {
            if (j == i || state[j].item != s[i].item || state[j].count >= full) continue;
            if (!current[j].equipped) {
                int limit = full;
                if (current[j].item == s[j].item) limit = std::min(limit, std::max<int>(sizes[j], s[j].count));
                const int moved = std::max(0, std::min<int>(limit - s[j].count, s[i].count));
                s[j].count = static_cast<std::uint16_t>(s[j].count + moved);
                s[i].count = static_cast<std::uint16_t>(s[i].count - moved);
            }
            if (!s[i].count || s[j].count < full) s[i] = {};
            return true;
        }
        state[i] = s[i];
    }
    return false;
}
}  // namespace detail

// The bag closest to `wanted` that this machine's game can take from `current`, for the repair's second write after the
// agreed copy was refused (`sizes`: each cell's record maximum; `hidden`: the items of its records outside the nine cells;
// `clear`: the native clear is there): the gun in hand as it is, kept records' levels as they are, no item the game has no
// rule for, each count within its slot (the rest in a free cell), a stack that would split topped up first, and no create a
// record held already would take. `current` itself when nothing closer plans.
inline Inventory SettleBag(const Inventory& current, const Inventory& wanted, online_inventory::FindItemRule lookup, void* context,
                           const std::array<int, kCells>& sizes, const std::vector<std::uint16_t>& hidden, bool clear) {
    using namespace online_inventory;
    Inventory s = wanted;
    for (std::size_t i = 0; i < kCells; ++i) {
        if (current[i].equipped || (!clear && current[i].item && s[i].item != current[i].item)) { s[i] = current[i]; continue; }
        s[i].equipped = false;
        if (!s[i].item) s[i] = {};
    }
    std::vector<std::pair<std::uint16_t, int>> overflow;
    for (std::size_t i = 0; i < kCells; ++i) {
        if (current[i].equipped || !s[i].item || (s[i] == current[i])) continue;
        const bool kept = current[i].item == s[i].item;
        const Cell gone = clear || !current[i].item ? Cell{} : current[i];
        const auto rule = detail::RuleOf(lookup, context, s[i].item);
        if (!rule || !rule->allowed || rule->id != s[i].item || ((s[i].item >> 8) == 1 && !rule->modelAvailable)) {
            s[i] = kept ? current[i] : gone;
            continue;
        }
        if (kept) { s[i].levels0 = current[i].levels0; s[i].levels1 = current[i].levels1; }
        else s[i].levels0 = s[i].levels1 = 0;
        int limit = rule->maxCount;
        if (kept) {
            if (sizes[i] < 0) { s[i] = current[i]; continue; }
            limit = std::min(limit, sizes[i]);
        }
        if (s[i].count > limit) {
            if ((s[i].item >> 8) != 1) overflow.push_back({s[i].item, s[i].count - limit});
            s[i].count = static_cast<std::uint16_t>(limit);
        }
        if (!s[i].count && !rule->allowEmptyCount) s[i] = kept && !clear ? current[i] : Cell{};
    }
    for (auto [item, left] : overflow) {
        const auto rule = detail::RuleOf(lookup, context, item);
        for (std::size_t j = 0; j < kCells && left > 0 && rule && rule->maxCount; ++j) {
            if (s[j].item || current[j].equipped || (current[j].item && !clear)) continue;
            const int put = std::min<int>(left, rule->maxCount);
            s[j] = {item, static_cast<std::uint16_t>(put)};
            left -= put;
        }
    }
    for (int round = 0; round < static_cast<int>(kCells) * 3; ++round) {
        const auto plan = PlanInventory(current, s, true, true, lookup, context);
        if (plan.error == PlanError::AmbiguousStack) {
            if (!detail::FoldAmbiguous(current, s, lookup, context, sizes)) return current;
            continue;
        }
        if (!plan.ok()) return current;
        const auto risk = FindCreateMergeRisk(plan, current, sizes, hidden);
        if (!risk) return s;
        auto& create = s[risk->createCell];
        if (risk->otherCell < 0 || sizes[static_cast<std::size_t>(risk->otherCell)] < 1 ||
            current[static_cast<std::size_t>(risk->otherCell)].equipped) {
            create = {};  // a record no plan reaches, or one of unknown size, would take it: no create
            continue;
        }
        auto& other = s[static_cast<std::size_t>(risk->otherCell)];
        const int room = std::max(0, sizes[static_cast<std::size_t>(risk->otherCell)] - other.count);
        const int moved = std::min<int>(room, create.count);
        other.count = static_cast<std::uint16_t>(other.count + moved);
        create.count = static_cast<std::uint16_t>(create.count - moved);
        if (!create.count || other.count < sizes[static_cast<std::size_t>(risk->otherCell)]) create = {};
    }
    return current;
}

}  // namespace rmre5::online_start_repair
