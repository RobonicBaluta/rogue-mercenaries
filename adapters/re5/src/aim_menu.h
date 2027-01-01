#pragma once

#include <string>
#include <vector>
#include "aim_options.h"
#include "native_menu.h"

namespace rmre5::aim {

enum class Row {
    Seat, Camera, Pointer, Display, Form, Size, Weight, Gap, Dot,
    Colour, Red, Green, Blue, Laser, BeamRed, BeamGreen, BeamBlue, Reset
};

inline std::vector<Row> Rows(const Options& o) {
    using enum Row;
    std::vector<Row> rows{Seat, Camera, Pointer, Display, Form};
    if (o.shape != Shape::Dot) {
        rows.push_back(Size);
        rows.push_back(Weight);
    }
    if (o.shape == Shape::Cross) rows.push_back(Gap);
    if (o.shape == Shape::Dot || o.shape == Shape::Ring) rows.push_back(Dot);
    rows.push_back(Colour);
    if (o.colour.index == kCustom) rows.insert(rows.end(), {Red, Green, Blue});
    rows.push_back(Laser);
    if (o.laser.index == kCustom) rows.insert(rows.end(), {BeamRed, BeamGreen, BeamBlue});
    rows.push_back(Reset);
    return rows;
}

inline bool Step(Profiles& p, int& seat, Row row, int dir) {
    auto& o = p[seat];
    const auto wrap = [dir](int n, int lo, int hi) {
        return lo + (n - lo + dir + hi - lo + 1) % (hi - lo + 1);
    };
    switch (row) {
        case Row::Seat: seat = 1 - seat; break;
        case Row::Camera: o.free = !o.free; break;
        case Row::Pointer:
            if (!o.free) return false;
            o.pointer = !o.pointer;
            break;
        case Row::Display: o.sight = static_cast<Sight>(wrap(static_cast<int>(o.sight), 0, 3)); break;
        case Row::Form: o.shape = static_cast<Shape>(wrap(static_cast<int>(o.shape), 0, 3)); break;
        case Row::Size: o.size = wrap(o.size, 4, 32); break;
        case Row::Weight: o.thickness = wrap(o.thickness, 1, 8); break;
        case Row::Gap: o.gap = wrap(o.gap, 1, 20); break;
        case Row::Dot: o.dot = wrap(o.dot, 1, 12); break;
        case Row::Colour: o.colour.index = wrap(o.colour.index, 0, kCustom); break;
        case Row::Laser: o.laser.index = wrap(o.laser.index, 0, kCustom); break;
        case Row::Reset: return false;
        default: {
            const bool beam = row >= Row::BeamRed;
            const int channel = static_cast<int>(row) - static_cast<int>(beam ? Row::BeamRed : Row::Red);
            if (channel < 0 || channel >= 3) return false;
            int& n = (beam ? o.laser : o.colour).custom[channel];
            n = wrap(n, 0, 255);
        }
    }
    return true;
}

inline nativemenu::Screen Menu(const Profiles& p, int seat, bool control, bool sight) {
    const auto& o = p[seat];
    nativemenu::Screen screen;
    screen.header = seat == 0 ? "AIMING   P1" : "AIMING   P2";
    screen.motion = "aiming";
    screen.aimPreview = std::make_shared<Options>(o);
    constexpr const char* forms[] = {"OPEN CROSS", "DOT", "RING + DOT", "CHEVRON"};
    constexpr const char* displays[] = {"ORIGINAL", "CROSSHAIR", "LASER", "BOTH"};
    constexpr const char* colours[] = {"WHITE", "RED", "ORANGE", "YELLOW", "LIME", "CYAN", "BLUE", "PINK", "CUSTOM"};
    for (Row r : Rows(o)) {
        const auto add = [&](const char* name, std::string value, const char* hint, bool locked = false) {
            nativemenu::Item item{name, hint, locked, 0, "crosshair"};
            item.key = "aim/" + std::to_string(static_cast<int>(r));
            item.stepper = !locked && r != Row::Reset;
            item.value = value;
            screen.items.push_back(std::move(item));
        };
        switch (r) {
            case Row::Seat: add("EDIT", seat ? "PLAYER 2" : "PLAYER 1", "Solo and online use Player 1. Player 2 is the second local view."); break;
            case Row::Camera:
                add("CAMERA", !control ? "UNAVAILABLE" : o.free ? "FREE AIM" : "ORIGINAL",
                    !control ? "Free aim is unavailable on this install." :
                    "Turn near the edges. Lower the gun to centre the next shot.\nFree aim puts ranked runs in WITH EM.", !control); break;
            case Row::Pointer:
                add("MOUSE POINTER", !o.free || !control ? "FREE AIM ONLY" : o.pointer ? "ON" : "OFF",
                    "ON follows mouse travel directly. OFF limits fast sweeps.\nThe controller keeps its usual stick.", !o.free || !control); break;
            case Row::Display:
                add("SIGHT", sight ? displays[static_cast<int>(o.sight)] : "UNAVAILABLE",
                    sight ? "Choose a crosshair or RE5's laser on supported guns. Scopes and thrown items keep RE5's sights." :
                    "Changing the sight is unavailable on this install.", !sight); break;
            case Row::Form: add("SHAPE", forms[static_cast<int>(o.shape)], "The preview shows both colours. Change SIGHT to use them in play."); break;
            case Row::Size: add("SIZE", std::to_string(o.size), "Length of the arms or radius of the ring. Independent of HUD SIZE."); break;
            case Row::Weight: add("THICKNESS", std::to_string(o.thickness), "Width of the lines inside the dark edge."); break;
            case Row::Gap: add("CENTRE GAP", std::to_string(o.gap), "Clear space between the centre and each arm."); break;
            case Row::Dot: add("DOT SIZE", std::to_string(o.dot), "Radius of the centre dot."); break;
            case Row::Colour: add("CROSSHAIR COLOUR", colours[o.colour.index], "Pick a swatch or choose CUSTOM for red, green and blue."); break;
            case Row::Laser: add("LASER COLOUR", colours[o.laser.index], "The beam and its spot share this colour. CUSTOM opens the mixer."); break;
            case Row::Reset: add("RESET AIM", "", "Restore only this player's aiming settings. The other player keeps theirs."); break;
            default: {
                const bool beam = r >= Row::BeamRed;
                const int channel = static_cast<int>(r) - static_cast<int>(beam ? Row::BeamRed : Row::Red);
                constexpr const char* channels[] = {"RED", "GREEN", "BLUE", "LASER RED", "LASER GREEN", "LASER BLUE"};
                add(channels[channel + (beam ? 3 : 0)], std::to_string((beam ? o.laser : o.colour).custom[channel]),
                    "Mix from 0 to 255. The preview changes as you go.");
            }
        }
    }
    return screen;
}
}  // namespace rmre5::aim
