#pragma once

// The WARDROBE, out of the SHOP (desk card wardrobe-out-of-the-shop; the user's answers on the Wardrobe out of the shop workshop,
// 2026-12-29, https://claude.ai/artifact/GojpLsbhDCd3V9Biji8Ybx): its own main menu row under PERKS, a locker (w-layout "locker")
// in tabs, NAME CARD, GUNS, TAUNTS, VOICES & MUSIC (w-what "heard") and OUTFITS (q-outfits "do"). On the left every slot of the
// tab with what is in it now and how many looks fit it (q-count); beside them only the looks that fit the open slot, the worn
// one first, then the newest (w-order "newest"); NEW stays on a look until the cursor has rested on it (q-new). The caller
// (mod.cpp) gives each slot and each look (their rows and squares, from the season's, the crates' and the SHOP's builders);
// this lays them out as a ShopShelf with ShopShelf::locker.

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "native_menu.h"
#include "shop_shelf.h"

namespace rmre5::wardrobe {

inline constexpr const char* kNameCard = "NAME CARD";
inline constexpr const char* kGuns = "GUNS";
inline constexpr const char* kTaunts = "TAUNTS";
inline constexpr const char* kHeard = "VOICES & MUSIC";
inline constexpr const char* kOutfits = "OUTFITS";

// A slot's item key: "wslot/<slot id>".
inline constexpr const char* kSlotKey = "wslot/";
// The slots' ids.
inline constexpr const char* kBackground = "background";
inline constexpr const char* kTitle = "title";
inline constexpr const char* kIcon = "icon";
inline constexpr const char* kColour = "colour";
inline constexpr const char* kGunSlot = "gun:";        // "gun:<the game's item>"
inline constexpr const char* kTauntSlot = "taunt:";    // "taunt:<0..3>" (UP, RIGHT, DOWN, LEFT)
inline constexpr const char* kClearSlot = "clear";     // the stage clear's pick
inline constexpr const char* kMerchant = "merchant";
inline constexpr const char* kAnnouncer = "announcer";
inline constexpr const char* kMusicSlot = "music";
inline constexpr const char* kOutfitSlot = "outfit:";  // "outfit:<0..2>"
inline constexpr int kOutfitCount = 3;
// The OUTFITS' squares: PUT IT ON, SAVE WHAT I WEAR, and what the outfit holds.
inline constexpr const char* kPutOnKey = "outfit/on/";      // "outfit/on/<n>"
inline constexpr const char* kSaveKey = "outfit/save/";     // "outfit/save/<n>"
inline constexpr const char* kPieceKey = "outfit/piece/";   // "outfit/piece/<n>/<i>"

inline std::string SlotKey(const std::string& slot) { return kSlotKey + slot; }
/// The slot of a slot's key ("" another key).
inline std::string SlotOfKey(const std::string& key) {
    return key.rfind(kSlotKey, 0) == 0 ? key.substr(std::string(kSlotKey).size()) : std::string();
}
/// The number after a prefix in a slot id or key ("taunt:2", "outfit/on/1"): -1 when it has none.
inline int NumberAfter(const std::string& text, const char* prefix) {
    const std::string p(prefix);
    if (text.rfind(p, 0) != 0 || text.size() == p.size()) return -1;
    int n = 0;
    for (std::size_t i = p.size(); i < text.size(); ++i) {
        if (text[i] < '0' || text[i] > '9') break;
        n = n * 10 + (text[i] - '0');
    }
    return n;
}

// A slot: its tab, its kind and what is in it now.
struct Slot {
    std::string id;           // kBackground, "gun:4", "taunt:0", ...
    std::string tab;          // kNameCard, ...
    std::string kind;         // "BACKGROUND", "M92F", "UP"
    std::string name;         // what is in it ("HAZARD STRIPES"; "NONE", "EMPTY")
    std::string icon;
    std::string banner;       // a banner's picture behind it ("" none)
    std::uint32_t swatch = 0;  // a name colour's (0xRRGGBB; 0 none)
    bool empty = false;
    std::string help;         // its row's help
    std::string x;            // X's word on it ("Empty", "Save here"; "" none)
    bool counts = true;       // its kind says how many fit it ("TITLE · 14")
    std::string list;         // the looks it opens, when they are another slot's too (TAUNTS' four slots: "taunts"); "" its own
    const std::string& Looks() const { return list.empty() ? id : list; }
};

// A look: the slot it fits and its row and square. Its good's item key is unique on the screen; `equipped` is "worn", `fresh` NEW,
// `counted` whether the slot's number counts it (an action or a note: not), `square.section` a header line before it.
struct Look {
    std::string slot;
    shopshelf::Good good;
    std::int64_t order = 0;  // when it was first had: higher is newer (0 not known: the oldest)
    bool pinned = false;     // first, before the worn one (the OUTFITS' PUT IT ON and SAVE WHAT I WEAR)
    bool last = false;       // last, after the rest (BACKGROUND's NO BANNER YET)
};

struct Inputs {
    std::vector<std::string> tabs;  // shown in this order when they have a slot
    std::vector<Slot> slots;
    std::vector<Look> looks;
    std::string tab;                // the tab wanted (none or gone: the first)
    std::string open;               // the slot wanted open (none or not the tab's: its first)
    std::string empty = "Nothing for this slot yet.";
};

struct Result {
    nativemenu::ShopShelf shelf;           // locker; its strip the tab's slots, its squares the open slot's looks
    std::vector<nativemenu::Item> items;   // the screen's: the slots' rows, then the squares'
    std::vector<int> looks;                // by item: its look (Inputs::looks; -1 a slot)
    std::string tab, open;                 // the tab shown and the slot open
    int fresh = 0;                         // the looks still NEW, every tab's (the main menu row's "2 NEW")
};

/// The looks in a slot, in the order shown: pinned first, then the worn one, then the newest (the same `order`: as given), then
/// the ones marked last.
inline std::vector<int> Ordered(const std::vector<Look>& looks, const std::string& slot) {
    std::vector<int> out;
    for (int i = 0; i < static_cast<int>(looks.size()); ++i)
        if (looks[static_cast<std::size_t>(i)].slot == slot) out.push_back(i);
    const auto rank = [&](int i) {
        const Look& l = looks[static_cast<std::size_t>(i)];
        return l.pinned ? 0 : l.last ? 3 : l.good.equipped ? 1 : 2;
    };
    std::stable_sort(out.begin(), out.end(), [&](int a, int b) {
        const int ra = rank(a), rb = rank(b);
        if (ra != rb) return ra < rb;
        return looks[static_cast<std::size_t>(a)].order > looks[static_cast<std::size_t>(b)].order;
    });
    return out;
}

inline Result Build(const Inputs& in) {
    Result out;
    nativemenu::ShopShelf& shelf = out.shelf;
    shelf.locker = true;
    const auto lookCount = [&](const std::string& slot, bool freshOnly) {
        int n = 0;
        for (const Look& l : in.looks)
            if (l.slot == slot && l.good.counted && (!freshOnly || l.good.fresh)) ++n;
        return n;
    };
    // The tabs with a slot, each with how many looks it holds (a list shared by slots once) and a dot while one is NEW.
    std::vector<std::string> tabs;
    for (const std::string& name : in.tabs) {
        nativemenu::ShopShelf::Tab tab;
        tab.name = name;
        bool any = false, counts = false;
        int held = 0;
        std::set<std::string> lists;
        for (const Slot& s : in.slots) {
            if (s.tab != name) continue;
            any = true;
            counts = counts || s.counts;
            if (!lists.insert(s.Looks()).second) continue;
            held += lookCount(s.Looks(), false);
            tab.fresh = tab.fresh || lookCount(s.Looks(), true) > 0;
        }
        if (!any) continue;
        tab.held = counts ? held : -1;  // OUTFITS: no count
        tabs.push_back(name);
        shelf.tabs.push_back(std::move(tab));
    }
    for (const Look& l : in.looks)
        if (l.good.fresh && l.good.counted) ++out.fresh;
    if (tabs.empty()) {
        shelf.empty = in.empty;
        return out;
    }
    int tab = 0;
    for (int i = 0; i < static_cast<int>(tabs.size()); ++i)
        if (tabs[static_cast<std::size_t>(i)] == in.tab) tab = i;
    shelf.tab = tab;
    out.tab = tabs[static_cast<std::size_t>(tab)];

    // The slots down the left: "TITLE · 14" over what is in it.
    std::vector<const Slot*> slots;
    for (const Slot& s : in.slots)
        if (s.tab == out.tab) slots.push_back(&s);
    int open = 0;
    for (int i = 0; i < static_cast<int>(slots.size()); ++i)
        if (slots[static_cast<std::size_t>(i)]->id == in.open) open = i;
    out.open = slots[static_cast<std::size_t>(open)]->id;
    shelf.open = open;
    std::set<std::string> told;  // a list shared by slots says its NEW on the first of them only
    for (const Slot* s : slots) {
        nativemenu::ShopShelf::Slot slot;
        const int n = lookCount(s->Looks(), false);
        slot.kind = s->counts ? s->kind + " \xC2\xB7 " + std::to_string(n) : s->kind;
        slot.name = s->name;
        slot.icon = s->icon;
        slot.empty = s->empty;
        slot.banner = s->banner;
        slot.fresh = told.insert(s->Looks()).second ? lookCount(s->Looks(), true) : 0;
        slot.swatch = s->swatch;
        slot.x = s->x;
        shelf.strip.push_back(std::move(slot));
        nativemenu::Item item;
        item.key = SlotKey(s->id);
        item.label = s->name;
        item.icon = s->icon;
        item.category = out.tab;
        item.detail = "Open";
        item.help = s->help;
        out.items.push_back(std::move(item));
        out.looks.push_back(-1);
    }

    // What fits the open slot, three across.
    for (const int i : Ordered(in.looks, slots[static_cast<std::size_t>(open)]->Looks())) {
        const Look& l = in.looks[static_cast<std::size_t>(i)];
        nativemenu::ShopShelf::Square sq = l.good.square;
        if (l.good.fresh && !l.good.equipped) sq.chip = "NEW";
        else if (l.good.equipped && sq.chip.empty()) sq.chip = "WEARING";
        shelf.squares.push_back(std::move(sq));
        nativemenu::Item item = l.good.item;
        item.category = out.tab;
        out.items.push_back(std::move(item));
        out.looks.push_back(i);
    }
    if (shelf.squares.empty()) shelf.empty = in.empty;
    return out;
}

// ---- the order looks were first had in (w-order "newest") ----------------------------------------------------------------

/// `known` (the keys as first had, oldest first) with the keys not in it added at its end, the newest last; true when it grew.
inline bool AddHad(std::vector<std::string>& known, const std::vector<std::string>& keys) {
    std::set<std::string> have(known.begin(), known.end());
    bool grew = false;
    for (const std::string& k : keys) {
        if (k.empty() || !have.insert(k).second) continue;
        known.push_back(k);
        grew = true;
    }
    return grew;
}
/// Each key's place in `known` (1 the oldest; a key not in it 0).
inline std::map<std::string, std::int64_t> OrderOf(const std::vector<std::string>& known) {
    std::map<std::string, std::int64_t> out;
    for (std::size_t i = 0; i < known.size(); ++i) out.emplace(known[i], static_cast<std::int64_t>(i + 1));
    return out;
}

// ---- OUTFITS (q-outfits "do": up to three whole looks, one put on with a press) ------------------------------------------

struct Outfit {
    bool saved = false;
    std::string name;                               // its slot's words when saved: the title worn ("" none)
    std::string plate, title, badge, colour;        // the name card's looks (ids; "" none in that slot)
    std::vector<std::string> finishes;              // the season's gun finishes worn
    std::vector<std::int64_t> drops;                // the crates' gun finishes worn (serials)
    std::array<std::string, 4> taunts{};            // the taunts' set ("" an empty slot)
    std::string clear;                              // the stage clear's pick ("" the character's own)
    bool season = false;                            // saved with the season's state known (else its season pieces stay as they are)
    bool operator==(const Outfit&) const = default;
};
using Outfits = std::array<Outfit, kOutfitCount>;

inline std::string OutfitsJson(const Outfits& outfits) {
    nlohmann::json list = nlohmann::json::array();
    for (const Outfit& o : outfits) {
        if (!o.saved) {
            list.push_back(nullptr);
            continue;
        }
        nlohmann::json j;
        j["name"] = o.name;
        j["plate"] = o.plate;
        j["title"] = o.title;
        j["badge"] = o.badge;
        j["colour"] = o.colour;
        j["finishes"] = o.finishes;
        j["drops"] = o.drops;
        j["taunts"] = std::vector<std::string>(o.taunts.begin(), o.taunts.end());
        j["clear"] = o.clear;
        j["season"] = o.season;
        list.push_back(std::move(j));
    }
    nlohmann::json root;
    root["version"] = 1;
    root["outfits"] = std::move(list);
    return root.dump(2);
}

/// The outfits of `text` (none saved where it does not read).
inline Outfits ParseOutfits(const std::string& text) {
    Outfits out{};
    const nlohmann::json root = nlohmann::json::parse(text, nullptr, false);
    if (root.is_discarded() || !root.is_object() || !root.contains("outfits") || !root["outfits"].is_array()) return out;
    const nlohmann::json& list = root["outfits"];
    const auto text_ = [](const nlohmann::json& j, const char* key) {
        return j.contains(key) && j[key].is_string() ? j[key].get<std::string>() : std::string();
    };
    for (std::size_t i = 0; i < list.size() && i < out.size(); ++i) {
        const nlohmann::json& j = list[i];
        if (!j.is_object()) continue;
        Outfit& o = out[i];
        o.saved = true;
        o.name = text_(j, "name");
        o.plate = text_(j, "plate");
        o.title = text_(j, "title");
        o.badge = text_(j, "badge");
        o.colour = text_(j, "colour");
        o.clear = text_(j, "clear");
        o.season = j.contains("season") && j["season"].is_boolean() && j["season"].get<bool>();
        if (j.contains("finishes") && j["finishes"].is_array())
            for (const nlohmann::json& f : j["finishes"])
                if (f.is_string()) o.finishes.push_back(f.get<std::string>());
        if (j.contains("drops") && j["drops"].is_array())
            for (const nlohmann::json& d : j["drops"])
                if (d.is_number_integer()) o.drops.push_back(d.get<std::int64_t>());
        if (j.contains("taunts") && j["taunts"].is_array())
            for (std::size_t t = 0; t < j["taunts"].size() && t < o.taunts.size(); ++t)
                if (j["taunts"][t].is_string()) o.taunts[t] = j["taunts"][t].get<std::string>();
    }
    return out;
}

}  // namespace rmre5::wardrobe
