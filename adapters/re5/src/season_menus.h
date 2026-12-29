#pragma once

// The Season Shop in the Rogue menus (desk card online-shop; the user's answers on the Season Shop and VIP workshop,
// 2026-12-10, https://claude.ai/artifact/RkMDGXrCAe7ELgMxb55ebY): the SHOP's SEASON tab (the whole catalogue, this week's
// three contracts above it), its WARDROBE tab (one of each kind worn, the same for every character), the profile card's
// lines, the supporters in CREDITS and MOD SETTINGS' TAG and STEAM LINK rows. BOUNTY lives on the leaderboards' server
// (server/supabase/SEASON.md); these build what the menus show from its last answer (rm/season.h).
// The Season Shop Rework (desk card seasonal-shop, the user's answers 2026-12-11, https://claude.ai/artifact/J4p9zLjrKtm5DHpriR4p6h):
// the gun finishes in a FINISHES tab (the Credits SHOP has its own GUNS), each tile's border in its price's rarity colour, a
// drop's items NEW for 14 days (a later drop's locked until its day), X pins a tile as the goal (a bar under it fills as the
// BOUNTY comes in), and X gives only inside Y's try-on. The WARDROBE wears one finish a gun.

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "name_look.h"
#include "native_menu.h"
#include "rm/season.h"

namespace rmre5::seasonmenus {

inline constexpr const char* kSeasonTab = "SEASON";
inline constexpr const char* kWardrobeTab = "WARDROBE";
inline constexpr const char* kFinishTab = "FINISHES";
/// The SHOP's tabs the season's rows are in.
inline bool SeasonTab(const std::string& category) { return category == kSeasonTab || category == kFinishTab || category == kWardrobeTab; }
/// A finish tile's picture (gunlooks: the player's own picture of the gun, painted): "finish:<item>".
inline std::string FinishPictureKey(const std::string& item) { return "finish:" + item; }
inline constexpr const char* kItemKey = "season/";     // a SEASON tile: "season/<item>"
inline constexpr const char* kContractKey = "contract/";
inline constexpr const char* kWearKey = "wear/";       // a WARDROBE row: "wear/<item>"
// The BANNERS band's square while no banner is had (q3 C, "Only the ones you have": NO BANNER YET); A does nothing.
inline constexpr const char* kNoBannerKey = "wear/-no-banner";

using TextFn = std::function<std::string(const std::string&)>;
inline std::string Same(const std::string& s) { return s; }

/// The item a SEASON or WARDROBE row is of ("" for any other row).
inline std::string ItemOfKey(const std::string& key) {
    if (key.rfind(kItemKey, 0) == 0) return key.substr(std::string(kItemKey).size());
    if (key.rfind(kWearKey, 0) == 0) return key.substr(std::string(kWearKey).size());
    return {};
}

/// "1,500,000 BOUNTY".
inline std::string BountyText(std::int64_t amount) { return rm::season::Amount(amount) + " BOUNTY"; }

/// An item's icon in the SHOP (a badge's own; the others by their kind).
inline std::string ItemIcon(const rm::season::Item& item) {
    using rm::season::Kind;
    switch (item.kind) {
        case Kind::Badge: return item.icon;
        case Kind::Plate: return "badge";
        case Kind::Title: return "medal";
        case Kind::Colour: return "flash";
        case Kind::Album: return "star";
        case Kind::Set: return "crown";
        case Kind::Finish: return "handgun";
    }
    return "star";
}

/// An item's colour on its row (0xAARRGGBB; 0 the row's own).
inline std::uint32_t ItemColour(const rm::season::Item& item) {
    using rm::season::Kind;
    std::uint32_t rgb = 0;
    switch (item.kind) {
        case Kind::Badge: rgb = item.tint; break;
        case Kind::Colour: rgb = item.color; break;
        case Kind::Plate: rgb = item.line; break;
        case Kind::Set: rgb = 0xFFC74D; break;
        case Kind::Title: rgb = namelook::TitleInk(item.metal); break;  // an achievement's: its metal
        default: break;
    }
    return rgb != 0 ? 0xFF000000u | rgb : 0u;
}

/// A look's word on its WARDROBE square and row: "TITLE", "PLATE", "BANNER" (a plate with a picture), "BADGE", "EMBLEM"
/// (a badge with a picture), "NAME COLOUR"; "" any other kind.
inline std::string LookWord(const rm::season::Item& item) {
    using rm::season::Kind;
    switch (item.kind) {
        case Kind::Title: return "TITLE";
        case Kind::Plate: return item.picture.empty() ? "PLATE" : "BANNER";
        case Kind::Badge: return item.picture.empty() ? "BADGE" : "EMBLEM";
        case Kind::Colour: return "NAME COLOUR";
        default: return {};
    }
}

struct ShopInputs {
    const rm::season::Catalogue* catalogue = nullptr;
    const rm::season::State* state = nullptr;  // the server's last answer (none: not had one yet)
    std::string status;                        // why there is none, or "" ("ASKING THE SERVER...")
    bool fresh = false;                        // the state is this session's (else the last one seen, offline)
    std::string now;                           // ISO 8601 UTC, for the days left
    std::string name;                          // the player's name on the boards
    rm::season::Look tried;                    // Y's try-on: what is tried on over the look worn
    bool tryOn = false;                        // Y's larger try-on shown
    std::string partnerName, partnerPlayer;       // X gives the cursor's item to them (qp-gift; "" no partner known)
    std::string note, noteKey;                 // the last press's outcome and the row it is about
    std::string goal;                          // X's pinned goal (an item; "" none)
    // Developer mode: the WARDROBE lists every gun finish, worn on this PC without buying it (the partner sees it too), so a
    // finish can be tried in a run and online before anyone owns one.
    bool developer = false;
    std::vector<std::string> devFinishes;      // the ones worn so
    // The achievements' looks (rm/achievement_looks.h; the Achievement Looks workshop, 2026-12-12): the ones the PC's
    // achievements gave (and in developer mode every other one, DEV), with the season's in the WARDROBE, in and out of a
    // season (the user's picks: one WARDROBE, slot by slot; it lists only what you have).
    struct AchievementLook {
        std::string item;
        std::string from;                      // "Majini Hunter III", "Chris Master"
        bool dev = false;                      // not earned: developer mode wears it
        bool crate = false;                    // a Credits crate's name look (rm/crates.h): this PC's only, never on the boards
        std::uint32_t rarity = 0;              // a crate's look: its rarity's border (0xRRGGBB; 0 none)
    };
    std::vector<AchievementLook> achLooks;
    rm::season::Look pcWorn;                   // the achievements' looks worn, by slot (over the season's)
    std::set<std::string> newLooks;            // the WARDROBE's NEW this visit (qp-new)
};

struct ShopParts {
    std::vector<nativemenu::Item> items;  // the SEASON tab, the FINISHES tab, then the WARDROBE tab
    std::vector<rm::season::Look> looks;  // by item: the name wearing it (Plain: not a look)
    std::vector<std::int64_t> prices;     // by item: its price in BOUNTY (-1 none)
    std::vector<bool> gifts;              // by item: X gives it to the last partner (a set can't be given)
    std::vector<std::uint32_t> rarity;    // by item: its border's rarity colour (0xRRGGBB; 0 none)
    std::vector<float> goals;             // by item: the pinned goal's share saved, 0..1 (-1: not the goal)
    std::vector<bool> pins;               // by item: X pins it as the goal
    std::vector<std::string> kinds;       // by item: its kind as the SHOP shelf's filters name it ("BACKGROUNDS"; "" a contract or a note)
    std::vector<std::string> lines;       // by item: its square's word ("BANNER"; "" the kind's)
    std::vector<std::string> bands;       // by item: its band inside its filter (WardrobeBand: "BANNERS", "PLATES"; "" none)
};

/// A kind as the SHOP shelf's SEASON and WARDROBE filters name it (the Shop Rework, 2026-12-12: "SEASON by kind (FINISHES,
/// PLATES, TITLES...)").
inline const char* KindFilter(rm::season::Kind kind) {
    using rm::season::Kind;
    switch (kind) {
        case Kind::Finish: return "FINISHES";
        case Kind::Plate: return "BACKGROUNDS";  // plates and banners (the WARDROBE bands them: WardrobeBand)
        case Kind::Title: return "TITLES";
        case Kind::Badge: return "ICONS";        // badges and emblems
        case Kind::Colour: return "COLOURS";
        case Kind::Album: return "ALBUMS";
        case Kind::Set: return "SETS";
    }
    return "";
}

/// A WARDROBE row's band inside its filter (the user, 2026-12-14, the Enemy issues workshop: "Wardrobe has no banner
/// section", q2 C "Banners first, inside Backgrounds"): BACKGROUNDS shows BANNERS (a plate with a picture) first, then PLATES,
/// as PERKS splits its sections. "" no band.
inline std::string WardrobeBand(const rm::season::Item& item) {
    if (item.kind != rm::season::Kind::Plate) return {};
    return item.picture.empty() ? "PLATES" : "BANNERS";
}

namespace detail {

inline std::string DaysWords(int days) {
    if (days < 0) return {};
    if (days == 0) return "today";
    return days == 1 ? std::string("in 1 day") : "in " + std::to_string(days) + " days";
}

// A finish's words: "M92F", "Gold".
inline std::string GunName(const rm::season::Catalogue& cat, const rm::season::Item& item) {
    const rm::season::GunDef* gun = cat.FindGun(item.gun);
    return gun != nullptr ? gun->name : item.gun;
}

inline bool Has(const std::vector<std::string>& list, const std::string& id) { return std::find(list.begin(), list.end(), id) != list.end(); }

}  // namespace detail

/// The SEASON tab's rows (this week's contracts, then every item on sale but the gun finishes), the FINISHES tab's (the gun
/// finishes on sale, a later drop's locked until its day) and the WARDROBE tab's (what is owned, a row each, its slot's item
/// marked WEARING; one finish a gun). With no season known: one row saying why (and, in developer mode, the finishes to wear).
inline ShopParts SeasonShopItems(const ShopInputs& in, const TextFn& plain = Same) {
    using rm::season::Kind;
    ShopParts parts;
    struct Extra {
        rm::season::Look look;
        std::int64_t price = -1;
        bool gift = false;
        std::uint32_t rarity = 0;
        float goal = -1.0f;
        bool pin = false;
        std::string kind;
        std::string line;
        std::string band;
    };
    int bannerRows = 0;  // the BANNERS band's rows so far
    const auto push = [&](nativemenu::Item item, Extra extra = {}) {
        if (extra.band == "BANNERS") ++bannerRows;
        parts.bands.push_back(std::move(extra.band));
        parts.items.push_back(std::move(item));
        parts.looks.push_back(std::move(extra.look));
        parts.prices.push_back(extra.price);
        parts.gifts.push_back(extra.gift);
        parts.rarity.push_back(extra.rarity);
        parts.goals.push_back(extra.goal);
        parts.pins.push_back(extra.pin);
        parts.kinds.push_back(std::move(extra.kind));
        parts.lines.push_back(std::move(extra.line));
    };
    // The achievements' looks of one slot (all four with `slot` none), worn over `base` in the previews.
    const auto slotOf = [](const rm::season::Look& l, Kind k) -> const std::string& {
        return k == Kind::Plate ? l.plate : k == Kind::Title ? l.title : k == Kind::Badge ? l.badge : l.colour;
    };
    const auto achRows = [&](const rm::season::Catalogue& cat, const rm::season::Look& base, std::optional<Kind> only) {
        bool any = false;
        for (const ShopInputs::AchievementLook& a : in.achLooks) {
            const rm::season::Item* it = cat.Find(a.item);
            if (it == nullptr || (only && it->kind != *only)) continue;
            any = true;
            const bool wearing = slotOf(in.pcWorn, it->kind) == a.item;
            const std::string key = kWearKey + a.item;
            const std::string word = LookWord(*it);
            nativemenu::Item item;
            item.key = key;
            item.category = kWardrobeTab;
            item.label = namelook::Caps(plain(it->kind == Kind::Title ? it->text : it->name));
            item.icon = ItemIcon(*it);
            item.color = ItemColour(*it);
            item.detail = wearing ? "WEARING" : a.dev ? "DEV" : word;
            item.badge = in.newLooks.count(a.item) ? "NEW" : std::string();
            const std::string noteLine = in.noteKey == key && !in.note.empty() ? in.note + "\n" : std::string();
            item.help = noteLine + word + ", from " + plain(a.from) + "." +
                        (wearing ? "\nWearing it: press to take it off." : "\nPress to wear it, in place of the one worn now.") +
                        (a.crate ? std::string("\nThe lobby, Browse Hosts, your partner's HUD and the run's end\nshow it (the boards show the season's and the achievements').")
                                 : std::string("\nEveryone sees it: the boards, the lobby, Browse Hosts,\nyour partner's HUD and the run's end."));
            if (a.dev) item.help += "\nDEVELOPER MODE: worn without earning it (the boards show it only here).";
            Extra extra;
            extra.rarity = a.rarity;
            extra.look = wearing ? base : namelook::Wearing(cat, base, a.item);
            extra.kind = KindFilter(it->kind);
            extra.line = word;
            extra.band = WardrobeBand(*it);
            push(std::move(item), std::move(extra));
        }
        return any;
    };
    // BACKGROUNDS' BANNERS band with none had: its square says so (not counted as a row of the WARDROBE's).
    const auto noBanner = [&](const rm::season::Look& base) {
        if (bannerRows > 0) return;
        nativemenu::Item item;
        item.key = kNoBannerKey;
        item.category = kWardrobeTab;
        item.label = "NO BANNER YET";
        item.icon = "badge";
        item.locked = true;
        item.help = "Banners are achievements': a picture of your game behind your name.\nEarn one and it shows here, first in BACKGROUNDS.";
        Extra extra;
        extra.look = base;
        extra.kind = KindFilter(Kind::Plate);
        extra.line = "BANNER";
        extra.band = "BANNERS";
        push(std::move(item), std::move(extra));
    };
    const rm::season::State* s = in.state;
    const bool inSeason = in.catalogue != nullptr && s != nullptr && s->in_season;
    // The WARDROBE's gun finishes: the owned ones, and every one in developer mode (worn on this PC alone).
    const auto finishRows = [&](const rm::season::Catalogue& cat) {
        bool any = false;
        for (const rm::season::GunDef& gun : cat.guns) {
            for (const rm::season::Item& it : cat.items) {
                if (it.kind != Kind::Finish || it.gun != gun.id) continue;
                const bool owned = inSeason && s->Owns(it.id);
                if (!owned && !in.developer) continue;
                any = true;
                const bool dev = !owned;
                const bool wearing = dev ? detail::Has(in.devFinishes, it.id) : detail::Has(s->look.finishes, it.id) || detail::Has(in.devFinishes, it.id);
                const std::string key = kWearKey + it.id;
                nativemenu::Item item;
                item.key = key;
                item.category = kWardrobeTab;
                item.label = namelook::Caps(plain(it.name));
                item.icon = ItemIcon(it);
                item.gameItem = gun.item;
                item.namedGun = FinishPictureKey(it.id);
                item.detail = wearing ? "WEARING" : dev ? "DEV" : namelook::Caps(plain(gun.name));
                std::string via;
                if (owned) {
                    for (const rm::season::Owned& o : s->owned)
                        if (o.item == it.id) via = o.via;
                }
                const std::string noteLine = in.noteKey == key && !in.note.empty() ? in.note + "\n" : std::string();
                item.help = noteLine + "GUN FINISH: your " + plain(gun.name) + " in " + plain(cat.FindFinish(it.finish) ? cat.FindFinish(it.finish)->name : it.finish) +
                            (via == "gift" ? ", a gift." : via == "earned" ? ", earned." : ".") +
                            (wearing ? "\nWearing it: press to take it off (the " + plain(gun.name) + "'s own look again)."
                                     : "\nPress to wear it, in place of the " + plain(gun.name) + "'s finish worn now.") +
                            "\nIn your runs from the next arena; your online partner sees it too.";
                if (dev) item.help += "\nDEVELOPER MODE: worn on this PC without buying it.";
                Extra extra;
                extra.kind = KindFilter(Kind::Finish);
                push(std::move(item), std::move(extra));
            }
        }
        return any;
    };
    if (!inSeason) {
        nativemenu::Item item;
        item.key = "season/none";
        item.category = kSeasonTab;
        item.icon = "clock";
        item.locked = true;
        if (in.catalogue == nullptr) {
            item.label = "NO SEASON";
            item.help = "configs\\season.json is missing or broken in this install.";
        } else if (s == nullptr) {
            item.label = in.status.empty() ? "ASKING THE SERVER" : in.status;
            item.help = "Your BOUNTY and the season's shop are kept on the leaderboards' server.\nThey show here once it answers.";
        } else {
            item.label = "BETWEEN SEASONS";
            item.help = "The next season's shop opens when it starts.\nYour LIFETIME BOUNTY: " + BountyText(s->lifetime) + ".";
        }
        push(std::move(item));
        if (in.catalogue != nullptr) {
            // The achievements' looks are this PC's: worn between seasons and without the server too.
            achRows(*in.catalogue, in.pcWorn, std::nullopt);
            noBanner(in.pcWorn);
            if (in.developer) finishRows(*in.catalogue);
        }
        return parts;
    }
    const rm::season::Catalogue& cat = *in.catalogue;
    const std::string season = rm::season::SeasonLine(*s, in.now);
    const std::string stale = in.fresh ? std::string() : "\n(Offline: the last balance the server gave.)";
    const std::string wallet = "You have " + BountyText(s->balance) + "." +
                               (s->held > 0 ? " " + BountyText(s->held) + " waits for a review." : std::string()) + stale;
    const auto noteFor = [&](const std::string& key) { return in.noteKey == key && !in.note.empty() ? in.note + "\n" : std::string(); };

    // This week's contracts (src-contracts: "use"): three goals, the same for everyone; easy, medium and hard.
    const std::string weekEnds = detail::DaysWords(rm::season::DaysLeft(s->week_ends, in.now));
    for (const rm::season::Goal& goal : s->goals) {
        nativemenu::Item item;
        item.key = kContractKey + std::to_string(goal.slot);
        item.category = kSeasonTab;
        item.label = "CONTRACT: " + namelook::Caps(plain(goal.text));
        item.icon = goal.done ? "medal" : "flag";
        item.detail = goal.done ? "DONE" : rm::season::Amount(std::min(goal.progress, goal.target), true) + " / " + rm::season::Amount(goal.target, true);
        item.locked = true;
        item.color = goal.done ? 0xFFA6D46Fu : 0u;
        item.help = "This week's " + (goal.tier.empty() ? std::string() : goal.tier + " ") + "contract: " + plain(goal.text) + ".\nIt pays " +
                    BountyText(goal.reward) + " once" + (goal.done ? ": done, paid." : ", the moment a run meets it.") +
                    (weekEnds.empty() ? std::string() : "\nNew contracts " + weekEnds + ".");
        push(std::move(item));
    }

    // Every item on sale, in the server's order (layout "catalogue": the whole season's shop at once); the gun finishes in
    // their own tab.
    for (const rm::season::ShopRow& row : s->shop) {
        const rm::season::Item* it = cat.Find(row.item);
        if (it == nullptr) continue;  // a newer catalogue's item this install can't draw
        const bool finish = it->kind == Kind::Finish;
        const std::string key = kItemKey + row.item;
        const bool owned = s->Owns(row.item);
        const bool soon = !rm::season::OnSale(row.from, in.now);
        const bool isGoal = !in.goal.empty() && in.goal == row.item && !owned;
        nativemenu::Item item;
        item.key = key;
        item.category = finish ? kFinishTab : kSeasonTab;
        item.label = namelook::Caps(plain(it->name));
        item.icon = ItemIcon(*it);
        item.color = ItemColour(*it);
        item.detail = owned ? "OWNED" : soon ? "FROM " + rm::season::DayMonth(row.from) : rm::season::Amount(row.price, true);
        item.locked = owned || soon || row.price > s->balance;
        item.badge = isGoal ? "GOAL" : rm::season::IsNew(row.from, in.now) ? "NEW" : "";
        std::string help = noteFor(key);
        if (finish) {
            const rm::season::FinishDef* look = cat.FindFinish(it->finish);
            const std::string gun = detail::GunName(cat, *it);
            item.gameItem = cat.FindGun(it->gun) ? cat.FindGun(it->gun)->item : 0;
            item.namedGun = FinishPictureKey(row.item);
            item.color = look != nullptr ? 0xFF000000u | look->menu : 0u;
            help += "GUN FINISH: your " + plain(gun) + " in " + plain(look != nullptr ? look->name : it->finish) +
                    ", in your runs, made from your own game's gun. Your online partner sees it too.\nOne finish a gun: wear it from the WARDROBE.";
        } else {
            help += std::string(rm::season::KindLabel(it->kind)) + (it->about.empty() ? std::string(".") : ": " + plain(it->about));
        }
        if (it->kind == Kind::Title) help += "\n\"" + plain(it->text) + "\" under your name.";
        if (soon) help += "\nOn sale from " + rm::season::DayMonth(row.from) + ": the season's next drop.";
        else if (rm::season::IsNew(row.from, in.now)) help += "\nNEW: this drop came out on " + rm::season::DayMonth(row.from) + ".";
        help += "\n" + season + ". Its items never come back once it ends.";
        if (owned) {
            help += it->kind == Kind::Set ? "\nYours: its pieces are in the WARDROBE. A opens it." : "\nYours: A opens it in the WARDROBE, to wear it.";
        } else {
            help += "\n" + wallet;
            if (row.price > s->balance) help += "\nShort by " + BountyText(row.price - s->balance) + ".";
            if (!s->linked) help += "\nBuying needs your Steam account linked (MOD SETTINGS).";
            help += isGoal ? "\nYour goal: X unpins it." : "\nX: set it as your goal (a bar fills after each run).";
        }
        const bool gift = !in.partnerPlayer.empty() && it->kind != Kind::Set && !soon;
        help += gift ? "\nY, then X: give it to " + plain(in.partnerName) + " (your last partner)." : std::string();
        item.help = std::move(help);
        Extra extra;
        extra.price = owned ? -1 : row.price;
        extra.gift = gift;
        extra.rarity = rm::season::RarityColour(row.price);
        extra.pin = !owned && row.price > 0;
        extra.kind = KindFilter(it->kind);
        if (isGoal) extra.goal = row.price > 0 ? static_cast<float>(std::clamp(static_cast<double>(s->balance) / static_cast<double>(row.price), 0.0, 1.0)) : 1.0f;
        if (!finish) {
            // The try-on: the look worn, what Y tried on over it, then this item.
            rm::season::Look look = s->look;
            for (const std::string& tried : {in.tried.plate, in.tried.title, in.tried.badge, in.tried.colour})
                if (!tried.empty()) look = namelook::Wearing(cat, look, tried);
            extra.look = namelook::Wearing(cat, look, row.item);
        }
        push(std::move(item), std::move(extra));
    }

    // The WARDROBE: what the wallet owns and the achievements gave, by slot (one of each worn, the same for every character;
    // an achievement's worn over the season's), then the gun finishes.
    bool any = false;
    rm::season::Look shown = s->look;
    for (const Kind slot : {Kind::Plate, Kind::Title, Kind::Badge, Kind::Colour})
        if (!slotOf(in.pcWorn, slot).empty()) shown = namelook::Wearing(cat, shown, slotOf(in.pcWorn, slot));
    for (const Kind slot : {Kind::Plate, Kind::Title, Kind::Badge, Kind::Colour}) {
        for (const rm::season::Owned& o : s->owned) {
            const rm::season::Item* it = cat.Find(o.item);
            if (it == nullptr || it->kind != slot) continue;
            any = true;
            const std::string worn = slot == Kind::Plate ? s->look.plate : slot == Kind::Title ? s->look.title : slot == Kind::Badge ? s->look.badge : s->look.colour;
            const bool wearing = worn == o.item && slotOf(in.pcWorn, slot).empty();
            const std::string key = kWearKey + o.item;
            nativemenu::Item item;
            item.key = key;
            item.category = kWardrobeTab;
            item.label = namelook::Caps(plain(it->name));
            item.icon = ItemIcon(*it);
            item.color = ItemColour(*it);
            item.badge = in.newLooks.count(o.item) ? "NEW" : std::string();
            item.detail = wearing ? "WEARING" : LookWord(*it);
            item.help = noteFor(key) + std::string(rm::season::KindLabel(slot)) +
                        (o.via == "gift"          ? ", a gift."
                         : o.via == "set"         ? ", from the summit set."
                         : o.via == "achievement" ? ", an achievement's: only achievements give it."
                         : o.via == "event"       ? ", the holiday event's: only its missions give it."
                                                  : ".") +
                        (wearing ? "\nWearing it: press to take it off." : "\nPress to wear it, in place of the one worn now.") +
                        "\nEveryone sees it: the boards, the lobby, Browse Hosts,\nyour partner's HUD and the run's end.";
            rm::season::Look look = shown;
            if (!wearing) look = namelook::Wearing(cat, look, o.item);
            Extra extra;
            extra.look = std::move(look);
            extra.kind = KindFilter(slot);
            extra.line = LookWord(*it);
            extra.band = WardrobeBand(*it);
            push(std::move(item), std::move(extra));
        }
        any = achRows(cat, shown, slot) || any;
        if (slot == Kind::Plate) noBanner(shown);
    }
    any = finishRows(cat) || any;
    if (!any) {
        nativemenu::Item item;
        item.key = "wear/none";
        item.category = kWardrobeTab;
        item.label = "NOTHING YET";
        item.icon = "person";
        item.locked = true;
        item.help = "What you buy in the SEASON and FINISHES tabs and what your achievements give is kept here, a row each.\nWear one background, title, icon and name colour,\nthe same for every character, and one finish a gun.";
        Extra extra;
        extra.look = shown;
        push(std::move(item), std::move(extra));
    }
    return parts;
}

/// The profile card's lines (flex-profile; qp-history: a mark for each season played, its summit owned).
inline std::string LifetimeLine(const rm::season::ProfileCard& p) { return "LIFETIME " + BountyText(p.lifetime); }
inline std::vector<std::string> SeasonMarks(const rm::season::ProfileCard& p) {
    std::vector<std::string> marks;
    for (const rm::season::SeasonEntry& e : p.seasons) {
        std::string mark = namelook::Caps(e.name);
        if (e.year > 0) mark += " " + std::to_string(e.year);
        if (e.summit) mark += "  SUMMIT";
        marks.push_back(std::move(mark));
    }
    return marks;
}

/// CREDITS' SUPPORTERS (vip-rules "thanks": a name and its metal, nothing sold): a row each, after the rest; `first` the
/// row number its keys start at ("line/<n>", as CREDITS' other rows).
inline std::vector<nativemenu::Item> SupporterItems(const std::vector<rm::season::Supporter>& supporters, const rm::season::Catalogue* catalogue,
                                                    std::size_t first, const TextFn& plain = Same) {
    std::vector<nativemenu::Item> items;
    for (const rm::season::Supporter& s : supporters) {
        nativemenu::Item item;
        item.key = "line/" + std::to_string(first + items.size());
        item.label = namelook::Caps(plain(s.name));
        const rm::season::Tier* tier = catalogue != nullptr ? catalogue->FindTier(s.tier) : nullptr;
        item.detail = tier != nullptr ? namelook::Caps(tier->name) + " SUPPORTER" : std::string("SUPPORTER");
        if (tier != nullptr && tier->colors.size() >= 2) item.color = 0xFF000000u | tier->colors[1];
        item.icon = "medal";
        item.help = plain(s.name) + " supports Rogue Mercenaries. Thank you.\nSupporting is a thank-you only: it buys nothing in the mod.";
        items.push_back(std::move(item));
    }
    return items;
}

/// MOD SETTINGS' SEASON TAG row: the tag a supporter writes in their Ko-fi message (vip-link "tag").
inline nativemenu::Item TagRow(const rm::season::State* s, const std::string& status) {
    nativemenu::Item item;
    item.key = "season/tag";
    item.icon = "badge";
    const bool known = s != nullptr && !s->tag.empty();
    item.label = "SEASON TAG   " + (known ? s->tag : std::string("-"));
    item.locked = !known;
    item.help = known ? "Your tag on the Season Shop's server. Press to copy it.\nSupporting the mod on Ko-fi? Write it in your message\nand your name gets its metal."
                      : (status.empty() ? std::string("Given by the leaderboards' server the first time it answers.") : status);
    if (s != nullptr) item.help += "\nYour BOUNTY: " + BountyText(s->balance) + " this season, " + BountyText(s->lifetime) + " in all.";
    return item;
}

/// MOD SETTINGS' STEAM LINK row: one wallet for every PC and Deck with that Steam account (identity "steam").
inline nativemenu::Item SteamLinkRow(const rm::season::State* s) {
    nativemenu::Item item;
    item.key = "season/link";
    item.icon = "key";
    const bool linked = s != nullptr && s->linked;
    item.label = std::string("STEAM LINK   ") + (s == nullptr ? "-" : linked ? "LINKED" : "NOT LINKED");
    item.locked = s == nullptr || linked;
    item.help = linked ? "This install's BOUNTY and items are your Steam account's:\nyour other PCs and your Deck share them once linked too."
                       : "Links your season wallet to your Steam account, so a PC\nand a Deck share one. Buying and gifting need it.\nPress for its QR code and address (Steam's own sign-in).";
    return item;
}

namespace detail {

inline std::string Ordinal(std::int64_t n) {
    const std::int64_t tens = n % 100;
    const char* suffix = tens >= 11 && tens <= 13 ? "TH" : n % 10 == 1 ? "ST" : n % 10 == 2 ? "ND" : n % 10 == 3 ? "RD" : "TH";
    return std::to_string(n) + suffix;
}

}  // namespace detail

/// One of LEADERBOARDS' season boards as last answered.
struct SeasonBoardInput {
    const std::vector<rm::season::BoardRow>* rows = nullptr;  // none: not answered yet
    std::string error;                                        // why it did not load ("" it did, or it is loading)
};

inline constexpr const char* kSeasonBoardTitle = "SEASON";
inline constexpr const char* kLifetimeBoardTitle = "LIFETIME";
inline constexpr const char* kAchievementsBoardTitle = "ACHIEVEMENTS";
// The season's boards after the others: this season's BOUNTY, every season's, and ACHIEVEMENTS (the points of the
// server-checked achievements alone: desk card achievements, the user's pick "an ACHIEVEMENTS board"; the workshop: "the
// board can only count the server-checked ones").
inline constexpr int kSeasonBoards = 3;
inline constexpr const char* kSeasonBoardKinds[kSeasonBoards] = {"season", "lifetime", "achievements"};
inline constexpr int kSeasonAchievementsBoard = 2;

/// LEADERBOARDS' three season boards after the others (qp-board): this season's top BOUNTY, LIFETIME's and ACHIEVEMENTS'
/// points, tabs `first` to `first` + 2; a row each ("lb/<tab>/<player>", as the other boards' rows), BOUNTY (or POINTS)
/// in the score column. `look` gives a row's player's look (none: plain).
inline void AddSeasonBoards(std::vector<nativemenu::Item>& items, nativemenu::BoardTable& table, int first,
                            const std::array<SeasonBoardInput, kSeasonBoards>& boards, const rm::season::State* state, const std::string& now,
                            const std::string& me, const TextFn& plain = Same,
                            const std::function<std::shared_ptr<const namelook::Look>(const std::string&)>& look = {}) {
    for (int k = 0; k < kSeasonBoards; ++k) {
        const SeasonBoardInput& b = boards[static_cast<std::size_t>(k)];
        const int tabIndex = first + k;
        const bool points = k == 2;  // ACHIEVEMENTS: points, not BOUNTY
        const auto amount = [&](std::int64_t n) { return points ? rm::season::Amount(n) + " POINTS" : BountyText(n); };
        const std::string title = k == 0 ? kSeasonBoardTitle : k == 1 ? kLifetimeBoardTitle : kAchievementsBoardTitle;
        const std::string key = "lb/" + std::to_string(tabIndex);
        nativemenu::BoardTable::Tab t;
        t.title = title;
        if (k == 0) t.info.push_back(state != nullptr ? rm::season::SeasonLine(*state, now) : std::string("THIS SEASON'S BOUNTY"));
        else if (k == 1) t.info.push_back("EVERY SEASON'S BOUNTY");
        else t.info.push_back("THE SERVER-CHECKED ACHIEVEMENTS' POINTS");
        t.info.push_back(points ? "POINTS: bronze 10, silver 25, gold 50, platinum 100" : "BOUNTY: what the runs on the boards paid");
        const rm::season::BoardRow* mine = nullptr;
        if (b.rows != nullptr) {
            for (const auto& r : *b.rows)
                if (r.mine || (!me.empty() && r.player == me)) mine = &r;
            t.count = std::to_string(b.rows->size()) + (b.rows->size() == 1 ? " PLAYER" : " PLAYERS");
        } else {
            t.count = b.error.empty() ? "LOADING" : "NO ANSWER";
            t.status = t.count;
        }
        if (mine != nullptr) {
            t.youTitle = "YOU, " + detail::Ordinal(mine->place);
            t.youLine = amount(mine->amount) + ".";
        } else if (b.rows != nullptr) {
            t.youTitle = "YOU";
            t.youSub = "not on this board";
            t.youLine = points ? "LADDER, EVENTS and Beat the Developer count here: the server checks them."
                               : "Every run the boards take pays BOUNTY.";
        }
        table.tabs.push_back(std::move(t));
        const auto placeholder = [&](std::string label, std::string help) {
            nativemenu::Item item;
            item.key = key;
            item.category = title;
            item.label = std::move(label);
            item.help = std::move(help);
            nativemenu::BoardTable::Row row;
            row.tab = tabIndex;
            row.entry = false;
            row.name = item.label;
            items.push_back(std::move(item));
            table.rows.push_back(std::move(row));
        };
        if (b.rows == nullptr) {
            if (!b.error.empty()) placeholder("NO ANSWER", "The board did not answer (" + b.error + ").\nPress to try again.");
            else placeholder("LOADING", "Asking the leaderboards.");
            continue;
        }
        if (b.rows->empty()) {
            if (points)
                placeholder("NO POINTS YET", "No one has a server-checked achievement yet (LADDER, EVENTS): earn one to be the first.");
            else
                placeholder("NO BOUNTY YET", k == 0 ? "No one has earned BOUNTY this season yet: finish a run to be the first."
                                                    : "No one has earned BOUNTY yet: finish a run to be the first.");
            continue;
        }
        std::int64_t last = 0;
        for (const rm::season::BoardRow& r : *b.rows) {
            const bool isMine = r.mine || (!me.empty() && r.player == me);
            nativemenu::Item item;
            item.key = key + "/" + r.player;
            item.category = title;
            item.label = plain(r.name);
            item.help = plain(r.name) + ": " + amount(r.amount) + (k == 0 ? " this season." : k == 1 ? " in all seasons." : " of achievements.");
            if (isMine) item.color = 0xFFE8B54Au;
            items.push_back(std::move(item));
            nativemenu::BoardTable::Row row;
            row.tab = tabIndex;
            row.rank = static_cast<int>(std::min<std::int64_t>(r.place, 1000000));
            row.place = std::to_string(r.place);
            row.name = plain(r.name);
            row.score = rm::season::Amount(r.amount);
            row.asc = "-";
            row.mine = isMine;
            row.gapBefore = last > 0 && r.place > last + 1;
            last = r.place;
            row.title = plain(r.name);
            row.sub = detail::Ordinal(r.place) + (k == 0 ? " THIS SEASON" : k == 1 ? " OF ALL TIME" : " IN ACHIEVEMENTS");
            row.stats.push_back({points ? "POINTS" : "BOUNTY", amount(r.amount)});
            if (look) row.look = look(r.player);
            table.rows.push_back(std::move(row));
            if (isMine) table.canJump = true;
        }
    }
}

}  // namespace rmre5::seasonmenus
