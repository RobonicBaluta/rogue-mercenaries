#pragma once

#include "native_menu.h"
#include "online_inventory_codec.h"
#include <optional>

namespace rmre5::online_stage_ui {

// UI-thread selections carry the exact owner grid the player saw. The game
// thread verifies it again and moves only native cell indices.
struct GridMove {
    int from, to;
    online_inventory::Inventory before;
};

struct ShopOrganizer {
    bool open = false;
    bool loaded = false;
    bool gridDisplayed = false;
    int pick = -1;
    online_inventory::Inventory grid{};
    std::array<std::string, online_inventory::kCells> names{};
    std::array<std::string, online_inventory::kCells> icons{};
    std::array<std::uint16_t, online_inventory::kCells> ammo{};  // each cell's gun's rounds (0: none)
    std::optional<GridMove> move;
    std::string notice;

    bool Update(const online_inventory::Inventory& current, decltype(names) labels, bool resolved,
                bool changed, decltype(icons) art, decltype(ammo) rounds = {}) {
        if (!open || (move && !resolved)) return false;
        if (loaded && current == grid && !resolved) return false;
        if (!resolved && pick >= 0 && current[pick] != grid[pick]) { pick = -1; changed = true; }
        if (resolved) { move.reset(); pick = -1; }
        loaded = true;
        gridDisplayed = false;
        grid = current;
        names = std::move(labels);
        icons = std::move(art);
        ammo = rounds;
        notice = changed ? "Your inventory changed. Select the item again." : "";
        return true;
    }

    nativemenu::Decision Decide(int index) {
        using nativemenu::Outcome;
        if (move) return {Outcome::Denied};
        if (index < 0 || index == (loaded ? static_cast<int>(grid.size()) : 1)) {
            if (index < 0 && pick >= 0) pick = -1;
            else *this = {};
            return {Outcome::Refresh};
        }
        if (!loaded || index >= static_cast<int>(grid.size())) return {Outcome::Denied};
        if (!gridDisplayed) return {Outcome::Refresh};
        notice.clear();
        if (pick < 0) {
            if (!grid[index].item) return {Outcome::Denied};
            pick = index;
        } else if (index == pick) pick = -1;
        else move = GridMove{pick, index, grid};
        return {Outcome::Refresh};
    }

    nativemenu::Screen Build(const std::string& owner) {
        using nativemenu::Item;
        nativemenu::Screen screen;
        screen.panel = nativemenu::Panel::Inventory;
        screen.owner = owner;
        screen.header = move ? "MOVING ITEM" : pick < 0 ? "ORGANIZE INVENTORY" : "CHOOSE A DESTINATION";
        if (!loaded) {
            screen.items.push_back(Item{"READING INVENTORY", "", true});
        } else {
            gridDisplayed = true;
            screen.grid = static_cast<int>(grid.size());
            for (std::size_t i = 0; i < grid.size(); ++i) {
                const auto& cell = grid[i];
                const bool picked = static_cast<int>(i) == pick;
                // Rounds on the gun that takes them (or the gun on its rounds) load it, as RE5's organize does.
                const bool loads = pick >= 0 && !picked && cell.item && grid[pick].item &&
                    ((ammo[i] && ammo[i] == grid[pick].item) || (ammo[pick] && ammo[pick] == cell.item));
                const std::string help = move ? "Confirming your inventory move." :
                    !notice.empty() ? notice : pick < 0 ? "Select an item to move." :
                    picked ? "Select again to put it back." :
                    loads ? "Load the gun with the rounds." :
                    cell.item ? "Swap the two items." : "Move the item here.";
                Item item{cell.item ? names[i] : "EMPTY", help, move.has_value() || (pick < 0 && !cell.item)};
                item.icon = icons[i];
                item.key = "cell:" + std::to_string(i);
                if (cell.item) {
                    if (picked) item.detail = "SELECTED  ";
                    if (cell.equipped) item.detail += "EQUIPPED  ";
                    item.detail += "x" + std::to_string(cell.count);
                }
                screen.items.push_back(std::move(item));
            }
        }
        Item back{"BACK TO SHOP", "Return to your purchases.", move.has_value()};
        back.key = "inventory:back";
        screen.items.push_back(std::move(back));
        return screen;
    }
};
} // namespace rmre5::online_stage_ui
