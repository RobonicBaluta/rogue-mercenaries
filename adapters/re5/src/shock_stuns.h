// The Shock element's stun on each enemy it reaches (a tester via the user, 2026-12-06: "The only thing I would change from
// electro, is the constant face-targeting when It links to other enemies. It'd be fun to see them stunned on different parts
// of the body, so It doesn't feel like a flash grenade with extra steps"). Every shocked enemy played the flash grenade's
// stun (DmgFlash, hands over the face). Now each draws one of three: its knees give (DmgKnee, the leg shot's kneel), a
// stagger (DmgYoroke) or the face (DmgFlash). Only stuns whose start reads no hit (the game's code, 2026-12-06: DmgKnee
// 0x00C22950, DmgYoroke 0x00C23620 and DmgFlash 0x00C246A0 pick their motion from the unit's own state), since the mod
// starts them without one; DmgHead, DmgLeg and DmgBody read the last hit's bits and are left out.
#pragma once

namespace rmre5::shockstun {

enum class Stun { Knee, Stagger, Face };

inline constexpr double kKeep = 3.0;  // seconds an enemy keeps its stun, so a flame's ticks or a chain's next jump keep it

/// The stun a roll in [0, 1) draws: knees 40 percent, a stagger 30, the face 30.
inline Stun Pick(double roll) {
    if (roll < 0.4) return Stun::Knee;
    if (roll < 0.7) return Stun::Stagger;
    return Stun::Face;
}

inline const char* Name(Stun s) {
    switch (s) {
        case Stun::Knee: return "its knees";
        case Stun::Stagger: return "a stagger";
        case Stun::Face: return "its face";
    }
    return "?";
}

}  // namespace rmre5::shockstun
