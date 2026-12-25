#pragma once

// MOD SETTINGS' KEYS tab (desk add-options-for-sound-in-game-in-the-rog; the user's answers on the workshop, 2026-12-22,
// https://claude.ai/artifact/5KtvUaeGT1MtWtcUx1tLd7): "A KEYS tab after GAME, one row per key: A then the new key", "every
// key a fight uses: SKILL Q, SECOND X, THIRD C, FOURTH V, FORM ATTACKS 1-4, TAUNT T, SNIPER SCOPE Z, RUN CARD F7", "X on a
// row picks its combo from LB + RB, R3, L3, A, B, X or Y, each taken once", "a clash: another mod key swaps; a game key asks
// KEEP IT or PICK ANOTHER", checked against the player's own RE5 keys. Decided on the page: only same-moment uses clash
// (the form's 1-4 SHARED with the bag's), Esc, Enter, Windows, Alt and Print Screen can't be picked.
//
// A key is a DirectInput scan code (1..255; 0x80 and up the extended keys, as the game's keyboard state has them) or one of
// the mouse's three (kMouseMiddle, kMouse4, kMouse5: the workshop's quick pick "mouse side buttons and wheel click as keys").
// A combo is LB held with one more button, named as the pads' bindings name them (RB, RS, LS, A, B, X, Y).

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rm::keybinds {

// The last five (desk drone-view, the Drone view workshop, 2026-12-23: "They get their own rows in MOD SETTINGS > KEYS") are
// the camera's while this player is down online: SWITCH CAMERA F (Y), PING E (A; a left click too), DRONE UP Space (RT),
// DRONE DOWN Ctrl (LT), DRONE FASTER Shift (LB). Nothing else is wanted then: they meet only each other and RUN CARD, and of
// the game's own keys only its four move keys (the drone flies with them; the rest do nothing for a player who is down).
// The drone's flight modes (desk drone-flight-modes-and-a-drone-you-can-s, 2026-12-25) add three: DRONE MODE R (the D-pad),
// DRONE FLIP Q (B), DRONE HORN H (X).
enum class Bind { Skill, Second, Third, Fourth, Form1, Form2, Form3, Form4, Taunt, Scope, RunCard,
                  DroneSwitch, DronePing, DroneUp, DroneDown, DroneFast, DroneMode, DroneFlip, DroneHorn };
inline constexpr int kBindCount = 19;
inline constexpr int kFormCount = 4;
inline constexpr int kDroneCount = 8;

inline constexpr int kMouseMiddle = 0x102;
inline constexpr int kMouse4 = 0x103;
inline constexpr int kMouse5 = 0x104;

/// The buttons a combo can add to LB, in the picker's order.
inline constexpr std::array<std::string_view, 7> kPadButtons = {"RB", "RS", "LS", "A", "B", "X", "Y"};

/// Its id in menu_settings.json's "keys" and "pads" ("skill", "form1" ... "run_card").
std::string_view Id(Bind b);
std::optional<Bind> FromId(std::string_view id);
/// The row's name on the KEYS tab ("SKILL", "FORM ATTACK 1", "RUN CARD").
std::string_view Name(Bind b);
/// The binds whose pad buttons are the game's or fixed (TAUNT's L3 + R3, SNIPER SCOPE's R3, RUN CARD's START, the down
/// camera's Y, A, RT, LT, LB, the D-pad, B and X).
bool PadFixed(Bind b);
/// The form's four attacks.
bool IsForm(Bind b);
/// The camera's while down online (DroneSwitch ... DroneHorn).
bool IsDrone(Bind b);

/// Two of the mod's keys can be wanted at the same moment: all of them, but a build's FOURTH SPECIAL and the Uroboros form's
/// attacks (a build with a fourth special has no form: they share LB + B by default), and the down camera's with any but
/// each other and RUN CARD (the fight's keys do nothing while down).
bool SameMoment(Bind a, Bind b);

/// A key the player may pick: none of Esc, Enter, the Windows keys, Alt or Print Screen; a scan code or a mouse button.
bool Pickable(int code);
/// Why a key can't be picked ("ESC KEEPS THE OLD KEY" is the capture's own): "" when it can.
std::string_view Refused(int code);

struct Keys {
    std::array<int, kBindCount> key{};
    std::array<std::string, kBindCount> pad{};  // the button with LB ("" for a fixed pad)
    bool operator==(const Keys&) const = default;
};
/// As the mod came: Q X C V, 1 2 3 4, T Z F7, F E Space Ctrl Shift R Q H; LB + RB, RS, LS, B and A X B Y.
Keys Defaults();

/// One of the game's keyboard (or mouse) keys: its code, what it does ("RELOAD"), and whether it is one of the bag's cells
/// (the form's attacks take those on purpose while transformed: SHARED, not a clash).
struct GameKey {
    int code = 0;
    std::string action;
    bool bag = false;
    bool move = false;  // MOVE FORWARD, MOVE BACK, TURN LEFT or TURN RIGHT: the down camera's drone flies with these
};

enum class Clash { None, Mod, Game, Shared };
struct Check {
    Clash kind = Clash::None;
    std::optional<Bind> other;  // Mod: the mod's key that has it
    std::string action;         // Game and Shared: what the game does with it
};
/// What `code` for `b` meets: another of the mod's keys wanted at the same moment (they swap), one of the game's (asked
/// first; for the down camera's only RE5's four move keys, the drone flying with them and the rest doing nothing then), a
/// bag key under a form's attack (shared), or nothing. The mod's own come first.
Check CheckKey(const Keys& keys, Bind b, int code, const std::vector<GameKey>& game);

/// `b` takes `code`; each of the mod's keys wanted at the same moment that had it takes b's old key. The ones that swapped.
std::vector<Bind> AssignKey(Keys& keys, Bind b, int code);
/// `b`'s combo becomes LB + `button`; each combo wanted at the same moment that had it takes b's old one. Nothing for a
/// fixed pad or a button that is not one of kPadButtons.
std::vector<Bind> AssignPad(Keys& keys, Bind b, std::string_view button);

/// The rows a game key also has and that are not shared (the "!" while a clash is kept, the workshop's quick pick); the down
/// camera's only on one of RE5's four move keys.
std::vector<Bind> GameClashes(const Keys& keys, const std::vector<GameKey>& game);
/// Two of the mod's keys wanted at the same moment on one key or one combo (an adapter.json written by hand): the first.
std::optional<std::pair<Bind, Bind>> ModClash(const Keys& keys);

}  // namespace rm::keybinds
