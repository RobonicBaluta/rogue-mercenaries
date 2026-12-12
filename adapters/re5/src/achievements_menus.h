#pragma once

// ACHIEVEMENTS in the Rogue menus (desk card achievements; the user's answers on the Achievements workshop, 2026-12-10,
// https://claude.ai/artifact/NWFTUZG91zzd8Yzn3gWv5Z): its own row under STATISTICS ("24 OF 127", NEW after one is earned),
// a screen of tiles like the SHOP's with a tab each (CAREER, FEATS, LADDER, SECRETS, EVENTS, CHARACTERS, UNLOCKS) and the
// cursor's in the strip under them; each icon cast in its metal, dark until earned. The PC counts CAREER, FEATS, SECRETS and
// CHARACTERS (rm/achievements.h); LADDER and EVENTS come from the boards' server (its last answer, ServerState). A pins
// an earned one to the profile card (three at most).

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "native_menu.h"
#include "rm/achievement_looks.h"
#include "rm/achievements.h"
#include "rm/profile.h"
#include "rm/run_controller.h"
#include "rm/season.h"

namespace rmre5::achmenus {

inline constexpr const char* kKey = "ach/";            // an achievement's tile: "ach/<id>"
inline constexpr const char* kCharacterKey = "achc/";  // a CHARACTERS tile: "achc/<character>"
inline constexpr const char* kMissionKey = "achm/";    // an event's mission: "achm/<mission>"
inline constexpr const char* kEventKey = "ache/";      // an event's own tile: "ache/<event>"
inline constexpr const char* kUnlockKey = "achu/";     // an UNLOCKS tile: "achu/<character or skin>"

using TextFn = std::function<std::string(const std::string&)>;
inline std::string Same(const std::string& s) { return s; }
/// A tile's bust: (character, outfit) -> its portrait slot (-1 none); outfit "" = the character as CHARACTERS shows it.
using PortraitFn = std::function<int(const std::string& character, const std::string& skin)>;

inline std::string UpperText(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

inline std::string Count(std::int64_t n) { return rm::season::Amount(n); }

/// 0xAARRGGBB of a metal's icon on a tile; unearned ones dark.
inline std::uint32_t Tint(rm::achievements::Metal m) { return 0xFF000000u | rm::achievements::MetalColour(m); }
inline constexpr std::uint32_t kDark = 0xFF5B4A3Cu;
inline constexpr std::uint32_t kOpen = 0xFFA6D46Fu;

/// A metal as a row carries it (nativemenu::Item::metal): 1 bronze, 2 silver, 3 gold, 4 platinum.
inline int MetalRank(rm::achievements::Metal m) { return static_cast<int>(m) + 1; }
/// Each tier of a CAREER achievement as its row's pips: its metal, negative while not earned.
inline std::vector<int> TierPips(const rm::achievements::Catalogue& cat, const rm::achievements::Def& d, int earned) {
    std::vector<int> pips;
    for (int t = 1; t <= d.TierCount(); ++t) {
        const int m = MetalRank(d.MetalAt(t, cat.tier_metals));
        pips.push_back(t <= earned ? m : -m);
    }
    return pips;
}

/// The share of players who have it, as its strip says ("EARNED BY 4%", "EARNED BY 0.4%"); empty when unknown.
inline std::string RarityText(const rm::achievements::ServerState& server, const std::string& id) {
    const auto it = server.rarity.find(id);
    if (!server.reached || it == server.rarity.end() || server.players < 10) return {};
    const double pct = std::clamp(it->second * 100.0, 0.0, 100.0);
    char buf[32];
    if (pct > 0.0 && pct < 1.0) std::snprintf(buf, sizeof buf, "EARNED BY %.1f%%", pct);
    else std::snprintf(buf, sizeof buf, "EARNED BY %d%%", static_cast<int>(pct + 0.5));
    return buf;
}

/// The main menu row's tag: NEW once one is earned and not looked at, else how many of all.
inline std::string RowDetail(const rm::achievements::Catalogue& cat, const rm::Profile& profile) {
    if (!profile.achievements.unseen.empty()) return "NEW";
    return std::to_string(rm::achievements::EarnedCount(cat, profile)) + " OF " + std::to_string(rm::achievements::Total(cat));
}

/// The screen's line after its header: "24 OF 127   345 POINTS" (the server's total when it said one), and the title worn.
inline std::string OwnerLine(const rm::achievements::Catalogue& cat, const rm::Profile& profile, const rm::achievements::ServerState& server,
                             const std::string& worn_title) {
    const std::int64_t points = server.reached && server.points >= 0 ? server.points : rm::achievements::Points(cat, profile);
    std::string line = std::to_string(rm::achievements::EarnedCount(cat, profile)) + " OF " + std::to_string(rm::achievements::Total(cat)) +
                       "   " + Count(points) + " POINTS";
    if (!worn_title.empty()) line = UpperText(worn_title) + "   " + line;
    return line;
}

struct Inputs {
    const rm::achievements::Catalogue* cat = nullptr;
    const rm::Profile* profile = nullptr;
    rm::achievements::Live live;
    rm::achievements::ServerState server;
    std::vector<rm::CharacterAvailability> characters;  // UNLOCKS, and CHARACTERS' busts
    rm::StringSet fresh;            // NEW on this visit (the ones not looked at when it opened)
    std::string now;                // "2026-12-10T12:00:00Z": an event's days
    bool unlocked = false;          // the unlocked package: it earns nothing (the help says so)
    bool everything = false;        // developer mode: every look worn from any tile (rm::looks; the WARDROBE's DEV)
    const rm::season::Catalogue* season = nullptr;  // the server's looks' names (LADDER's items); null: none named
    TextFn plain = Same;            // a name in the menus' letters
    // The busts of CHARACTERS and UNLOCKS: a mod character's or outfit's own picture (HUNK's, not the Chris costume he
    // wears; MrPatriot's report, 2026-12-11). Empty: the costume slot's bust.
    PortraitFn portrait;
};

inline std::string TileOfKey(const std::string& key);

using SkinTest = std::function<bool(const std::string& skin)>;

/// The outfit whose picture a character's bust shows ("" = none: its costume slot's bust), as the CHARACTERS screen picks
/// it: the one it wears (`chosen`, the selected character's chosen skin; "" for any other), else its first open one,
/// else its first whose mod is found (`ready`) with a picture. Unlike that screen, a character with none of those shows
/// its first outfit's picture when it has one (`pictured`: a locked or not installed HUNK shows the one shipped in
/// configs\portraits, not the Chris S.T.A.R.S. costume he borrows; MrPatriot's report, 2026-12-11).
inline std::string LookSkin(const rm::CharacterAvailability& c, const std::string& chosen, const SkinTest& ready,
                            const SkinTest& pictured) {
    const rm::SkinAvailability* look = nullptr;
    for (const rm::SkinAvailability& s : c.skins)
        if (look == nullptr && !chosen.empty() && s.id == chosen && s.gate == rm::CharacterGate::Selectable) look = &s;
    for (const rm::SkinAvailability& s : c.skins)
        if (look == nullptr && s.gate == rm::CharacterGate::Selectable) look = &s;
    for (const rm::SkinAvailability& s : c.skins)
        if (look == nullptr && ready && pictured && ready(s.id) && pictured(s.id)) look = &s;
    if (look == nullptr && !c.skins.empty()) look = &c.skins.front();
    return look != nullptr && pictured && pictured(look->id) ? look->id : std::string();
}

namespace detail {

inline std::string Tab(const rm::achievements::Catalogue& cat, rm::achievements::Tab tab) {
    const rm::achievements::TabDef* t = cat.FindTab(tab);
    return t ? t->name : std::string(rm::achievements::TabId(tab));
}

inline std::string Pinned(const rm::Profile& p, const std::string& id) {
    const auto& pins = p.achievements.pins;
    return std::find(pins.begin(), pins.end(), id) != pins.end() ? "PINNED" : std::string();
}

inline std::string EarnedOn(const rm::AchievementMark& mark) {
    return mark.at.size() >= 10 ? "Earned " + mark.at.substr(0, 10) + "." : std::string("Earned.");
}

/// A character's bust (skin "") or an outfit's: the game's picture when it gave one, else the costume slot's.
inline int Portrait(const Inputs& in, const std::string& character, const std::string& skin = std::string()) {
    for (const rm::CharacterAvailability& c : in.characters) {
        if (c.id != character) continue;
        if (in.portrait) return in.portrait(character, skin);
        if (skin.empty()) return static_cast<int>(c.costume_index);
        for (const rm::SkinAvailability& s : c.skins)
            if (s.id == skin) return static_cast<int>(s.costume_index >= 0 ? s.costume_index : c.costume_index);
        return static_cast<int>(c.costume_index);
    }
    return -1;
}

/// " Y wears its looks." / " Y takes its looks off." for a tile with looks the player has ("" none).
inline std::string WearLine(const rm::achievements::Catalogue& cat, const rm::Profile& p, const std::string& tile, bool everything) {
    const std::vector<std::string> ids = rm::looks::TileLooks(cat, p, tile, everything);
    if (ids.empty()) return {};
    const std::string what = ids.size() == 1 ? "its look" : "its looks";
    return rm::looks::TileWorn(cat, p, tile, everything) ? " Y takes " + what + " off." : " Y wears " + what + ".";
}

/// A server achievement's looks, by their names in season.json: "Gives the title DAILY CHAMPION, the badge CROWN and the
/// banner TOP PREDATOR."
inline std::string ServerGivesText(const Inputs& in, const rm::achievements::Def& d) {
    if (in.season == nullptr || d.items.empty()) return {};
    std::vector<std::string> parts;
    for (const std::string& id : d.items) {
        const rm::season::Item* it = in.season->Find(id);
        if (it == nullptr) continue;
        const bool picture = !it->picture.empty();
        switch (it->kind) {
            case rm::season::Kind::Title: parts.push_back("the title " + UpperText(it->text)); break;
            case rm::season::Kind::Plate: parts.push_back(std::string(picture ? "the banner " : "the plate ") + UpperText(it->name)); break;
            case rm::season::Kind::Badge: parts.push_back(std::string(picture ? "the emblem " : "the badge ") + UpperText(it->name)); break;
            case rm::season::Kind::Colour: parts.push_back("the name colour " + UpperText(it->name)); break;
            default: break;
        }
    }
    if (parts.empty()) return {};
    std::string out = "Gives ";
    for (std::size_t i = 0; i < parts.size(); ++i) out += (i == 0 ? "" : i + 1 == parts.size() ? " and " : ", ") + parts[i];
    return out + ".";
}

}  // namespace detail

/// Every tile of the screen, tab by tab in the catalogue's order.
inline std::vector<nativemenu::Item> Items(const Inputs& in) {
    using namespace rm::achievements;
    std::vector<nativemenu::Item> out;
    if (in.cat == nullptr || in.profile == nullptr) return out;
    const Catalogue& cat = *in.cat;
    const rm::Profile& p = *in.profile;
    const std::string closing = in.unlocked ? "\nThe unlocked package earns none." : std::string();
    for (const TabDef& tab : cat.tabs) {
        if (tab.tab == Tab::Events) {
            for (const EventDef& e : cat.events) {
                nativemenu::Item head;
                head.key = std::string(kEventKey) + e.id;
                head.category = tab.name;
                head.label = e.name;
                head.icon = e.icon;
                const int toStart = in.now.empty() ? -1 : rm::season::DaysLeft(e.starts, in.now);
                const int toEnd = in.now.empty() ? -1 : rm::season::DaysLeft(e.ends, in.now);
                std::string when = e.starts.substr(0, 10) + " to " + e.ends.substr(0, 10);
                if (toStart > 0) head.detail = "IN " + std::to_string(toStart) + (toStart == 1 ? " DAY" : " DAYS");
                else if (toEnd > 0) head.detail = std::to_string(toEnd) + (toEnd == 1 ? " DAY LEFT" : " DAYS LEFT");
                else if (toEnd == 0) head.detail = "OVER";
                head.tint = toEnd == 0 ? kDark : Tint(Metal::Gold);
                head.help = UpperText(e.name) + "\nEvery mission done gives its title and badge, WINTER 2026 in the WARDROBE. A missed "
                            "event never comes back. The boards' server counts the runs it took (the normal package's, online "
                            "too)." + closing;
                head.locked = toEnd == 0;
                out.push_back(std::move(head));
                for (const Mission& m : e.missions) {
                    nativemenu::Item item;
                    item.key = std::string(kMissionKey) + m.id;
                    item.category = tab.name;
                    item.label = m.name;
                    item.icon = m.icon;
                    item.level = "+" + Count(m.bounty) + " BOUNTY";
                    const auto it = std::find_if(in.server.missions.begin(), in.server.missions.end(),
                                                 [&](const ServerState::MissionProgress& mp) { return mp.id == m.id; });
                    const bool done = it != in.server.missions.end() && it->done;
                    const std::int64_t progress = it != in.server.missions.end() ? std::min(it->progress, m.target) : 0;
                    item.detail = done ? "DONE" : in.server.reached ? Count(progress) + " / " + Count(m.target) : Count(m.target);
                    item.tint = done ? Tint(Metal::Gold) : kDark;
                    item.metal = MetalRank(Metal::Gold);
                    item.cast = done;
                    item.help = UpperText(m.name) + "\n" + m.text + " Pays " + Count(m.bounty) + " BOUNTY.\n" +
                                (done ? std::string("Done.") : in.server.reached ? Count(progress) + " of " + Count(m.target) + "."
                                                                                  : std::string("The boards' server counts it.")) +
                                closing;
                    out.push_back(std::move(item));
                }
            }
            continue;
        }
        if (tab.tab == Tab::Characters) {
            for (const CharacterName& ch : cat.characters) {
                nativemenu::Item item;
                item.key = std::string(kCharacterKey) + ch.id;
                item.category = tab.name;
                item.label = in.plain(ch.short_name.empty() ? ch.name : ch.short_name);
                item.icon = "person";
                item.portrait = detail::Portrait(in, ch.id);
                int have = 0;
                std::string lines;
                for (const std::string& kind : cat.mastery_kinds) {
                    const Def* d = cat.Find(Catalogue::MasteryId(ch.id, kind));
                    if (d == nullptr) continue;
                    const Progress pr = ProgressOf(cat, *d, p, in.live);
                    if (pr.done) ++have;
                    item.pips.push_back(pr.done ? MetalRank(d->metal) : -MetalRank(d->metal));
                    lines += "\n" + std::string(pr.done ? "Done. " : "") + d->name + ", " + std::string(MetalLabel(d->metal)) + ". " +
                             d->TextAt(1) + (pr.done ? std::string() : " " + Count(std::min(pr.count, d->target)) + " of " + Count(d->target) + ".");
                }
                const int all = static_cast<int>(cat.mastery_kinds.size());
                item.level = std::to_string(have) + " OF " + std::to_string(all);
                item.detail = have == all && all > 0 ? UpperText(cat.MasteryTitle(ch.id)) : std::string();
                item.tint = have == all && all > 0 ? Tint(Metal::Gold) : have > 0 ? Tint(Metal::Bronze) : kDark;
                if (have == all && all > 0) {
                    item.metal = MetalRank(Metal::Gold);
                    item.cast = true;
                }
                const std::string gives = rm::looks::CharacterGivesText(cat, ch.id);
                item.help = UpperText(ch.name) + lines + (gives.empty() ? std::string() : "\n" + gives) +
                            detail::WearLine(cat, p, "mas-" + ch.id, in.everything) + closing;
                out.push_back(std::move(item));
            }
            continue;
        }
        if (tab.tab == Tab::Unlocks) {
            for (const rm::CharacterAvailability& c : in.characters) {
                const auto add = [&](const std::string& id, const std::string& name, rm::CharacterGate gate, const std::string& text,
                                     const rm::ChallengeProgress& ch, bool skin) {
                    if (ch.target <= 0 && gate == rm::CharacterGate::Selectable) return;  // open from the start: nothing to earn
                    if (text.empty()) return;
                    nativemenu::Item item;
                    item.key = std::string(kUnlockKey) + id;
                    item.category = tab.name;
                    item.label = in.plain(name);
                    item.icon = skin ? "badge" : "person";
                    item.portrait = detail::Portrait(in, c.id, skin ? id : std::string());
                    const bool open = gate != rm::CharacterGate::Locked;
                    item.tint = open ? kOpen : kDark;
                    item.level = skin ? "OUTFIT" : "CHARACTER";
                    item.detail = open ? "OPEN" : ch.target > 0 ? Count(std::min(ch.current, ch.target)) + " / " + Count(ch.target) : "LOCKED";
                    item.help = UpperText(in.plain(name)) + "\n" + in.plain(text) + "\n" + (open ? std::string("Open.") : "Locked.");
                    out.push_back(std::move(item));
                };
                add(c.id, c.name, c.gate, c.unlock_text, c.challenge, false);
                for (std::size_t i = 1; i < c.skins.size(); ++i) {
                    const rm::SkinAvailability& s = c.skins[i];
                    add(s.id, c.name + " " + s.name, s.gate, s.unlock_text, s.challenge, true);
                }
            }
            continue;
        }
        for (const Def& d : cat.list) {
            if (d.tab != tab.tab) continue;
            const Progress pr = ProgressOf(cat, d, p, in.live);
            const auto mark = p.achievements.earned.find(d.id);
            const bool earned = pr.tier > 0;
            nativemenu::Item item;
            item.key = std::string(kKey) + d.id;
            item.category = tab.name;
            item.icon = d.icon;
            item.badge = in.fresh.count(d.id) ? "NEW" : detail::Pinned(p, d.id);
            const std::string rarity = RarityText(in.server, d.id);
            const bool secret = d.tab == Tab::Secrets && !earned;
            item.label = secret ? std::string("???") : d.name;
            std::string help;
            if (d.tab == Tab::Career) {
                const int shown = std::max(1, std::min(pr.tier + (pr.done ? 0 : 1), pr.tiers));
                item.tint = earned ? Tint(d.MetalAt(pr.tier, cat.tier_metals)) : kDark;
                item.metal = MetalRank(d.MetalAt(std::max(1, pr.tier), cat.tier_metals));
                item.cast = earned;
                item.pips = TierPips(cat, d, pr.tier);
                item.level = earned ? "TIER " + Roman(pr.tier) + " OF " + Roman(pr.tiers) : "TIER " + Roman(1) + " NEXT";
                item.detail = pr.done ? "DONE" : Count(pr.count) + " / " + Count(pr.next_goal);
                help = UpperText(TierName(d, shown)) + "\n" + d.TextAt(shown);
                if (!pr.done) {
                    const std::size_t next = static_cast<std::size_t>(pr.tier);
                    const std::int64_t credits = next < cat.tier_credits.size() ? cat.tier_credits[next] : 0;
                    help += " " + std::string(MetalLabel(d.MetalAt(pr.tier + 1, cat.tier_metals))) + ", +" + Count(credits) + " Credits.";
                    help += "\n" + Count(pr.count) + " of " + Count(pr.next_goal) + ".";
                } else {
                    help += "\nEvery tier earned.";
                }
            } else {
                item.tint = earned ? Tint(d.metal) : kDark;
                item.metal = MetalRank(d.metal);
                item.cast = earned;
                item.level = MetalLabel(d.metal);
                if (d.repeats && mark != p.achievements.earned.end() && mark->second.times > 1) item.detail = std::to_string(mark->second.times) + " TIMES";
                else item.detail = earned ? "EARNED" : rarity.empty() ? std::string() : rarity;
                help = (secret ? std::string("???") : UpperText(d.name)) + "\n" + (secret ? "A secret. " + d.hint : d.text);
                if (!d.PcCounted()) help += d.tab == Tab::Ladder ? " The boards' server checks it when the day or season closes."
                                                                 : " The boards' server checks it.";
                if (d.repeats) help += " Counted each time.";
            }
            // What it gives (the user's pick "mine": the WARDROBE lists only what you have, so this says what each gives).
            if (!secret) {
                const std::string gives = d.PcCounted() ? rm::looks::GivesText(cat, d) : detail::ServerGivesText(in, d);
                if (!gives.empty()) help += "\n" + gives;
            }
            if (earned && mark != p.achievements.earned.end()) help += "\n" + detail::EarnedOn(mark->second);
            if (!rarity.empty()) help += (earned ? " " : "\n") + rarity + ".";
            if (earned) help += detail::Pinned(p, d.id).empty() ? " A pins it to your profile card." : " A takes it off your profile card.";
            if (d.PcCounted()) help += detail::WearLine(cat, p, d.id, in.everything);
            else if (earned && !d.items.empty()) help += " Its looks are in the WARDROBE.";
            item.help = help + closing;
            out.push_back(std::move(item));
        }
    }
    return out;
}

/// The achievement a tile is of ("" for any other).
inline std::string IdOfKey(const std::string& key) {
    const std::string k(kKey);
    return key.rfind(k, 0) == 0 ? key.substr(k.size()) : std::string();
}

/// The tile Y wears the looks of (rm::looks::TileLooks): an achievement's id, "mas-<character>" for a character's; "" for
/// any other.
inline std::string TileOfKey(const std::string& key) {
    if (const std::string id = IdOfKey(key); !id.empty()) return id;
    if (key.rfind(kCharacterKey, 0) == 0) return "mas-" + key.substr(std::string(kCharacterKey).size());
    return {};
}

/// The worn title's words ("" none or no longer earned): the PC's, from an achievement.
inline std::string WornTitle(const rm::achievements::Catalogue& cat, const rm::Profile& p, bool everything = false) {
    const std::string id = rm::looks::Worn(cat, p, everything).title;
    if (id.empty()) return {};
    for (const rm::season::Item& it : rm::looks::Items(cat))
        if (it.id == id) return it.text;
    return {};
}

/// STATISTICS' ACHIEVEMENTS section (the profile card: the user's picks "the total on the profile card" and "pin
/// three"): the points, how many of all, the title worn and each pinned one. `everything`: developer mode (any title worn).
inline std::vector<nativemenu::Item> ProfileTiles(const rm::achievements::Catalogue& cat, const rm::Profile& p,
                                                  const rm::achievements::ServerState& server, bool everything = false) {
    using namespace rm::achievements;
    std::vector<nativemenu::Item> out;
    const auto tile = [&](std::string key, std::string label, std::string help, const char* icon, std::string number, std::string caption) {
        nativemenu::Item item;
        item.key = std::move(key);
        item.label = std::move(label);
        item.help = std::move(help);
        item.icon = icon;
        item.tileSection = "ACHIEVEMENTS";
        item.tileNumber = std::move(number);
        item.tileCaption = std::move(caption);
        out.push_back(std::move(item));
    };
    const std::int64_t points = server.reached && server.points >= 0 ? server.points : Points(cat, p);
    tile("ach-points", Count(points) + " POINTS", "Each achievement counts its metal: bronze 10, silver 25,\ngold 50, platinum 100. "
         "The LEADERBOARDS' ACHIEVEMENTS board ranks them.", "medal", Count(points), points == 1 ? "POINT" : "POINTS");
    const int have = EarnedCount(cat, p), all = Total(cat);
    tile("ach-count", std::to_string(have) + " OF " + std::to_string(all) + " ACHIEVEMENTS", "ACHIEVEMENTS, in the Rogue menu, lists them all.",
         "trophy", std::to_string(have), "OF " + std::to_string(all) + " EARNED");
    if (const std::string title = WornTitle(cat, p, everything); !title.empty())
        tile("ach-title", "TITLE: " + UpperText(title), "Worn from the WARDROBE (the SHOP) or ACHIEVEMENTS (Y).", "badge", UpperText(title),
             "TITLE WORN");
    for (const std::string& id : p.achievements.pins) {
        const Def* d = cat.Find(id);
        const auto mark = p.achievements.earned.find(id);
        if (d == nullptr || mark == p.achievements.earned.end()) continue;
        const int tier = std::max(1, mark->second.tier);
        const Metal m = d->tab == Tab::Career ? d->MetalAt(tier, cat.tier_metals) : d->metal;
        tile("ach-pin/" + id, UpperText(TierName(*d, tier)), UpperText(TierName(*d, tier)) + "\nPinned from ACHIEVEMENTS (A takes it off there).",
             "medal", MetalLabel(m), UpperText(TierName(*d, tier)));
        out.back().icon = d->icon;
        out.back().tint = Tint(m);
        out.back().metal = MetalRank(m);
        out.back().cast = true;
    }
    return out;
}

}  // namespace rmre5::achmenus
