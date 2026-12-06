#pragma once

#include <string>

// MOD SETTINGS > TOP RIGHT TEXT: where the "Rogue Mercenaries - Play menu or F7" line shows (the user, 2026-12-06: "Is
// there a way to hide the 'Rogue Mercenaries - Play menu or F7' text at the top right? ... I'd say we should have a toggle
// in mod settings"; the workshop "Top Right Text": ALWAYS, MENUS ONLY or HIDDEN, MENUS ONLY from the start for new
// installs and updates alike). Kept in <data>\menu_settings.json ("top_right_text"). Only that line: the corner's
// messages, the run's HUD, F7 and the Play menu's row are the same whatever it says.
namespace rmre5::toprighttext {

enum Mode : int { kAlways = 0, kMenusOnly = 1, kHidden = 2 };
constexpr int kDefault = kMenusOnly;

/// A mode from anything read from a file: out of range is the default.
inline int Clamp(int mode) { return mode >= kAlways && mode <= kHidden ? mode : kDefault; }

/// Pressing the row: ALWAYS -> MENUS ONLY -> HIDDEN -> ALWAYS.
inline int Next(int mode) { return (Clamp(mode) + 1) % 3; }

/// The row's value as MOD SETTINGS shows it.
inline const char* Value(int mode) {
    switch (Clamp(mode)) {
        case kAlways: return "ALWAYS";
        case kHidden: return "HIDDEN";
        default: return "MENUS ONLY";
    }
}

/// menu_settings.json's word for it.
inline const char* Key(int mode) {
    switch (Clamp(mode)) {
        case kAlways: return "always";
        case kHidden: return "hidden";
        default: return "menus_only";
    }
}

/// menu_settings.json's word back; anything else is `fallback`.
inline int FromKey(const std::string& key, int fallback) {
    if (key == "always") return kAlways;
    if (key == "menus_only") return kMenusOnly;
    if (key == "hidden") return kHidden;
    return Clamp(fallback);
}

/// Whether the line shows. `characterInWorld`: a player of this machine is in the world (a campaign chapter, plain
/// Mercenaries, their pause menus); none on the title screen and the game's menus.
inline bool Shows(int mode, bool characterInWorld) {
    switch (Clamp(mode)) {
        case kAlways: return true;
        case kHidden: return false;
        default: return !characterInWorld;
    }
}

/// The row's help text; the unlocked package says so, since the line that also tells it can be gone.
inline std::string Help(int mode, bool unlockedPackage) {
    std::string help;
    switch (Clamp(mode)) {
        case kAlways:
            help = "The Rogue Mercenaries line at the top right.\nShown everywhere outside a run.\nPress for the menus only.";
            break;
        case kHidden:
            help = "The Rogue Mercenaries line at the top right is hidden.\nF7 and the Play menu still open the mod.\nPress to show it.";
            break;
        default:
            help = "The Rogue Mercenaries line at the top right.\nOn the game's menus, gone while you play.\nPress to hide it.";
            break;
    }
    if (unlockedPackage) help += "\nThis is the everything-unlocked package.";
    return help;
}

}  // namespace rmre5::toprighttext
