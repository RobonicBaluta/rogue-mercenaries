#pragma once

// Moving in the Rogue lobby (the "Moving in the lobby" workshop, answered 2026-12-24,
// https://claude.ai/artifact/TmxgTY9Gx6dhW76SCoAxMi; desk onlline-menu, the user: "it is not very clear how to move between
// the cards in the menu of the lobby, kinda weird"). The user's picks: "A · One grid" (left and right move along a row, up
// and down between the run's tiles and the action bar; Up lands on the tile you left, ARENA the first time; the ends stop),
// "A · A drop-down of its choices" (A on a tile opens its choices under it: up and down choose, A sets it, B keeps the old
// one), "C · Pictures only" (the player cards are no stops), and the quick picks "B asks before leaving" (B goes to LEAVE,
// which asks LEAVE?; a second B leaves, anything else stays) and "the guest's cursor visits the host's tiles" (to read
// them; A there changes nothing). The decisions only, with no game call, so the tests run them; mod.cpp DriveRogueLobby
// does what they say (the bar's own moves and presses, the list's values).

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "ui_prompts.h"

namespace rmre5::lobbynav {

// One press, as the menus read it (the D-pad or the left stick, the arrow keys; A and B as the game's confirm and back).
enum class Key : std::uint8_t { None, Up, Down, Left, Right, A, B };

// Where the cursor is.
struct State {
    int tile = -1;          // the strip's tile under the cursor; -1: the action bar has it
    int lastTile = -1;      // the tile Up goes back to (-1: none yet, so ARENA, the first)
    int drop = -1;          // the open list's highlighted choice (a list on `tile`); -1: no list open
    int dropFirst = -1;     // the open list's first row shown (-1: not placed yet; its driver keeps it, lobbylayout::DropFirst)
    bool leaveAsk = false;  // B asked LEAVE? (the bar's cursor on LEAVE): a second B leaves
    bool operator==(const State&) const = default;
};

// The lobby as one press finds it.
struct Facts {
    int tiles = 0;          // the strip's tiles (0: none)
    bool editable = false;  // the host may change the run now (its own lobby before READY, a new run)
    int choices = 0;        // the cursor's tile's choices (its list's length; 0: none to choose)
    int now = 0;            // the cursor's tile's value in that list
    bool onLeave = false;   // the bar's cursor is on LEAVE
};

// What a press does beside the cursor's move: the driver acts on it.
enum class Act : std::uint8_t {
    None,      // nothing (a row's or a list's end: no sound)
    Move,      // the cursor moved: along the tiles, up into them, down to the bar, or in the list
    BarMove,   // left or right on the bar: the driver steps along it
    BarPress,  // A on the bar: the driver presses its action under the cursor
    Deny,      // A on a tile the player may not change (the guest's, READY, a saved run's or the day's)
    Open,      // the tile's list opened, its cursor on the value now (`index`)
    Set,       // the list's choice `index` taken (the list closed)
    Keep,      // B closed the list: the old value stays
    AskLeave,  // B: the bar's cursor goes to LEAVE, which asks LEAVE?
    Leave,     // B again on LEAVE?: leave the lobby
};
struct Result {
    Act act = Act::None;
    int index = -1;
    bool operator==(const Result&) const = default;
};

// Before a frame's presses: the cursor kept on what is there (the strip may lose START AT), an open list closed once its tile
// can no longer change (READY, the arena starting, the tile's choices gone), LEAVE? taken back once the cursor left LEAVE (the
// mouse). True when an open list closed.
inline bool Settle(State& s, const Facts& f) {
    if (f.tiles <= 0) s.tile = -1;
    else if (s.tile >= f.tiles) s.tile = f.tiles - 1;
    if (s.lastTile >= f.tiles) s.lastTile = -1;
    if (s.leaveAsk && (s.tile >= 0 || !f.onLeave)) s.leaveAsk = false;
    if (s.drop >= 0 && (s.tile < 0 || !f.editable || f.choices <= 0)) {
        s.drop = -1;
        return true;
    }
    if (s.drop >= f.choices) s.drop = f.choices - 1;
    return false;
}

// One press (the frame's Settle first).
inline Result Step(State& s, Key key, const Facts& f) {
    if (key == Key::None) return {};
    // The open list: up and down choose (stopping at its ends), A sets, B keeps the old value; left and right do nothing.
    if (s.drop >= 0) {
        switch (key) {
            case Key::Up:
            case Key::Down: {
                const int next = std::clamp(s.drop + (key == Key::Up ? -1 : 1), 0, std::max(0, f.choices - 1));
                if (next == s.drop) return {};
                s.drop = next;
                return {Act::Move, next};
            }
            case Key::A: {
                const int at = s.drop;
                s.drop = -1;
                return {Act::Set, at};
            }
            case Key::B: s.drop = -1; return {Act::Keep};
            default: return {};
        }
    }
    // B anywhere else (the quick pick "B asks before leaving"): to LEAVE, which asks; B again there leaves.
    if (key == Key::B) {
        if (s.leaveAsk && s.tile < 0 && f.onLeave) {
            s.leaveAsk = false;
            return {Act::Leave};
        }
        if (s.tile >= 0) s.lastTile = s.tile;
        s.tile = -1;
        s.leaveAsk = true;
        return {Act::AskLeave};
    }
    s.leaveAsk = false;
    if (s.tile >= 0) {
        switch (key) {
            case Key::Left:
            case Key::Right: {
                const int next = std::clamp(s.tile + (key == Key::Left ? -1 : 1), 0, std::max(0, f.tiles - 1));
                if (next == s.tile) return {};
                s.tile = s.lastTile = next;
                return {Act::Move, next};
            }
            case Key::Down:
                s.lastTile = s.tile;
                s.tile = -1;
                return {Act::Move};
            case Key::A:
                if (!f.editable || f.choices <= 0) return {Act::Deny};
                s.drop = std::clamp(f.now, 0, f.choices - 1);
                s.dropFirst = -1;
                return {Act::Open, s.drop};
            default: return {};  // Up: the top row
        }
    }
    switch (key) {
        case Key::Up:
            if (f.tiles <= 0) return {};
            s.tile = s.lastTile >= 0 && s.lastTile < f.tiles ? s.lastTile : 0;
            return {Act::Move, s.tile};
        case Key::Left:
        case Key::Right: return {Act::BarMove};
        case Key::A: return {Act::BarPress};
        default: return {};  // Down: the bottom row
    }
}

// The mouse over a tile: the cursor there, unless a list is open (the list keeps it until a click or B).
inline Result PointTile(State& s, int tile, const Facts& f) {
    if (s.drop >= 0 || tile < 0 || tile >= f.tiles || s.tile == tile) return {};
    s.tile = s.lastTile = tile;
    s.leaveAsk = false;
    return {Act::Move, tile};
}

// A click on a tile (`f` that tile's facts): its list opens, or closes when it is the one open; another tile's list opens in
// place of an open one.
inline Result ClickTile(State& s, int tile, const Facts& f) {
    if (tile < 0 || tile >= f.tiles) return {};
    s.leaveAsk = false;
    if (s.drop >= 0 && s.tile == tile) {
        s.drop = -1;
        return {Act::Keep};
    }
    s.drop = -1;
    s.tile = s.lastTile = tile;
    if (!f.editable || f.choices <= 0) return {Act::Deny};
    s.drop = std::clamp(f.now, 0, f.choices - 1);
    s.dropFirst = -1;
    return {Act::Open, s.drop};
}

// The mouse over the open list's choice `at` (a click sets it: ClickChoice).
inline Result PointChoice(State& s, int at, const Facts& f) {
    if (s.drop < 0 || at < 0 || at >= f.choices || at == s.drop) return {};
    s.drop = at;
    return {Act::Move, at};
}
inline Result ClickChoice(State& s, int at, const Facts& f) {
    if (s.drop < 0 || at < 0 || at >= f.choices) return {};
    s.drop = -1;
    return {Act::Set, at};
}

// The mouse on the bar (`click`: pressed): the bar takes the cursor; a click while a list is open only closes it.
inline Result PointBar(State& s, bool click) {
    if (s.drop >= 0) {
        if (!click) return {};
        s.drop = -1;
        return {Act::Keep};
    }
    if (s.tile >= 0) s.lastTile = s.tile;
    s.tile = -1;
    s.leaveAsk = false;
    return {click ? Act::BarPress : Act::None};
}

// The prompts at the right of the line under the strip: each hint's button ("LR", "UD", "A", "B", "VIEW", "X", "Y", "RB") as
// the player's input draws it (the pad's D-pad halves and buttons, the keyboard's arrows and keys; the mouse points, so it has
// no moves, and Click and Right click for A and B). `Hints`: items with `button` and `label`.
template <class Hints>
std::vector<prompts::Prompt> HintPrompts(const Hints& hints, prompts::Input input, bool confirmIsB, const std::string& confirmKey,
                                         const std::string& backKey) {
    using prompts::Glyph;
    std::vector<prompts::Prompt> out;
    for (const auto& h : hints) {
        const bool lr = h.button == "LR", ud = h.button == "UD";
        if (input == prompts::Input::Pad) {
            const Glyph g = lr ? Glyph::DPadLeftRight : ud ? Glyph::DPadUpDown : prompts::ButtonGlyph(h.button, confirmIsB);
            if (g != Glyph::None) out.push_back({g, Glyph::None, h.label});
            continue;
        }
        if (lr || ud) {
            if (input == prompts::Input::Keyboard) out.push_back({lr ? Glyph::Arrows : Glyph::ArrowsUpDown, Glyph::None, h.label});
            continue;
        }
        const std::string cap = prompts::KeyCap(h.button, input, confirmKey, backKey);
        if (!cap.empty()) out.push_back({Glyph::Key, Glyph::None, h.label, cap, ""});
    }
    return out;
}

}  // namespace rmre5::lobbynav
