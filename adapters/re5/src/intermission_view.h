#pragma once

#include "achievements_layout.h"
#include "board_layout.h"
#include "browse_layout.h"
#include "doors_layout.h"
#include "intermission_navigation.h"
#include "lobby_layout.h"
#include "match_ui.h"
#include "music_layout.h"
#include "perk_layout.h"
#include "run_map_layout.h"
#include "run_shop_layout.h"
#include "shop_layout.h"
#include <utility>

namespace rmre5::matchui {

// PERKS' boxes for a view (perk_layout.h): its cards, the slots' screen's with their slot's word.
inline perklayout::Picker PerkBoxes(const intermissionlayout::Layout& layout, const View& view) {
    const bool kinds = view.perks && std::any_of(view.perks->cards.begin(), view.perks->cards.end(), [](const auto& c) { return !c.kind.empty(); });
    return perklayout::Make(layout, view.textSize, view.compact, view.totalItems, kinds);
}

// Title, lobby and between-arena screens publish the same visible rows.
// Both click handling and drawing use their positions in this exact view.
inline View MenuView(const nativemenu::Screen& screen, int cursor, int& offset, bool compact, int size) {
    View view;
    view.panel = screen.panel;
    view.header = screen.header;
    view.aimPreview = screen.aimPreview;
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
    view.health = screen.health;
    view.healthMax = screen.healthMax;
    view.healthOnRevive = screen.healthOnRevive;
    view.credits = screen.credits;
    view.map = screen.map;
    view.lobby = screen.lobby;
    view.loading = screen.loading;
    view.draw = screen.draw;
    view.loadingPlayers = screen.loadingPlayers;
    view.portraits = screen.portraits;
    view.splitPick = screen.splitPick;
    view.roulette = screen.roulette;
    view.stageClear = screen.stageClear;
    view.runEnd = screen.runEnd;
    view.stopScene = screen.stopScene;
    view.stopReveal = screen.stopReveal;
    view.randomDraw = screen.randomDraw;
    view.refineReveal = screen.refineReveal;
    view.takeAll = screen.takeAll;
    view.board = screen.board;
    view.boardRuns = screen.boardRuns;
    view.nameKeys = screen.nameKeys;
    view.welcome = screen.welcome;
    view.music = screen.music;
    view.browse = screen.browse;
    view.season = screen.season;
    view.shop = screen.shop;
    view.runShop = screen.runShop;
    view.steamLink = screen.steamLink;
    view.achievements = screen.achievements;
    view.perks = screen.perks;
    view.confirm = screen.confirm;
    view.stats = screen.stats;
    view.doors = screen.doors;
    view.chooseWord = screen.chooseWord;
    view.xWord = screen.xWord;
    view.yWord = screen.yWord;
    for (const auto& item : screen.items) {
        if (!item.category.empty() && std::find(view.categories.begin(), view.categories.end(), item.category) == view.categories.end())
            view.categories.push_back(item.category);
    }
    cursor = std::clamp(cursor, 0, std::max(0, view.totalItems - 1));
    view.cursor = cursor;
    view.oneTab = screen.oneTab;
    const auto span = intermissionnav::ListSpan(screen, cursor);
    view.listFrom = span.from;
    view.listTo = span.to;
    // The bust's room under the help: only when the cursor's tab has busts (the Achievements that fit workshop, 2026-12-13:
    // ACHIEVEMENTS kept room for CHARACTERS' busts on every tab, and its help paged after seven lines). No tabs: the screen's.
    if (!view.categories.empty() && view.totalItems > 0) {
        const auto tab = achlayout::TabOf(screen.items, cursor);
        view.portraitSlot = screen.portrait >= 0 || std::any_of(screen.items.begin() + tab.from, screen.items.begin() + tab.to,
                                                                [](const auto& item) { return item.portrait >= 0; });
    }
    view.help = view.totalItems ? screen.items[cursor].help : screen.empty_help;
    if (view.totalItems) view.moves = screen.items[cursor].moves;
    if (view.totalItems) view.sections = screen.items[cursor].sections;
    if (view.totalItems) view.healthRows = screen.items[cursor].healthRows;
    if (view.totalItems && screen.items[cursor].portrait >= 0) view.portrait = screen.items[cursor].portrait;
    view.stage = view.totalItems && screen.items[cursor].stage >= 0 ? screen.items[cursor].stage : screen.stage;
    auto layout = intermissionlayout::Make(compact, view.textSize, view.grid > 0, view.gridColumns, !view.categories.empty());
    // A style stage's roulette takes the top of the list's room.
    if (view.roulette.id != 0) layout = intermissionlayout::BelowRoulette(layout, intermissionlayout::RouletteBand(compact, view.roulette.Lanes()));
    if (view.achievements) {
        // ACHIEVEMENTS' tiles: `offset` is the first row of the cursor's tab shown.
        offset = achlayout::FirstRow(offset, cursor, achlayout::Make(layout, compact, achlayout::TabOf(screen.items, cursor)));
    } else if (view.perks) {
        // PERKS' cards: `offset` is the first card shown.
        offset = perklayout::FirstRow(offset, cursor, PerkBoxes(layout, view));
    } else if (view.shop) {
        // The SHOP's shelf: `offset` is the first line of squares shown.
        offset = shoplayout::FirstLine(offset, cursor, shoplayout::Make(layout, view.textSize, compact, *view.shop));
    } else if (view.runShop) {
        // The run's shop's shelves: `offset` is the first line of squares shown.
        offset = runshoplayout::FirstLine(offset, cursor, runshoplayout::Make(layout, view.textSize, compact, *view.runShop, view.totalItems));
    } else if (view.music) {
        // The MUSIC screen's covers: `offset` is the first row shown.
        offset = musiclayout::FirstRow(offset, cursor, musiclayout::Make(layout, view.textSize, view.totalItems, compact));
    } else if (view.splitPick) {
        // Both players' CHARACTERS: `offset` is the first row of tiles shown, `cursor` the lead player's tile.
        offset = intermissionlayout::PortraitFirstRow(offset, cursor, splitpick::Make(layout, view.textSize, view.totalItems).grid);
    } else if (view.portraits) {
        // The portrait tiles: `offset` is the first row shown.
        offset = intermissionlayout::PortraitFirstRow(
            offset, cursor, intermissionlayout::MakePortraitGrid(layout, view.textSize, view.totalItems, compact));
    } else if (view.oneTab) {
        // One tab's rows: `offset` is the first of them shown, the tab's own first when it just opened.
        offset = intermissionnav::FirstListed(offset, cursor, span.from, span.to, layout.listRows);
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
        row.tint = item.tint;
        row.metal = item.metal;
        row.cast = item.cast;
        row.pips = item.pips;
        row.stepper = item.stepper;
        row.value = item.value;
        row.valueAtStart = item.valueAtStart;
        row.valueAtEnd = item.valueAtEnd;
        row.hold = item.hold;
        row.clickChooses = item.clickChooses;
        row.tileNumber = item.tileNumber;
        row.tileCaption = item.tileCaption;
        row.tileSection = item.tileSection;
        row.health = item.health;
        if (screen.doors) row.help = item.help;
        view.rows.push_back(std::move(row));
    };
    if (view.portraits || view.music || view.splitPick || view.shop || view.runShop || view.achievements || view.perks) {
        for (int i = 0; i < view.totalItems; ++i) add(i);  // every tile; the drawer shows the rows from firstListed
        return view;
    }
    if (view.browse) {
        // Browse Hosts: its rows from firstListed (at most RE5's ten), or the empty list's actions.
        const auto rows = browselayout::Make(layout).rows;
        offset = view.browse->hosts.empty() ? 0 : browselayout::FirstRow(offset, cursor, view.totalItems, rows);
        view.firstListed = offset;
        for (int i = 0; i < view.totalItems; ++i) add(i);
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
    if (view.nameKeys || view.welcome || view.confirm || view.stats || view.doors) {
        offset = 0;
        view.firstListed = 0;
        for (int i = 0; i < view.totalItems; ++i) add(i);
        return view;
    }
    for (int i = 0; i < view.grid; ++i) add(i);
    for (int i = offset; i < std::min(view.oneTab ? span.to : view.totalItems, offset + layout.listRows); ++i) add(i);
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

// ONLINE CO-OP's doors' keys, in the items' order (every row is in a doors view).
inline std::vector<std::string> DoorKeys(const View& view) {
    std::vector<std::string> keys;
    for (const ViewRow& row : view.rows) keys.push_back(row.key);
    return keys;
}

// The Rogue lobby's strip tile under the pointer, for its driver (mod.cpp DriveRogueLobby): "TILE:<n>" pointed at, with ":A"
// when `click` (":LEFT" or ":RIGHT" on its arrows' fifths, drawn for the mouse on the host's tiles while no list is open); an
// open list's row "DROP:<n>" (its ordinal in the list, ":A" clicked); "" none.
inline std::string LobbyTileAt(const View& view, float x, float y, bool click) {
    if (view.lobby.cards.empty() || view.lobby.strip.empty()) return {};
    const auto layout = intermissionlayout::Make(view.compact, view.textSize, false);
    const auto l = lobbylayout::Make(layout, static_cast<int>(LobbyActions(view).size()), view.compact,
                                     static_cast<int>(view.lobby.strip.size()), static_cast<int>(view.lobby.cards.size()));
    const int open = view.lobby.dropTile;
    if (open >= 0 && open < static_cast<int>(view.lobby.strip.size())) {
        const auto d = lobbylayout::MakeDrop(l, open, static_cast<int>(view.lobby.strip[static_cast<std::size_t>(open)].choices.size()),
                                             view.lobby.dropCursor, view.compact, view.lobby.dropFirst);
        if (const int row = lobbylayout::DropAt(d, x, y); row >= 0) return "DROP:" + std::to_string(row) + (click ? ":A" : "");
    }
    const int at = lobbylayout::TileAt(l, x, y);
    if (at < 0) return {};
    std::string out = "TILE:" + std::to_string(at);
    if (click) {
        const bool arrows = view.input == prompts::Input::Mouse && view.lobby.stripEditable && open < 0;
        const int side = arrows ? lobbylayout::TileArrowAt(l.tiles[static_cast<std::size_t>(at)], x) : 0;
        out += side < 0 ? ":LEFT" : side > 0 ? ":RIGHT" : ":A";
    }
    return out;
}

// STATISTICS' sections: its rows grouped by their tile section, in order (a row without one is a section of its own).
struct StatGroup {
    std::string name;
    std::vector<const ViewRow*> rows;
};
inline std::vector<StatGroup> StatGroups(const View& view) {
    std::vector<StatGroup> out;
    for (const ViewRow& row : view.rows) {
        if (out.empty() || row.tileSection.empty() || out.back().name != row.tileSection) out.push_back({row.tileSection, {}});
        out.back().rows.push_back(&row);
    }
    return out;
}
inline std::vector<int> StatCounts(const std::vector<StatGroup>& groups) {
    std::vector<int> counts;
    for (const StatGroup& g : groups) counts.push_back(static_cast<int>(g.rows.size()));
    return counts;
}
// The sections with a row of their own: ACHIEVEMENTS (the Achievements that fit workshop, 2026-12-13: "its own row across").
inline std::vector<bool> StatWide(const std::vector<StatGroup>& groups) {
    std::vector<bool> wide;
    for (const StatGroup& g : groups) wide.push_back(g.name == "ACHIEVEMENTS");
    return wide;
}

inline const ViewRow* MenuRowAt(const View& view, float x, float y) {
    // The stage's end and the run's cover the panel: a click anywhere on it is its CONTINUE (the first ends the animation).
    if (view.stageClear.id != 0 || (view.runEnd.id != 0 && !view.compact)) return view.rows.empty() || x < 0.0f || y < 0.0f || x > 1280.0f || y > 720.0f ? nullptr : &view.rows.front();
    auto layout = intermissionlayout::Make(view.compact, view.textSize, view.grid > 0, view.gridColumns, !view.categories.empty());
    if (view.roulette.id != 0) layout = intermissionlayout::BelowRoulette(layout, intermissionlayout::RouletteBand(view.compact, view.roulette.Lanes()));
    if (view.panel == nativemenu::Panel::Route && !view.map.layers.empty()) {
        // The run map: a choice's node is its row.
        const int item = runmaplayout::ItemAt(runmaplayout::Make(layout, view.map, view.compact), view.map, x, y);
        for (const ViewRow& row : view.rows) {
            if (row.index == item) return &row;
        }
        return nullptr;
    }
    if (view.browse) {
        const auto l = browselayout::Make(layout);
        if (view.browse->step >= 0 || !view.browse->countdown.empty()) return nullptr;  // the joining card: B alone
        if (view.browse->hosts.empty()) {
            // The empty list's actions (HOST PUBLIC, SEARCH NOW).
            const auto actions = LobbyActions(view);
            const auto status = browselayout::MakeStatus(l, layout, static_cast<int>(actions.size()));
            for (std::size_t i = 0; i < actions.size() && i < status.actions.size(); ++i) {
                if (status.actions[i].Contains(x, y)) return actions[i];
            }
            return nullptr;
        }
        const int at = browselayout::RowAt(l, view.firstListed, view.totalItems, x, y);
        for (const ViewRow& row : view.rows) {
            if (at >= 0 ? row.index == at : row.selected && browselayout::MakePreview(l, layout).join.Contains(x, y)) return &row;
        }
        return nullptr;
    }
    if (!view.lobby.cards.empty()) {
        // The Rogue lobby: its action bar's buttons are its rows (the strip's tiles are LobbyTileAt's).
        const auto actions = LobbyActions(view);
        const int at = lobbylayout::ActionAt(
            lobbylayout::Make(layout, static_cast<int>(actions.size()), view.compact, static_cast<int>(view.lobby.strip.size()),
                              static_cast<int>(view.lobby.cards.size())), x, y);
        return at >= 0 ? actions[static_cast<std::size_t>(at)] : nullptr;
    }
    if (view.doors) {
        // ONLINE CO-OP's doors: each item's box.
        const int at = doorslayout::At(doorslayout::Make(layout, DoorKeys(view), view.compact), x, y);
        for (const ViewRow& row : view.rows) {
            if (row.index == at) return &row;
        }
        return nullptr;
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
    if (view.confirm) {
        // A confirm card: its two buttons.
        const auto card = intermissionlayout::MakeConfirmCard(layout);
        for (const ViewRow& row : view.rows) {
            if ((row.index == 0 ? card.go : row.index == 1 ? card.keep : intermissionlayout::Rect{}).Contains(x, y)) return &row;
        }
        return nullptr;
    }
    if (view.stats) {
        // STATISTICS: its tiles.
        const auto groups = StatGroups(view);
        const auto tiles = intermissionlayout::MakeStatTiles(layout, StatCounts(groups), StatWide(groups));
        for (std::size_t s = 0; s < groups.size() && s < tiles.sections.size(); ++s) {
            for (std::size_t t = 0; t < groups[s].rows.size() && t < tiles.sections[s].tiles.size(); ++t) {
                if (tiles.sections[s].tiles[t].Contains(x, y)) return groups[s].rows[t];
            }
        }
        return nullptr;
    }
    if (view.achievements) {
        // ACHIEVEMENTS: the cursor's tab's tiles (every item is a row, by its index).
        const int at = achlayout::ItemAt(achlayout::Make(layout, view.compact, achlayout::TabOf(view.rows, view.cursor)), view.firstListed, x, y);
        return at >= 0 && at < static_cast<int>(view.rows.size()) ? &view.rows[static_cast<std::size_t>(at)] : nullptr;
    }
    if (view.perks) {
        const int at = perklayout::ItemAt(PerkBoxes(layout, view), view.firstListed, x, y);
        return at >= 0 && at < static_cast<int>(view.rows.size()) ? &view.rows[static_cast<std::size_t>(at)] : nullptr;
    }
    if (view.shop) {
        const auto s = shoplayout::Make(layout, view.textSize, view.compact, *view.shop);
        if (view.shop->inspect && s.grid.Contains(x, y)) return nullptr;  // Y's closer look covers the squares
        const int at = shoplayout::ItemAt(s, view.firstListed, x, y);
        for (const ViewRow& row : view.rows) {
            if (row.index == at) return &row;
        }
        return nullptr;
    }
    if (view.runShop) {
        const auto s = runshoplayout::Make(layout, view.textSize, view.compact, *view.runShop, view.totalItems);
        const int at = runshoplayout::ItemAt(s, view.firstListed, x, y);
        for (const ViewRow& row : view.rows) {
            if (row.index == at) return &row;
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
    if (view.splitPick) {
        // Both players' CHARACTERS: the tiles (the cards' skins are the title host's, native_menu.cpp SplitPickFrame).
        const int at = splitpick::TileAt(splitpick::Make(layout, view.textSize, view.totalItems), view.firstListed, x, y);
        for (const ViewRow& row : view.rows) {
            if (row.index == at) return &row;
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
    const int item = runmaplayout::ItemAt(runmaplayout::MakeSplitRoute(view.textSize, view.map).map, view.map, x, y);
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
    return (view.motion.empty() ? view.header : view.motion) + "|" + (view.music || view.shop ? std::string() : view.owner) + "|" +
           std::to_string(static_cast<int>(view.panel));
}

// A click on a value row's arrows (value_rows.h): -1 the left one, +1 the right one, 0 elsewhere (the row's A).
inline int ValueStepAt(const View& view, float x, float y) {
    const auto* row = MenuRowAt(view, x, y);
    if (!row || !row->stepper || row->value.empty() || row->cell || view.portraits || view.music || view.shop || view.runShop || view.board ||
        view.nameKeys || view.welcome || !view.lobby.cards.empty() || !view.map.layers.empty() || view.doors)
        return 0;
    auto layout = intermissionlayout::Make(view.compact, view.textSize, view.grid > 0, view.gridColumns, !view.categories.empty());
    if (view.roulette.id != 0) layout = intermissionlayout::BelowRoulette(layout, intermissionlayout::RouletteBand(view.compact, view.roulette.Lanes()));
    const auto arrows = intermissionlayout::MakeValueArrows(layout.Row(row->index - view.firstListed, false), layout.detailSize);
    if (arrows.left.Contains(x, y)) return -1;
    if (arrows.right.Contains(x, y)) return 1;
    return 0;
}

// The SHOP shelf's tab or filter chip under the pointer: "TAB:<n>" or "FILTER:<n>" (Model::Press); Y's closer look clicked:
// "Y" (it closes); "" none.
inline std::string ShopChipAt(const View& view, float x, float y) {
    if (!view.shop) return {};
    auto layout = intermissionlayout::Make(view.compact, view.textSize, view.grid > 0, view.gridColumns, !view.categories.empty());
    const auto s = shoplayout::Make(layout, view.textSize, view.compact, *view.shop);
    if (view.shop->inspect && s.grid.Contains(x, y)) return "Y";
    if (const int tab = shoplayout::TabAt(s, static_cast<int>(view.shop->tabs.size()), x, y); tab >= 0) return "TAB:" + std::to_string(tab);
    if (const int filter = shoplayout::FilterAt(s, *view.shop, x, y); filter >= 0) return "FILTER:" + std::to_string(filter);
    return {};
}

// The tab whose name is under the pointer, on a screen that shows one at a time (Screen::oneTab); -1 none.
inline int TabChipAt(const View& view, float x, float y) {
    if (!view.oneTab) return -1;
    const auto layout = intermissionlayout::Make(view.compact, view.textSize, view.grid > 0, view.gridColumns, !view.categories.empty());
    const auto chips = intermissionlayout::MakeTabChips(layout, static_cast<int>(view.categories.size()));
    for (std::size_t i = 0; i < chips.size(); ++i) {
        if (chips[i].Contains(x, y)) return static_cast<int>(i);
    }
    return -1;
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
