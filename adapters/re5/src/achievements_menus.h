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

#include "name_look.h"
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
inline constexpr std::uint32_t kDark = nativemenu::AchievementCard::kDark;
inline constexpr std::uint32_t kOpen = nativemenu::AchievementCard::kOpen;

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

/// The share of players who have it ("4%", "0.4%"); empty when unknown (fewer than ten players counted).
inline std::string RarityShare(const rm::achievements::ServerState& server, const std::string& id) {
    const auto it = server.rarity.find(id);
    if (!server.reached || it == server.rarity.end() || server.players < 10) return {};
    const double pct = std::clamp(it->second * 100.0, 0.0, 100.0);
    char buf[32];
    if (pct > 0.0 && pct < 1.0) std::snprintf(buf, sizeof buf, "%.1f%%", pct);
    else std::snprintf(buf, sizeof buf, "%d%%", static_cast<int>(pct + 0.5));
    return buf;
}
/// ...as its strip said it ("EARNED BY 4%"); empty when unknown.
inline std::string RarityText(const rm::achievements::ServerState& server, const std::string& id) {
    const std::string share = RarityShare(server, id);
    return share.empty() ? std::string() : "EARNED BY " + share;
}

/// A day as the card says it (the user's quick pick on the Achievements that fit workshop, 2026-12-13: "10 Dec" instead of
/// "2026-12-10"): "10 DEC", with its year when it is not `now`'s ("10 DEC 2025"); "" without a date.
inline std::string ShortDate(const std::string& at, const std::string& now) {
    static const char* const kMonths[] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
    if (at.size() < 10 || at[4] != '-' || at[7] != '-') return {};
    const int month = (at[5] - '0') * 10 + (at[6] - '0'), day = (at[8] - '0') * 10 + (at[9] - '0');
    if (month < 1 || month > 12 || day < 1 || day > 31) return {};
    std::string out = std::to_string(day) + " " + kMonths[month - 1];
    if (now.size() >= 4 && now.compare(0, 4, at, 0, 4) != 0) out += " " + at.substr(0, 4);
    return out;
}

/// The main menu row's tag: NEW once one is earned and not looked at, else how many of all.
inline std::string RowDetail(const rm::achievements::Catalogue& cat, const rm::Profile& profile) {
    if (!profile.achievements.unseen.empty()) return "NEW";
    return std::to_string(rm::achievements::EarnedCount(cat, profile)) + " OF " + std::to_string(rm::achievements::Total(cat));
}

/// The screen's line after its header: "24 OF 127   345 POINTS" (the server's total when it said one), and the title worn.
/// The unlocked package says here, once, that it earns none (the Achievements that fit workshop: it was on every card).
inline constexpr const char* kUnlockedNote = "THE UNLOCKED PACKAGE EARNS NONE";
inline std::string OwnerLine(const rm::achievements::Catalogue& cat, const rm::Profile& profile, const rm::achievements::ServerState& server,
                             const std::string& worn_title, bool unlocked = false) {
    const std::int64_t points = server.reached && server.points >= 0 ? server.points : rm::achievements::Points(cat, profile);
    std::string line = std::to_string(rm::achievements::EarnedCount(cat, profile)) + " OF " + std::to_string(rm::achievements::Total(cat)) +
                       "   " + Count(points) + " POINTS";
    if (!worn_title.empty()) line = UpperText(worn_title) + "   " + line;
    if (unlocked) line = std::string(kUnlockedNote) + "   " + line;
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
    bool unlocked = false;          // the unlocked package: it earns nothing (OwnerLine says so)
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

inline constexpr const char* kDot = " \xC2\xB7 ";  // " · " between the card's words

/// The card's foot: "EARNED 10 DEC · 31% OF PLAYERS HAVE IT · PINNED" (each part only when it is so).
inline std::string Foot(bool earned, const std::string& on, const std::string& share, bool pinned) {
    std::vector<std::string> parts;
    if (earned) parts.push_back(on.empty() ? std::string("EARNED") : "EARNED " + on);
    if (!share.empty()) parts.push_back(share + " OF PLAYERS HAVE IT");
    if (pinned) parts.push_back("PINNED");
    std::string out;
    for (const std::string& part : parts) out += (out.empty() ? "" : kDot) + part;
    return out;
}

/// A look's line on the card ("TITLE EXTERMINATOR", "SKULL BADGE"; the kind alone when it has no name).
inline std::string LookWords(const rm::looks::GiveLine& g) {
    if (g.name.empty()) return g.kind;
    if (g.kind == "BADGE") return g.name + " BADGE";
    return g.kind + " " + g.name;
}

/// The server's looks of an achievement as the card's lines: its configs/season.json items by kind and name.
inline std::vector<rm::looks::GiveLine> ServerGiveLines(const rm::season::Catalogue* season, const rm::achievements::Def& d) {
    std::vector<rm::looks::GiveLine> out;
    if (season == nullptr) return out;
    for (const std::string& id : d.items) {
        const rm::season::Item* it = season->Find(id);
        if (it == nullptr) continue;
        const bool picture = !it->picture.empty();
        rm::looks::GiveLine line;
        switch (it->kind) {
            case rm::season::Kind::Title: line.kind = "TITLE"; line.name = UpperText(it->text); break;
            case rm::season::Kind::Plate: line.kind = picture ? "BANNER" : "PLATE"; line.name = UpperText(it->name); break;
            case rm::season::Kind::Badge: line.kind = picture ? "EMBLEM" : "BADGE"; line.name = UpperText(it->name); break;
            case rm::season::Kind::Colour: line.kind = "NAME COLOUR"; line.name = UpperText(it->name); break;
            default: continue;
        }
        out.push_back(std::move(line));
    }
    return out;
}

/// Y's word on a tile with looks the player has ("Wear", "Take off"; "" none: Y does nothing there).
inline std::string WearWord(const rm::achievements::Catalogue& cat, const rm::Profile& p, const std::string& tile, bool everything) {
    if (tile.empty() || rm::looks::TileLooks(cat, p, tile, everything).empty()) return {};
    return rm::looks::TileWorn(cat, p, tile, everything) ? "Take off" : "Wear";
}

inline float Share(std::int64_t count, std::int64_t goal) {
    return goal > 0 ? std::clamp(static_cast<float>(static_cast<double>(count) / static_cast<double>(goal)), 0.0f, 1.0f) : 0.0f;
}

inline void Replace(std::string& s, const std::string& from, const std::string& to) {
    if (from.empty()) return;
    for (std::size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size())) s.replace(at, from.size(), to);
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

}  // namespace detail

/// The screen: every tile, tab by tab in the catalogue's order, and each one's card (nativemenu::AchievementCard; the
/// user's answers on the Achievements that fit workshop, 2026-12-13): the card says it all, so a tile's help is its goal.
struct Built {
    std::vector<nativemenu::Item> items;
    std::vector<nativemenu::AchievementCard> cards;  // by item
};

inline Built Build(const Inputs& in) {
    using namespace rm::achievements;
    using Card = nativemenu::AchievementCard;
    Built out;
    if (in.cat == nullptr || in.profile == nullptr) return out;
    const Catalogue& cat = *in.cat;
    const rm::Profile& p = *in.profile;
    const auto push = [&](nativemenu::Item item, Card card) {
        item.help = card.goal.empty() ? card.name : card.goal;
        out.items.push_back(std::move(item));
        out.cards.push_back(std::move(card));
    };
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
                if (toStart > 0) head.detail = "IN " + std::to_string(toStart) + (toStart == 1 ? " DAY" : " DAYS");
                else if (toEnd > 0) head.detail = std::to_string(toEnd) + (toEnd == 1 ? " DAY LEFT" : " DAYS LEFT");
                else if (toEnd == 0) head.detail = "OVER";
                head.tint = toEnd == 0 ? kDark : Tint(Metal::Gold);
                head.locked = toEnd == 0;
                Card card;
                card.kind = Card::Kind::Checklist;
                card.name = e.name;
                card.tier = "EVENT";
                card.next = head.detail;
                card.goal = "Every mission done gives its title and badge, WINTER 2026 in the WARDROBE.";
                card.note = "A missed event never comes back. The boards' server counts the runs it took, online too.";
                card.head = "MISSIONS";
                int done = 0;
                std::vector<nativemenu::Item> missions;
                std::vector<Card> missionCards;
                for (const Mission& m : e.missions) {
                    nativemenu::Item item;
                    item.key = std::string(kMissionKey) + m.id;
                    item.category = tab.name;
                    item.label = m.name;
                    item.icon = m.icon;
                    item.level = "+" + Count(m.bounty) + " BOUNTY";
                    const auto it = std::find_if(in.server.missions.begin(), in.server.missions.end(),
                                                 [&](const ServerState::MissionProgress& mp) { return mp.id == m.id; });
                    const bool isDone = it != in.server.missions.end() && it->done;
                    const std::int64_t progress = it != in.server.missions.end() ? std::min(it->progress, m.target) : 0;
                    item.detail = isDone ? "DONE" : in.server.reached ? Count(progress) + " / " + Count(m.target) : Count(m.target);
                    item.tint = isDone ? Tint(Metal::Gold) : kDark;
                    item.metal = MetalRank(Metal::Gold);
                    item.cast = isDone;
                    done += isDone ? 1 : 0;
                    Card::Line line;
                    line.icon = m.icon;
                    line.name = m.name;
                    line.sub = m.text;
                    line.gives = item.level;
                    line.metal = MetalRank(Metal::Gold);
                    line.done = isDone;
                    line.count = isDone ? std::string("DONE") : in.server.reached ? Count(progress) + " / " + Count(m.target) : std::string();
                    line.bar = isDone || !in.server.reached ? -1.0f : detail::Share(progress, m.target);
                    card.lines.push_back(line);
                    Card mc;
                    mc.name = m.name;
                    mc.tier = item.level;
                    mc.tierMetal = MetalRank(Metal::Gold);
                    mc.next = isDone ? std::string("DONE") : std::string();
                    mc.nextMetal = -1;
                    mc.goal = m.text;
                    if (!in.server.reached) mc.note = "The boards' server counts it.";
                    if (in.server.reached) {
                        mc.bar = isDone ? 1.0f : detail::Share(progress, m.target);
                        mc.count = Count(isDone ? m.target : progress) + " / " + Count(m.target);
                    }
                    mc.after = "A mission of " + e.name + ". Every one done gives its title and badge.";
                    mc.tileBar = in.server.reached ? mc.bar : -1.0f;
                    mc.tileCount = item.detail;
                    mc.tileDone = isDone;
                    missions.push_back(std::move(item));
                    missionCards.push_back(std::move(mc));
                }
                card.tileLine = std::to_string(done) + " OF " + std::to_string(e.missions.size()) + " DONE";
                card.tileCount = head.detail;
                push(std::move(head), std::move(card));
                for (std::size_t i = 0; i < missions.size(); ++i) push(std::move(missions[i]), std::move(missionCards[i]));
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
                Card card;
                card.kind = Card::Kind::Checklist;
                card.name = in.plain(ch.name);
                card.head = "MASTERY";
                int have = 0;
                for (const std::string& kind : cat.mastery_kinds) {
                    const Def* d = cat.Find(Catalogue::MasteryId(ch.id, kind));
                    if (d == nullptr) continue;
                    const Progress pr = ProgressOf(cat, *d, p, in.live);
                    if (pr.done) ++have;
                    item.pips.push_back(pr.done ? MetalRank(d->metal) : -MetalRank(d->metal));
                    Card::Line line;
                    line.icon = d->icon;
                    line.name = d->name;
                    line.sub = d->TextAt(1);
                    detail::Replace(line.sub, " as " + ch.name, "");  // the card is theirs: "Kill 500 enemies."
                    const auto gives = rm::looks::GiveLines(cat, *d);
                    if (!gives.empty()) line.gives = detail::LookWords(gives.front());
                    line.metal = MetalRank(d->metal);
                    line.done = pr.done;
                    line.count = pr.done ? std::string("DONE") : Count(std::min(pr.count, d->target)) + " / " + Count(d->target);
                    line.bar = pr.done ? -1.0f : detail::Share(pr.count, d->target);
                    card.lines.push_back(std::move(line));
                }
                const int all = static_cast<int>(cat.mastery_kinds.size());
                const std::string master = UpperText(cat.MasteryTitle(ch.id));
                item.level = std::to_string(have) + " OF " + std::to_string(all);
                item.detail = have == all && all > 0 ? master : std::string();
                item.tint = have == all && all > 0 ? Tint(Metal::Gold) : have > 0 ? Tint(Metal::Bronze) : kDark;
                if (have == all && all > 0) {
                    item.metal = MetalRank(Metal::Gold);
                    item.cast = true;
                }
                card.tier = item.level;
                card.next = have == all && all > 0 ? master : "ALL FIVE: " + master;
                card.nextMetal = have == all && all > 0 ? MetalRank(Metal::Gold) : 0;
                card.after = have == all && all > 0 ? "ALL FIVE DONE: THE TITLE " + master : "ALL FIVE: THE TITLE " + master;
                card.tileLine = have == all && all > 0 ? master : std::string();
                card.tileLineMetal = MetalRank(Metal::Gold);
                card.tileCount = have == all && all > 0 ? std::string() : item.level;
                card.wear = detail::WearWord(cat, p, "mas-" + ch.id, in.everything);
                push(std::move(item), std::move(card));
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
                    Card card;
                    card.name = item.label;
                    card.tier = item.level;
                    card.next = open ? "OPEN" : "LOCKED";
                    card.nextMetal = open ? -1 : 0;
                    card.goal = in.plain(text);
                    if (!open && ch.target > 0) {
                        card.bar = detail::Share(ch.current, ch.target);
                        card.count = Count(std::min(ch.current, ch.target)) + " / " + Count(ch.target);
                    }
                    card.tileBar = open ? 1.0f : card.bar;
                    card.tileCount = item.detail;
                    card.tileDone = open;
                    card.tileDim = !open;
                    push(std::move(item), std::move(card));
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
            const bool pinned = !detail::Pinned(p, d.id).empty();
            nativemenu::Item item;
            item.key = std::string(kKey) + d.id;
            item.category = tab.name;
            item.icon = d.icon;
            item.badge = in.fresh.count(d.id) ? "NEW" : detail::Pinned(p, d.id);
            const std::string rarity = RarityText(in.server, d.id);
            const bool secret = d.tab == Tab::Secrets && !earned;
            item.label = secret ? std::string("???") : d.name;
            Card card;
            card.name = item.label;
            const std::string on = earned && mark != p.achievements.earned.end() ? ShortDate(mark->second.at, in.now) : std::string();
            card.foot = detail::Foot(earned, on, RarityShare(in.server, d.id), pinned);
            if (earned) card.pin = pinned ? "Unpin" : "Pin";
            if (d.tab == Tab::Career) {
                const int shown = std::max(1, std::min(pr.tier + (pr.done ? 0 : 1), pr.tiers));
                item.tint = earned ? Tint(d.MetalAt(pr.tier, cat.tier_metals)) : kDark;
                item.metal = MetalRank(d.MetalAt(std::max(1, pr.tier), cat.tier_metals));
                item.cast = earned;
                item.pips = TierPips(cat, d, pr.tier);
                item.level = earned ? "TIER " + Roman(pr.tier) + " OF " + Roman(pr.tiers) : "TIER " + Roman(1) + " NEXT";
                item.detail = pr.done ? "DONE" : Count(pr.count) + " / " + Count(pr.next_goal);
                card.kind = Card::Kind::Tiers;
                card.tier = earned ? item.level : std::string("NOT EARNED YET");
                card.tierMetal = earned ? MetalRank(d.MetalAt(pr.tier, cat.tier_metals)) : 0;
                if (pr.done) {
                    card.next = "EVERY TIER EARNED";
                    card.nextMetal = -1;
                } else {
                    card.next = "NEXT: " + Roman(pr.tier + 1) + ", " + MetalLabel(d.MetalAt(pr.tier + 1, cat.tier_metals));
                    card.nextMetal = MetalRank(d.MetalAt(pr.tier + 1, cat.tier_metals));
                }
                card.goal = d.TextAt(shown);
                card.bar = pr.done ? 1.0f : detail::Share(pr.count, pr.next_goal);
                card.count = pr.done ? Count(pr.count) : Count(pr.count) + " / " + Count(pr.next_goal);
                card.head = "TIERS";
                const auto gives = rm::looks::GiveLines(cat, d);
                for (int t = 1; t <= d.TierCount(); ++t) {
                    Card::Line line;
                    line.mark = Roman(t);
                    line.name = Count(d.GoalAt(t));
                    const std::size_t at = static_cast<std::size_t>(t - 1);
                    if (at < cat.tier_credits.size()) line.credits = "+" + Count(cat.tier_credits[at]) + " CR";
                    for (const rm::looks::GiveLine& g : gives)
                        if (g.tier == t) line.gives += (line.gives.empty() ? "" : ", ") + detail::LookWords(g);
                    line.metal = MetalRank(d.MetalAt(t, cat.tier_metals));
                    line.done = t <= pr.tier;
                    line.next = t == pr.tier + 1;
                    card.lines.push_back(std::move(line));
                }
                for (const rm::looks::GiveLine& g : gives) {
                    if (!g.climbs) continue;
                    std::string words = g.name;
                    std::transform(words.begin(), words.end(), words.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                    card.after = (g.tier > 1 ? "From tier " + Roman(g.tier) + " the " : std::string("The ")) + words +
                                 " badge takes each tier's metal.";
                }
                card.tileBar = card.bar;
                card.tileCount = item.detail;
                card.tileDone = pr.done;
            } else {
                item.tint = earned ? Tint(d.metal) : kDark;
                item.metal = MetalRank(d.metal);
                item.cast = earned;
                item.level = MetalLabel(d.metal);
                const int times = d.repeats && mark != p.achievements.earned.end() ? mark->second.times : 0;
                if (times > 1) item.detail = std::to_string(times) + " TIMES";
                else item.detail = earned ? "EARNED" : rarity.empty() ? std::string() : rarity;
                card.tier = MetalLabel(d.metal);
                card.tierMetal = MetalRank(d.metal);
                if (earned) {
                    card.next = times > 1 ? "EARNED " + std::to_string(times) + " TIMES" : std::string("EARNED");
                    card.nextMetal = -1;
                }
                // A secret: its hint until it is earned (the user's quick pick: on its square too, under the ???).
                card.goal = secret ? "A secret. " + d.hint : d.text;
                if (!d.PcCounted()) card.note = d.tab == Tab::Ladder ? "The boards' server checks it when the day or season closes."
                                                                       : "The boards' server checks it.";
                if (d.repeats) card.note += (card.note.empty() ? "" : " ") + std::string("Counted each time.");
                if (!secret) {
                    const auto gives = d.PcCounted() ? rm::looks::GiveLines(cat, d) : detail::ServerGiveLines(in.season, d);
                    for (const rm::looks::GiveLine& g : gives) {
                        Card::Line line;
                        line.mark = g.kind;
                        line.name = g.name;
                        card.lines.push_back(std::move(line));
                    }
                    if (!card.lines.empty()) card.head = "GIVES";
                    if (earned && !d.PcCounted() && !d.items.empty()) card.after = "Its looks are in the WARDROBE.";
                }
                card.tileLine = secret ? d.hint : std::string(MetalLabel(d.metal));
                card.tileLineMetal = secret ? 0 : MetalRank(d.metal);
                card.tileCount = earned ? item.detail : std::string();
                if (!earned && !secret && d.target > 0) {  // one that counts to its goal (Hourglass Hunter's maps)
                    card.bar = card.tileBar = detail::Share(pr.count, d.target);
                    card.count = card.tileCount = item.detail = Count(std::min(pr.count, d.target)) + " / " + Count(d.target);
                }
                card.tileDone = earned;
            }
            if (d.PcCounted()) card.wear = detail::WearWord(cat, p, d.id, in.everything);
            push(std::move(item), std::move(card));
        }
    }
    return out;
}

/// Every tile of the screen (Build's items).
inline std::vector<nativemenu::Item> Items(const Inputs& in) { return Build(in).items; }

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

/// The worn title's item (nullopt: none, or no longer earned): the PC's, from an achievement.
inline std::optional<rm::season::Item> WornTitleItem(const rm::achievements::Catalogue& cat, const rm::Profile& p, bool everything = false) {
    const std::string id = rm::looks::Worn(cat, p, everything).title;
    if (id.empty()) return std::nullopt;
    for (const rm::season::Item& it : rm::looks::Items(cat))
        if (it.id == id) return it;
    return std::nullopt;
}
/// ...its words ("" none).
inline std::string WornTitle(const rm::achievements::Catalogue& cat, const rm::Profile& p, bool everything = false) {
    const auto it = WornTitleItem(cat, p, everything);
    return it ? it->text : std::string();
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
    if (const auto worn = WornTitleItem(cat, p, everything); worn && !worn->text.empty()) {
        const std::string title = UpperText(worn->text);
        tile("ach-title", "TITLE: " + title, "Worn from the WARDROBE (the SHOP) or ACHIEVEMENTS.", "badge", title, "TITLE WORN");
        // In its own ink (its metal's, as on the player's name; the Achievements that fit workshop: "in its own letters").
        if (const std::uint32_t ink = namelook::TitleInk(worn->metal); ink != 0) out.back().tint = 0xFF000000u | ink;
    }
    for (const std::string& id : p.achievements.pins) {
        const Def* d = cat.Find(id);
        const auto mark = p.achievements.earned.find(id);
        if (d == nullptr || mark == p.achievements.earned.end()) continue;
        const int tier = std::max(1, mark->second.tier);
        const Metal m = d->tab == Tab::Career ? d->MetalAt(tier, cat.tier_metals) : d->metal;
        tile("ach-pin/" + id, UpperText(TierName(*d, tier)), UpperText(TierName(*d, tier)) + "\nPinned from ACHIEVEMENTS, and unpinned there.",
             "medal", MetalLabel(m), UpperText(TierName(*d, tier)));
        out.back().icon = d->icon;
        out.back().tint = Tint(m);
        out.back().metal = MetalRank(m);
        out.back().cast = true;
    }
    return out;
}

}  // namespace rmre5::achmenus
