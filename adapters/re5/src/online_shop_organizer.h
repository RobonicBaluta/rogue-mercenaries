#pragma once

#include "hold_press.h"
#include "intermission_screens.h"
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
    // The player's own storage (2026-12-21, the "Online: the same run as solo" workshop, K1 "own"), as solo's: a cell moved into it
    // (keepRequest); a stored one picked (keptPick, its id), then taken out (takeRequest; into the empty cell pressed, `landing`)
    // or sold (sellKeptRequest).
    std::optional<int> keepRequest;
    std::optional<std::uint8_t> sellKeptRequest;
    bool keeping = false;
    std::uint8_t keptPick = 0;
    std::uint8_t ownCount = 0;
    std::array<online_intermission::OwnEntry, online_intermission::kOwnSlots> own{};
    std::map<std::uint8_t, std::int64_t> ownPrices;  // id -> what it sells for (the game thread's, PriceOwn)
    std::array<std::uint32_t, online_intermission::kOwnSlots> ownColours{};  // a gun's, by its tier
    std::array<std::string, online_intermission::kOwnSlots> ownLevels{};    // a gun's tier and SHOP level
    struct Landing {
        int cell = -1;
        online_inventory::Inventory before{};
        bool arrived = false;  // the item is in the bag: it goes to `cell` from the one it was given
    };
    std::optional<Landing> landing;
    std::string notice;
    bool ownNaira = false;  // a sale pays this player's own Naira (own wallets), else the two players' purse

    bool Update(const online_inventory::Inventory& current, decltype(names) labels, bool resolved,
                bool changed, decltype(icons) art, OrganizerCellInfo cells = {}) {
        if (!open || (move && !resolved)) return false;
        const bool lands = landing && landing->arrived && !resolved;
        if (!lands && loaded && current == grid && !resolved && cells.prices == info.prices && cells.combos == info.combos) return false;
        if (!resolved && pick >= 0 && current[pick] != grid[pick]) { pick = -1; changed = true; }
        if (resolved) { move.reset(); pick = -1; }
        loaded = true;
        gridDisplayed = false;
        grid = current;
        names = std::move(labels);
        icons = std::move(art);
        info = cells;
        if (!lands) {
            notice = changed ? "Your inventory changed. Select the item again." : "";
            return true;
        }
        // Out of the storage into the first free cell (as every delivery goes): on to the one the player pressed.
        const Landing to = *std::exchange(landing, std::nullopt);
        for (std::size_t i = 0; i < grid.size() && !grid[static_cast<std::size_t>(to.cell)].item; ++i) {
            if (!grid[i].item || to.before[i].item) continue;
            move = GridMove{static_cast<int>(i), to.cell, grid};
            break;
        }
        return true;
    }

    // The SELL row's index (after the grid) while a sellable item is picked and no sale waits; -1 otherwise.
    int SellIndex() const {
        const bool sells = pick >= 0 ? info.prices[static_cast<std::size_t>(pick)] > 0 : keptPick && KeptPrice() > 0;
        return loaded && !Busy() && sells ? static_cast<int>(grid.size()) : -1;
    }
    bool Busy() const { return move.has_value() || selling || storing || taking || keeping; }
    // The stored one picked, as the storage has it now (null: none).
    const online_intermission::OwnEntry* KeptPicked() const {
        for (std::size_t i = 0; keptPick && i < ownCount; ++i)
            if (own[i].id == keptPick) return &own[i];
        return nullptr;
    }
    std::int64_t KeptPrice() const {
        const auto price = ownPrices.find(keptPick);
        return KeptPicked() && price != ownPrices.end() ? price->second : 0;
    }
    // MOVE TO STORAGE's index (after SELL) while an item the storage takes is picked, TAKE FROM STORAGE's while a stored one is;
    // -1 otherwise.
    int KeepIndex() const {
        if (!loaded || pick < 0 || Busy()) return -1;
        const auto& cell = grid[static_cast<std::size_t>(pick)];
        return online_intermission::GunItem(cell.item) || (cell.count && online_inventory::ShopConsumable(cell.item))
                   ? static_cast<int>(grid.size()) + (SellIndex() >= 0 ? 1 : 0) : -1;
    }
    int TakeIndex() const { return loaded && !Busy() && pick < 0 && KeptPicked() ? static_cast<int>(grid.size()) + (SellIndex() >= 0 ? 1 : 0) : -1; }
    // PUT IN TEAM BOX's index (after those) while a consumable is picked and nothing waits; -1 otherwise.
    int StoreIndex() const {
        return loaded && pick >= 0 && !Busy() && grid[static_cast<std::size_t>(pick)].count &&
               online_inventory::ShopConsumable(grid[static_cast<std::size_t>(pick)].item)
                   ? static_cast<int>(grid.size()) + (SellIndex() >= 0 ? 1 : 0) + (KeepIndex() >= 0 ? 1 : 0) : -1;
    }
    // The storage's rows: its entries, or one EMPTY row; after the picked one's. Then the box's, the same.
    int OwnIndex() const {
        return static_cast<int>(grid.size()) + (SellIndex() >= 0 ? 1 : 0) + (KeepIndex() >= 0 || TakeIndex() >= 0 ? 1 : 0) + (StoreIndex() >= 0 ? 1 : 0);
    }
    int OwnRows() const { return std::max<int>(1, ownCount); }
    int BoxIndex() const { return OwnIndex() + OwnRows(); }
    int BoxRows() const { return std::max<int>(1, boxCount); }
    int BackIndex() const { return loaded ? BoxIndex() + BoxRows() : 1; }

    // The box as the host's last view had it: an entry on its way out (taken) or a pick that is gone is no longer offered.
    void SetBox(const online_intermission::View& view) {
        boxCount = std::min<std::uint8_t>(view.boxCount, static_cast<std::uint8_t>(online_intermission::kBoxSlots));
        box = view.box;
        ownNaira = view.ownWallets;
        ownCount = std::min<std::uint8_t>(view.ownCount, static_cast<std::uint8_t>(online_intermission::kOwnSlots));
        own = view.own;
        for (std::size_t i = 0; i < own.size(); ++i) {
            ownColours[i] = 0;
            ownLevels[i].clear();
            if (i >= ownCount || !online_intermission::GunItem(own[i].item)) continue;
            const auto gun = static_cast<std::uint8_t>(own[i].item & 0xFF);
            for (std::size_t t = 0; t < view.gunTierCount && t < view.gunTiers.size(); ++t) {
                if (view.gunTiers[t].gun != gun || view.gunTiers[t].rarity >= rm::kRarityCount) continue;
                ownLevels[i] = std::string(rm::RarityName(rm::kAllRarities[view.gunTiers[t].rarity]));
                ownColours[i] = intermission::RarityColour(ownLevels[i]);
                for (char& c : ownLevels[i]) c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
            }
            for (std::size_t s = 0; s < view.gunStepCount && s < view.gunSteps.size(); ++s)
                if (view.gunSteps[s].gun == gun) ownLevels[i] += (ownLevels[i].empty() ? "LV " : "  LV ") + std::to_string(view.gunSteps[s].steps + 1);
        }
        if (keptPick && !KeptPicked()) keptPick = 0;
    }
    bool PriceOwn(const std::map<std::uint8_t, std::int64_t>& prices) {
        if (prices == ownPrices) return false;
        ownPrices = prices;
        return true;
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
            else if (index < 0 && keptPick) keptPick = 0;
            else *this = {};
            return {Outcome::Refresh};
        }
        if (index == TakeIndex()) return TakeOut(-1);
        if (index == KeepIndex()) {
            keepRequest = pick;
            keeping = true;
            notice.clear();
            return {Outcome::Refresh};
        }
        if (index == SellIndex()) {
            if (pick >= 0) sellRequest = pick;
            else sellKeptRequest = keptPick;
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
        if (loaded && index >= OwnIndex() && index < OwnIndex() + OwnRows()) {
            // A stored one is picked, or left there again; with a cell picked the row takes that in, as solo's.
            const int entry = index - OwnIndex();
            if (pick >= 0) return KeepIndex() >= 0 ? Decide(KeepIndex()) : nativemenu::Decision{Outcome::Denied};
            if (entry >= ownCount) return {Outcome::Denied};
            const std::uint8_t id = own[static_cast<std::size_t>(entry)].id;
            keptPick = keptPick == id ? std::uint8_t{0} : id;
            notice.clear();
            return {Outcome::Refresh};
        }
        if (loaded && index >= BoxIndex() && index < BoxIndex() + BoxRows()) {
            // An entry comes out with nothing picked (the EMPTY row is only a sign).
            const int entry = index - BoxIndex();
            if (pick >= 0 || keptPick || entry >= boxCount) return {Outcome::Denied};
            takeRequest = box[static_cast<std::size_t>(entry)].id;
            taking = true;
            notice.clear();
            return {Outcome::Refresh};
        }
        if (!loaded || index >= static_cast<int>(grid.size())) return {Outcome::Denied};
        if (!gridDisplayed) return {Outcome::Refresh};
        if (const auto* kept = pick < 0 ? KeptPicked() : nullptr) {
            // The stored one picked: into the empty cell pressed, or onto its own stack.
            const auto& cell = grid[static_cast<std::size_t>(index)];
            if (cell.item && (cell.item != kept->item || online_intermission::GunItem(cell.item))) return {Outcome::Denied};
            return TakeOut(cell.item ? -1 : index);
        }
        notice.clear();
        if (pick < 0) {
            if (!grid[index].item) return {Outcome::Denied};
            pick = index;
        } else if (index == pick) pick = -1;
        else move = GridMove{pick, index, grid};
        return {Outcome::Refresh};
    }

    // The stored one picked, asked out of the storage (`cell`: the empty one it goes to, -1 any).
    nativemenu::Decision TakeOut(int cell) {
        takeRequest = keptPick;
        taking = true;
        landing.reset();
        if (cell >= 0) landing = Landing{cell, grid, false};
        notice.clear();
        return {nativemenu::Outcome::Refresh};
    }

    // The host answered the sale: it is over either way (an accepted one has taken the item out; a refused one says why).
    void SaleSettled(bool accepted, const std::string& why) {
        selling = false;
        sellRequest.reset();
        sellKeptRequest.reset();
        pick = -1;
        keptPick = 0;
        notice = accepted ? "" : (why.empty() ? std::string("The sale was refused.") : why);
    }
    // The host answered a Store or a Take (or the game thread withdrew it before it was sent).
    void BoxSettled(bool take, bool accepted, const std::string& why) {
        const bool stored = keeping || keptPick;  // the player's own storage, not the team box
        storing = taking = keeping = false;
        storeRequest.reset();
        takeRequest.reset();
        keepRequest.reset();
        pick = -1;
        keptPick = 0;
        if (!accepted || !take) landing.reset();
        else if (landing) landing->arrived = true;
        notice = accepted ? (stored ? (take ? "Taken from your storage." : "In your storage.") : take ? "Taken from the team box." : "Put in the team box.")
                          : (why.empty() ? std::string(stored ? "Your storage could not do that." : "The team box could not do that.") : why);
    }

    nativemenu::Screen Build(const std::string& owner) {
        using nativemenu::Item;
        nativemenu::Screen screen;
        screen.panel = nativemenu::Panel::Inventory;
        screen.owner = owner;
        const auto* kept = KeptPicked();
        const bool inBag = kept && std::any_of(grid.begin(), grid.end(), [&](const auto& cell) { return cell.item == kept->item; });
        screen.header = selling ? "SELLING ITEM" : storing ? "INTO THE TEAM BOX" : keeping ? "INTO YOUR STORAGE"
                        : taking ? (keptPick ? "FROM YOUR STORAGE" : "FROM THE TEAM BOX") : move ? "MOVING ITEM"
                        : pick >= 0 ? "CHOOSE A DESTINATION" : kept ? "TAKE IT OUT" : "ORGANIZE INVENTORY";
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
                    keeping ? "Waiting for the host to keep it in your storage." :
                    taking ? "Waiting for the host to hand it over." :
                    move ? "Confirming your inventory move." :
                    kept ? (!cell.item ? (!inBag ? "Put the stored item here." : online_intermission::GunItem(kept->item) ? "You have one already."
                                                                                                                          : "It joins the stack you have.") : cell.item == kept->item && !online_intermission::GunItem(cell.item)
                            ? "Put them together." : "Choose an empty cell for the stored item.") :
                    !notice.empty() ? notice : pick < 0 ? "Select an item to move, combine, sell or store." :
                    picked ? "Select again to put it back." :
                    loads ? "Load the gun with the rounds." :
                    combines ? "Combine the two." :
                    cell.item ? "Swap the two items." : "Move the item here.";
                const bool noPlace = kept ? cell.item && (cell.item != kept->item || online_intermission::GunItem(cell.item)) : pick < 0 && !cell.item;
                Item item{cell.item ? names[i] : "EMPTY", help, Busy() || noPlace};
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
            const auto named = [this](std::uint16_t id) {
                const auto it = boxNames.find(id);
                return it != boxNames.end() ? it->second : std::pair<std::string, std::string>{};
            };
            if (SellIndex() >= 0 && kept) {
                const std::string price = rm::NairaText(KeptPrice());
                Item row{"SELL   " + named(kept->item).first, "Hold to sell it for " + price + (ownNaira ? "." : " to the shared Naira."), false};
                row.icon = "supplies";
                row.key = "inventory:sell";
                row.detail = price;
                row.hold = holdpress::kSellSeconds;
                row.clickChooses = true;  // the mouse's click sells it at once
                screen.items.push_back(std::move(row));
            } else if (SellIndex() >= 0) {
                const auto i = static_cast<std::size_t>(pick);
                const std::string price = rm::NairaText(info.prices[i]) + (info.atLeast[i] ? "+" : "");
                Item row{"SELL   " + names[i], "Hold to sell it for " + price + (ownNaira ? "." : " to the shared Naira.") +
                                                  (info.atLeast[i] ? "\nA rarer gun sells for more." : ""), false};
                row.icon = "supplies";
                row.key = "inventory:sell";
                row.detail = price;
                row.hold = holdpress::kSellSeconds;  // held, not tapped (hold_press.h)
                row.clickChooses = true;  // ... but the mouse's click sells it at once
                screen.items.push_back(std::move(row));
            }
            if (TakeIndex() >= 0) {
                Item row{"TAKE FROM STORAGE", "Add this item to your inventory. Matching stacks fill first.\nOr press an empty cell on the left to put it there.", false};
                row.icon = "box";
                row.key = "inventory:take";
                screen.items.push_back(std::move(row));
            }
            if (KeepIndex() >= 0) {
                const auto i = static_cast<std::size_t>(pick);
                Item row{"MOVE TO STORAGE   " + names[i], grid[i].equipped ? "Your hands take another weapon, then it goes to your storage."
                                                                          : "Keep it in your own storage for a later shop. Your partner can't take it.", false};
                row.icon = "box";
                row.key = "inventory:keep";
                row.detail = "STORAGE";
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
            // The player's own storage: its entries, or a sign that it is empty.
            for (std::size_t i = 0; i < ownCount; ++i) {
                const auto& entry = own[i];
                const auto [name, icon] = named(entry.item);
                const bool picked = entry.id == keptPick;
                Item row{name.empty() ? "ITEM" : name, picked ? "Select again to leave it there." : pick >= 0 ? "Put the picked item in your storage."
                                                              : "Select it to take it out or sell it.", Busy() || (pick >= 0 && KeepIndex() < 0)};
                row.icon = icon.empty() ? "box" : icon;
                row.gameItem = entry.item;
                row.key = "own:" + std::to_string(entry.id);
                row.detail = picked ? "SELECTED" : "STORED";
                if (online_intermission::GunItem(entry.item)) row.detail += ownLevels[i].empty() ? std::string() : "  " + ownLevels[i];
                else row.detail += "  x" + std::to_string(entry.count);
                row.color = ownColours[i];
                screen.items.push_back(std::move(row));
            }
            if (!ownCount) {
                Item row{"YOUR STORAGE", KeepIndex() >= 0 ? "Put the picked item in your storage."
                                                          : "Yours alone: guns, ammo, healing items and grenades wait here. Rewards and purchases with no room come here too.",
                         KeepIndex() < 0};
                row.icon = "box";
                row.key = "own:empty";
                row.detail = "EMPTY";
                screen.items.push_back(std::move(row));
            }
            // The team box: its entries for either player to take out, or a sign that it is empty.
            for (std::size_t i = 0; i < boxCount; ++i) {
                const auto& entry = box[i];
                const auto [name, icon] = named(entry.item);
                Item row{name.empty() ? "ITEM" : name, pick >= 0 || kept ? "Put the picked item back first, then take this out." : "Take it out of the team box.",
                         Busy() || pick >= 0 || kept};
                row.icon = icon.empty() ? "box" : icon;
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
