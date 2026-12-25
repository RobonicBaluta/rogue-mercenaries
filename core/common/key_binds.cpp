#include "rm/key_binds.h"

#include <algorithm>

namespace rm::keybinds {
namespace {

struct Info {
    std::string_view id, name;
    int key;
    std::string_view pad;
};
// Bind's order.
constexpr std::array<Info, kBindCount> kInfo = {{
    {"skill", "SKILL", 0x10, "RB"},             // Q, LB + RB
    {"second", "SECOND SPECIAL", 0x2D, "RS"},   // X, LB + R3
    {"third", "THIRD SPECIAL", 0x2E, "LS"},     // C, LB + L3
    {"fourth", "FOURTH SPECIAL", 0x2F, "B"},    // V, LB + B
    {"form1", "FORM ATTACK 1", 0x02, "A"},      // 1, LB + A
    {"form2", "FORM ATTACK 2", 0x03, "X"},      // 2, LB + X
    {"form3", "FORM ATTACK 3", 0x04, "B"},      // 3, LB + B
    {"form4", "FORM ATTACK 4", 0x05, "Y"},      // 4, LB + Y
    {"taunt", "TAUNT", 0x14, ""},               // T (a pad's L3 + R3 is the game's)
    {"scope", "SNIPER SCOPE", 0x2C, ""},        // Z (R3 while aiming)
    {"run_card", "RUN CARD", 0x41, ""},         // F7 (START > ROGUE: RUN)
    {"drone_switch", "SWITCH CAMERA", 0x21, ""},  // F (Y), while down online
    {"drone_ping", "PING", 0x12, ""},             // E (A; the left button too)
    {"drone_up", "DRONE UP", 0x39, ""},           // Space (RT)
    {"drone_down", "DRONE DOWN", 0x1D, ""},       // the left Ctrl (LT)
    {"drone_fast", "DRONE FASTER", 0x2A, ""},     // the left Shift (LB)
    {"drone_mode", "DRONE MODE", 0x13, ""},       // R (the D-pad): LEVEL, ANGLE, ACRO
    {"drone_flip", "DRONE FLIP", 0x10, ""},       // Q (B), ACRO
    {"drone_horn", "DRONE HORN", 0x23, ""},       // H (X)
}};

constexpr std::size_t At(Bind b) { return static_cast<std::size_t>(b); }

bool KnownButton(std::string_view button) {
    return std::find(kPadButtons.begin(), kPadButtons.end(), button) != kPadButtons.end();
}

}  // namespace

std::string_view Id(Bind b) { return kInfo[At(b)].id; }

std::optional<Bind> FromId(std::string_view id) {
    for (int i = 0; i < kBindCount; ++i) {
        if (kInfo[static_cast<std::size_t>(i)].id == id) return static_cast<Bind>(i);
    }
    return std::nullopt;
}

std::string_view Name(Bind b) { return kInfo[At(b)].name; }

bool PadFixed(Bind b) { return b == Bind::Taunt || b == Bind::Scope || b == Bind::RunCard || IsDrone(b); }

bool IsForm(Bind b) { return b >= Bind::Form1 && b <= Bind::Form4; }

bool IsDrone(Bind b) { return b >= Bind::DroneSwitch && b <= Bind::DroneHorn; }

bool SameMoment(Bind a, Bind b) {
    if (a == b) return false;
    if (IsDrone(a) || IsDrone(b)) return (IsDrone(a) && IsDrone(b)) || a == Bind::RunCard || b == Bind::RunCard;
    return !((a == Bind::Fourth && IsForm(b)) || (b == Bind::Fourth && IsForm(a)));
}

std::string_view Refused(int code) {
    switch (code) {
        case 0x01: return "ESC";
        case 0x1C:
        case 0x9C: return "ENTER";
        case 0xDB:
        case 0xDC: return "THE WINDOWS KEY";
        case 0x38:
        case 0xB8: return "ALT";
        case 0xB7: return "PRINT SCREEN";
        default: break;
    }
    if (code == kMouseMiddle || code == kMouse4 || code == kMouse5) return {};
    if (code <= 0 || code > 0xFF) return "THAT KEY";
    return {};
}

bool Pickable(int code) { return Refused(code).empty(); }

Keys Defaults() {
    Keys k;
    for (std::size_t i = 0; i < kInfo.size(); ++i) {
        k.key[i] = kInfo[i].key;
        k.pad[i] = std::string(kInfo[i].pad);
    }
    return k;
}

Check CheckKey(const Keys& keys, Bind b, int code, const std::vector<GameKey>& game) {
    Check c;
    for (int i = 0; i < kBindCount; ++i) {
        const Bind other = static_cast<Bind>(i);
        if (other != b && SameMoment(b, other) && keys.key[At(other)] == code) {
            c.kind = Clash::Mod;
            c.other = other;
            return c;
        }
    }
    for (const GameKey& g : game) {
        if (g.code != code) continue;
        if (IsDrone(b) && !g.move) continue;  // the game's keys do nothing for a player who is down, but the drone flies on its move keys
        if (g.bag && IsForm(b)) {
            c.kind = Clash::Shared;
            c.action = g.action;
            continue;  // a real clash on the same key still wins
        }
        c.kind = Clash::Game;
        c.action = g.action;
        return c;
    }
    return c;
}

std::vector<Bind> AssignKey(Keys& keys, Bind b, int code) {
    std::vector<Bind> swapped;
    const int old = keys.key[At(b)];
    if (old == code) return swapped;
    for (int i = 0; i < kBindCount; ++i) {
        const Bind other = static_cast<Bind>(i);
        if (other == b || !SameMoment(b, other) || keys.key[At(other)] != code) continue;
        keys.key[At(other)] = old;
        swapped.push_back(other);
    }
    keys.key[At(b)] = code;
    return swapped;
}

std::vector<Bind> AssignPad(Keys& keys, Bind b, std::string_view button) {
    std::vector<Bind> swapped;
    if (PadFixed(b) || !KnownButton(button)) return swapped;
    const std::string old = keys.pad[At(b)];
    if (old == button) return swapped;
    for (int i = 0; i < kBindCount; ++i) {
        const Bind other = static_cast<Bind>(i);
        if (other == b || PadFixed(other) || !SameMoment(b, other) || keys.pad[At(other)] != button) continue;
        keys.pad[At(other)] = old;
        swapped.push_back(other);
    }
    keys.pad[At(b)] = std::string(button);
    return swapped;
}

std::vector<Bind> GameClashes(const Keys& keys, const std::vector<GameKey>& game) {
    std::vector<Bind> out;
    for (int i = 0; i < kBindCount; ++i) {
        const Bind b = static_cast<Bind>(i);
        const bool clash = std::any_of(game.begin(), game.end(), [&](const GameKey& g) {
            return g.code == keys.key[At(b)] && !(g.bag && IsForm(b)) && (!IsDrone(b) || g.move);
        });
        if (clash) out.push_back(b);
    }
    return out;
}

std::optional<std::pair<Bind, Bind>> ModClash(const Keys& keys) {
    for (int i = 0; i < kBindCount; ++i) {
        for (int j = i + 1; j < kBindCount; ++j) {
            const Bind a = static_cast<Bind>(i), b = static_cast<Bind>(j);
            if (!SameMoment(a, b)) continue;
            if (keys.key[At(a)] == keys.key[At(b)]) return std::make_pair(a, b);
            if (!PadFixed(a) && !PadFixed(b) && !keys.pad[At(a)].empty() && keys.pad[At(a)] == keys.pad[At(b)]) return std::make_pair(a, b);
        }
    }
    return std::nullopt;
}

}  // namespace rm::keybinds
