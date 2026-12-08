#pragma once

#include "board_layout.h"
#include "intermission_navigation.h"
#include "lobby_layout.h"
#include "match_ui.h"
#include "music_layout.h"
#include "run_map_layout.h"
#include <utility>

namespace rmre5::matchui {

// Title, lobby and between-arena screens publish the same visible rows.
// Both click handling and drawing use their positions in this exact view.
inline View MenuView(const nativemenu::Screen& screen, int cursor, int& offset, bool compact, int size) {
    View view;
    view.panel = screen.panel;
    view.header = screen.header;
    view.motion = screen.motion;
    view.owner = screen.owner;
    view.portrait = screen.portrait;
    view.portraitSlot = screen.portrait >= 0 ||
        std::any_of(screen.items.begin(), screen.items.end(), [](const auto& item) { return item.portrait >= 0; });
    view.textSize = std::clamp(size, 0, 2);
    view.compact = compact;
    view.totalItems = static_cast<int>(screen.items.size());
    view.gridColumns = std::clamp(screen.gridColumns, 1, 4);
    view.grid = std::clamp(screen.grid, 0, std::min(view.gridColumns * 3, view.totalItems));
    view.money = screen.money;
    view.credits = screen.credits;
    view.map = screen.map;
    view.lobby = screen.lobby;
    view.loading = screen.loading;
    view.draw = screen.draw;
    view.portraits = screen.portraits;
    view.roulette = screen.roulette;
    view.stageClear = screen.stageClear;
    view.runEnd = screen.runEnd;
    view.stopScene = screen.stopScene;
    view.stopReveal = screen.stopReveal;
    view.refineReveal = screen.refineReveal;
    view.takeAll = screen.takeAll;
    view.board = screen.board;
    view.boardRuns = screen.boardRuns;
    view.nameKeys = screen.nameKeys;
    view.welcome = screen.welcome;
    view.music = screen.music;
    for (const auto& item : screen.items) {
        if (!item.category.empty() && std::find(view.categories.begin(), view.categories.end(), item.category) == view.categories.end())
            view.categories.push_back(item.category);
    }
    cursor = std::clamp(cursor, 0, std::max(0, view.totalItems - 1));
    view.cursor = cursor;
    view.help = view.totalItems ? screen.items[cursor].help : screen.empty_help;
    if (view.totalItems) view.moves = screen.items[cursor].moves;
    if (view.totalItems) view.sections = screen.items[cursor].sections;
    if (view.totalItems && screen.items[cursor].portrait >= 0) view.portrait = screen.items[cursor].portrait;
    view.stage = view.totalItems && screen.items[cursor].stage >= 0 ? screen.items[cursor].stage : screen.stage;
    auto layout = intermissionlayout::Make(compact, view.textSize, view.grid > 0, view.gridColumns, !view.categories.empty());
    // A style stage's roulette takes the top of the list's room.
    if (view.roulette.id != 0) layout = intermissionlayout::BelowRoulette(layout, intermissionlayout::RouletteBand(compact));
    if (view.music) {
        // The MUSIC screen's covers: `offset` is the first row shown.
        offset = musiclayout::FirstRow(offset, cursor, musiclayout::Make(layout, view.textSize, view.totalItems, compact));
    } else if (view.portraits) {
        // The portrait tiles: `offset` is the first row shown.
        offset = intermissionlayout::PortraitFirstRow(
            offset, cursor, intermissionlayout::MakePortraitGrid(layout, view.textSize, view.totalItems, compact));
    } else {
        offset = intermissionnav::FirstListed(offset, cursor, view.grid, view.totalItems, layout.listRows);
    }
    view.firstListed = offset;
    const auto add = [&](int index) {
        const auto& item = screen.items[index];
        ViewRow row;
        row.index = index;
        row.label = item.label;
        row.key = item.key;
        row.icon = item.icon;
        row.gameItem = item.gameItem;
        row.namedGun = item.namedGun;
        row.detail = item.detail;
        row.stage = item.stage;
        row.price = item.price;
        row.category = item.category;
        row.button = item.button;
        row.level = item.level;
        row.argb = item.color;
        row.selected = index == cursor;
        row.locked = item.locked;
        row.cell = index < view.grid;
        row.portrait = item.portrait;
        row.badge = item.badge;
        row.ascension = item.ascension;
        view.rows.push_back(std::move(row));
    };
    if (view.portraits || view.music) {
        for (int i = 0; i < view.totalItems; ++i) add(i);  // every tile; the drawer shows the rows from firstListed
        return view;
    }
    // The refined LEADERBOARDS: the board shows its cursor's tab, a window of it from firstListed; a run card the cursor's
    // run; the name's keyboard and the first time's card every item.
    if (view.board) {
        const auto& rows = view.board->rows;
        const int tab = cursor < static_cast<int>(rows.size()) ? rows[static_cast<std::size_t>(cursor)].tab : 0;
        int from = cursor, to = cursor + 1;
        while (from > 0 && from - 1 < static_cast<int>(rows.size()) && rows[static_cast<std::size_t>(from - 1)].tab == tab) --from;
        while (to < view.totalItems && to < static_cast<int>(rows.size()) && rows[static_cast<std::size_t>(to)].tab == tab) ++to;
        offset = boardlayout::FirstRow(offset, cursor, from, to);
        view.firstListed = offset;
        for (int i = offset; i < std::min(to, offset + boardlayout::kTableRows); ++i) add(i);
        return view;
    }
    if (view.boardRuns) {
        offset = cursor;
        view.firstListed = cursor;
        if (view.totalItems > 0) add(cursor);
        return view;
    }
    if (view.nameKeys || view.welcome) {
        offset = 0;
        view.firstListed = 0;
        for (int i = 0; i < view.totalItems; ++i) add(i);
        return view;
    }
    for (int i = 0; i < view.grid; ++i) add(i);
    for (int i = offset; i < std::min(view.totalItems, offset + layout.listRows); ++i) add(i);
    return view;
}

// The Rogue lobby's action bar: its rows that carry a button, in the screen's order.
inline std::vector<const ViewRow*> LobbyActions(const View& view) {
    std::vector<const ViewRow*> out;
    for (const ViewRow& row : view.rows) {
        if (!row.button.empty()) out.push_back(&row);
    }
    return out;
}

inline const ViewRow* MenuRowAt(const View& view, float x, float y) {
    // The stage's end and the run's cover the panel: a click anywhere on it is its CONTINUE (the first ends the animation).
    if (view.stageClear.id != 0 || (view.runEnd.id != 0 && !view.compact)) return view.rows.empty() || x < 0.0f || y < 0.0f || x > 1280.0f || y > 720.0f ? nullptr : &view.rows.front();
    auto layout = intermissionlayout::Make(view.compact, view.textSize, view.grid > 0, view.gridColumns, !view.categories.empty());
    if (view.roulette.id != 0) layout = intermissionlayout::BelowRoulette(layout, intermissionlayout::RouletteBand(view.compact));
    if (view.panel == nativemenu::Panel::Route && !view.map.layers.empty()) {
        // The run map: a choice's node is its row.
        const int item = runmaplayout::ItemAt(runmaplayout::Make(layout, view.map, view.compact), view.map, x, y);
        for (const ViewRow& row : view.rows) {
            if (row.index == item) return &row;
        }
        return nullptr;
    }
    if (!view.lobby.cards.empty()) {
        // The Rogue lobby: its action bar's buttons are its rows.
        const auto actions = LobbyActions(view);
        const int at = lobbylayout::ActionAt(lobbylayout::Make(layout, static_cast<int>(actions.size()), view.compact), x, y);
        return at >= 0 ? actions[static_cast<std::size_t>(at)] : nullptr;
    }
    if (view.board) {
        const auto board = boardlayout::MakeBoard(layout);
        for (const ViewRow& row : view.rows) {
            if (board.Row(row.index - view.firstListed).Contains(x, y)) return &row;
        }
        return nullptr;
    }
    if (view.boardRuns) return nullptr;  // a run card: LB RB and the D-pad go through the runs
    if (view.nameKeys) {
        const int keys = view.nameKeys->keys;
        const auto grid = boardlayout::MakeKeys(layout, view.nameKeys->columns, keys, view.totalItems - keys);
        for (const ViewRow& row : view.rows) {
            const auto box = row.index < keys ? grid.Key(row.index) : grid.Action(row.index - keys);
            if (box.Contains(x, y)) return &row;
        }
        return nullptr;
    }
    if (view.welcome) {
        const auto card = boardlayout::MakeWelcome(layout);
        for (const ViewRow& row : view.rows) {
            if (card.Choice(row.index).Contains(x, y)) return &row;
        }
        return nullptr;
    }
    if (view.music) {
        const auto shelf = musiclayout::Make(layout, view.textSize, view.totalItems, view.compact);
        for (const ViewRow& row : view.rows) {
            if (shelf.Hit(row.index, view.firstListed).Contains(x, y)) return &row;
        }
        return nullptr;
    }
    if (view.portraits) {
        const auto tiles = intermissionlayout::MakePortraitGrid(layout, view.textSize, view.totalItems, view.compact);
        for (const ViewRow& row : view.rows) {
            if (tiles.Hit(row.index, view.firstListed).Contains(x, y)) return &row;
        }
        return nullptr;
    }
    for (const ViewRow& row : view.rows) {
        const int ordinal = row.cell ? row.index : row.index - view.firstListed;
        if (layout.Row(ordinal, row.cell).Contains(x, y)) return &row;
    }
    return nullptr;
}

// Split screen's vote on one map: the choice under (x, y) on the whole screen (not the player's half); -1 elsewhere.
inline int SplitRouteHit(const View& view, const nativemenu::Screen& current, float x, float y) {
    if (view.panel != nativemenu::Panel::Route || view.map.layers.empty() || current.panel != view.panel) return -1;
    const int item = runmaplayout::ItemAt(runmaplayout::Make(runmaplayout::SplitRoutePanel(view.textSize), view.map, false), view.map, x, y);
    if (item < 0 || item >= static_cast<int>(current.items.size())) return -1;
    for (const ViewRow& row : view.rows) {
        if (row.index == item) return intermissionnav::SameRow(current, row.index, row.key, row.label) ? item : -1;
    }
    return -1;
}

// The screen's name for the entrance motion: the panel and rows rise in again only when it changes. A header that
// carries live values (credits, the item picked in ORGANIZE) names its screen in `motion`, so buying a perk or
// picking an item keeps the screen still (the user, 2026-11-29: "when selecting an item ... like a refresh"). The MUSIC
// screen's owner tag is its live count ("3 OF 4 ON"), not a player: switching a cover keeps it still too (the user,
// 2026-12-08: "when I select an album it does the refresh animation, it shouldn't do that").
inline std::string MotionKey(const View& view) {
    return (view.motion.empty() ? view.header : view.motion) + "|" + (view.music ? std::string() : view.owner) + "|" +
           std::to_string(static_cast<int>(view.panel));
}

inline int MenuHit(const View& view, float x, float y) {
    const auto* row = MenuRowAt(view, x, y);
    return row ? row->index : -1;
}

inline int MenuHit(const View& view, const nativemenu::Screen& current, float x, float y) {
    if (view.panel != current.panel) return -1;
    const auto* row = MenuRowAt(view, x, y);
    return row && intermissionnav::SameRow(current, row->index, row->key, row->label) ? row->index : -1;
}

}  // namespace rmre5::matchui

namespace rmre5::nativemenu {
bool TitleView(matchui::View& view);
}
