#pragma once

// A one-use gun of the run (the rocket launcher: weapons.json "restocks") is back at the start of every arena, online too
// (2026-12-21, the user: "HUNK lost the rocker launcher after using it once on first stage"; their log: fired at 15:12:34 in
// arena 1, in no arena after it, its SHOP upgrades bought all the same). Solo gives it back at each arena's start (mod.cpp
// RestockWeapons), which online never ran: each PC carries its own player's bag to the next arena as it was.
//
// Now each PC puts it into the bag it carries, before the travel: the host asks its session which guns of its seat come
// back; the guest reads its seat's guns off the intermission's last view, which names them all with their tiers. Nothing new
// on the wire, and the host takes the guest's bag as it arrives, as for any carried gun. A gun that was sold has left the
// run, so it stays gone. Pure, tested in tests/test_online_restock.cpp.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include "online_intermission_messages.h"
#include "online_inventory_codec.h"
#include "online_start_items.h"
#include "restock_reload.h"
#include "rm/content.h"

namespace rmre5::online_restock {

// The record ids of the seat's guns that come back at every arena, from its view (the guest's PC). One in the player's own
// storage stays there.
inline std::vector<std::uint16_t> Guns(const rm::Content& content, const online_intermission::View& view) {
    std::vector<std::uint16_t> out;
    for (std::size_t i = 0; i < view.gunTierCount && i < view.gunTiers.size(); ++i) {
        const auto* base = start_items::WeaponFor(content, 0x0100u | view.gunTiers[i].gun);
        if (base != nullptr && base->restocks && !view.gunTiers[i].kept)
            out.push_back(static_cast<std::uint16_t>(start_items::RecordItemId(static_cast<std::uint32_t>(base->game_item))));
    }
    return out;
}

// The SHOP steps of every gun of a START AT run's first arena, as its first view will name them (each PC for its own player's
// bag): the run opens with its guns fully upgraded (rm::StartAtGunLevel, `level`), and the game's own levels (magazine, reload,
// fire speed) follow the steps, which the first view brings only after the fight. `ids`: the record ids the bag has held.
inline online_intermission::View StartAtSteps(const rm::Content& content, const std::vector<std::uint32_t>& ids, int level) {
    online_intermission::View view;
    for (const std::uint32_t id : ids) {
        const auto* base = start_items::WeaponFor(content, id);
        if (base == nullptr || base->game_item < 0x0100 || base->game_item > 0x01FF || level < 2 || view.gunStepCount >= view.gunSteps.size()) continue;
        const auto gun = static_cast<std::uint8_t>(base->game_item & 0xFF);
        const auto end = view.gunSteps.begin() + view.gunStepCount;
        if (!gun || std::any_of(view.gunSteps.begin(), end, [gun](const auto& s) { return s.gun == gun; })) continue;
        view.gunSteps[view.gunStepCount++] = {gun, static_cast<std::uint8_t>(std::min(level - 1, 60))};
    }
    return view;
}

// The launcher's further rockets of an arena (its SHOP levels' extra_every_levels), as solo gives them: one more each time the
// last has been out of the bag for a moment, until the arena's number is out.
struct ExtraUses {
    static constexpr double kAfter = 2.0;
    int given = 1;  // the arena's own (Restock)
    bool seen = false;
    double goneSince = -1.0;
    // Asked twice a second in the fight; true once for each one due (given or not: no second try).
    bool Due(bool held, int perArena, double now) {
        if (held) {
            seen = true;
            goneSince = -1.0;
            return false;
        }
        if (!seen || given >= perArena) return false;
        if (goneSince < 0.0) goneSince = now;
        if (now - goneSince < kAfter) return false;
        ++given;
        seen = false;
        goneSince = -1.0;
        return true;
    }
};

struct Put {
    std::uint16_t item = 0;
    int cell = -1;          // -1: no free cell in the bag
    bool reloaded = false;  // carried over empty (fired as the arena ended): loaded where it is
};

// Puts each of `guns` missing from the carried bag into its first free cell, a fresh one with its full magazine; one carried
// over empty is loaded where it is. `magazine` takes a record id (the game's item table). A gun the bag holds loaded is left
// alone and not in the answer.
inline std::vector<Put> Restock(online_inventory::Inventory& cells, std::array<int, online_inventory::kCells>& maxima,
                                const std::vector<std::uint16_t>& guns, const std::function<int(std::uint16_t)>& magazine) {
    std::vector<Put> out;
    for (const std::uint16_t item : guns) {
        const int full = item && magazine ? magazine(item) : 0;
        if (full < 1 || full > online_inventory::kMaxCount) continue;
        std::vector<int> counts;
        std::vector<int> at;
        for (std::size_t i = 0; i < cells.size(); ++i) {
            if (cells[i].item != item) continue;
            counts.push_back(cells[i].count);
            at.push_back(static_cast<int>(i));
        }
        if (!counts.empty()) {
            const int empty = RestockEmptyRecord(counts);
            if (empty < 0) continue;
            const auto cell = static_cast<std::size_t>(at[static_cast<std::size_t>(empty)]);
            cells[cell].count = static_cast<std::uint16_t>(maxima[cell] > 0 ? std::min(full, maxima[cell]) : full);
            out.push_back({item, static_cast<int>(cell), true});
            continue;
        }
        const auto free = std::find_if(cells.begin(), cells.end(), [](const online_inventory::Cell& c) { return c.item == 0; });
        if (free == cells.end()) {
            out.push_back({item, -1, false});
            continue;
        }
        const auto cell = static_cast<std::size_t>(free - cells.begin());
        cells[cell] = {item, static_cast<std::uint16_t>(full), 0, 0, false};
        maxima[cell] = full;
        out.push_back({item, static_cast<int>(cell), false});
    }
    return out;
}

}  // namespace rmre5::online_restock
