#pragma once

// A magazine filled from the rounds in the inventory, as the game's own reload does (Twin Fury's end: the user, 2026-12-14,
// "reloading when you use abilities is fine, but it should take from the ammo of the inventory, right now its infinite ammo
// cheat"). The smallest stacks give first, so a nearly spent one frees its cell; nothing in the inventory, nothing loaded.
#include <algorithm>
#include <cstddef>
#include <numeric>
#include <vector>

namespace rmre5::bagreload {

struct Plan {
    std::vector<int> take;  // rounds taken from each stack, in the order given
    int loaded = 0;         // their sum: the magazine goes from `count` to count + loaded
};

// `count` of `max` in the magazine; `stacks`: the rounds of each of the inventory's stacks of the gun's ammo.
inline Plan FromStacks(int count, int max, const std::vector<int>& stacks) {
    Plan p;
    p.take.assign(stacks.size(), 0);
    int need = std::max(0, max - std::max(0, count));
    std::vector<std::size_t> order(stacks.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return stacks[a] < stacks[b]; });
    for (const std::size_t i : order) {
        if (need <= 0) break;
        const int t = std::min(need, std::max(0, stacks[i]));
        p.take[i] = t;
        need -= t;
        p.loaded += t;
    }
    return p;
}

}  // namespace rmre5::bagreload
