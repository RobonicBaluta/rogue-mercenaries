#pragma once

// PERKS as a screen of its own again (the user's answers on the Easier perk picking workshop, 2026-12-13,
// https://claude.ai/artifact/RJw6yKg6kReHuAURcRSrYR; the ask: "picking perks is confusing right now, make it easier"):
// - Q1 "Your three slots, then a list": PERKS shows the character played's STYLE, SUPPLY and SUPPORT slots and the skin's
//   build, a card each; A on a slot opens that slot's perks with what they do; A wears one and goes back.
// - Q2 (not answered on the page; my pick): a perk not owned yet is in its slot's list, dimmed with its price; A buys and
//   wears it in one press when the Credits are there, else the panel says how much is short.
// - Q3 "Name and what it does": each card its badge, its name and its effect in a line.
// - The quick picks: the main menu's PERKS row shows the three worn; an empty slot says EMPTY (in rust) and PERKS opens on
//   the first one; IN PLACE OF the one worn under the cursor's; the skin's build on the same screen (A opens SKINS); NEW on
//   a perk bought or added since its slot was last looked at.
// Only what the character played can wear: their own perks and everyone's (another character's stay in the SHOP). The
// caller gives those perks; this orders them and makes the two screens' items and cards.

#include <algorithm>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "native_menu.h"

namespace rmre5::perkpicker {

inline constexpr const char* kDot = " \xC2\xB7 ";              // " · " between the PERKS row's names
inline constexpr const char* kSkinKey = "perks/skin";            // the SKIN card: A opens SKINS
inline constexpr const char* kCharactersKey = "perks/characters";  // no character yet: A opens CHARACTERS
inline constexpr const char* kSlots[3] = {"STYLE", "SUPPLY", "SUPPORT"};

// A slot's card's key ("perks/slot/style") and the slot a key names ("" none).
inline std::string SlotKey(const std::string& slot) {
    std::string key = "perks/slot/";
    for (const char c : slot) key += static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    return key;
}
inline std::string SlotOfKey(const std::string& key) {
    for (const char* slot : kSlots) {
        if (SlotKey(slot) == key) return slot;
    }
    return {};
}
inline std::string PerkKey(const std::string& id) { return "perk/" + id; }

// One perk the character played may wear (their own or everyone's).
struct Perk {
    std::string id, name;      // "chris_iron_grip", "Iron Grip"
    std::string slot;          // "STYLE", "SUPPLY", "SUPPORT"
    std::string icon;          // its badge
    std::string text;          // what it does, in full (a supply perk: what this skin gets)
    std::vector<healthbar::MaxRow> health;  // your health without it and with it (rm::PerkHealthRows), none when it leaves it alone
    std::uint32_t colour = 0;  // its rarity's (0xAARRGGBB; 0 none)
    bool own = false;          // the character's own (else everyone's)
    bool owned = false;        // bought, or free
    bool worn = false;         // in its slot now
    bool trait = false;        // the character's starting trait: worn while the STYLE slot has nothing else
    bool fresh = false;        // NEW
    std::int64_t price = 0;    // its Credits (shown while it is not owned)
};

struct Inputs {
    std::string who;        // "Chris Redfield" (empty: no character chosen, or RANDOM)
    // RANDOM is the pick (rm/random_pick.h): who plays is drawn as the run starts, in their own three perks as last worn here.
    bool random = false;
    std::string shortName;  // "Chris"
    int portrait = -1;
    std::vector<Perk> perks;  // every slot's, in the content's order
    std::int64_t credits = 0;
    // The skin's build (the SKIN card): its name, badge and line; no card without one.
    bool skin = false;
    std::string skinName, skinIcon, skinLine;
    std::vector<healthbar::MaxRow> skinHealth;  // the skin's health, and with the worn perks (rm::SkinHealthRows)
};

struct Screen {
    std::vector<nativemenu::Item> items;
    nativemenu::PerkPicker picker;  // its cards, by item
    std::string focus;              // the key the cursor opens on
};

namespace detail {

inline std::string Upper(std::string s) {
    for (char& c : s) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    return s;
}

inline std::string Lower(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

inline std::string Number(std::int64_t n) {
    std::string digits = std::to_string(n < 0 ? -n : n), out;
    for (std::size_t i = 0; i < digits.size(); ++i) {
        if (i > 0 && (digits.size() - i) % 3 == 0) out += ',';
        out += digits[i];
    }
    return (n < 0 ? "-" : "") + out;
}

inline std::string Credits(std::int64_t n) { return Number(n) + (n == 1 ? " Credit" : " Credits"); }

}  // namespace detail

// A perk's effect for its card's line: its text without the character's name in front ("Chris. Clearing an arena ..." ->
// "Clearing an arena ..."), as CHARACTERS' style line has it; the rest as it is.
inline std::string EffectLine(const std::string& text) {
    const auto stop = text.find(". ");
    if (stop != std::string::npos && stop > 0 && text.find(' ') > stop) return text.substr(stop + 2);
    return text;
}

// The slot's perks in the order the list shows them: the ones owned first (the character's own before everyone's, each in the
// content's order), then the ones still to buy, cheapest first.
inline std::vector<const Perk*> SlotPerks(const std::vector<Perk>& perks, const std::string& slot) {
    std::vector<const Perk*> out;
    for (const Perk& p : perks) {
        if (p.slot == slot) out.push_back(&p);
    }
    std::stable_sort(out.begin(), out.end(), [](const Perk* a, const Perk* b) {
        if (a->owned != b->owned) return a->owned;
        if (a->owned) return a->own && !b->own;
        return a->price < b->price;
    });
    return out;
}

inline const Perk* Worn(const std::vector<Perk>& perks, const std::string& slot) {
    for (const Perk& p : perks) {
        if (p.slot == slot && p.worn) return &p;
    }
    return nullptr;
}

// How many of the slot's perks are NEW (its card's chip).
inline int FreshIn(const std::vector<Perk>& perks, const std::string& slot) {
    int n = 0;
    for (const Perk& p : perks) n += p.slot == slot && p.fresh ? 1 : 0;
    return n;
}

// The main menu's PERKS row: the three worn, "IRON GRIP · AMMO BELT · FIELD MEDIC" (an empty slot: EMPTY); "" with no
// character chosen.
inline std::string RowDetail(const Inputs& in) {
    if (in.who.empty()) return {};
    std::string out;
    for (const char* slot : kSlots) {
        const Perk* worn = Worn(in.perks, slot);
        if (!out.empty()) out += kDot;
        out += worn != nullptr ? detail::Upper(worn->name) : std::string("EMPTY");
    }
    return out;
}

// How many slots are empty (the PERKS row's help).
inline int EmptySlots(const Inputs& in) {
    if (in.who.empty()) return 0;
    int n = 0;
    for (const char* slot : kSlots) n += Worn(in.perks, slot) == nullptr ? 1 : 0;
    return n;
}

// PERKS: the three slots, then the skin's build; it opens on the first empty slot (else the first).
inline Screen Slots(const Inputs& in) {
    Screen out;
    nativemenu::PerkPicker& p = out.picker;
    p.who = detail::Upper(in.who);
    p.portrait = in.portrait;
    if (in.who.empty()) {
        p.who = in.random ? "RANDOM" : "NO CHARACTER YET";
        p.line = in.random ? "DRAWN AS THE RUN STARTS" : "CHOOSE WHO YOU PLAY FIRST";
        nativemenu::Item item;
        item.key = kCharactersKey;
        item.label = "CHOOSE A CHARACTER";
        item.icon = "person";
        item.help = in.random ? "RANDOM's pick wears their own three perks, as you\nleft them here. Choose a character to set theirs."
                              : "Perks are each character's own: choose who you play,\nthen their three slots show here.";
        out.items.push_back(std::move(item));
        nativemenu::PerkPicker::Card card;
        card.kind = "CHARACTER";
        card.line = in.random ? "RANDOM's pick wears their own three, as last worn." : "Each character wears their own three perks.";
        card.action = "Characters";
        p.cards.push_back(std::move(card));
        // Named, so the Play menu keeps it as the cursor's key: once a character is chosen from it, the rebuilt PERKS puts the
        // cursor on its first empty slot (intermissionnav::RestoreCursor).
        out.focus = kCharactersKey;
        return out;
    }
    int empty = 0;
    for (const char* slot : kSlots) {
        const std::vector<const Perk*> all = SlotPerks(in.perks, slot);
        const Perk* worn = Worn(in.perks, slot);
        const int fresh = FreshIn(in.perks, slot);
        const std::string word = slot;
        nativemenu::Item item;
        item.key = SlotKey(slot);
        nativemenu::PerkPicker::Card card;
        card.kind = word;
        card.tag = all.empty() ? std::string("NONE YET") : std::to_string(all.size()) + " TO CHOOSE";
        if (fresh > 0) card.fresh = fresh == 1 ? std::string("NEW") : std::to_string(fresh) + " NEW";
        card.action = all.empty() ? std::string() : std::string("Choose");
        const std::string choices = std::to_string(all.size()) + " " + word + " perk" + (all.size() == 1 ? "" : "s");
        if (worn != nullptr) {
            item.label = detail::Upper(worn->name);
            item.icon = worn->icon;
            item.color = worn->colour;
            card.line = EffectLine(worn->text);
            card.who = worn->own ? in.shortName + "'s own " + word + " perk" : "A " + word + " perk for everyone";
            item.healthRows = worn->health;
            item.help = worn->text + "\n" +
                        (worn->trait ? in.shortName + "'s trait: it is worn while nothing else is in the slot.\n" : std::string()) +
                        "A: the " + choices + ", to change it.";
        } else {
            ++empty;
            item.label = "EMPTY";
            item.icon = "";
            card.empty = true;
            card.line = all.empty() ? std::string("No " + word + " perk for " + in.shortName + " yet.")
                                    : "A free slot: choose one of the " + choices + ".";
            card.who = "Your " + word + " slot";
            item.help = "Nothing in your " + word + " slot: a perk left behind.\n" +
                        (all.empty() ? std::string("There is none for " + in.shortName + " yet.") : "A: the " + choices + ", to choose one.");
            if (out.focus.empty()) out.focus = item.key;
        }
        item.detail = card.tag;
        out.items.push_back(std::move(item));
        p.cards.push_back(std::move(card));
    }
    if (in.skin) {
        nativemenu::Item item;
        item.key = kSkinKey;
        item.label = detail::Upper(in.skinName);
        item.icon = in.skinIcon.empty() ? std::string("person") : in.skinIcon;
        item.help = (in.skinLine.empty() ? in.skinName + ": no build of its own." : in.skinLine) +
                    "\nIt comes with the skin: A opens SKINS to change it.";
        item.healthRows = in.skinHealth;
        item.detail = "SKINS";
        nativemenu::PerkPicker::Card card;
        card.kind = "SKIN";
        card.line = in.skinLine.empty() ? std::string("No build of its own.") : in.skinLine;
        card.tag = "SKINS";
        card.who = "Your skin's build, part of the skin";
        card.action = "Skins";
        out.items.push_back(std::move(item));
        p.cards.push_back(std::move(card));
    }
    p.line = empty == 0 ? std::string("YOUR THREE PERKS") + (in.skin ? " AND YOUR SKIN'S BUILD" : "")
                        : std::to_string(empty) + (empty == 1 ? " EMPTY SLOT" : " EMPTY SLOTS");
    if (out.focus.empty() && !out.items.empty()) out.focus = out.items.front().key;
    return out;
}

// A slot's list: its perks as SlotPerks orders them; it opens on the one worn (else the first).
inline Screen List(const Inputs& in, const std::string& slot) {
    Screen out;
    nativemenu::PerkPicker& p = out.picker;
    p.who = detail::Upper(in.who);
    p.portrait = in.portrait;
    const std::vector<const Perk*> all = SlotPerks(in.perks, slot);
    const Perk* worn = Worn(in.perks, slot);
    const Perk* trait = nullptr;
    for (const Perk* perk : all) {
        if (perk->trait) trait = perk;
    }
    p.line = slot + ": " + std::to_string(all.size()) + " TO CHOOSE";
    for (const Perk* perk : all) {
        nativemenu::Item item;
        item.key = PerkKey(perk->id);
        item.label = detail::Upper(perk->name);
        item.icon = perk->icon;
        item.color = perk->colour;
        nativemenu::PerkPicker::Card card;
        card.line = EffectLine(perk->text);
        card.who = perk->own ? in.shortName + "'s own " + slot + " perk" : "A " + slot + " perk for everyone";
        card.worn = perk->worn;
        card.dim = !perk->owned;
        card.fresh = perk->fresh ? "NEW" : "";
        const std::string instead = worn != nullptr && worn != perk ? detail::Upper(worn->name) : std::string();
        if (!instead.empty()) card.instead = "IN PLACE OF " + instead;
        std::string what;
        if (perk->worn) {
            card.tag = "WEARING";
            if (perk->trait) {
                what = "You wear it: " + in.shortName + "'s trait stays in the slot until you wear another.";
            } else {
                card.action = "Take off";
                what = std::string("You wear it. A takes it off") +
                       (trait != nullptr && slot == "STYLE" ? ": " + detail::Upper(trait->name) + ", " + in.shortName + "'s trait, comes back."
                                                             : std::string(", and the slot is empty."));
            }
        } else if (perk->owned) {
            card.action = "Wear";
            what = instead.empty() ? "Yours: A wears it." : "Yours: A wears it in place of " + instead + ".";
        } else {
            card.tag = detail::Upper(detail::Credits(perk->price));
            card.price = perk->price;
            card.afford = perk->price <= in.credits;
            if (card.afford) {
                card.action = "Buy and wear";
                what = "Not yours yet: A buys it for " + detail::Credits(perk->price) + " and wears it" +
                       (instead.empty() ? std::string(".") : " in place of " + instead + ".");
            } else {
                what = "Not yours yet: it costs " + detail::Credits(perk->price) + ", " + detail::Credits(perk->price - in.credits) +
                       " more than you have.";
            }
        }
        item.help = perk->text + "\n" + what;
        item.healthRows = perk->health;
        item.detail = card.tag;
        item.locked = !perk->owned && !card.afford;
        if (perk->worn) out.focus = item.key;
        out.items.push_back(std::move(item));
        p.cards.push_back(std::move(card));
    }
    if (out.focus.empty() && !out.items.empty()) out.focus = out.items.front().key;
    return out;
}

// NEW (the quick pick "NEW on new perks"): a perk is NEW until its slot's list was looked at since it came, or since it was
// bought. The keys kept (<data>\perks_seen.txt) are "perk/<id>" for one seen while still to buy and "owned/<id>" for one seen
// once it was owned.
inline std::string SeenKey(const std::string& id, bool owned) { return (owned ? "owned/" : "perk/") + id; }
inline bool Fresh(const std::set<std::string>& seen, const std::string& id, bool owned) {
    if (owned) return seen.count(SeenKey(id, true)) == 0;
    return seen.count(SeenKey(id, false)) == 0 && seen.count(SeenKey(id, true)) == 0;
}

}  // namespace rmre5::perkpicker
