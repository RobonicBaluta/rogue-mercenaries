// Real explosions (the user, 2026-12-06: "explosive should have explosions. Real ones"). The Explosive element's kill
// blasts (and Chain Reaction's), a volatile elite's death blast and a cluster grenade's bomblets were the mod's damage and
// throw with a burst head or no look at all (the user's Chain Reaction run, 2026-12-04 12:17: three blasts, nothing of an
// explosion). Each is now the game's own hand grenade going off at its place (engine::MakeBlastGrenade): its explosion's
// look, sound and scorch as a thrown one's, its own blast attacks off (the mod's damage and throw stay the blast's). The
// grenade is made at once and set off when its setup has given it its sound, owned by the player whose blast it is (the
// game plays a thrown grenade's sound through its thrower). When it cannot be made, the hand grenade's look alone. Online each
// PC makes its own (owned by its own player) for the blasts it shows (Choose).
#pragma once

#include <cstddef>
#include <cstdint>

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

/// A real grenade, or the look alone and why. Online too (desk next-things-for-online, 2026-12-28): the grenade the mod makes is
/// this PC's alone. The item manager's create (0x007BD750 (dti, 0)) gives it no network id (+0xD80 0), so the game's owner test
/// (0x007F2930) holds here and its flight update sets it off here, and nothing of it is sent (no send in uWp06's code); its
/// blast attacks are off, so it hurts nobody on either PC. Each PC makes its own for what it shows (the host's blasts reach the
/// guest's PC on the gun wire). `shared`: a grenade made online this session had a network id after all (MayGoOff): the look
/// alone from then on.
inline Choice Choose(bool online, bool canMake, bool archiveLoaded, std::size_t waiting, bool shared = false) {
    if (online && shared) return {Way::LookOnly, "online, and a grenade made earlier had a network id (the game would share it)"};
    if (!canMake) return {Way::LookOnly, "this game's hand grenade does not match the mod's reading"};
    if (!archiveLoaded) return {Way::LookOnly, "uWp06 is not loaded here"};
    if (waiting >= kMostAtOnce) return {Way::LookOnly, "too many at once"};
    return {Way::Grenade, ""};
}

/// Whether a made grenade may go off here: offline always; online only while the game gave it no network id (`networkId`, its
/// +0xD80): one with an id is the game's to share with the other PC (only its owner's PC sets it off), so it is taken away.
inline bool MayGoOff(bool online, std::uint32_t networkId) { return !online || networkId == 0; }

enum class Step { Wait, WithSound, Silent };

/// A made grenade's next step: with its sound once its setup gave it one and its player is known; without, at once when no
/// player is (nothing to play it through) or once kSoundWait has passed.
inline Step WhenToSetOff(double made, double now, bool soundReady, bool ownerKnown) {
    if (!ownerKnown) return Step::Silent;
    if (soundReady) return Step::WithSound;
    return now - made >= kSoundWait ? Step::Silent : Step::Wait;
}

}  // namespace rmre5::realblast
