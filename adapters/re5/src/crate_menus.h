#pragma once

// The Credits crate in the menus (rm/crates.h; desk card shop, the user's answers on the Credits Shop and Crate workshop,
// 2026-12-27, https://claude.ai/artifact/EhZnJ218uo6oJDpfo2M9Dh): the SHOP's LOOKS tab after VOICES (a crate a square: A opens
// one, X five, Y what is inside and the odds, always shown; a stage clear pose a square: A buys it, then wears it or takes it
// off), the WARDROBE's crate finishes under FINISHES, a band a gun (A wears one, X twice scraps it), the crate's reel (the
// style boxes' reel, one lane a crate) and the list of what an opening gave. Pure: mod.cpp (crates_drive.inc) gathers the
// profile and the screens draw them.

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "name_look.h"
#include "native_menu.h"
#include "rm/crates.h"
#include "rm/economy.h"
#include "rm/profile.h"
#include "rm/rarity.h"
#include "rm/rng.h"
#include "rm/season.h"
#include "season_menus.h"
#include "shop_shelf.h"

namespace rmre5::cratemenus {

inline constexpr const char* kLooksTab = "LOOKS";
inline constexpr const char* kCrateKey = "crate/";     // a crate's square: "crate/<id>"
inline constexpr const char* kPoseKey = "pose/";       // a pose's square: "pose/<id>"
inline constexpr const char* kDropKey = "drop/";       // a crate finish in the WARDROBE: "drop/<serial>"
// The WARDROBE's TAUNTS (the Taunts workshop, 2026-12-29): a slot of the set, a taunt owned (OWN TAUNT: "taunt/own"), the clear.
inline constexpr const char* kTauntSlotKey = "tslot/";  // "tslot/<0..3>"
inline constexpr const char* kTauntKey = "taunt/";      // "taunt/<id>"
inline constexpr const char* kClearKey = "tclear";
inline constexpr const char* kClearPickKey = "tpick/";  // the WARDROBE's STAGE CLEAR choices: "tpick/<id>" (kOwnTaunt, kRandomPose, a taunt)
inline constexpr const char* kTauntsKind = "TAUNTS";
inline constexpr const char* kWonKey = "opened/won/";  // what an opening gave: "opened/won/<n>"
inline constexpr const char* kAgainKey = "opened/again";
inline constexpr const char* kFiveKey = "opened/five";
inline constexpr const char* kBackKey = "opened/back";
inline constexpr std::uint32_t kCrateArgb = 0xFFE8C060u;  // the crate's own colour (its square, its tile by the reel)
inline constexpr int kCards = 40;                         // a lane's cards ...
inline constexpr int kStop = 34;                          // ... and the one it lands on

// Keep the full-colour case art independent of translated names and rarity tints.
inline const nativemenu::Roulette::CrateArt& ArtFor(const rm::crates::Crate& crate) {
    static const nativemenu::Roulette::CrateArt field{"field_case", "field_case_open"};
    static const nativemenu::Roulette::CrateArt taunts{"taunt_case", "taunt_case_open"};
    static const nativemenu::Roulette::CrateArt generic{};
    return crate.id == "field" ? field : crate.id == "taunts" ? taunts : generic;
}

inline const std::string& ShopIcon(const rm::crates::Crate& crate) {
    static const std::string box = "box";
    const auto& art = ArtFor(crate);
    return art.closed.empty() ? box : art.closed;
}

/// The part of `key` after `prefix` ("" when it doesn't start so).
inline std::string After(const std::string& key, const char* prefix) {
    const std::string p(prefix);
    return key.rfind(p, 0) == 0 ? key.substr(p.size()) : std::string();
}

/// A rarity's colour (0xAARRGGBB, the reel's and the borders'): grey, green, blue, purple, gold.
inline std::uint32_t RarityArgb(rm::Rarity r) {
    switch (r) {
        case rm::Rarity::Uncommon: return 0xFF7CDC7Cu;
        case rm::Rarity::Rare: return 0xFF5CA8FFu;
        case rm::Rarity::Epic: return 0xFFC884FFu;
        case rm::Rarity::Legendary: return 0xFFFFB040u;
        default: return 0xFFD9D9D9u;
    }
}
inline std::string RarityWord(rm::Rarity r) { return namelook::Caps(std::string(rm::RarityName(r))); }

inline std::string CreditsWords(std::int64_t n) { return namelook::Caps(rm::CreditsText(n)); }

/// A finish on a gun as the menus picture it: "crate:<gun>.<finish>.<pattern>.<wear>" (pattern 0: the finish as the crate's
/// contents show it, mint).
inline std::string PictureKey(const std::string& gun, const std::string& finish, int pattern, int wear) {
    return "crate:" + gun + "." + finish + "." + std::to_string(pattern) + "." + std::to_string(wear);
}

/// A wear in words for the help: "mint", "field-worn", "battered".
inline const char* WearWords(int wear) { return wear <= 0 ? "mint" : wear == 1 ? "field-worn" : "battered"; }

/// A chance as its panel says it: "55%", "0.5%".
inline std::string ChanceText(double percent) {
    char text[16];
    if (percent > 0.0 && percent < 1.0) std::snprintf(text, sizeof text, "%.1f%%", percent);
    else std::snprintf(text, sizeof text, "%.0f%%", percent);
    return text;
}

/// A crate's contents, a rarity a line, rarest first, with its chance: "LEGENDARY 1%   MOLTEN (M92F, L.HAWK)", "COMMON 55%   OLIVE
/// DRAB, BATTLE-WORN, 6 NAME LOOKS" (a finish on every one of the crate's guns: its name alone).
inline std::vector<std::string> ContentLines(const rm::crates::Catalogue& cat, const rm::crates::Crate& crate,
                                             const seasonmenus::TextFn& plain = seasonmenus::Same) {
    std::array<std::vector<std::string>, rm::crates::kRarities> finishes;  // by rarity: "MOLTEN (M92F, L.HAWK)"
    std::array<int, rm::crates::kRarities> pairs{};
    std::array<int, rm::crates::kRarities> looks{};
    std::array<int, rm::crates::kRarities> taunts{};
    std::map<std::string, std::vector<std::string>> guns;                   // finish -> its guns' names
    std::vector<std::string> order;
    for (const rm::crates::Entry& e : rm::crates::Contents(cat, crate)) {
        const std::size_t r = std::min<std::size_t>(rm::RarityIndex(e.rarity), rm::crates::kRarities - 1);
        if (e.look) {
            if (cat.FindLook(e.item) != nullptr) ++looks[r];
            continue;
        }
        if (e.taunt) {
            if (cat.FindPose(e.item) != nullptr) ++taunts[r];
            continue;
        }
        const rm::crates::Gun* gun = cat.FindGun(e.gun);
        if (gun == nullptr) continue;
        ++pairs[r];
        if (guns.count(e.finish) == 0) order.push_back(e.finish);
        guns[e.finish].push_back(namelook::Caps(plain(gun->name)));
    }
    for (const std::string& id : order) {
        const rm::crates::Finish* f = cat.FindFinish(id);
        if (f == nullptr) continue;
        const std::vector<std::string>& on = guns[id];
        std::string text = namelook::Caps(plain(f->name));
        if (on.size() < crate.guns.size()) {
            std::string list;
            for (const std::string& g : on) list += (list.empty() ? "" : ", ") + g;
            text += " (" + list + ")";
        }
        finishes[std::min<std::size_t>(rm::RarityIndex(f->rarity), rm::crates::kRarities - 1)].push_back(std::move(text));
    }
    const std::array<double, rm::crates::kRarities> chances = rm::crates::Chances(cat, crate);
    std::vector<std::string> out;
    for (int r = rm::crates::kRarities - 1; r >= 0; --r) {
        const auto k = static_cast<std::size_t>(r);
        if (finishes[k].empty() && looks[k] == 0 && taunts[k] == 0) continue;
        std::string parts;
        for (const std::string& f : finishes[k]) parts += (parts.empty() ? "" : ", ") + f;
        if (looks[k] > 0) parts += (parts.empty() ? "" : ", ") + std::to_string(looks[k]) + (looks[k] == 1 ? " NAME LOOK" : " NAME LOOKS");
        if (taunts[k] > 0) parts += (parts.empty() ? "" : ", ") + std::to_string(taunts[k]) + (taunts[k] == 1 ? " TAUNT" : " TAUNTS");
        const std::string label = RarityWord(static_cast<rm::Rarity>(r)) + " " + ChanceText(chances[k]);
        if (r == static_cast<int>(rm::Rarity::Legendary) && pairs[k] && !looks[k] && !taunts[k]) {
            char rate[32];
            std::snprintf(rate, sizeof rate, "%.2f%% EACH", chances[k] / pairs[k]);
            out.push_back(label + "   " + finishes[k].front() + "   " + rate);
            for (std::size_t n = 1; n < finishes[k].size(); ++n) out.push_back(finishes[k][n] + "   " + rate);
        } else out.push_back(label + "   " + parts);
    }
    return out;
}

// ---- the SHOP's LOOKS tab -----------------------------------------------------------------------------------------------------

struct LooksInputs {
    const rm::crates::Catalogue* cat = nullptr;
    std::int64_t credits = 0;
    int free = 0;                   // free crates held
    std::string now;                // ISO 8601 UTC (a crate's on sale from)
    bool show = false;              // the unlocked package: a crate opens for show (nothing kept), every pose is worn without buying
    rm::StringSet poses;            // the taunts owned
    rm::StringSet looks;            // the name looks owned (a crate of new things alone: how many are left)
    std::string pose;               // the stage clear's ("" the character's own taunt)
    rm::StringSet fresh;            // NEW on this visit (keys)
    std::string note, noteKey;      // the last press's outcome, on its square
    seasonmenus::TextFn plain = seasonmenus::Same;
};

inline std::vector<shopshelf::Good> LooksGoods(const LooksInputs& in) {
    std::vector<shopshelf::Good> out;
    if (in.cat == nullptr) return out;
    const auto& plain = in.plain;
    const auto noteFor = [&](const std::string& key) { return in.noteKey == key && !in.note.empty() ? in.note + "\n" : std::string(); };
    const auto shortBy = [&](std::int64_t price) {
        return price > in.credits ? "\nShort by " + rm::CreditsText(price - in.credits) + "." : std::string();
    };
    for (const rm::crates::Crate& crate : in.cat->crates) {
        shopshelf::Good g;
        g.item.key = kCrateKey + crate.id;
        g.item.label = namelook::Caps(plain(crate.name));
        g.item.icon = ShopIcon(crate);
        g.item.color = kCrateArgb;
        g.tab = kLooksTab;
        g.kind = "CRATES";
        g.counted = false;  // never owned: the tab counts the poses
        g.soon = !crate.from.empty() && !rm::season::OnSale(crate.from, in.now);
        const bool free = in.free > 0 && !in.show;
        g.price = free || in.show ? 0 : crate.price;
        g.fresh = in.fresh.count(g.item.key) > 0;
        g.item.price = g.price;
        g.item.detail = g.soon ? "FROM " + rm::season::DayMonth(crate.from) : free ? std::string("FREE") : CreditsWords(crate.price);
        nativemenu::ShopShelf::Square& sq = g.square;
        sq.line = "CRATE";
        sq.price = g.soon ? g.item.detail : free ? (in.free > 1 ? "FREE (" + std::to_string(in.free) + ")" : std::string("FREE")) : CreditsWords(crate.price);
        if (free) sq.chip = "FREE";
        std::size_t finishes = 0;
        for (const std::string& f : crate.finishes) finishes += in.cat->FindFinish(f) != nullptr ? 1 : 0;
        std::string who;
        const auto part = [&](std::size_t n, const char* one, const char* many) {
            if (n > 0) who += (who.empty() ? "" : ", ") + std::to_string(n) + " " + (n == 1 ? one : many);
        };
        part(crate.guns.size(), "gun", "guns");
        part(finishes, "gun finish", "gun finishes");
        part(crate.looks.size(), "name look", "name looks");
        part(crate.taunts.size(), "taunt", "taunts");
        sq.who = who;
        // A crate of new things alone (the Taunt Crate): what is left to find; none, it opens no more.
        const int left = crate.OnlyNew() && !in.show ? rm::crates::NewLeft(*in.cat, crate, in.looks, in.poses) : -1;
        if (left >= 0) sq.who += ", " + std::to_string(left) + " still to find";
        const bool done = left == 0;
        // The odds, always shown (the workshop's "odds"): each rarity's chance and its bar.
        const std::array<double, rm::crates::kRarities> chances = rm::crates::Chances(*in.cat, crate);
        for (int r = 0; r < rm::crates::kRarities; ++r) {
            const auto rarity = static_cast<rm::Rarity>(r);
            sq.facts.push_back({RarityWord(rarity), ChanceText(chances[static_cast<std::size_t>(r)]),
                                static_cast<float>(chances[static_cast<std::size_t>(r)] / 100.0)});
        }
        sq.songs = ContentLines(*in.cat, crate, plain);
        sq.listTitle = "WHAT'S INSIDE";
        sq.listBeside = true;
        if (!g.soon && !done) {
            sq.action = free ? "Open free" : "Open";
            if (left < 0 || left >= 5) sq.x = "Open 5";
        }
        if (done) {
            sq.chip = "ALL YOURS";
            sq.price.clear();
            g.price = 0;
            g.item.detail = "ALL YOURS";
        }
        std::string help = noteFor(g.item.key) + (crate.about.empty() ? std::string() : plain(crate.about) + "\n");
        if (done) {
            help += "You own everything in it.";
        } else if (g.soon) {
            help += "On sale from " + rm::season::DayMonth(crate.from) + ".";
        } else {
            help += "A opens one for " + rm::CreditsText(crate.price) + ", X five for " + rm::CreditsText(crate.price * 5) + ".";
            if (free) help += in.free == 1 ? "\nYour free crate opens first." : "\nYour " + std::to_string(in.free) + " free crates open first.";
        }
        if (crate.OnlyNew()) help += "\nNever one you own: once you own them all, it opens no more. What it gives goes to the WARDROBE's TAUNTS.\nY: what's inside.";
        else help += "\nWhat it gives goes to the WARDROBE, with wear and up to " + std::to_string(in.cat->patterns) + " patterns per finish.\nY: what's inside.";
        if (in.show) help += "\nTHE UNLOCKED PACKAGE: a crate opens to show its reel; nothing is kept.";
        else if (!free && !g.soon) help += shortBy(crate.price);
        g.item.help = std::move(help);
        out.push_back(std::move(g));
    }
    // The taunts for sale (the first seven; the Taunt Crate's twenty are its own): A buys one, into the set's first empty slot.
    for (const rm::crates::Pose& pose : in.cat->poses) {
        if (!pose.Sold()) continue;
        shopshelf::Good g;
        g.item.key = kPoseKey + pose.id;
        g.item.label = namelook::Caps(plain(pose.name));
        g.item.icon = pose.icon;
        g.tab = kLooksTab;
        g.kind = kTauntsKind;
        const bool owned = in.show || in.poses.count(pose.id) > 0;
        g.owned = owned;
        g.equipped = false;
        g.price = owned ? -1 : pose.price;
        g.fresh = in.fresh.count(g.item.key) > 0;
        g.item.price = g.price;
        g.item.detail = owned ? "OWNED" : CreditsWords(pose.price);
        nativemenu::ShopShelf::Square& sq = g.square;
        sq.line = "TAUNT";
        sq.who = pose.from.empty() ? std::string("A taunt") : "From " + plain(pose.from);
        sq.price = owned ? std::string() : CreditsWords(pose.price);
        if (owned) sq.chip = "IN WARDROBE";  // A opens the WARDROBE on it (the Wardrobe out of the shop workshop)
        sq.action = !owned ? "Buy" : "Open in WARDROBE";
        sq.pin = !owned;
        std::string help = noteFor(g.item.key) + (pose.about.empty() ? std::string() : plain(pose.about) + "\n") +
                           "A taunt for your set of four: tap the taunt (L3 + R3) for the top one, hold it for the wheel. At the stage clear too, "
                           "and your online partner sees it.";
        if (!owned) help += "\nOnce bought it is yours for good, in your set's first empty slot." + shortBy(pose.price);
        else help += "\nYours: A opens it in the WARDROBE's TAUNTS, to put it in your set.";
        if (in.show && in.poses.count(pose.id) == 0) help += "\nTHE UNLOCKED PACKAGE: yours without buying it.";
        g.item.help = std::move(help);
        out.push_back(std::move(g));
    }
    return out;
}

inline std::string Grade(const rm::crates::Finish& f, int pattern, int wear) {
    return std::string(rm::crates::WearLabel(wear)) + (f.paint.Fixed() ? " FIXED" : " " + rm::crates::PatternText(pattern));
}

inline std::string Placement(const rm::crates::Finish& f, int pattern, int count) {
    return f.paint.Fixed() ? ", fixed eye" : ", pattern " + rm::crates::PatternText(pattern) + " of " + std::to_string(count);
}

// ---- the WARDROBE's crate finishes -----------------------------------------------------------------------------------------

struct DropInputs {
    const rm::crates::Catalogue* cat = nullptr;
    const rm::CratesRecord* rec = nullptr;
    std::string note, noteKey;
    std::int64_t armed = 0;  // the drop whose X was pressed once (again: scrapped)
    std::set<std::string> fresh;  // NEW on this visit (rm::crates::DropKey: "d<serial>"; the WARDROBE's visit marks them seen)
    seasonmenus::TextFn plain = seasonmenus::Same;
};

inline std::vector<shopshelf::Good> DropGoods(const DropInputs& in) {
    std::vector<shopshelf::Good> out;
    if (in.cat == nullptr || in.rec == nullptr) return out;
    const auto& plain = in.plain;
    const rm::crates::Catalogue& cat = *in.cat;
    // By the catalogue's guns; on each the one worn first, then the rarest, the newest first.
    for (const rm::crates::Gun& gun : cat.guns) {
        std::vector<const rm::CrateDrop*> drops;
        for (const rm::CrateDrop& d : in.rec->drops) {
            if (d.gun == gun.id && cat.FindFinish(d.finish) != nullptr) drops.push_back(&d);
        }
        const auto wornIt = in.rec->worn.find(gun.id);
        const std::int64_t worn = wornIt != in.rec->worn.end() ? wornIt->second : 0;
        std::stable_sort(drops.begin(), drops.end(), [&](const rm::CrateDrop* a, const rm::CrateDrop* b) {
            if ((a->serial == worn) != (b->serial == worn)) return a->serial == worn;
            const std::size_t ra = rm::RarityIndex(cat.FindFinish(a->finish)->rarity), rb = rm::RarityIndex(cat.FindFinish(b->finish)->rarity);
            if (ra != rb) return ra > rb;
            return a->serial > b->serial;
        });
        for (const rm::CrateDrop* d : drops) {
            const rm::crates::Finish& f = *cat.FindFinish(d->finish);
            const rm::crates::Crate* crate = cat.FindCrate(d->crate);
            shopshelf::Good g;
            g.item.key = kDropKey + std::to_string(d->serial);
            g.item.label = rm::crates::DropName(cat, *d);
            g.item.icon = "handgun";
            g.item.gameItem = gun.item;
            g.item.namedGun = PictureKey(gun.id, f.id, d->pattern, d->wear);
            g.item.color = RarityArgb(f.rarity);
            g.tab = shopshelf::kWardrobe;
            g.kind = "FINISHES";
            g.band = namelook::Caps(plain(gun.name));
            g.owned = true;
            g.equipped = d->serial == worn;
            g.fresh = in.fresh.count(rm::crates::DropKey(d->serial)) > 0;
            g.item.detail = g.equipped ? "WEARING" : Grade(f, d->pattern, d->wear);
            nativemenu::ShopShelf::Square& sq = g.square;
            sq.line = Grade(f, d->pattern, d->wear);
            sq.rarity = RarityArgb(f.rarity) & 0xFFFFFFu;
            if (g.equipped) sq.chip = "WEARING";
            sq.action = g.equipped ? "Take off" : "Wear";
            if (!g.equipped) sq.x = in.armed == d->serial ? "Scrap: sure?" : "Scrap";
            sq.who = RarityWord(f.rarity) + " gun finish" + (crate != nullptr ? ", from the " + plain(crate->name) : std::string());
            const std::int64_t scrap = rm::crates::ScrapValue(cat, *d);
            std::string help = (in.noteKey == g.item.key && !in.note.empty() ? in.note + "\n" : std::string()) + "GUN FINISH: your " + plain(gun.name) +
                               " in " + plain(f.name) + Placement(f, d->pattern, cat.patterns) + ", " + WearWords(d->wear) + ".";
            help += g.equipped ? "\nWearing it: A takes it off (the " + plain(gun.name) + "'s own look, or its season finish)."
                               : "\nA wears it on your " + plain(gun.name) + ", in place of the finish on it now.";
            help += "\nIn your runs from the next arena; your online partner sees it too.";
            if (!g.equipped) help += "\nX twice scraps it for " + rm::CreditsText(scrap) + ".";
            g.item.help = std::move(help);
            out.push_back(std::move(g));
        }
    }
    return out;
}

// ---- the WARDROBE's TAUNTS -----------------------------------------------------------------------------------------------------

struct TauntInputs {
    const rm::crates::Catalogue* cat = nullptr;
    rm::crates::TauntSet set{};     // as worn
    std::string clear;              // the stage clear's pick ("" own, kRandomPose, an id)
    int picked = 0;                 // the slot A puts a taunt in
    rm::StringSet owned;            // the taunts owned
    bool show = false;              // the unlocked package: every one
    std::set<std::string> fresh;    // NEW on this visit (keys)
    std::string note, noteKey;
    seasonmenus::TextFn plain = seasonmenus::Same;
};

/// A taunt's name as the menus show it ("OWN TAUNT" for the character's own; "" for none).
inline std::string TauntLabel(const rm::crates::Catalogue& cat, const std::string& id, const seasonmenus::TextFn& plain = seasonmenus::Same) {
    if (id.empty()) return std::string();
    if (id == rm::crates::kOwnTaunt) return "OWN TAUNT";
    if (id == rm::crates::kRandomPose) return "RANDOM FROM MY SET";
    const rm::crates::Pose* p = cat.FindPose(id);
    return p != nullptr ? namelook::Caps(plain(p->name)) : namelook::Caps(id);
}

/// The WARDROBE's TAUNTS: YOUR SET (a slot a square: A picks it, X empties it), AT THE STAGE CLEAR (A changes it: your own, RANDOM
/// FROM MY SET, each taunt owned), YOUR TAUNTS (OWN TAUNT and each owned: A puts it in the picked slot). The side panel draws the
/// set as the fight's wheel.
inline std::vector<shopshelf::Good> TauntGoods(const TauntInputs& in) {
    std::vector<shopshelf::Good> out;
    if (in.cat == nullptr) return out;
    const auto& plain = in.plain;
    const auto noteFor = [&](const std::string& key) { return in.noteKey == key && !in.note.empty() ? in.note + "\n" : std::string(); };
    std::vector<std::string> wheel;
    for (const std::string& t : in.set) wheel.push_back(TauntLabel(*in.cat, t, plain));
    const int top = rm::crates::TapSlot(in.set);
    const auto base = [&](const std::string& key, const std::string& band) {
        shopshelf::Good g;
        g.item.key = key;
        g.tab = shopshelf::kWardrobe;
        g.kind = kTauntsKind;
        g.band = band;
        g.owned = true;
        g.price = -1;
        g.item.price = -1;
        g.counted = false;
        g.fresh = in.fresh.count(key) > 0;
        g.square.wheel = wheel;
        return g;
    };
    for (int i = 0; i < rm::crates::kTauntSlots; ++i) {
        const std::string& id = in.set[static_cast<std::size_t>(i)];
        shopshelf::Good g = base(kTauntSlotKey + std::to_string(i), "YOUR SET");
        const rm::crates::Pose* pose = id.empty() || id == rm::crates::kOwnTaunt ? nullptr : in.cat->FindPose(id);
        g.item.label = id.empty() ? std::string("EMPTY") : TauntLabel(*in.cat, id, plain);
        g.item.icon = pose != nullptr ? pose->icon : id.empty() ? std::string("flag") : std::string("person");
        g.item.detail = rm::crates::SlotName(i);
        g.equipped = i == in.picked;
        nativemenu::ShopShelf::Square& sq = g.square;
        sq.line = rm::crates::SlotName(i);
        sq.who = i == top ? std::string("A tap plays it; the D-pad's ") + rm::crates::SlotName(i) + " on the wheel"
                          : std::string("The D-pad's ") + rm::crates::SlotName(i) + " on the wheel (hold the taunt)";
        sq.chip = i == in.picked ? "PICKED" : i == top ? "TAP" : "";
        sq.action = "Pick";
        sq.x = id.empty() ? std::string() : std::string("Empty");
        sq.wheelLit = i;
        if (pose != nullptr) sq.rarity = RarityArgb(pose->rarity) & 0xFFFFFFu;
        g.item.help = noteFor(g.item.key) + "Your set's " + rm::crates::SlotName(i) + ": " + (id.empty() ? std::string("empty") : TauntLabel(*in.cat, id, plain)) +
                      ".\nA picks this slot, then A on one of YOUR TAUNTS puts it here." + (id.empty() ? std::string() : "\nX empties it.") +
                      "\nIn a fight: tap the taunt (L3 + R3, or the taunt key) for the top one; hold it for the wheel, and the D-pad (or 1 to 4) picks.";
        out.push_back(std::move(g));
    }
    {
        shopshelf::Good g = base(kClearKey, "AT THE STAGE CLEAR");
        const std::string pick = in.clear.empty() ? std::string(rm::crates::kOwnTaunt) : in.clear;
        g.item.label = TauntLabel(*in.cat, pick, plain);
        const rm::crates::Pose* pose = in.cat->FindPose(pick);
        g.item.icon = pose != nullptr ? pose->icon : pick == rm::crates::kRandomPose ? std::string("dice") : std::string("person");
        g.item.detail = "STAGE CLEAR";
        nativemenu::ShopShelf::Square& sq = g.square;
        sq.line = "STAGE CLEAR";
        sq.who = "What you play as each arena ends";
        sq.action = "Change";
        g.item.help = noteFor(g.item.key) + "As each arena ends you play " + (pick == rm::crates::kOwnTaunt ? std::string("your character's own taunt")
                                                                            : pick == rm::crates::kRandomPose ? std::string("one of your set, drawn each arena")
                                                                                                              : TauntLabel(*in.cat, pick, plain)) +
                      ".\nA changes it: your own, RANDOM FROM MY SET, or each taunt you own.";
        out.push_back(std::move(g));
    }
    std::vector<std::string> ids = {rm::crates::kOwnTaunt};
    for (const rm::crates::Pose& p : in.cat->poses) {
        if (in.show || in.owned.count(p.id) > 0) ids.push_back(p.id);
    }
    for (const std::string& id : ids) {
        shopshelf::Good g = base(kTauntKey + id, "YOUR TAUNTS");
        g.fresh = g.fresh || in.fresh.count(id) > 0;  // a taunt's NEW is its id (rm::CratesRecord::unseen)
        const rm::crates::Pose* pose = in.cat->FindPose(id);
        g.item.label = TauntLabel(*in.cat, id, plain);
        g.item.icon = pose != nullptr ? pose->icon : std::string("person");
        int in_slot = -1;
        for (int i = 0; i < rm::crates::kTauntSlots; ++i)
            if (in.set[static_cast<std::size_t>(i)] == id) in_slot = i;
        g.equipped = in_slot >= 0;
        g.item.detail = in_slot >= 0 ? std::string("IN SET: ") + rm::crates::SlotName(in_slot) : std::string("TAUNT");
        nativemenu::ShopShelf::Square& sq = g.square;
        sq.line = pose != nullptr ? RarityWord(pose->rarity) : std::string("TAUNT");
        sq.who = pose == nullptr ? std::string("Your character's own taunt") : pose->from.empty() ? std::string("A taunt") : "From " + plain(pose->from);
        sq.chip = in_slot >= 0 ? std::string("IN SET: ") + rm::crates::SlotName(in_slot) : std::string();
        sq.action = std::string("Into ") + rm::crates::SlotName(in.picked);
        sq.wheelLit = in.picked;
        if (pose != nullptr) sq.rarity = RarityArgb(pose->rarity) & 0xFFFFFFu;
        g.item.help = noteFor(g.item.key) + (pose != nullptr && !pose->about.empty() ? plain(pose->about) + "\n" : std::string()) +
                      "A puts it in your set's " + rm::crates::SlotName(in.picked) + " (pick another slot in YOUR SET first)." +
                      (pose != nullptr ? "\nIt plays over your own taunt, about " + std::to_string(static_cast<int>(pose->seconds + 0.5f)) + " s." : std::string());
        out.push_back(std::move(g));
    }
    return out;
}

/// The WARDROBE's STAGE CLEAR slot (the Wardrobe out of the shop workshop, 2026-12-29): what plays as each arena ends, a square
/// each: OWN TAUNT, RANDOM FROM MY SET, then each taunt owned; A plays it there. `in.clear` the pick now ("" own).
inline std::vector<shopshelf::Good> ClearGoods(const TauntInputs& in) {
    std::vector<shopshelf::Good> out;
    if (in.cat == nullptr) return out;
    const auto& plain = in.plain;
    std::vector<std::string> ids = {rm::crates::kOwnTaunt, rm::crates::kRandomPose};
    for (const rm::crates::Pose& p : in.cat->poses) {
        if (in.show || in.owned.count(p.id) > 0) ids.push_back(p.id);
    }
    const std::string now = in.clear.empty() ? std::string(rm::crates::kOwnTaunt) : in.clear;
    for (const std::string& id : ids) {
        const rm::crates::Pose* pose = in.cat->FindPose(id);
        shopshelf::Good g;
        g.item.key = kClearPickKey + id;
        g.item.label = TauntLabel(*in.cat, id, plain);
        g.item.icon = pose != nullptr ? pose->icon : id == rm::crates::kRandomPose ? std::string("dice") : std::string("person");
        g.tab = shopshelf::kWardrobe;
        g.kind = kTauntsKind;
        g.owned = true;
        g.counted = false;  // the taunts are counted once, in YOUR TAUNTS (their NEW is there too)
        g.price = -1;
        g.item.price = -1;
        g.equipped = id == now;
        g.item.detail = g.equipped ? "WEARING" : "STAGE CLEAR";
        nativemenu::ShopShelf::Square& sq = g.square;
        sq.line = pose != nullptr ? RarityWord(pose->rarity) : std::string("STAGE CLEAR");
        sq.who = id == rm::crates::kOwnTaunt     ? std::string("Your character's own taunt")
                 : id == rm::crates::kRandomPose ? std::string("One of your set, drawn each arena")
                 : pose->from.empty()            ? std::string("A taunt")
                                                 : "From " + plain(pose->from);
        sq.action = g.equipped ? std::string() : std::string("Play it");
        if (pose != nullptr) sq.rarity = RarityArgb(pose->rarity) & 0xFFFFFFu;
        g.item.help = (in.noteKey == g.item.key && !in.note.empty() ? in.note + "\n" : std::string()) +
                      (g.equipped ? "What you play as each arena ends now." : "A: you play it as each arena ends.") +
                      (pose != nullptr ? "\nIt plays over your own taunt, about " + std::to_string(static_cast<int>(pose->seconds + 0.5f)) + " s." : std::string());
        out.push_back(std::move(g));
    }
    return out;
}

// ---- the crate's reel and what it gave ----------------------------------------------------------------------------------------

/// One of the crate's things as a card of its reel: a finish on its gun (its picture painted), a name look's icon. A drawn
/// finish (`pattern` > 0) says its wear and pattern under it.
inline nativemenu::Roulette::Card CardOf(const rm::crates::Catalogue& cat, const rm::crates::Entry& e, int pattern, int wear,
                                         const seasonmenus::TextFn& plain = seasonmenus::Same) {
    nativemenu::Roulette::Card card;
    card.argb = RarityArgb(e.rarity);
    if (e.look) {
        const rm::crates::Look* look = cat.FindLook(e.item);
        if (look == nullptr) return card;
        const rm::season::Item& it = look->item;
        card.icon = seasonmenus::ItemIcon(it);
        card.label = namelook::Caps(plain(it.kind == rm::season::Kind::Title ? it.text : it.name));
        card.sub = seasonmenus::LookWord(it);
        return card;
    }
    if (e.taunt) {
        const rm::crates::Pose* pose = cat.FindPose(e.item);
        if (pose == nullptr) return card;
        card.icon = pose->icon;
        card.label = namelook::Caps(plain(pose->name));
        card.sub = "TAUNT";
        return card;
    }
    const rm::crates::Finish* f = cat.FindFinish(e.finish);
    const rm::crates::Gun* gun = cat.FindGun(e.gun);
    if (f == nullptr || gun == nullptr) return card;
    card.gameItem = gun->item;
    card.namedGun = PictureKey(gun->id, f->id, pattern, wear);
    card.icon = "handgun";
    card.label = namelook::Caps(plain(f->name));
    card.sub = pattern > 0 ? Grade(*f, pattern, wear) : namelook::Caps(plain(gun->name));
    return card;
}

/// A lane of the reel: kCards cards drawn by the crate's odds (the same each time from `seed`), `draw` at kStop.
inline std::vector<nativemenu::Roulette::Card> Lane(const rm::crates::Catalogue& cat, const rm::crates::Crate& crate, const rm::crates::Draw& draw,
                                                    std::uint64_t seed, const seasonmenus::TextFn& plain = seasonmenus::Same) {
    std::vector<nativemenu::Roulette::Card> cards;
    const std::vector<rm::crates::Entry> contents = rm::crates::Contents(cat, crate);
    if (contents.empty()) return cards;
    const std::array<double, rm::crates::kRarities> chances = rm::crates::Chances(cat, crate);
    rm::Rng rng(seed);
    for (int i = 0; i < kCards; ++i) {
        if (i == kStop) {
            cards.push_back(CardOf(cat, draw.what, draw.pattern, draw.wear, plain));
            continue;
        }
        const std::size_t r = rng.WeightedIndex(chances);
        std::vector<const rm::crates::Entry*> of;
        for (const rm::crates::Entry& e : contents) {
            if (rm::RarityIndex(e.rarity) == r) of.push_back(&e);
        }
        const rm::crates::Entry& e = of.empty() ? contents[rng.Index(contents.size())] : *of[rng.Index(of.size())];
        cards.push_back(CardOf(cat, e, 0, 0, plain));
    }
    return cards;
}

/// The opening's reel: a lane a crate opened (OPEN 5: five, landing one after another), the crate's tile in the rank's place.
inline nativemenu::Roulette Wheel(const rm::crates::Catalogue& cat, const rm::crates::Crate& crate, const std::vector<rm::crates::Draw>& draws,
                                  std::uint32_t id, const seasonmenus::TextFn& plain = seasonmenus::Same) {
    nativemenu::Roulette r;
    if (draws.empty()) return r;
    r.id = id;
    r.crate = namelook::Caps(plain(crate.name));
    r.crateArgb = kCrateArgb;
    r.crateArt = ArtFor(crate);
    for (std::size_t k = 0; k < draws.size(); ++k) {
        std::vector<nativemenu::Roulette::Card> lane = Lane(cat, crate, draws[k], static_cast<std::uint64_t>(id) * 31u + k, plain);
        if (k == 0) {
            r.reel = std::move(lane);
            r.reelStop = kStop;
        } else {
            r.moreReels.push_back(std::move(lane));
            r.moreStops.push_back(kStop);
        }
    }
    return r;
}

struct OpenedInputs {
    const rm::crates::Catalogue* cat = nullptr;
    const rm::crates::Crate* crate = nullptr;
    std::vector<rm::crates::Draw> draws;
    std::vector<std::int64_t> drops;  // by draw: the drop's serial (0 a name look, or shown only)
    std::int64_t credits = 0;
    int free = 0;
    bool show = false;
    seasonmenus::TextFn plain = seasonmenus::Same;
};

/// What an opening gave, a row each (rarest first as drawn), then OPEN ANOTHER, OPEN FIVE and BACK.
inline std::vector<nativemenu::Item> OpenedItems(const OpenedInputs& in) {
    std::vector<nativemenu::Item> items;
    if (in.cat == nullptr || in.crate == nullptr) return items;
    const auto& plain = in.plain;
    const rm::crates::Catalogue& cat = *in.cat;
    for (std::size_t k = 0; k < in.draws.size(); ++k) {
        const rm::crates::Draw& d = in.draws[k];
        nativemenu::Item item;
        item.key = kWonKey + std::to_string(k);
        item.color = RarityArgb(d.what.rarity);
        item.detail = RarityWord(d.what.rarity);
        if (d.what.look) {
            const rm::crates::Look* look = cat.FindLook(d.what.item);
            if (look == nullptr) continue;
            const rm::season::Item& it = look->item;
            item.label = namelook::Caps(plain(it.kind == rm::season::Kind::Title ? it.text : it.name));
            item.icon = seasonmenus::ItemIcon(it);
            item.level = seasonmenus::LookWord(it);
            item.help = std::string(rm::season::KindLabel(it.kind)) + ": " + plain(it.kind == rm::season::Kind::Title ? it.text : it.name) +
                        (it.about.empty() ? std::string(".") : ". " + plain(it.about));
            item.help += in.show ? "\nShown only: the unlocked package keeps nothing." : "\nYours, in the WARDROBE, the same for every character.";
        } else if (d.what.taunt) {
            const rm::crates::Pose* pose = cat.FindPose(d.what.item);
            if (pose == nullptr) continue;
            item.label = namelook::Caps(plain(pose->name));
            item.icon = pose->icon;
            item.level = "TAUNT";
            item.help = "TAUNT" + (pose->from.empty() ? std::string() : " from " + plain(pose->from)) + (pose->about.empty() ? std::string(".") : ": " + plain(pose->about));
            item.help += in.show ? "\nShown only: the unlocked package keeps nothing."
                                 : "\nYours, in your set's first empty slot when it had one.\nA opens it in the WARDROBE's TAUNTS.";
        } else {
            const rm::crates::Finish* f = cat.FindFinish(d.what.finish);
            const rm::crates::Gun* gun = cat.FindGun(d.what.gun);
            if (f == nullptr || gun == nullptr) continue;
            item.label = namelook::Caps(plain(f->name)) + " " + namelook::Caps(plain(gun->name));
            item.icon = "handgun";
            item.gameItem = gun->item;
            item.namedGun = PictureKey(gun->id, f->id, d.pattern, d.wear);
            item.level = Grade(*f, d.pattern, d.wear);
            item.help = "GUN FINISH: your " + plain(gun->name) + " in " + plain(f->name) + Placement(*f, d.pattern, cat.patterns) + ", " + WearWords(d.wear) + ".";
            rm::CrateDrop drop;
            drop.crate = in.crate->id;
            item.help += in.show ? "\nShown only: the unlocked package keeps nothing."
                                 : "\nYours, in the WARDROBE (GUNS), where X twice scraps it for " + rm::CreditsText(rm::crates::ScrapValue(cat, drop)) + ".";
        }
        items.push_back(std::move(item));
    }
    const std::int64_t price = in.crate->price;
    const bool free = in.free > 0 && !in.show;
    nativemenu::Item again;
    again.key = kAgainKey;
    again.label = "OPEN ANOTHER";
    again.icon = ShopIcon(*in.crate);
    again.detail = free ? std::string("FREE") : CreditsWords(price);
    again.locked = !in.show && !free && in.credits < price;
    again.help = free ? "Your next crate is free (" + std::to_string(in.free) + " left)." : "Another " + plain(in.crate->name) + " for " + rm::CreditsText(price) + ".";
    if (again.locked) again.help += "\nShort by " + rm::CreditsText(price - in.credits) + ".";
    items.push_back(std::move(again));
    nativemenu::Item five;
    five.key = kFiveKey;
    five.label = "OPEN FIVE";
    five.icon = ShopIcon(*in.crate);
    const int freeFive = in.show ? 0 : std::min(in.free, 5);
    const std::int64_t fivePrice = price * (5 - freeFive);
    five.detail = fivePrice <= 0 || in.show ? std::string("FREE") : CreditsWords(fivePrice);
    five.locked = !in.show && in.credits < fivePrice;
    five.help = "Five at once, their reels one under another, for " + rm::CreditsText(price * 5) + (freeFive > 0 ? " (your " + std::to_string(freeFive) + " free first)." : ".");
    if (five.locked) five.help += "\nShort by " + rm::CreditsText(fivePrice - in.credits) + ".";
    items.push_back(std::move(five));
    nativemenu::Item back;
    back.key = kBackKey;
    back.label = "BACK TO THE SHOP";
    back.icon = "flag";
    back.help = "The SHOP's LOOKS. What you got is in the WARDROBE.";
    items.push_back(std::move(back));
    return items;
}

}  // namespace rmre5::cratemenus
