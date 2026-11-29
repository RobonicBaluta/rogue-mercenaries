// The Xbox button prompts at the foot of the Rogue screens (2026-11-29, the user: "make all the buttons actual xbox
// buttons and all that"; the canvas "Your picks, refined"): each prompt is the button itself (A green, B red, X blue,
// Y yellow, the bumpers, the D-pad) and what it does here. A chooses, B goes back, Y is a screen's second action and X
// its third; the game's own setting may swap A and B, and the glyphs follow it.
#pragma once

#include <string>
#include <vector>

namespace rmre5::prompts {

enum class Glyph : unsigned char { None, A, B, X, Y, LB, RB, DPad, DPadUpDown, DPadLeftRight };

struct Prompt {
    Glyph glyph = Glyph::None;
    Glyph second = Glyph::None;  // a pair, "LB RB"
    std::string label;
    bool operator==(const Prompt&) const = default;
};

// What a screen's footer offers.
struct Footer {
    std::string choose;      // A's word ("Select", "Buy", "Take", "Go"); empty: nothing to choose on this row
    std::string back;        // B's word; empty: B does nothing here
    std::string x, y;        // the screen's shortcuts (items with a button); empty: none
    bool tabs = false;       // LB/RB jump between the shop's categories
    Glyph move = Glyph::None;  // a D-pad prompt for moving (tiles, the run map)
    std::string moveLabel = "Move";
    bool confirmIsB = false;   // the game's confirm is B: A and B swap
};

inline std::vector<Prompt> Build(const Footer& f) {
    std::vector<Prompt> out;
    const Glyph confirm = f.confirmIsB ? Glyph::B : Glyph::A;
    const Glyph cancel = f.confirmIsB ? Glyph::A : Glyph::B;
    if (f.tabs) out.push_back({Glyph::LB, Glyph::RB, "Category"});
    if (f.move != Glyph::None) out.push_back({f.move, Glyph::None, f.moveLabel});
    if (!f.choose.empty()) out.push_back({confirm, Glyph::None, f.choose});
    if (!f.x.empty()) out.push_back({Glyph::X, Glyph::None, f.x});
    if (!f.y.empty()) out.push_back({Glyph::Y, Glyph::None, f.y});
    if (!f.back.empty()) out.push_back({cancel, Glyph::None, f.back});
    return out;
}

// A shop tile's or row's shortcut button by its name ("X", "Y"; the lobby's bar also "A", "B", "LB", "RB"); None
// otherwise. `confirmIsB`: the game's confirm is B, so the confirm's "A" draws as B and the back's "B" as A.
inline Glyph ButtonGlyph(const std::string& name, bool confirmIsB = false) {
    if (name == "A") return confirmIsB ? Glyph::B : Glyph::A;
    if (name == "B") return confirmIsB ? Glyph::A : Glyph::B;
    if (name == "X") return Glyph::X;
    if (name == "Y") return Glyph::Y;
    if (name == "LB") return Glyph::LB;
    if (name == "RB") return Glyph::RB;
    return Glyph::None;
}

}  // namespace rmre5::prompts
