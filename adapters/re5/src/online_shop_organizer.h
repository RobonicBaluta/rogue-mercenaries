#pragma once

#include "hold_press.h"
#include "native_menu.h"
#include "online_intermission_messages.h"
#include "online_inventory_codec.h"
#include "rm/economy.h"
#include <map>
#include <optional>
#include <utility>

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
    // The team box (M11b B5, the user's pick "one team storage"): the cell asked to go in (storeRequest) or the entry asked
    // to come out (takeRequest, its id), then waiting for the host. The box as the last view had it; its items' names and
    // icons from the game thread (NameBox).
    std::optional<int> storeRequest;
    std::optional<std::uint8_t> takeRequest;
    bool storing = false, taking = false;
    std::uint8_t boxCount = 0;
    std::array<online_intermission::BoxEntry, online_intermission::kBoxSlots> box{};
    std::map<std::uint16_t, std::pair<std::string, std::string>> boxNames;  // item -> name, icon
    std::string notice;
    bool ownNaira = false;  // a sale pays this player's own Naira (own wallets), else the two players' purse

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
        return loaded && pick >= 0 && !Busy() && info.prices[static_cast<std::size_t>(pick)] > 0
                   ? static_cast<int>(grid.size()) : -1;
    }
    bool Busy() const { return move.has_value() || selling || storing || taking; }
    // PUT IN TEAM BOX's index (after SELL) while a consumable is picked and nothing waits; -1 otherwise.
    int StoreIndex() const {
        return loaded && pick >= 0 && !Busy() && grid[static_cast<std::size_t>(pick)].count &&
               online_inventory::ShopConsumable(grid[static_cast<std::size_t>(pick)].item)
                   ? static_cast<int>(grid.size()) + (SellIndex() >= 0 ? 1 : 0) : -1;
    }
    // The box's rows: its entries, or one EMPTY row; after SELL and PUT IN TEAM BOX.
    int BoxIndex() const { return static_cast<int>(grid.size()) + (SellIndex() >= 0 ? 1 : 0) + (StoreIndex() >= 0 ? 1 : 0); }
    int BoxRows() const { return std::max<int>(1, boxCount); }
    int BackIndex() const { return loaded ? BoxIndex() + BoxRows() : 1; }

    // The box as the host's last view had it: an entry on its way out (taken) or a pick that is gone is no longer offered.
    void SetBox(const online_intermission::View& view) {
        boxCount = std::min<std::uint8_t>(view.boxCount, static_cast<std::uint8_t>(online_intermission::kBoxSlots));
        box = view.box;
        ownNaira = view.ownWallets;
    }
    // The items the box holds now, to be named on the game thread.
    std::vector<std::uint16_t> BoxItems() const {
        std::vector<std::uint16_t> items;
        for (std::size_t i = 0; i < boxCount; ++i) items.push_back(box[i].item);
        return items;
    }
    bool NameBox(const std::map<std::uint16_t, std::pair<std::string, std::string>>& named) {
        bool added = false;
        for (const auto& [item, name] : named) added |= boxNames.insert_or_assign(item, name).second;
        return added;
    }

    nativemenu::Decision Decide(int index) {
        using nativemenu::Outcome;
        if (Busy()) return {Outcome::Denied};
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
        if (index == StoreIndex()) {
            storeRequest = pick;
            storing = true;
            notice.clear();
            return {Outcome::Refresh};
        }
        if (loaded && index >= BoxIndex() && index < BoxIndex() + BoxRows()) {
            // An entry comes out with nothing picked (the EMPTY row is only a sign).
            const int entry = index - BoxIndex();
            if (pick >= 0 || entry >= boxCount) return {Outcome::Denied};
            takeRequest = box[static_cast<std::size_t>(entry)].id;
            taking = true;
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
    // The host answered a Store or a Take (or the game thread withdrew it before it was sent).
    void BoxSettled(bool take, bool accepted, const std::string& why) {
        storing = taking = false;
        storeRequest.reset();
        takeRequest.reset();
        pick = -1;
        notice = accepted ? (take ? "Taken from the team box." : "Put in the team box.")
                          : (why.empty() ? std::string("The team box could not do that.") : why);
    }

    nativemenu::Screen Build(const std::string& owner) {
        using nativemenu::Item;
        nativemenu::Screen screen;
        screen.panel = nativemenu::Panel::Inventory;
        screen.owner = owner;
        screen.header = selling ? "SELLING ITEM" : storing ? "INTO THE TEAM BOX" : taking ? "FROM THE TEAM BOX" : move ? "MOVING ITEM"
                        : pick < 0 ? "ORGANIZE INVENTORY" : "CHOOSE A DESTINATION";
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
                    storing ? "Waiting for the host to keep it in the team box." :
                    taking ? "Waiting for the host to hand it over." :
                    move ? "Confirming your inventory move." :
                    !notice.empty() ? notice : pick < 0 ? "Select an item to move, combine, sell or put in the team box." :
                    picked ? "Select again to put it back." :
                    loads ? "Load the gun with the rounds." :
                    combines ? "Combine the two." :
                    cell.item ? "Swap the two items." : "Move the item here.";
                Item item{cell.item ? names[i] : "EMPTY", help, Busy() || (pick < 0 && !cell.item)};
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
                Item row{"SELL   " + names[i], "Hold to sell it for " + price + (ownNaira ? "." : " to the shared Naira.") +
                                                  (info.atLeast[i] ? "\nA rarer gun sells for more." : ""), false};
                row.icon = "supplies";
                row.key = "inventory:sell";
                row.detail = price;
                row.hold = holdpress::kSellSeconds;  // held, not tapped (hold_press.h)
                screen.items.push_back(std::move(row));
            }
            if (StoreIndex() >= 0) {
                const auto i = static_cast<std::size_t>(pick);
                Item row{"PUT IN TEAM BOX   " + names[i], "Keep it in the team box: either of you can take it out at a shop.", false};
                row.icon = "box";
                row.key = "inventory:store";
                row.detail = "TEAM BOX";
                screen.items.push_back(std::move(row));
            }
            // The team box: its entries for either player to take out, or a sign that it is empty.
            for (std::size_t i = 0; i < boxCount; ++i) {
                const auto& entry = box[i];
                const auto named = boxNames.find(entry.item);
                const std::string name = named != boxNames.end() && !named->second.first.empty() ? named->second.first : "ITEM";
                Item row{name, pick >= 0 ? "Put the picked item back first, then take this out." : "Take it out of the team box.",
                         Busy() || pick >= 0};
                row.icon = named != boxNames.end() && !named->second.second.empty() ? named->second.second : "box";
                row.gameItem = entry.item;
                row.key = "box:" + std::to_string(entry.id);
                row.detail = "TEAM BOX  x" + std::to_string(entry.count);
                screen.items.push_back(std::move(row));
            }
            if (!boxCount) {
                Item row{"TEAM BOX", "Shared with your partner: put ammo, healing items or grenades in, either of you takes them out.", true};
                row.icon = "box";
                row.key = "box:empty";
                row.detail = "EMPTY";
                screen.items.push_back(std::move(row));
            }
        }
        Item back{"BACK TO SHOP", "Return to your purchases.", Busy()};
        back.key = "inventory:back";
        screen.items.push_back(std::move(back));
        return screen;
    }
};
} // namespace rmre5::online_stage_ui
