#pragma once

// The flamethrower's stream in its element's colour (settings flame_streams; hooks_combat.cpp Wp21FireDetour), and online both
// players' streams on both PCs (desk next-things-for-online, the "Online: the next batch" workshop's G, its one piece left out,
// 2026-12-28). No engine, no transport.
//
// - The fire's stream id: the game's fire (uWp21 0x00BA4E00) starts its flame wp2100 and keeps its id at +0x1C8C; the update
//   (0x00BBC8C0) plays the flame's sounds while that id is set and makes the flame's hits only from the effect it finds. A
//   flamethrower with a look writes an id no effect has (kSilentStreamId): the sound plays, no flame, no hits; the look plays at
//   the nozzle. The game ends every fire through the weapon's fire end (vtable +0x1D0, 0x00B9B0C0, from the fire action's end
//   0x00C72790): it stops that id (an unknown one is a no-op) and writes 0.
// - Online: the host's run decides each player's flamethrower and its element (its session's seats), and the guest's PC learns
//   them from the host's gun message (RMW1, online_gun_wire.h: each seat's element guns, with each gun's level since this piece).
//   Each PC shows its own player's stream (slot 0) and its copy of the partner's (slot 1) from the same word, so both PCs show
//   both streams alike. The partner's copy flames through the game's own fire on this PC (the fire action's start 0x00C8C8B0
//   calls the gun in hand's fire, vtable +0x1C8, with no owner test), so the same hook swaps its flame for the look; no message
//   says when the partner fires. The flame's damage stays the mod's own flame, dealt by the host for both seats (DriveFlameStream,
//   ApplyGuestFlame); the game's own flame and its hits go under a look, as solo's.
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "online_gun_wire.h"
#include "rm/weapons.h"

namespace rmre5::flamestream {

// ---- the fire's stream id --------------------------------------------------------------------------------------------------

/// An id no effect has (the effect manager counts its ids up from 1).
inline constexpr std::uint32_t kSilentStreamId = 0x7FFFFF21u;

/// What a fire writes as its stream's id: nullopt with no look (the game's own fire runs: its flame and its hits); with a look
/// the silent id while the flame's sound is on (adapter.json flame_stream_sound), else 0 (no sound either).
inline std::optional<std::uint32_t> StreamIdAtFire(bool lookSet, bool sound) {
    if (!lookSet) return std::nullopt;
    return sound ? kSilentStreamId : 0u;
}

/// The old stream a fire with a look stops first: the game's own one (neither none nor the silent id).
inline bool StopsOldStream(std::uint32_t old) { return old != 0 && old != kSilentStreamId; }

/// A flame with a look whose fire the game has not ended yet (it writes 0 at the fire's end).
inline bool StillFiring(std::uint32_t streamId) { return streamId == kSilentStreamId; }

/// The game's own stream on a flamethrower whose look is set: a fire that did not come through the hook (its flame shows, its
/// look does not).
inline bool GameStreamUnderLook(std::uint32_t streamId) { return streamId != 0 && streamId != kSilentStreamId; }

// ---- online: whose stream each PC shows, and how ---------------------------------------------------------------------------

inline constexpr std::uint16_t kFlamethrowerItem = 0x0121;
inline constexpr int kOwnSlot = 0;       // online: this PC's player's flamethrower (Wp21FireDetour's look slot)
inline constexpr int kPartnerSlot = 1;   // ... and this PC's copy of the partner's
inline constexpr unsigned long kFireHoldMs = 350;  // a fire keeps its look going by itself this long (DriveFlameStream's)
inline constexpr double kBaseReachCm = 500.0;      // the flame's reach at level 1 (mod.cpp kFlameReach)

/// The seat whose flamethrower a slot is on this PC: its own player's (the host's seat 0, the guest's seat 1), the partner's.
inline int SeatOfSlot(bool host, int slot) {
    const int own = host ? 0 : 1;
    return slot == kOwnSlot ? own : 1 - own;
}

// The native flame hook has only one remote replacement. The host can apply its hit reaction
// only to the same seat and gun owner. Other shooters keep their own elemental damage rules.
inline bool UsesPartnerLook(int seat, std::uintptr_t shooter, std::uintptr_t owner) {
    return seat == SeatOfSlot(true, kPartnerSlot) && shooter && shooter == owner;
}

// Group damage uses the first flamethrower in the attacker's run, like FlameGunInstance.
// The host has only one remote stream slot, so a rendered copy cannot identify this shooter.
inline std::optional<rm::Element> AttackingFlame(const std::vector<rm::WeaponInstance>& weapons) {
    for (const auto& gun : weapons) {
        if (gun.base_id != "flamethrower") continue;
        if (gun.elements.empty()) return std::nullopt;
        return gun.elements.front();
    }
    return std::nullopt;
}

/// A seat's flamethrower with an element.
struct SeatFlame {
    rm::Element element = rm::Element::Incendiary;
    bool evolved = false;
    int level = 1;  // its level as the host's run holds it (1 when the word did not say)
    bool operator==(const SeatFlame&) const = default;
};

/// A seat's flamethrower among its element guns as the host's word carries them (online_gunwire::SeatGuns: each gun's first
/// element): the first flamethrower; nullopt for none (no flamethrower, or one with no element: the game's flame).
inline std::optional<SeatFlame> FlameOf(const std::vector<online_gunwire::Gun>& guns) {
    for (const online_gunwire::Gun& g : guns) {
        if (g.item != kFlamethrowerItem || g.element >= online_gunwire::kElementKinds) continue;
        return SeatFlame{static_cast<rm::Element>(g.element), g.evolved, g.level > 0 ? static_cast<int>(g.level) : 1};
    }
    return std::nullopt;
}

/// What a PC shows: [its own slot, the partner's slot], each that seat's flamethrower (nullopt: the game's flame).
inline std::array<std::optional<SeatFlame>, 2> FlamesFor(bool host, const std::array<std::vector<online_gunwire::Gun>, 2>& seats) {
    std::array<std::optional<SeatFlame>, 2> out;
    for (int slot = kOwnSlot; slot <= kPartnerSlot; ++slot)
        out[static_cast<std::size_t>(slot)] = FlameOf(seats[static_cast<std::size_t>(SeatOfSlot(host, slot))]);
    return out;
}

/// A flame's look in settings flame_streams, as solo's UpdateFlameStreamLook picks it: its "<element>_evolved" entry when evolved
/// and there is one, else "<element>"; the first of that entry's "a|b" alternatives `inMemory` says is loaded. nullopt: none (an
/// element with no entry, an entry of "", none loaded): the game's flame.
template <class InMemory>
std::optional<std::string> PickLook(const SeatFlame& f, const std::map<std::string, std::string>& streams, InMemory&& inMemory) {
    const std::string key(rm::ElementName(f.element));
    auto it = f.evolved ? streams.find(key + "_evolved") : streams.end();
    if (it == streams.end()) it = streams.find(key);
    if (it == streams.end()) return std::nullopt;
    const std::string& value = it->second;
    std::size_t from = 0;
    while (from <= value.size()) {
        const std::size_t bar = value.find('|', from);
        const std::string one = value.substr(from, bar == std::string::npos ? std::string::npos : bar - from);
        if (!one.empty() && inMemory(one)) return one;
        if (bar == std::string::npos) break;
        from = bar + 1;
    }
    return std::nullopt;
}

/// The flame's reach at `level` over its level 1 reach, as the damage's (mod.cpp FlameReach: 5 m and reach_m more a level).
inline double ReachFactor(int level, double reachPerLevelM) {
    const int steps = level > 1 ? level - 1 : 0;
    return (kBaseReachCm + reachPerLevelM * 100.0 * steps) / kBaseReachCm;
}

/// Whether this PC's copy of the partner's flame is going (its look kept going): a fire of the look's (its stream id still the
/// silent one, or a fire this look saw, `firedSeen`, since the copy last left its fire action; the flame's sound off writes 0 at
/// the fire) while the copy is in its fire action (cPlAction_pl_act_weapon_fire, where the game holds the flame) or under
/// kFireHoldMs after it. A silent id left past that (a fire whose end the game never ran on the copy: grabbed mid-stream, an
/// action skipped over the network) is no flame: its look stops, and the stop's 0 ends its sound (the second read, 2026-12-28).
inline bool CopyFiring(std::uint32_t streamId, bool firedSeen, unsigned long msSinceFire, bool fireAction) {
    if (!StillFiring(streamId) && !firedSeen) return false;
    return fireAction || msSinceFire < kFireHoldMs;
}

}  // namespace rmre5::flamestream
