#pragma once

// The online leaderboards' screens (rm/leaderboard.h; the plan's step 3, https://claude.ai/artifact/2tedTkTJJCF2sTyef3NAxN,
// the user's answers of 2026-12-02, and the Leaderboards Refined canvas, https://claude.ai/artifact/CxsW5tjQMhMTo6h5wRGF8J,
// "start now"): LEADERBOARDS, one board at a time in a table (LB and RB the boards, Y the period, X a character), the run
// under the cursor previewed and the player's own place; a run opened (A) arena by arena beside the player's best; the
// name on the boards typed on a keyboard grid; the first time's card (the Steam name offered); and where a run landed, for
// the run's end. Pure: the adapter (mod.cpp) builds them from what the service answered; the tests check them.

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "intermission_screens.h"
#include "meta_menus.h"
#include "native_menu.h"
#include "rm/content.h"
#include "rm/daily.h"
#include "rm/leaderboard.h"
#include "rm/score.h"

namespace rmre5::boardmenus {

/// A board as the screen knows it: asked and waiting, the last call's failure, and its page once answered.
struct Board {
    bool waiting = false;
    std::string error;
    std::optional<rm::leaderboard::Page> page;
};

/// "4m 05s", "1h 02m 03s" (the menus' font has no colon).
inline std::string Clock(double seconds) {
    const auto s = static_cast<long long>(seconds < 0 ? 0 : seconds + 0.5);
    char text[32];
    if (s >= 3600) std::snprintf(text, sizeof(text), "%lldh %02lldm %02llds", s / 3600, (s / 60) % 60, s % 60);
    else std::snprintf(text, sizeof(text), "%lldm %02llds", s / 60, s % 60);
    return text;
}

using PortraitFn = std::function<int(const std::string&, const std::string&)>;

/// A character's name and an outfit's ("Sheva Alomar", "BSAA"); the IDs when the content does not know them.
inline std::string CharacterName(const rm::Content& content, const std::string& id) {
    const rm::CharacterDef* c = content.FindCharacter(id);
    return c != nullptr && !c->name.empty() ? c->name : id;
}
inline std::string SkinName(const rm::Content& content, const std::string& character, const std::string& skin) {
    if (const rm::CharacterDef* c = content.FindCharacter(character)) {
        for (const rm::SkinDef& s : c->skins) {
            if (s.id == skin && !s.name.empty()) return s.name;
        }
    }
    return skin;
}

/// "2 of 3 beaten", "beaten", "fell to it", "none": the boss arenas of a run.
inline std::string BossesLine(const std::vector<rm::leaderboard::RowArena>& arenas) {
    int bosses = 0, beaten = 0;
    std::string last;
    for (const auto& a : arenas) {
        if (!a.boss) continue;
        ++bosses;
        beaten += a.cleared ? 1 : 0;
        last = a.map;
    }
    if (bosses == 0) return "none reached";
    if (bosses == 1) return last + (beaten == 1 ? ", beaten" : ", not beaten");
    return std::to_string(beaten) + " of " + std::to_string(bosses) + " beaten";
}

/// A run's Ascension, as the board counts it: "544,870 raised to 926,279" (the boards rank the raised score).
inline std::string AscensionLine(const rm::leaderboard::Row& r) {
    return rm::score::FormatPoints(r.total) + " raised to " + rm::score::FormatPoints(r.ranked);
}

/// A board's places shown together: whether places are skipped above the row at `i` (the top ten, then the player's own
/// far below).
inline bool GapBefore(const std::vector<rm::leaderboard::Row>& rows, std::size_t i) {
    if (i == 0) return rows[0].place > 1;
    const std::int64_t above = rows[i - 1].place;
    if (rows[i].place == above) return false;
    std::int64_t tied = 0;
    for (const auto& r : rows) tied += r.place == above ? 1 : 0;
    return above + tied < rows[i].place;
}

/// The words after a place: "today", "this week", "all time".
inline std::string PlaceLine(std::int64_t place, rm::leaderboard::Period period, bool verified) {
    return rm::leaderboard::Ordinal(place) + " " + rm::leaderboard::PeriodWords(period) + (verified ? ", Steam linked" : "");
}

/// What a tab's strip says: the daily's day and draw (`dailyInfo`, from the adapter), else what the board ranks.
inline std::vector<std::string> TabInfo(const rm::leaderboard::Tab& tab, std::string_view today, const std::vector<std::string>& dailyInfo,
                                        const std::vector<std::string>& dailyTwoInfo = {}) {
    std::vector<std::string> info;
    if (tab.today) {
        info.push_back(metamenus::Caps(rm::DailyLabel(today)));
        for (const std::string& line : tab.coop_daily ? dailyTwoInfo : dailyInfo) info.push_back(line);
        return info;
    }
    std::string about = tab.about;
    for (char& c : about) {
        if (c == '\n') c = ' ';
    }
    info.push_back(about);
    return info;
}

/// LEADERBOARDS: the items (a tab's rows under its title, or its one placeholder: "lb/<tab>", press: ask again; a row
/// "lb/<tab>/<player>", press: open its run) and the table the overlay draws from them.
struct BoardScreenParts {
    std::vector<nativemenu::Item> items;
    std::shared_ptr<nativemenu::BoardTable> table;
};

// An online pair's row (2026-12-21, the "Online: the same run as solo" workshop's L, L1 "pair": one CO-OP row for the two, the
// host's name first, both busts): its key's player part ("<host>+<partner>"; a one-player row's its player), its name ("HOST &
// GUEST") and who played it.
// The Online leaderboards workshop (2026-12-24): a record whose partner's has not come is the row of its side only, its partner
// named when the record knows them (no partner's character: one bust); one player in both seats is their name once.
inline std::string RowKey(const rm::leaderboard::Row& r) { return r.partner.empty() ? r.player : r.player + "+" + r.partner; }
inline std::string RowName(const rm::leaderboard::Row& r, const metamenus::TextFn& plain) {
    if (r.players>2) {
        std::string names = plain(r.name);
        for (const auto& member : r.team) names += " & " + plain(member.name);
        return names;
    }
    return r.partner.empty() || r.partner_name.empty() ? plain(r.name) : plain(r.name) + " & " + plain(r.partner_name);
}
inline std::string RowWho(const rm::Content& content, const rm::leaderboard::Row& r) {
    const std::string host = metamenus::Who(content, r.character_id, r.skin_id);
    return r.partner.empty() || r.partner_character.empty() ? host : host + " & " + metamenus::Who(content, r.partner_character, r.partner_skin);
}
// The preview's ONLINE line ("" none): who hosted and with whom, or how much of the pair is there.
inline std::string OnlineLine(const rm::leaderboard::Row& r, const metamenus::TextFn& plain) {
    if (r.players>2) return std::to_string(r.team.size()+1) + "/" + std::to_string(r.players) + " records";
    if (r.BothSeats()) return "Both seats: " + plain(r.name);
    if (r.Lone()) return r.partner_name.empty() ? plain(r.name) + "'s record only" : plain(r.partner_name) + "'s record to come";
    if (!r.partner.empty()) return "Host " + plain(r.name) + ", with " + plain(r.partner_name);
    return {};
}

struct BoardInputs {
    const std::vector<rm::leaderboard::Tab>* tabs = nullptr;
    const std::vector<Board>* boards = nullptr;
    std::string me;                     // the player's ID
    std::string today;                  // the UTC date
    rm::leaderboard::Period period = rm::leaderboard::Period::Today;
    rm::leaderboard::EmSide em = rm::leaderboard::EmSide::All;  // Enhanced Movement's side (LT)
    std::string characterName;          // the filter's character ("" all)
    std::vector<std::string> dailyInfo; // the daily's draw: "Sheva Alomar (BSAA)", "Short, 4 arenas", "Perks: ..."
    std::vector<std::string> dailyTwoInfo;  // DAILY FOR TWO's: "Chris Redfield (BSAA) & Sheva Alomar (Tribal)", "Short, 4 arenas"
    std::string dailyNote;              // "Resets in 8h 54m"
    // The two-player boards' length chip (RT): the chips and the one shown (nullptr: none).
    const std::vector<rm::leaderboard::LengthChip>* lengthChips = nullptr;
    int lengthChip = 0;
};

inline BoardScreenParts BoardScreen(const rm::Content& content, const BoardInputs& in, const metamenus::TextFn& plain = metamenus::Same,
                                    const PortraitFn& portrait = {}) {
    using namespace rm::leaderboard;
    BoardScreenParts out;
    auto table = std::make_shared<nativemenu::BoardTable>();
    for (int p = 0; p < 3; ++p) table->periods.push_back(PeriodTitle(static_cast<Period>(p)));
    table->period = static_cast<int>(in.period);
    for (int s = 0; s < 3; ++s) table->emSides.push_back(EmSideTitle(static_cast<EmSide>(s)));
    table->emSide = static_cast<int>(in.em);
    table->character = in.characterName.empty() ? std::string("ALL CHARACTERS") : metamenus::Caps(in.characterName);
    if (in.lengthChips != nullptr) {
        for (const LengthChip& chip : *in.lengthChips) table->lengths.push_back(chip.title);
        table->length = std::clamp(in.lengthChip, 0, std::max(0, static_cast<int>(table->lengths.size()) - 1));
    }
    if (in.tabs == nullptr || in.boards == nullptr) {
        out.table = table;
        return out;
    }
    const auto& tabs = *in.tabs;
    const auto& boards = *in.boards;
    for (std::size_t i = 0; i < tabs.size() && i < boards.size(); ++i) {
        const Tab& tab = tabs[i];
        const Board& b = boards[i];
        const std::string key = "lb/" + std::to_string(i);
        nativemenu::BoardTable::Tab t;
        t.title = tab.title;
        t.info = TabInfo(tab, in.today, in.dailyInfo, in.dailyTwoInfo);
        if (tab.today) t.note = in.dailyNote;
        t.lengths = tab.lengths && !table->lengths.empty();
        if (b.page) {
            t.count = metamenus::Caps(metamenus::Count(b.page->entries, "player", "players")) + " " +
                      metamenus::Caps(PeriodWords(in.period));
        } else if (!b.error.empty()) {
            t.count = "NO ANSWER";
            t.status = "NO ANSWER";
        } else {
            t.count = "LOADING";
            t.status = "LOADING";
        }
        const Row* mine = b.page ? Mine(*b.page, in.me) : nullptr;
        if (mine != nullptr) {
            t.youTitle = "YOU, " + metamenus::Caps(Ordinal(mine->place));
            const int top = TopPercent(mine->place, b.page->entries);
            t.youSub = top > 0 ? "top " + std::to_string(top) + " percent" : std::string();
            const std::string figure = rm::score::FormatPoints(mine->ranked) + " points";
            if (mine->place == 1) {
                t.youLine = figure + ". First place.";
            } else if (const auto up = NextUp(*b.page, *mine)) {
                t.youLine = figure + ", " + rm::score::FormatPoints(up->points) + " points behind " + Ordinal(up->place) + ".";
            } else {
                t.youLine = figure + ".";
            }
        } else if (b.page && !in.me.empty()) {
            t.youTitle = "YOU";
            t.youSub = "not on this board " + PeriodWords(in.period);
            t.youLine = tab.coop_daily       ? "Host or join today's DAILY FOR TWO in ONLINE CO-OP to get on it."
                        : tab.today          ? "Play today's daily to get on it."
                        : tab.online == 1    ? "Finish an online run to get on it."
                                             : "Finish a run to get on it.";
        }
        table->tabs.push_back(std::move(t));

        const auto placeholder = [&](std::string label, std::string help) {
            nativemenu::Item item;
            item.key = key;
            item.category = tab.title;
            item.label = std::move(label);
            item.help = std::move(help);
            out.items.push_back(std::move(item));
            nativemenu::BoardTable::Row row;
            row.tab = static_cast<int>(i);
            row.entry = false;
            row.name = out.items.back().label;
            table->rows.push_back(std::move(row));
        };
        if (!b.page) {
            if (!b.error.empty()) placeholder("NO ANSWER", "The leaderboards did not answer (" + b.error + ").\nPress to try again.");
            else placeholder("LOADING", "Asking the leaderboards.");
            continue;
        }
        if (b.page->rows.empty()) {
            placeholder("NO RUNS YET", in.em == EmSide::With ? "No runs here yet with Move While Aiming or Enhanced Movement."
                                       : tab.coop_daily && in.period == Period::Today ? "No pair has posted today's DAILY FOR TWO yet: play it to be the first."
                                       : tab.today && in.period == Period::Today ? "No one has posted today's daily yet: play it to be the first."
                                                                                : "No one has posted here yet: finish a run to be the first.");
            continue;
        }
        for (std::size_t k = 0; k < b.page->rows.size(); ++k) {
            const Row& r = b.page->rows[k];
            const bool isMine = r.Played(in.me);
            nativemenu::Item item;
            item.key = key + "/" + RowKey(r);
            item.category = tab.title;
            item.label = RowName(r, plain);
            item.help = RowWho(content, r);
            if (portrait) item.portrait = portrait(r.character_id, r.skin_id);
            if (isMine) item.color = 0xFFE8B54Au;
            out.items.push_back(std::move(item));

            nativemenu::BoardTable::Row row;
            row.tab = static_cast<int>(i);
            row.rank = static_cast<int>(std::min<std::int64_t>(r.place, 1000000));
            row.place = std::to_string(r.place);
            row.name = RowName(r, plain);
            if (portrait) for (const auto& member : r.team) row.teamPortraits.push_back(portrait(member.character,member.skin));
            if (portrait && !r.partner.empty() && !r.partner_character.empty()) row.partnerPortrait = portrait(r.partner_character, r.partner_skin);
            row.score = rm::score::FormatPoints(r.ranked);
            row.asc = r.ascension > 0 ? std::to_string(r.ascension) : std::string("-");
            row.arenas = r.endless ? std::to_string(r.arenas_cleared) : std::to_string(r.arenas_cleared) + "/" + std::to_string(r.arena_count);
            row.time = Clock(r.seconds);
            row.kills = rm::score::FormatPoints(r.kills);
            row.hits = r.hits >= 0 ? rm::score::FormatPoints(r.hits) : std::string("-");
            row.verified = r.verified;
            row.em = r.em && in.em == EmSide::All;  // a side's rows are all one side
            row.mine = isMine;
            row.gapBefore = GapBefore(b.page->rows, k);
            row.title = RowName(r, plain);
            row.sub = PlaceLine(r.place, in.period, r.verified);
            row.stats.push_back({"SCORE", rm::score::FormatPoints(r.ranked)});
            row.stats.push_back({"WHO", RowWho(content, r)});
            if (const std::string online = OnlineLine(r, plain); !online.empty()) row.stats.push_back({"ONLINE", online});
            if (r.em) row.stats.push_back({"WITH EM", "Move while aiming or Enhanced Movement"});
            if (r.ascension > 0) row.stats.push_back({"ASCENSION " + std::to_string(r.ascension), AscensionLine(r)});
            if (!r.arenas.empty()) row.stats.push_back({"BOSS", BossesLine(r.arenas)});
            // The Cheaters workshop (2026-12-17, "redone arenas shown on the boards").
            if (const int redone = rm::leaderboard::RedoneArenas(r.arenas); redone > 0) {
                row.stats.push_back({"REDONE", metamenus::Count(redone, "arena played again", "arenas played again")});
            }
            if (r.hits >= 0) row.stats.push_back({"HITS TAKEN", rm::score::FormatPoints(r.hits) + " in " + metamenus::Count(static_cast<std::int64_t>(r.arenas.empty() ? r.arenas_cleared : static_cast<int>(r.arenas.size())), "arena", "arenas")});
            if (!r.version.empty()) row.stats.push_back({"VERSION", r.version});
            for (const auto& a : r.arenas) row.bars.push_back({plain(a.map), a.score, a.boss});
            table->rows.push_back(std::move(row));
            if (isMine) table->canJump = true;
        }
    }
    out.table = table;
    return out;
}

/// The item a tab's own row is on ("lb/<tab>/<me>", or an online pair's "lb/<tab>/<host>+<partner>" with the player either);
/// -1 none.
inline int MineIndex(const std::vector<nativemenu::Item>& items, int tab, std::string_view me) {
    if (me.empty()) return -1;
    const std::string base = "lb/" + std::to_string(tab) + "/";
    const std::string mine = std::string(me);
    for (std::size_t i = 0; i < items.size(); ++i) {
        const std::string& key = items[i].key;
        if (key.rfind(base, 0) != 0) continue;
        const std::string who = key.substr(base.size());
        const auto plus = who.find('+');
        if (who == mine || (plus != std::string::npos && (who.substr(0, plus) == mine || who.substr(plus + 1) == mine)))
            return static_cast<int>(i);
    }
    return -1;
}

/// The tab of a LEADERBOARDS item key ("lb/3", "lb/3/<player>"); -1 none.
inline int TabOfKey(const std::string& key) {
    if (key.rfind("lb/", 0) != 0 || key.size() < 4) return -1;
    int tab = 0;
    std::size_t i = 3;
    for (; i < key.size() && key[i] >= '0' && key[i] <= '9'; ++i) tab = tab * 10 + (key[i] - '0');
    return i > 3 ? tab : -1;
}

// ---- a run, opened --------------------------------------------------------------------------------------------------

struct RunCardInputs {
    const rm::leaderboard::Tab* tab = nullptr;
    const rm::leaderboard::Page* page = nullptr;
    std::string me;
    std::string today;
    rm::leaderboard::Period period = rm::leaderboard::Period::Today;
    bool hideBest = false;
    std::function<std::string(std::int64_t run)> report;  // the report's state for a run ("" none)
    std::string length;  // the length chip's on a two-player board ("SHORT"; "" every length)
};

struct RunCardParts {
    std::vector<nativemenu::Item> items;  // "run/<player>": one per run on the board, by place
    std::shared_ptr<std::vector<nativemenu::BoardRun>> runs;
};

inline RunCardParts RunCards(const rm::Content& content, const RunCardInputs& in, const metamenus::TextFn& plain = metamenus::Same,
                             const PortraitFn& portrait = {}) {
    using namespace rm::leaderboard;
    RunCardParts out;
    out.runs = std::make_shared<std::vector<nativemenu::BoardRun>>();
    if (in.tab == nullptr || in.page == nullptr) return out;
    const Tab& tab = *in.tab;
    const Page& page = *in.page;
    const Row* mine = Mine(page, in.me);
    const std::string boardName = tab.title + (in.length.empty() ? std::string() : " " + in.length) + ", " +
                                  (tab.today && in.period == Period::Today ? metamenus::Caps(rm::DailyLabel(in.today))
                                                                           : metamenus::Caps(PeriodWords(in.period)));
    for (std::size_t k = 0; k < page.rows.size(); ++k) {
        const Row& r = page.rows[k];
        nativemenu::Item item;
        item.key = "run/" + RowKey(r);
        item.category = item.key;  // LB and RB step run to run
        item.label = RowName(r, plain);
        out.items.push_back(std::move(item));

        nativemenu::BoardRun card;
        card.name = metamenus::Caps(RowName(r, plain));
        card.place = metamenus::Caps(Ordinal(r.place)) + " OF " + rm::score::FormatPoints(page.entries);
        card.board = boardName;
        card.verified = r.verified;
        card.mine = r.Played(in.me);
        card.character = metamenus::Caps(CharacterName(content, r.character_id));
        card.outfit = SkinName(content, r.character_id, r.skin_id) + " outfit";
        card.portrait = portrait ? portrait(r.character_id, r.skin_id) : -1;
        if (!r.partner.empty() && !r.partner_character.empty()) {  // an online pair's (L1 "pair"): the guest's bust beside the host's
            card.partnerCharacter = metamenus::Caps(CharacterName(content, r.partner_character));
            card.partnerOutfit = SkinName(content, r.partner_character, r.partner_skin) + " outfit";
            card.partnerPortrait = portrait ? portrait(r.partner_character, r.partner_skin) : -1;
        }
        for (const std::string& id : r.perks) {
            nativemenu::BoardRun::Perk perk;
            if (const rm::PerkDef* def = content.FindPerk(id)) {
                perk.name = plain(def->name);
                perk.slot = metamenus::Caps(std::string(rm::PerkCategoryName(def->category)));
                perk.icon = def->icon;
                perk.argb = intermission::RarityColour(rm::RarityName(def->rarity));
            } else {
                perk.name = id;
            }
            card.perks.push_back(std::move(perk));
        }
        card.totals.push_back({"SCORE", rm::score::FormatPoints(r.ranked)});
        if (r.ascension > 0) card.totals.push_back({"ASCENSION " + std::to_string(r.ascension), AscensionLine(r)});
        card.totals.push_back({"TIME", Clock(r.seconds)});
        card.totals.push_back({"KILLS", rm::score::FormatPoints(r.kills)});
        if (r.hits >= 0) card.totals.push_back({"HITS TAKEN", rm::score::FormatPoints(r.hits)});
        if (const int redone = rm::leaderboard::RedoneArenas(r.arenas); redone > 0) card.totals.push_back({"REDONE", std::to_string(redone)});
        card.totals.push_back({"ARENAS", r.endless ? std::to_string(r.arenas_cleared) + " cleared"
                                                   : std::to_string(r.arenas_cleared) + " of " + std::to_string(r.arena_count)});
        if (!r.posted.empty()) card.totals.push_back({"POSTED", r.posted});
        if (!r.version.empty()) card.totals.push_back({"VERSION", r.version});

        const bool compare = mine != nullptr && !card.mine && !in.hideBest;
        card.hasBest = mine != nullptr && !card.mine;
        std::int64_t widest = 1;
        for (const auto& a : r.arenas) widest = std::max(widest, a.score);
        if (compare) {
            for (const auto& a : mine->arenas) widest = std::max(widest, a.score);
        }
        std::int64_t worstGap = 0;
        std::string worstMap;
        for (const auto& a : r.arenas) {
            nativemenu::BoardRun::Arena row;
            row.n = std::to_string(a.n);
            row.map = plain(a.map) + (a.redo ? " (REDONE)" : "");
            row.points = rm::score::FormatPoints(a.score);
            row.time = Clock(a.seconds);
            row.kills = rm::score::FormatPoints(a.kills);
            row.hits = rm::score::FormatPoints(a.hits);
            row.boss = a.boss;
            row.cleared = a.cleared;
            row.bar = static_cast<float>(static_cast<double>(a.score) / static_cast<double>(widest));
            if (compare) {
                const RowArena* own = nullptr;
                for (const auto& m : mine->arenas) {
                    if (m.n == a.n) own = &m;
                }
                if (own != nullptr) {
                    row.you = rm::score::FormatPoints(own->score);
                    row.youBar = static_cast<float>(static_cast<double>(own->score) / static_cast<double>(widest));
                    const std::int64_t gap = a.score - own->score;
                    // From the player's side: "-5,900" where this run beat their best by that much.
                    row.diff = gap == 0 ? std::string("0") : (gap > 0 ? "-" : "+") + rm::score::FormatPoints(gap > 0 ? gap : -gap);
                    row.ahead = gap > 0;
                    if (gap > worstGap) {
                        worstGap = gap;
                        worstMap = row.map;
                    }
                } else {
                    row.you = "-";
                }
            }
            card.arenas.push_back(std::move(row));
        }
        if (card.mine) {
            card.summary = "Your best on this board.";
        } else if (mine == nullptr) {
            card.summary = "You have no run on this board " + PeriodWords(in.period) + ".";
        } else {
            const std::int64_t gap = r.ranked - mine->ranked;
            if (gap > 0) {
                card.summary = rm::score::FormatPoints(gap) + " points behind" +
                               (worstGap > 0 && !worstMap.empty() ? ", most of it in " + worstMap + " (" + rm::score::FormatPoints(worstGap) + ")." : std::string("."));
            } else if (gap < 0) {
                card.summary = rm::score::FormatPoints(-gap) + " points ahead of this run.";
            } else {
                card.summary = "Level with your best.";
            }
            card.best = "Your best: " + rm::score::FormatPoints(mine->ranked) + ", " + Ordinal(mine->place);
        }
        if (in.report && r.run > 0 && !card.mine) card.report = in.report(r.run);
        card.counter = std::to_string(k + 1) + " OF " + std::to_string(page.rows.size());
        out.runs->push_back(std::move(card));
    }
    return out;
}

// ---- the name on the boards ---------------------------------------------------------------------------------------

/// The keyboard's rows (the canvas's): letters, then digits; the last of the third row is SPACE.
inline constexpr const char* kKeyRows[] = {"QWERTYUIOP", "ASDFGHJKL.", "ZXCVBNM-_ ", "1234567890"};
inline constexpr int kKeyColumns = 10;

struct NameScreenParts {
    std::vector<nativemenu::Item> items;  // the keys ("name/char/<c>"), then "name/case", "name/delete", "name/steam", "name/done"
    std::shared_ptr<nativemenu::NameKeys> keys;
};

/// NAME: the keys and the actions. `steam` the Steam name offered ("" none: STEAM NAME locked); `place` and `score` the
/// player's best on the boards for ON THE BOARD ("" none).
inline NameScreenParts NameScreen(const std::string& draft, bool lower, const std::string& steam, const std::string& place = {},
                                  const std::string& score = {}) {
    using rm::leaderboard::CleanName;
    NameScreenParts out;
    auto k = std::make_shared<nativemenu::NameKeys>();
    const bool full = draft.size() >= rm::leaderboard::kNameMax;
    for (const char* row : kKeyRows) {
        for (const char* p = row; *p != 0; ++p) {
            char c = *p;
            if (lower && c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            nativemenu::Item item;
            item.key = std::string("name/char/") + c;
            item.label = c == ' ' ? std::string("SPACE") : std::string(1, c);
            item.help = c == ' ' ? std::string("Add a space.") : std::string("Add ") + c + ".";
            item.locked = full || (c == ' ' && (draft.empty() || draft.back() == ' '));
            out.items.push_back(std::move(item));
        }
    }
    k->keys = static_cast<int>(out.items.size());
    k->columns = kKeyColumns;
    const std::string clean = CleanName(draft);
    const std::string steamClean = CleanName(steam);
    const auto action = [&](std::string key, std::string label, std::string help, bool locked) {
        nativemenu::Item item;
        item.key = std::move(key);
        item.label = std::move(label);
        item.help = std::move(help);
        item.locked = locked;
        out.items.push_back(std::move(item));
    };
    action("name/case", lower ? "abc" : "ABC", "Switch the letters between uppercase and lowercase.", false);
    action("name/delete", "DELETE", "Take off the last character.", draft.empty());
    action("name/steam", "STEAM NAME", steamClean.empty() ? "Your Steam name has letters the boards can't show." : "Use " + steamClean + ".",
           steamClean.empty());
    action("name/done", "DONE", clean.empty() ? "A name has 2 to 24 letters, digits, spaces,\ndots, dashes or underscores." : "Keep " + clean + ".",
           clean.empty());
    k->name = draft;
    k->count = std::to_string(draft.size()) + " / " + std::to_string(rm::leaderboard::kNameMax);
    k->valid = !clean.empty();
    k->rule = k->valid ? "Letters, digits, spaces, dots, dashes and underscores; 2 to 24 of them."
                       : "A name needs 2 to 24 letters, digits, spaces, dots, dashes or underscores.";
    k->lower = lower;
    k->steam = steamClean;
    k->place = place;
    k->score = score;
    k->controls = {{"D-PAD", "Moves between the keys"}, {"A", "Types the key"},           {"X", "Deletes the last letter"},
                   {"Y", "Your Steam name"},          {"LT", "Uppercase or lowercase"}, {"START", "Done"}};
    out.keys = k;
    return out;
}

/// A Steam name the boards show as it is, else "" (another alphabet, symbols: the name made for the player stays).
inline std::string NameFromSteam(const std::string& steam) { return rm::leaderboard::CleanName(steam); }

// ---- the first time -----------------------------------------------------------------------------------------------

struct WelcomeParts {
    std::vector<nativemenu::Item> items;  // "welcome/keep", "welcome/choose", "welcome/off"
    std::shared_ptr<nativemenu::BoardsWelcome> card;
};

/// The card the menu opens on the first time: the name the player shows up as (`steamName` when the boards take it, else
/// `madeName`) and what is sent; KEEP THIS NAME, CHOOSE ANOTHER NAME, DON'T SEND MY RUNS.
inline WelcomeParts WelcomeScreen(const std::string& steamName, const std::string& madeName, const metamenus::TextFn& plain = metamenus::Same) {
    WelcomeParts out;
    auto card = std::make_shared<nativemenu::BoardsWelcome>();
    const std::string steam = NameFromSteam(steamName);
    card->name = plain(steam.empty() ? madeName : steam);
    card->from = steam.empty() ? (steamName.empty() ? "A NAME MADE FOR YOU" : "YOUR STEAM NAME CAN'T SHOW HERE") : "YOUR STEAM NAME";
    card->lines = {"Your finished runs go to the online leaderboards, everyone's best by board.",
                   "Sent: this name, a random ID made on your PC, the mod version and each finished run (character, outfit, "
                   "perks, every arena's score, time and kills). Not your Steam account or your save.",
                   "MOD SETTINGS changes either choice later."};
    if (!steamName.empty() && steam.empty()) {
        card->lines.push_back("Your Steam name has letters the boards can't show, so you start as " + plain(madeName) + ".");
    }
    const auto add = [&](std::string key, std::string label, std::string sub) {
        nativemenu::Item item;
        item.key = std::move(key);
        item.label = std::move(label);
        item.detail = sub;
        item.help = std::move(sub);
        out.items.push_back(std::move(item));
    };
    add("welcome/keep", "KEEP THIS NAME", "see the boards");
    add("welcome/choose", "CHOOSE ANOTHER NAME", "type one");
    add("welcome/off", "DON'T SEND MY RUNS", "you can still look");
    out.card = card;
    return out;
}

// ---- where a run landed (the run's end) ---------------------------------------------------------------------------

/// The run's end's lines for its board (the canvas's AfterRun): its place and how many, the chips (up from, a new best, top
/// percent), the places around it and the gap to the next one up. `before` the player's place before this run (0: none);
/// `runId` this run's ID (a new best when the player's row is it).
// The row a run's landing is about (2026-12-21, L1 "pair": a player can have several rows on the CO-OP board, one with each
// partner and their own): the run's own row when the board shows it; else, for an online pair's run, its duo's row (the
// duo's best stands; none while the partner is not known), else a row of the player's, with anyone, that ranks at least
// `ranked` (this run's raised score, 0 not known: the board shows a run that is either one's best, so the player's best
// stands whatever the partner sends); else the player's own one-player row, else any row of theirs.
inline const rm::leaderboard::Row* LandingRow(const rm::leaderboard::Page& page, std::string_view me, std::string_view runId,
                                              bool pair = false, std::string_view partner = {}, std::int64_t ranked = 0) {
    if (me.empty()) return nullptr;
    for (const auto& r : page.rows)
        if (!runId.empty() && r.run_id == runId && r.Played(me)) return &r;
    if (pair) {
        for (const auto& r : page.rows)
            if (!partner.empty() && r.Played(me) && r.Played(partner)) return &r;
        for (const auto& r : page.rows)
            if (ranked > 0 && r.Played(me) && r.ranked >= ranked) return &r;
        return nullptr;
    }
    for (const auto& r : page.rows)
        if (r.player == me && r.partner.empty()) return &r;
    return rm::leaderboard::Mine(page, me);
}

// `length`: the length chip's title on a two-player board ("SHORT"; "" every length). A row of this side's record only (its
// partner's not in yet) says so (the Online leaderboards workshop, 2026-12-24); one player in both seats too.
inline std::optional<nativemenu::BoardLanding> LandingOf(const rm::leaderboard::Tab& tab, const rm::leaderboard::Page& page, std::string_view me,
                                        rm::leaderboard::Period period, std::int64_t before, std::string_view runId,
                                        const metamenus::TextFn& plain = metamenus::Same, bool pair = false,
                                        std::string_view partner = {}, std::int64_t ranked = 0, std::string_view length = {}) {
    using namespace rm::leaderboard;
    const Row* mine = LandingRow(page, me, runId, pair, partner, ranked);
    if (mine == nullptr) return std::nullopt;
    nativemenu::BoardLanding l;
    std::string board = tab.title;
    for (std::size_t i = 1; i < board.size(); ++i) board[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(board[i])));
    l.title = "SENT TO THE " + metamenus::Caps(board) + " BOARD" + (length.empty() ? std::string() : ", " + std::string(length));
    l.place = metamenus::Caps(Ordinal(mine->place));
    l.of = "of " + rm::score::FormatPoints(page.entries) + " " + PeriodWords(period);
    const bool best = !runId.empty() && mine->run_id == runId;
    if (before > 0 && mine->place < before) l.chips.push_back("UP FROM " + metamenus::Caps(Ordinal(before)));
    if (before == 0 && best) l.chips.push_back("NEW ON THE BOARD");
    if (best && before > 0) l.chips.push_back("NEW BEST");
    if (!best) l.chips.push_back("YOUR BEST STANDS");
    if (const int top = TopPercent(mine->place, page.entries); top > 0 && page.entries >= 10) l.chips.push_back("TOP " + std::to_string(top) + " PERCENT");
    if (mine->BothSeats()) l.chips.push_back("BOTH SEATS");
    for (const Row* r : Around(page, mine->place, 2)) {
        l.nearby.push_back({std::to_string(r->place), RowName(*r, plain), rm::score::FormatPoints(r->ranked), r->Played(me)});
    }
    if (mine->Lone() && mine->run_id == runId) {
        l.line = "Shown with your side only until your partner's record comes.";
    } else if (mine->place == 1) {
        l.line = "First place.";
    } else if (const auto up = NextUp(page, *mine)) {
        l.line = rm::score::FormatPoints(up->points) + " points to " + Ordinal(up->place) + ".";
    }
    return l;
}

}  // namespace rmre5::boardmenus
