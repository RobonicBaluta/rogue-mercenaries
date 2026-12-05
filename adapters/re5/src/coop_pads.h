// Whose pad is whose in split screen (M10). A tester, 2026-12-04: "now, with the new update, when we play splitscreen we
// have to take our turns to shop and upgrade our stuff". Their logs (0.3.5, every co-op run): "co-op: player 2 joined the
// lobby with a pad not seen", "co-op: pads: player 1 keyboard, player 2 unknown", and the game never once called the
// XInputGetState the mod hooks ("xinput: the game polls user" never logged): the mod saw no pad, so it never knew player 2's,
// and the screens stayed one, taken in turns, without a word. The game knew: its lobby fields read "+654=1 +658=0", player
// 2 on pad 0. Each player's menu input is read from the game's own pad object (match_ui SeatButtons), so the game's record
// is enough.
#pragma once

#include <optional>

namespace rmre5::cooppads {

/// Both players' pads as the game's own lobby left them. The user's split-screen run with a friend, 2026-12-05 ("On
/// post-match menu, P1 and P2 inventory/shop, are interchanged ... My friend was using Controller as P1 and I was on the
/// keyboard as P2"): the game's fields read "+654=0 +658=1" every time, right, while the mod's lobby watch saw no button
/// of the friend's and logged "player 1 readied with the keyboard", so each player's screens took the other's input.
struct LobbyPads {
    int one = -1;           // player 1's XInput user; -1 the keyboard
    int two = -1;           // player 2's pad index (the keyboard's own index when no controller has it)
    int keyboard_seat = -1; // the player the keyboard belongs to: 0 or 1; -1 not known (the game's own switch decides)
};

/// The game's record (game work +0x654 player 1's pad index, +0x658 player 2's; the keyboard takes an index no controller
/// has) read with the XInput users the mod sees connected. nullopt when it is not two different indexes 0..3.
inline std::optional<LobbyPads> FromGameRecord(int one, int two, const bool connected[4]) {
    if (one < 0 || one > 3 || two < 0 || two > 3 || one == two) return std::nullopt;
    LobbyPads p;
    p.two = two;
    if (connected[one] && !connected[two]) {
        p.one = one;
        p.keyboard_seat = 1;  // player 2's index has no controller: theirs is the keyboard
    } else if (!connected[one] && connected[two]) {
        p.one = -1;
        p.keyboard_seat = 0;
    } else {
        // Two controllers, or none the mod can see (the game reads its pads another way on some PCs): the game's indexes
        // for its own pad object, the keyboard as the game has it.
        p.one = one;
        p.keyboard_seat = -1;
    }
    return p;
}

/// Player 2's pad: the one the mod saw join the lobby (START); else the game's own lobby record (game work +0x658, which
/// the game fills whatever the mod sees); else the last XInput pad the mod saw connected; else -1 (none known).
inline int PlayerTwoPad(int seen, int gameRecord, const bool connected[4]) {
    if (seen >= 0 && seen < 4) return seen;
    if (gameRecord >= 0 && gameRecord < 4) return gameRecord;
    for (int user = 3; user >= 0; --user) {
        if (connected[user]) return user;
    }
    return -1;
}

/// Why split screen shows one screen in turns rather than one each (match_ui UpdateDual), "" when it shows one each.
inline const char* WhyOneScreen(bool overlayReady, bool split, int playerTwoPad, int seats) {
    if (seats < 2 || !split) return "";  // not a split-screen run: nothing to explain
    if (!overlayReady) return "the overlay is not running (player 2's screens are drawn by it)";
    if (playerTwoPad == -2) return "the game's per-player menu input does not match (signatures)";
    if (playerTwoPad < 0) return "player 2's pad is not known";
    return "";
}

}  // namespace rmre5::cooppads
