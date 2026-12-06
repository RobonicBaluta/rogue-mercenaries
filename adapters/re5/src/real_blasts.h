// Real explosions (the user, 2026-12-06: "explosive should have explosions. Real ones"). The Explosive element's kill
// blasts (and Chain Reaction's), a volatile elite's death blast and a cluster grenade's bomblets were the mod's damage and
// throw with a burst head or no look at all (the user's Chain Reaction run, 2026-12-04 12:17: three blasts, nothing of an
// explosion). Each is now the game's own hand grenade going off at its place (engine::MakeBlastGrenade): its explosion's
// look, sound and scorch as a thrown one's, its own blast attacks off (the mod's damage and throw stay the blast's). The
// grenade is made at once and set off when its setup has given it its sound, owned by the player whose blast it is (the
// game plays a thrown grenade's sound through its thrower). When it cannot be made, the hand grenade's look alone.
#pragma once

#include <cstddef>

namespace rmre5::realblast {

inline constexpr std::size_t kMostAtOnce = 12;  // grenades made and not yet gone off (a chain of chains)
inline constexpr double kSoundWait = 0.25;      // seconds a made one waits for its sound before it goes off without
inline constexpr double kKnownFor = 6.0;        // seconds a set-off one is known as the mod's (its hits are nobody's)
inline constexpr float kLift = 10.0f;           // made this far (cm) above the place, as a grenade lying there

enum class Way { Grenade, LookOnly };
struct Choice {
    Way way = Way::LookOnly;
    const char* why = "";
};

/// A real grenade, or the look alone and why.
inline Choice Choose(bool online, bool canMake, bool archiveLoaded, std::size_t waiting) {
    if (online) return {Way::LookOnly, "an online session (its units are the game's to share)"};
    if (!canMake) return {Way::LookOnly, "this game's hand grenade does not match the mod's reading"};
    if (!archiveLoaded) return {Way::LookOnly, "uWp06 is not loaded here"};
    if (waiting >= kMostAtOnce) return {Way::LookOnly, "too many at once"};
    return {Way::Grenade, ""};
}

enum class Step { Wait, WithSound, Silent };

/// A made grenade's next step: with its sound once its setup gave it one and its player is known; without, at once when no
/// player is (nothing to play it through) or once kSoundWait has passed.
inline Step WhenToSetOff(double made, double now, bool soundReady, bool ownerKnown) {
    if (!ownerKnown) return Step::Silent;
    if (soundReady) return Step::WithSound;
    return now - made >= kSoundWait ? Step::Silent : Step::Wait;
}

}  // namespace rmre5::realblast
