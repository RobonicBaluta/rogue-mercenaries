#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

#include "intermission_item_icons.h"
#include "native_menu.h"
#include "rm/content.h"
#include "rm/run_state.h"
#include "rm/score.h"

namespace rmre5::intermission {

struct CouchProgress {
    bool read_results = false;
    bool choose_element = false;
    bool can_shop = false;
    bool reward_chosen = false;
    bool shop_done = false;
    bool has_routes = false;
    bool voted = false;
    bool route_chosen = false;
    bool everyone_shopped = true;  // every player has left the shop: the vote's one big map opens for both together
    bool stop_voted = false;       // a "?" stop's vote cast (rm/stops.h)
    bool stop_pick = false;        // a "?" stop's pick (a refine, a gun, perks): no shop after it, the route vote once both chose
};

// The phases between two arenas, whose screens stay up in the match (the results, a reward, the shop, the next route, a
// "?" stop's choice, the run's end). A "?" stop was missing from the match's own list until 0.3.4h's fix (the user on the
// Deck, 2026-12-02: "the "?" marks just make me go back to the cleared map"): its screen closed the moment it opened.
inline bool BetweenArenas(rm::Phase phase) {
    switch (phase) {
        case rm::Phase::ArenaResults:
        case rm::Phase::RewardSelection:
        case rm::Phase::Shop:
        case rm::Phase::RouteSelection:
        case rm::Phase::Stop:
        case rm::Phase::RunComplete:
            return true;
        case rm::Phase::Idle:
        case rm::Phase::ArenaActive:
        case rm::Phase::RunFailed:
            break;
    }
    return false;
}

inline nativemenu::ScreenId CouchScreen(nativemenu::ScreenId current, rm::Phase phase, const CouchProgress& seat) {
    using nativemenu::ScreenId;
    if (phase == rm::Phase::Stop) return seat.stop_voted ? ScreenId::MatchWait : ScreenId::MatchStop;
    if (phase == rm::Phase::ArenaResults || (phase == rm::Phase::RewardSelection && !seat.read_results))
        return ScreenId::MatchResults;
    if (seat.choose_element) return ScreenId::MatchElement;
    // A stop's pick (Mr.Worlds on Discord, 0.3.8a, 2026-12-13: "?" Event Soft Locks Run): the players left the shop before the
    // stop, so the route test below took their pick's place with the last vote's map, whose vote the run refused ("phase is
    // reward_selection") while the pick never showed, after a reload too. Its pick, then a wait for the partner's.
    if (phase == rm::Phase::RewardSelection && seat.stop_pick) return seat.reward_chosen ? ScreenId::MatchWait : ScreenId::MatchRewards;
    if (seat.can_shop) return ScreenId::MatchShop;
    if (seat.shop_done && seat.has_routes && !seat.route_chosen)
        return seat.voted || !seat.everyone_shopped ? ScreenId::MatchWait : ScreenId::MatchRoute;
    if (phase == rm::Phase::RewardSelection && !seat.reward_chosen) return ScreenId::MatchRewards;
    if (phase == rm::Phase::RewardSelection || phase == rm::Phase::Shop) return ScreenId::MatchWait;
    if (phase == rm::Phase::RunComplete) return ScreenId::MatchRunOver;
    return current;
}

inline std::uint32_t RarityColour(std::string_view rarity) {
    if (rarity == "uncommon") return 0xFF7CDC7Cu;
    if (rarity == "rare") return 0xFF5CA8FFu;
    if (rarity == "epic") return 0xFFC884FFu;
    if (rarity == "legendary") return 0xFFFFB040u;
    if (rarity == "exotic") return 0xFF4CF0E6u;
    return 0;
}

inline const char* WeaponIcon(rm::WeaponCategory c) {
    switch (c) {
        case rm::WeaponCategory::Shotgun: return "shotgun";
        case rm::WeaponCategory::Smg:
        case rm::WeaponCategory::MachineGun: return "smg";
        case rm::WeaponCategory::Rifle: return "rifle";
        case rm::WeaponCategory::Magnum: return "magnum";
        case rm::WeaponCategory::Bow: return "bow";
        case rm::WeaponCategory::Launcher: return "launcher";
        case rm::WeaponCategory::Melee: return "shockwave";
        case rm::WeaponCategory::Flamethrower: return "fire";
        default: return "handgun";
    }
}

// A gun's own icon where it has one (the user, 2026-11-28: "the actual flamethrower icon instead of the gatling"), else its kind's.
inline const char* WeaponIconFor(const rm::WeaponBaseDef& w) {
    if (w.id == "gatling") return "gatling";
    if (w.id == "rocket_launcher") return "rocket";
    if (w.id == "flamethrower") return "flamethrower";
    return WeaponIcon(w.category);
}

// The shop's tab for an offer (Shop B, 2026-11-29): guns, their upgrades, ammunition, healing, the rest of the gear.
inline std::string ShopCategory(const std::string& kind, const std::string& icon) {
    if (kind == "weapon") return "GUNS";
    if (kind == "upgrade" || kind == "refine" || kind == "skill") return "UPGRADES";  // skill: the character skill's (2026-12-10)
    if (kind == "heal") return "HEALING";
    if (kind == "perk") return "PERKS";
    if (kind == "item") {
        if (icon == "ammo") return "AMMO";
        if (icon == "heal" || icon == "herb" || icon == "medkit" || icon == "syringe" || icon == "egg") return "HEALING";
        return "GEAR";
    }
    if (kind == "reroll") return "GEAR";
    return "";
}

// An upgrade offer's title "Upgrade M3 to Lv 3" as its tile shows it: "UPGRADE M3" over "LV 2 > 3". False for others.
inline bool SplitUpgradeTitle(const std::string& title, std::string& name, std::string& level) {
    const auto at = title.rfind(" to Lv ");
    if (at == std::string::npos) return false;
    int to = 0;
    try {
        to = std::stoi(title.substr(at + 7));
    } catch (...) {
        return false;
    }
    if (to < 2) return false;
    name = title.substr(0, at);
    level = "LV " + std::to_string(to - 1) + " > " + std::to_string(to);
    return true;
}

// An element's colour, on its choice and on the gun that has it.
inline std::uint32_t ElementColour(rm::Element e) {
    switch (e) {
        case rm::Element::Incendiary: return 0xFFFF8C3Cu;
        case rm::Element::Shock: return 0xFFFFE65Au;
        case rm::Element::Cryo: return 0xFF8CD7FFu;
        case rm::Element::Explosive: return 0xFFFF5A50u;
        case rm::Element::Toxic: return 0xFF8CF064u;
    }
    return 0;
}

// One element of a refined gun's choice, as the solo screen (MatchElement) words it: its name and the evolved one's at
// Legendary, or the evolved one's name when the gun is Legendary already; its line in the help.
inline nativemenu::Item ElementOption(const rm::Content* content, rm::Element e, bool evolved) {
    const auto upper = [](std::string s) {
        for (char& c : s) c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
        return s;
    };
    nativemenu::Item item;
    item.color = ElementColour(e);
    const rm::ElementDef* d = content ? content->FindElement(e) : nullptr;
    const rm::ElementDef* ev = content ? content->FindElement(e, true) : nullptr;
    if (!d) {
        item.label = upper(std::string(rm::ElementName(e)));
        return item;
    }
    const bool evolves = ev != nullptr && ev != d;
    if (evolved && evolves) {
        item.label = upper(ev->name);
        item.help = upper(d->name) + " evolved. " + ev->description + ".";
    } else {
        item.label = upper(d->name) + (evolves ? "   " + upper(ev->name) + " AT LEGENDARY" : std::string());
        std::string line = d->description;
        if (!line.empty()) line[0] = upper(line.substr(0, 1))[0];
        item.help = line + ".";
    }
    return item;
}
inline nativemenu::Item RandomElementOption() {
    nativemenu::Item random;
    random.label = "RANDOM ELEMENT";
    random.help = "Any of the five, each as likely: the rare ones too.\nWhat it draws is final.";
    return random;
}

// A reward's kind under its name (Reward A refined).
inline std::string RewardKind(const std::string& kind) {
    if (kind == "weapon") return "WEAPON";
    if (kind == "item" || kind == "heal") return "ITEMS";
    if (kind == "supplies") return "SUPPLIES";
    if (kind == "perk") return "PERK";
    if (kind == "refine") return "REFINE";
    if (kind == "upgrade") return "UPGRADE";
    return "";
}

inline const char* OfferIcon(const rm::Content* content, const std::string& kind, const std::string& id) {
    if (kind == "item" && content) {
        if (const auto* equipment = content->loadouts().FindEquipment(id); equipment && equipment->game_item >= 0)
            return EquipmentIcon(static_cast<std::uint32_t>(equipment->game_item));
    }
    if (kind == "weapon" && content) {
        if (const auto* weapon = content->FindWeapon(id)) return WeaponIconFor(*weapon);
    }
    if (kind == "supplies") return "supplies";
    if (kind == "heal") return "heal";
    if (kind == "perk") return "medal";
    if (kind == "upgrade" || kind == "refine") return "star";
    if (kind == "skill") {
        // The character skill's upgrade (2026-12-10): its id is the skill's own icon.
        static const char* const kSkillIcons[] = {"fist", "crosshair", "boot", "explosion", "medkit", "tornado", "star", "rocket",
                                                  "bolt", "syringe", "dash", "shield", "fire", "flash", "skull", "shockwave",
                                                  // every move's own (the Skills Upgrade workshop, 2026-12-27)
                                                  "dual_smg", "smg_spin", "smg_slide", "smg_stream", "radio"};
        for (const char* icon : kSkillIcons) {
            if (id == icon) return icon;
        }
        return "star";
    }
    if (kind == "reroll") return "badge";
    return "";
}

// The game's item an offer gives, whose own picture the menus draw (2026-11-29, the user: "the icons in inventory have
// to be the game ones"): an item's or a gun's; 0 for the rest (upgrades, refines, perks, Naira keep their icons).
inline std::uint32_t OfferGameItem(const rm::Content* content, const std::string& kind, const std::string& id) {
    if (!content) return 0;
    if (kind == "item") {
        if (const auto* e = content->loadouts().FindEquipment(id); e && e->game_item > 0) return static_cast<std::uint32_t>(e->game_item);
    }
    if (kind == "weapon") {
        if (const auto* w = content->FindWeapon(id); w && w->game_item > 0) return static_cast<std::uint32_t>(w->game_item);
    }
    return 0;
}

inline std::string ClearSummary(rm::Rating rating, std::uint32_t seconds, std::uint32_t kills,
                                std::uint32_t damage, std::int64_t supplies, std::int64_t credits, bool plus = false) {
    return "Rating " + std::string(rm::RatingName(rating)) + (plus ? "+" : "") + ", " + std::to_string(seconds) +
           (seconds == 1 ? " second, " : " seconds, ") + std::to_string(kills) + (kills == 1 ? " kill. " : " kills. ") +
           (damage ? std::to_string(damage) + " damage taken." : "No damage taken.") +
           "\n+" + rm::NairaText(supplies) + ", credits +" + std::to_string(credits) + ".";
}

// Score climb's tally for the clear (2026-11-29): the score and the bonuses it took.
inline std::string ScoreTally(std::int64_t score, std::int64_t untouched, std::int64_t quick, std::int64_t finisher) {
    std::string out = "Score " + rm::score::FormatPoints(score);
    std::string bonuses;
    const auto add = [&](const char* name, std::int64_t v) {
        if (v <= 0) return;
        bonuses += (bonuses.empty() ? "" : ", ") + std::string(name) + " +" + rm::score::FormatPoints(v);
    };
    add("Untouched", untouched);
    add("Quick", quick);
    add("Finisher", finisher);
    return bonuses.empty() ? out + "." : out + " (" + bonuses + ").";
}

inline nativemenu::Screen ArenaResults(int arena, std::string summary, const std::string& owner) {
    nativemenu::Screen screen;
    screen.panel = nativemenu::Panel::Results;
    screen.header = arena > 0 ? "ARENA " + std::to_string(arena) + " CLEARED" : "ARENA CLEARED";
    screen.owner = owner;
    nativemenu::Item next{"CONTINUE", std::move(summary), false, 0, "flag"};
    next.key = "results/continue";
    screen.items.push_back(std::move(next));
    return screen;
}

inline nativemenu::Item Reward(const rm::Content* content, const std::string& kind, const std::string& id,
                               const std::string& title, const std::string& detail, const std::string& rarity,
                               std::size_t choice) {
    nativemenu::Item row{title, detail, false, RarityColour(rarity), OfferIcon(content, kind, id)};
    row.key = "reward/" + kind + "/" + id + "/" + std::to_string(choice);
    row.gameItem = OfferGameItem(content, kind, id);
    if (kind == "perk" || kind == "weapon" || kind == "refine") row.detail = rarity;
    row.level = RewardKind(kind);
    if (row.help.empty() && kind == "supplies") row.help = "Add supplies to the run's shop balance.";
    if (row.help.empty() && kind == "weapon") row.help = "Add this weapon to your run.";
    return row;
}

inline nativemenu::Item RewardReroll(std::uint32_t tokens) {
    nativemenu::Item row{"REROLL", "Draw new reward choices. " + std::to_string(tokens) +
        (tokens == 1 ? " token left." : " tokens left."), false, 0, "badge"};
    row.key = "reward/reroll";
    row.button = "X";  // from anywhere on the screen (2026-11-29)
    return row;
}

inline nativemenu::Screen ArenaVote(bool voting, const std::string& owner) {
    nativemenu::Screen screen;
    screen.panel = nativemenu::Panel::Route;
    screen.header = voting ? "VOTE FOR THE NEXT ARENA" : "CHOOSE THE NEXT ARENA";
    screen.owner = owner;
    return screen;
}

inline nativemenu::Item ArenaOption(const std::string& name, const std::string& description, int choice) {
    nativemenu::Item row{name, description, false, 0, "flag"};
    row.key = "arena/" + std::to_string(choice);
    return row;
}

// Text in the game font's letters (its help line where the overlay does not draw): signs said as words, no colon, semicolon or
// apostrophe. Solo's Plain (mod.cpp) and the online screens' since 2026-12-20.
inline std::string PlainText(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        const bool digitNext = i + 1 < s.size() && std::isdigit(static_cast<unsigned char>(s[i + 1]));
        // A sign starts a number; inside a name ("AK-74", "PSG-1") the hyphen stays (the font has it).
        const bool wordBefore = i > 0 && std::isalnum(static_cast<unsigned char>(s[i - 1]));
        if (c == '%') out += " percent";
        else if (c == '+' && digitNext) out += "plus ";
        else if (c == '-' && digitNext && !wordBefore) out += "minus ";
        else if (c == ':' || c == ';') out += ",";  // the font has no colon or semicolon
        else if (c == '/') out += " or ";
        else if (c == '\'') continue;
        else out += c;
    }
    return out;
}

// ---- a refine's lines and its card (the user's Shop Upgrade workshop, 2026-12-07): solo's (mod.cpp) and, since 2026-12-20, the
// online shop's and rewards' (online_stage_ui.h; the "Online: the same run as solo" workshop, R1 "solo") ----
inline std::vector<nativemenu::StatRow> StatRowsOf(const std::vector<rm::StatChange>& lines) {
    std::vector<nativemenu::StatRow> rows;
    for (const rm::StatChange& c : lines) rows.push_back({c.label, c.now, c.after});
    return rows;
}
inline std::string CapitalFirst(std::string s) {
    if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') s[0] = static_cast<char>(s[0] - 'a' + 'A');
    return s;
}
inline std::string UpperText(std::string s) {
    for (char& c : s) c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
    return s;
}
// Its tier, its bonuses now -> after, its gains ("? ? ?" until it is bought or picked: `revealed`), then its element (the
// choice at Epic, the evolution at Legendary). `take`: "buy" in the shop, "take" for a reward.
inline std::vector<nativemenu::StatSection> RefineSectionsOf(const rm::RefineSummary& r, bool revealed, const char* take) {
    std::vector<nativemenu::StatSection> out;
    const std::string from(rm::RarityName(r.from)), to(rm::RarityName(r.to));
    out.push_back({"", {{"RARITY", CapitalFirst(from), CapitalFirst(to), RarityColour(from), RarityColour(to)}}, ""});
    if (!r.grow.empty()) out.push_back({"ITS BONUSES GROW", StatRowsOf(r.grow), ""});
    if (!r.gains.empty()) {
        const bool effects = std::all_of(r.gains.begin(), r.gains.end(), [](const auto& gain) { return gain.effect; });
        nativemenu::StatSection gains{r.gains.size() > 1 ? "NEW BONUSES" : effects ? "NEW EFFECT" : "NEW BONUS", {}, ""};
        for (const auto& gain : r.gains) {
            if (revealed) gains.rows.push_back({"", gain.text, "", RarityColour(to)});
            else gains.rows.push_back({"", "? ? ?", std::string("Revealed when you ") + take + " it", 0, 0, true});
        }
        out.push_back(std::move(gains));
    }
    if (!r.element.empty()) out.push_back({r.element_choice ? "THEN" : "ITS ELEMENT", {}, r.element + "."});
    return out;
}
// Its card over the next screen once it is bought or picked: `gun` its name as the card writes it.
inline nativemenu::RefineCard RefineCardOf(const rm::RefineSummary& r, std::string gun, std::uint32_t gameItem, std::string namedGun) {
    nativemenu::RefineCard card;
    card.gun = std::move(gun);
    card.gameItem = gameItem;
    card.namedGun = std::move(namedGun);
    const std::string from(rm::RarityName(r.from)), to(rm::RarityName(r.to));
    card.from = UpperText(from);
    card.to = UpperText(to);
    card.fromArgb = RarityColour(from);
    card.toArgb = RarityColour(to);
    card.grow = StatRowsOf(r.grow);
    for (const auto& gain : r.gains) card.gains.push_back({gain.effect ? "NEW EFFECT" : "NEW BONUS", gain.text, ""});
    if (!r.element_choice) card.element = r.element;
    card.next = r.element_choice ? "Choose its element" : "Continue";
    return card;
}
// The game font's help for the same lines (the overlay draws the rows; the game's own menu, without it, these).
inline std::string SectionsText(const std::vector<nativemenu::StatSection>& sections) {
    std::string out;
    for (const auto& s : sections) {
        for (const auto& r : s.rows) {
            std::string label = r.label;
            for (std::size_t i = 1; i < label.size(); ++i) label[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(label[i])));
            out += (out.empty() ? "" : "\n") + label + " " + r.now + (r.after.empty() ? "" : " to " + r.after);
        }
    }
    return out;
}
// "   S: ONE RARE OR BETTER", the rank's floor on the reward screen's header (solo's RankRewardNote; online since 2026-12-20,
// the "Online: the same run as solo" workshop: "a good rank lifts a gun first, and the header says so"); "" with none.
inline std::string RankRewardNote(const rm::Content& content, rm::Rating rating, bool plus) {
    const auto& rank = content.economy().rewards.rank;
    if (!rank.enabled) return "";
    const int marks = plus ? 5 : 4 - static_cast<int>(rm::RatingIndex(rating));
    const rm::Rarity floor = rank.floor[static_cast<std::size_t>(std::clamp(marks, 0, 5))];
    if (floor == rm::Rarity::Common) return "";
    return "   " + (plus ? std::string("S+") : std::string(rm::RatingName(rating))) + ": ONE " + UpperText(std::string(rm::RarityName(floor))) +
           " OR BETTER";
}

}  // namespace rmre5::intermission
