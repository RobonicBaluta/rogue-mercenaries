// U-8's grenade for every character (2026-11-29, the user: "can you now do the throw grenade animation to the u8 when you
// are playing with a character other than chris or sheva"; reported 2026-11-24). Static, the Steam build:
// - U-8 down (cEm43ActDown, its start 0x008D0820) opens its mouth (+0x216C = 1) and puts a hit shape 4.5 m in front of its
//   bone 3, 3 m lower (2.5 m wide); its update (0x008D2C90 -> 0x008D09B0) registers an action prompt (0x00764480: kind
//   0x15, text 0x101, event motion 0x60, callback 0x008CE7B0) for each player who carries a hand grenade (item 0x0106,
//   counted in the player's own items at +0x21A0).
// - Its callback starts the player's event and U-8's grenade entry (+0x230, 0x008CC050), which starts cEm43ActGrenadDamageStart
//   (0x25) on U-8 and cEm43GrenadDamageStart_Pl on the player through U-8's +0x234 (0x008CE820(player index, 0, 0)); a
//   throw takes one hand grenade (a tester's Sheva: 5, then 3 after two, 2026-11-28).
// - The prompt's event motion 0x60 has no row in the game's per-character remap (0x0113C158, by the class column table
//   0x0113C3D8): it is the campaign pair's motion, so only Chris and Sheva get the prompt.
// For the others the mod starts the same throw at the prompt's place.
#pragma once

#include <cmath>
#include <string_view>

namespace rmre5 {

// Chris and Sheva keep the game's own prompt.
inline bool GameThrowsU8Grenade(std::string_view playerClass) {
    return playerClass.rfind("uPl00", 0) == 0 || playerClass.rfind("uPl01", 0) == 0;
}

inline constexpr int kU8MouthBone = 3;
inline constexpr float kU8MouthAhead = 450.0f;   // along U-8's facing from the bone (0x00F55710)
inline constexpr float kU8MouthDrop = 300.0f;    // below it (0x00F54830)
inline constexpr float kU8MouthReach = 300.0f;   // the shape's 2.5 m (0x00F53804) and 0.5 m to spare
inline constexpr float kU8MouthHeight = 400.0f;  // up or down from it
inline constexpr double kU8MouthDwell = 0.3;     // seconds there before the throw: running past it does not throw
inline constexpr double kU8GrenadeCheck = 2.5;   // seconds after the throw: no grenade gone yet, the mod takes one

struct U8Point {
    float x = 0.0f, y = 0.0f, z = 0.0f;
};

// The prompt's place, from bone 3 and U-8's facing on the ground plane (+Z forward).
inline U8Point U8MouthPoint(const U8Point& bone, float fx, float fz) {
    return {bone.x + fx * kU8MouthAhead, bone.y - kU8MouthDrop, bone.z + fz * kU8MouthAhead};
}

inline bool AtU8Mouth(const U8Point& player, const U8Point& mouth) {
    const float dx = player.x - mouth.x, dz = player.z - mouth.z;
    return dx * dx + dz * dz <= kU8MouthReach * kU8MouthReach && std::fabs(player.y - mouth.y) <= kU8MouthHeight;
}

}  // namespace rmre5
