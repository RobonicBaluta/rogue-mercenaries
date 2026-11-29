#pragma once

#include "native_menu.h"
#include "online_inventory_codec.h"
#include "rm/economy.h"
#include <optional>

namespace rmre5::online_stage_ui {

// UI-thread selections carry the exact owner grid the player saw. The game
// thread verifies it again and moves only native cell indices.
struct GridMove {
    int from, to;
    online_inventory::Inventory before;
};

// What the organizer shows of each cell beside its item (the game thread works them out): the rounds its gun takes, what it
// sells for (0: it does not; `atLeast`: a gun, worth more at a higher rarity, the host pays its own price), and which
// other cells it combines with (a bit per cell: a mix, a stack put together, rounds loaded).
struct OrganizerCellInfo {
    std::array<std::uint16_t, online_inventory::kCells> ammo{};
    std::array<std::int64_t, online_inventory::kCells> prices{};
    std::array<bool, online_inventory::kCells> atLeast{};
    std::array<std::uint16_t, online_inventory::kCells> combos{};
};

struct ShopOrganizer {
    bool open = false;
    bool loaded = false;
    bool gridDisplayed = false;
    int pick = -1;
    online_inventory::Inventory grid{};
    std::array<std::string, online_inventory::kCells> names{};
    std::array<std::string, online_inventory::kCells> icons{};
    OrganizerCellInfo info{};
    std::optional<GridMove> move;
    // A sale (M11b B5, 2026-11-29): the cell asked to be sold (the model turns it into an action), then waiting for the host.
    std::optional<int> sellRequest;
    bool selling = false;
    std::string notice;

    bool Update(const online_inventory::Inventory& current, decltype(names) labels, bool resolved,
                bool changed, decltype(icons) art, OrganizerCellInfo cells = {}) {
        if (!open || (move && !resolved)) return false;
        if (loaded && current == grid && !resolved && cells.prices == info.prices && cells.combos == info.combos) return false;
        if (!resolved && pick >= 0 && current[pick] != grid[pick]) { pick = -1; changed = true; }
        if (resolved) { move.reset(); pick = -1; }
        loaded = true;
        gridDisplayed = false;
        grid = current;
        names = std::move(labels);
        icons = std::move(art);
        info = cells;
        notice = changed ? "Your inventory changed. Select the item again." : "";
        return true;
    }

    // The SELL row's index (after the grid) while a sellable item is picked and no sale waits; -1 otherwise.
    int SellIndex() const {
        return loaded && pick >= 0 && !selling && !move && info.prices[static_cast<std::size_t>(pick)] > 0
                   ? static_cast<int>(grid.size()) : -1;
    }
    int BackIndex() const { return loaded ? static_cast<int>(grid.size()) + (SellIndex() >= 0 ? 1 : 0) : 1; }

    nativemenu::Decision Decide(int index) {
        using nativemenu::Outcome;
        if (move || selling) return {Outcome::Denied};
        if (index < 0 || index == BackIndex()) {
            if (index < 0 && pick >= 0) pick = -1;
            else *this = {};
            return {Outcome::Refresh};
        }
        if (index == SellIndex()) {
            sellRequest = pick;
            selling = true;
            notice.clear();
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

    // The host answered the sale: it is over either way (an accepted one has taken the item out; a refused one says why).
    void SaleSettled(bool accepted, const std::string& why) {
        selling = false;
        sellRequest.reset();
        pick = -1;
        notice = accepted ? "" : (why.empty() ? std::string("The sale was refused.") : why);
    }

    nativemenu::Screen Build(const std::string& owner) {
        using nativemenu::Item;
        nativemenu::Screen screen;
        screen.panel = nativemenu::Panel::Inventory;
        screen.owner = owner;
        screen.header = selling ? "SELLING ITEM" : move ? "MOVING ITEM" : pick < 0 ? "ORGANIZE INVENTORY" : "CHOOSE A DESTINATION";
        screen.motion = "organize";  // one screen whatever the header says: a pick does not replay the entrance
        if (!loaded) {
            screen.items.push_back(Item{"READING INVENTORY", "", true});
        } else {
            gridDisplayed = true;
            screen.grid = static_cast<int>(grid.size());
            for (std::size_t i = 0; i < grid.size(); ++i) {
                const auto& cell = grid[i];
                const bool picked = static_cast<int>(i) == pick;
                // Rounds on the gun that takes them (or the gun on its rounds) load it, as RE5's organize does; herbs mix and
                // stacks go together the same way.
                const bool loads = pick >= 0 && !picked && cell.item && grid[pick].item &&
                    ((info.ammo[i] && info.ammo[i] == grid[pick].item) || (info.ammo[pick] && info.ammo[pick] == cell.item));
                const bool combines = pick >= 0 && !picked && cell.item && ((info.combos[pick] >> i) & 1u) != 0;
                const std::string help = selling ? "Waiting for the host to confirm the sale." :
                    move ? "Confirming your inventory move." :
                    !notice.empty() ? notice : pick < 0 ? "Select an item to move, combine or sell." :
                    picked ? "Select again to put it back." :
                    loads ? "Load the gun with the rounds." :
                    combines ? "Combine the two." :
                    cell.item ? "Swap the two items." : "Move the item here.";
                Item item{cell.item ? names[i] : "EMPTY", help, selling || move.has_value() || (pick < 0 && !cell.item)};
                item.icon = icons[i];
                item.gameItem = cell.item;
                item.key = "cell:" + std::to_string(i);
                if (cell.item) {
                    if (picked) item.detail = "SELECTED  ";
                    if (cell.equipped) item.detail += "EQUIPPED  ";
                    item.detail += "x" + std::to_string(cell.count);
                }
                screen.items.push_back(std::move(item));
            }
            if (const int sell = SellIndex(); sell >= 0) {
                const auto i = static_cast<std::size_t>(pick);
                const std::string price = rm::NairaText(info.prices[i]) + (info.atLeast[i] ? "+" : "");
                Item row{"SELL   " + names[i], "Sell it for " + price + " to the shared Naira." +
                                                  (info.atLeast[i] ? "\nA rarer gun sells for more." : ""), false};
                row.icon = "supplies";
                row.key = "inventory:sell";
                row.detail = price;
                screen.items.push_back(std::move(row));
            }
        }
        Item back{"BACK TO SHOP", "Return to your purchases.", move.has_value() || selling};
        back.key = "inventory:back";
        screen.items.push_back(std::move(back));
        return screen;
    }
};
} // namespace rmre5::online_stage_ui
