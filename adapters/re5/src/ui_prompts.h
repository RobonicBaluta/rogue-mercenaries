// The button prompts at the foot of the Rogue screens (2026-11-29, the user: "make all the buttons actual xbox buttons
// and all that"; the canvas "Your picks, refined"): each prompt is the button itself (A green, B red, X blue, Y yellow,
// the bumpers, the D-pad) and what it does here. A chooses, B goes back, Y is a screen's second action and X its third;
// the game's own setting may swap A and B, and the glyphs follow it.
// On the keyboard the prompts are its keys (the same day: "they didn't change to keyboard when using keyboard on pc"):
// the game's confirm and back keys, R for X's action, F for Y's, Q and E for the bumpers, the arrow keys to move; with the
// mouse, Click and Right click.
#pragma once

#include <string>
#include <vector>

namespace rmre5::prompts {

// LT, RT, L3, R3 and Start: real glyphs since 2026-12-09 (the Smaller Improvements page; keycaps reading "LT" and "RS" before).
enum class Glyph : unsigned char { None, A, B, X, Y, LB, RB, DPad, DPadUpDown, DPadLeftRight, Key, Arrows, ArrowsUpDown, View, LT, RT, L3, R3, Start };

// What the player is using now.
enum class Input : unsigned char { Pad, Keyboard, Mouse };

// The keyboard's keys for the pad's shortcut buttons.
inline constexpr const char* kKeyForX = "R";
inline constexpr const char* kKeyForY = "F";
inline constexpr const char* kKeyForLB = "Q";
inline constexpr const char* kKeyForRB = "E";
inline constexpr const char* kKeyForView = "M";  // the View button: MUSIC (2026-12-08)
inline constexpr const char* kKeyForLT = "Z";    // the SHOP shelf's filter (2026-12-12), the boards' Enhanced Movement side
inline constexpr const char* kKeyForRT = "C";    // the SHOP shelf's other filter way, the two-player boards' length (2026-12-24)

struct Prompt {
    Glyph glyph = Glyph::None;
    Glyph second = Glyph::None;  // a pair, "LB RB"
    std::string label;
    std::string key, key2;       // a Glyph::Key's keycap ("Enter", "Q"), the second's
    bool operator==(const Prompt&) const = default;
};

// What a screen's footer offers.
struct Footer {
    std::string choose;      // A's word ("Select", "Buy", "Take", "Go"); empty: nothing to choose on this row
    std::string back;        // B's word; empty: B does nothing here
    std::string x, y;        // the screen's shortcuts (items with a button); empty: none
    std::string view;        // the View button's word ("Music"); empty: none
    bool tabs = false;       // LB/RB jump between the shop's categories, or MOD SETTINGS' tabs
    std::string tabsLabel = "Category";
    Glyph move = Glyph::None;  // a D-pad prompt for moving (tiles, the run map)
    std::string moveLabel = "Move";
    bool confirmIsB = false;   // the game's confirm is B: A and B swap
    Input input = Input::Pad;
    std::string confirmKey = "Enter", backKey = "Esc";  // the keyboard's, as the game reads them
};

inline std::vector<Prompt> Build(const Footer& f) {
    std::vector<Prompt> out;
    if (f.input != Input::Pad) {
        const bool mouse = f.input == Input::Mouse;
        const auto key = [](const std::string& label, const std::string& cap) { return Prompt{Glyph::Key, Glyph::None, label, cap, ""}; };
        if (f.tabs) out.push_back({Glyph::Key, Glyph::Key, f.tabsLabel, kKeyForLB, kKeyForRB});
        if (f.move != Glyph::None && !mouse) {
            out.push_back({f.move == Glyph::DPadUpDown ? Glyph::ArrowsUpDown : Glyph::Arrows, Glyph::None, f.moveLabel, "", ""});
        }
        if (!f.choose.empty()) out.push_back(key(f.choose, mouse ? "Click" : f.confirmKey));
        if (!f.x.empty()) out.push_back(key(f.x, kKeyForX));
        if (!f.y.empty()) out.push_back(key(f.y, kKeyForY));
        if (!f.view.empty()) out.push_back(key(f.view, kKeyForView));
        if (!f.back.empty()) out.push_back(key(f.back, mouse ? "Right click" : f.backKey));
        return out;
    }
    const Glyph confirm = f.confirmIsB ? Glyph::B : Glyph::A;
    const Glyph cancel = f.confirmIsB ? Glyph::A : Glyph::B;
    if (f.tabs) out.push_back({Glyph::LB, Glyph::RB, f.tabsLabel});
    if (f.move != Glyph::None) out.push_back({f.move, Glyph::None, f.moveLabel});
    if (!f.choose.empty()) out.push_back({confirm, Glyph::None, f.choose});
    if (!f.x.empty()) out.push_back({Glyph::X, Glyph::None, f.x});
    if (!f.y.empty()) out.push_back({Glyph::Y, Glyph::None, f.y});
    if (!f.view.empty()) out.push_back({Glyph::View, Glyph::None, f.view});
    if (!f.back.empty()) out.push_back({cancel, Glyph::None, f.back});
    return out;
}

// A shop tile's or row's shortcut button by its name ("X", "Y"; the lobby's bar also "A", "B", "LB", "RB"; the moves and
// the leaderboards' "LT", "RT", the sticks' clicks "L3"/"R3" (the settings' "LS"/"RS") and "START"); None otherwise.
// `confirmIsB`: the game's confirm is B, so the confirm's "A" draws as B and the back's "B" as A.
inline Glyph ButtonGlyph(const std::string& name, bool confirmIsB = false) {
    if (name == "A") return confirmIsB ? Glyph::B : Glyph::A;
    if (name == "B") return confirmIsB ? Glyph::A : Glyph::B;
    if (name == "X") return Glyph::X;
    if (name == "Y") return Glyph::Y;
    if (name == "LB") return Glyph::LB;
    if (name == "RB") return Glyph::RB;
    if (name == "VIEW") return Glyph::View;
    if (name == "LT") return Glyph::LT;
    if (name == "RT") return Glyph::RT;
    if (name == "L3" || name == "LS") return Glyph::L3;
    if (name == "R3" || name == "RS") return Glyph::R3;
    if (name == "START" || name == "Start" || name == "MENU") return Glyph::Start;
    return Glyph::None;
}

// The same button's key on the keyboard (with the mouse, Click and Right click for A and B); empty for none.
inline std::string KeyCap(const std::string& name, Input input, const std::string& confirmKey = "Enter",
                          const std::string& backKey = "Esc") {
    if (name == "A") return input == Input::Mouse ? "Click" : confirmKey;
    if (name == "B") return input == Input::Mouse ? "Right click" : backKey;
    if (name == "X") return kKeyForX;
    if (name == "Y") return kKeyForY;
    if (name == "LB") return kKeyForLB;
    if (name == "RB") return kKeyForRB;
    if (name == "VIEW") return kKeyForView;
    if (name == "LT") return kKeyForLT;
    if (name == "RT") return kKeyForRT;
    return "";
}

}  // namespace rmre5::prompts
