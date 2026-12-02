#pragma once

// The online leaderboards' screens (rm/leaderboard.h; the plan's step 3, https://claude.ai/artifact/2tedTkTJJCF2sTyef3NAxN,
// and the user's answers of 2026-12-02): LEADERBOARDS, every board in one list, a tab each (LB and RB jump between
// them): its heading row (the board, how many players, loading or not answering), then each player's best by place and
// the player's own row wherever it is; and NAME, the name on the boards picked a character at a time. Pure: the adapter
// (mod.cpp) builds them from what the service answered; the tests check them.

#include <cstdint>
#include <cstdio>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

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

/// A row's own line under its name: who played, how far, how long, how many kills.
inline std::string RowHelp(const rm::Content& content, const rm::leaderboard::Tab& tab, const rm::leaderboard::Row& r) {
    std::string how;
    if (tab.board == "style") {
        how = std::to_string(r.arenas_cleared) + " of " + metamenus::Count(r.arena_count, "stage", "stages");
    } else if (r.endless) {
        how = "Endless, " + metamenus::Count(r.arenas_cleared, "arena", "arenas") + " cleared";
    } else {
        how = std::to_string(r.arenas_cleared) + " of " + metamenus::Count(r.arena_count, "arena", "arenas") +
              (r.completed ? ", complete" : "");
    }
    std::string line = metamenus::Who(content, r.character_id, r.skin_id) + "\n" + how + ", " + Clock(r.seconds) + ", " +
                       metamenus::Count(r.kills, "kill", "kills") + ".";
    if (tab.by_arenas || tab.board == "style") line += "\n" + rm::score::FormatPoints(r.total) + " points.";
    return line;
}

/// LEADERBOARDS' rows. `boards` beside `tabs`; `me` the player's ID (their row stands out); `today` the UTC date;
/// `portrait` a row's bust from its character and outfit (-1 none). Keys: "lb/<tab>" a heading (press: ask again),
/// "lb/<tab>/<player>" a row, "lb/<tab>/none" an empty board.
inline std::vector<nativemenu::Item> BoardItems(const rm::Content& content, const std::vector<rm::leaderboard::Tab>& tabs,
                                                const std::vector<Board>& boards, std::string_view me, std::string_view today,
                                                const metamenus::TextFn& plain = metamenus::Same,
                                                const std::function<int(const std::string&, const std::string&)>& portrait = {}) {
    std::vector<nativemenu::Item> items;
    for (std::size_t i = 0; i < tabs.size() && i < boards.size(); ++i) {
        const rm::leaderboard::Tab& tab = tabs[i];
        const Board& b = boards[i];
        const std::string key = "lb/" + std::to_string(i);
        nativemenu::Item head;
        head.key = key;
        head.category = tab.title;
        head.icon = "trophy";
        head.label = tab.title + (tab.today ? "   " + rm::DailyLabel(today) : std::string());
        head.help = tab.about;
        if (b.page) {
            head.detail = metamenus::Caps(metamenus::Count(b.page->entries, "player", "players"));
            head.help += "\nPress to load it again.";
        } else if (!b.error.empty()) {
            head.detail = "NO ANSWER";
            head.help += "\nThe leaderboards did not answer (" + b.error + ").\nPress to try again.";
        } else {
            head.detail = "LOADING";
        }
        items.push_back(std::move(head));
        if (!b.page) continue;
        if (b.page->rows.empty()) {
            nativemenu::Item none;
            none.key = key + "/none";
            none.category = tab.title;
            none.label = "NO RUNS YET";
            none.help = tab.today ? "No one has posted today's daily yet: play it\nto be the first." : "No one has posted here yet: finish a run\nto be the first.";
            items.push_back(std::move(none));
            continue;
        }
        for (const rm::leaderboard::Row& r : b.page->rows) {
            nativemenu::Item row;
            row.key = key + "/" + r.player;
            row.category = tab.title;
            const bool mine = !me.empty() && r.player == me;
            row.label = std::to_string(r.place) + "   " + plain(r.name) + (mine ? "   YOU" : "");
            row.detail = tab.by_arenas ? metamenus::Caps(metamenus::Count(r.arenas_cleared, "arena", "arenas"))
                                       : rm::score::FormatPoints(r.total);
            row.help = RowHelp(content, tab, r);
            if (mine) {
                row.help = "Your best here.\n" + row.help;
                row.color = 0xFFE8B54Au;  // the menus' gold
            }
            if (portrait) row.portrait = portrait(r.character_id, r.skin_id);
            items.push_back(std::move(row));
        }
    }
    return items;
}

/// NAME's rows: DONE (locked while the name would be refused), DELETE, the letters' case, SPACE, then the letters, the
/// digits and . - _ . Keys: "name/done", "name/delete", "name/case", "name/char/<c>".
inline std::vector<nativemenu::Item> NameItems(const std::string& draft, bool lower) {
    std::vector<nativemenu::Item> items;
    const auto add = [&](std::string key, std::string label, std::string help, bool locked = false) {
        nativemenu::Item item;
        item.key = std::move(key);
        item.label = std::move(label);
        item.help = std::move(help);
        item.locked = locked;
        items.push_back(std::move(item));
    };
    const std::string clean = rm::leaderboard::CleanName(draft);
    add("name/done", "DONE", clean.empty() ? "A name has 2 to 24 letters, digits, spaces,\ndots, dashes or underscores."
                                           : "Keep " + clean + " as your name on the leaderboards.",
        clean.empty());
    add("name/delete", "DELETE", "Take off the last character.", draft.empty());
    add("name/case", lower ? "LETTERS   lowercase" : "LETTERS   UPPERCASE", "Press to switch the letters below between\nuppercase and lowercase.");
    const bool full = draft.size() >= rm::leaderboard::kNameMax;
    add("name/char/ ", "SPACE", "Add a space.", full || draft.empty() || draft.back() == ' ');
    for (char c = 'A'; c <= 'Z'; ++c) {
        const char letter = lower ? static_cast<char>(c - 'A' + 'a') : c;
        add(std::string("name/char/") + letter, std::string(1, letter), std::string("Add ") + letter + ".", full);
    }
    for (char c = '0'; c <= '9'; ++c) add(std::string("name/char/") + c, std::string(1, c), std::string("Add ") + c + ".", full);
    for (const char c : {'.', '-', '_'}) add(std::string("name/char/") + c, std::string(1, c), std::string("Add ") + c + ".", full);
    return items;
}

}  // namespace rmre5::boardmenus
