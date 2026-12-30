#pragma once

// Fixed-width messages for one diagnostic arena. Fresh session challenges provide
// replay isolation for cooperating peers; the sender slot is not authentication.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>
#include "rm/economy.h"
#include "rm/rarity.h"
#include "online_champion.h"
#include "online_backup_ai.h"
#include "online_elites.h"
#include "online_extras.h"
#include "online_maps.h"
#include "online_nightmare.h"
#include "skill_cues.h"
#include "wesker_moves.h"

namespace rmre5::netprobe {

// Existing wire values remain stable; Preparing is an explicit pre-combat
// epoch for selection and inventory synchronization.
enum class ArenaPhase : std::uint8_t { Ready = 0, Active = 1, Cleared = 2, Aborted = 3, Preparing = 4 };

// `chainLeftMs`: what is left of the player's chain window since their last kill, in ms: solo's 3.5 s, or the player's own
// longer one (Lazy Killer's 6 s online since 2026-12-28; perks.json's chain_seconds go up to 30 s: kMostChainMs).
inline constexpr std::uint16_t kMostChainMs = 30000;
struct ArenaOffense {
    std::uint32_t damageDealt = 0, recentDamage = 0;
    std::uint16_t chain = 0, bestChain = 0, chainLeftMs = 0;
    bool operator==(const ArenaOffense&) const = default;
};
struct ArenaSeatHud {
    bool keysNeeded = false;
    std::uint32_t creditedKills = 0;
    std::uint32_t damageTaken = 0;
    ArenaOffense offense;
    bool operator==(const ArenaSeatHud&) const = default;
};
// The guest seat's incoming damage (M11b B3, 2026-11-29): the host's numbers for it (rm::IncomingProfile), applied by the
// guest to its own player, whose hits land on the guest's machine. `explosion` is the build's share of a blast's damage;
// the heal fields its heals (the build's and gained share, and a big heal's untouchable seconds).
struct ArenaIncoming {
    static constexpr std::size_t kLowHp = 4;
    float base = 1.0f, bonus = 0.0f, leaveFraction = 0.0f, explosion = 1.0f;
    float healMult = 1.0f, healBuffFraction = 0.0f, healUntouchable = 0.0f;
    std::uint8_t cheatDeathsLeft = 0, lowHpCount = 0;
    std::array<float, kLowHp> lowHpBelow{}, lowHpValue{};
    bool operator==(const ArenaIncoming&) const = default;
};
// Score climb (2026-11-29): the team's score while the arena runs, its par and the next letter's mark (0: past S+), the
// marks passed (0..5, S+ the fifth), the chain, each seat's clean streak (tenths of a second), the last scored kill's points
// and a serial for it.
struct ArenaScore {
    std::uint32_t score = 0, par = 0, next = 0;
    std::uint8_t marks = 0, chain = 0;
    std::array<std::uint16_t, 2> cleanTenths{};
    std::uint16_t lastGain = 0, gainSerial = 0;
    bool operator==(const ArenaScore&) const = default;
};
// The clear's score: the final score, its par, the bonuses and S+.
struct ArenaClearScore {
    std::uint32_t score = 0, par = 0, untouched = 0, quick = 0, finisher = 0;
    bool plus = false;
    bool operator==(const ArenaClearScore&) const = default;
};
// M11b B6 (2026-11-29): each seat's charm stacks (the host counts kills and hits; the guest's shadow run mirrors its own)
// and the last of the guest's special uses the host has applied (online_specials::Message's actions).
// `ally` (desk josh-online, 2026-12-20): the player slot of Josh's backup partner on the host's field (Sheva, the game's
// computer partner, which the guest's game adds in the same slot as its network copy), 0 with none; the block's byte 3.
// `ally2` (the Two Joshes workshop, 2026-12-23: "a second partner, right now", Jill): the second backup partner's slot, called
// while Sheva is out; byte 3's high half (the low half is `ally`), so the packet stays as it was. Never the same slot as `ally`.
// `refusedHost`, `refusedGuest`, `refusedSeat`, `refusedWhy` (desk josh-skill-online, 2026-12-23: the host's second call failed
// and the guest's PC showed and logged nothing): a bit for each seat that flips with every backup call of that seat the host's
// game answered with nobody this arena (two seats refused in one tick are both seen), and the last refusal's seat and why
// (BackupWhyCode); the block's byte 0 beside its flag (bit 0): bit 1 the host's, 2 the guest's, 3 the seat, 4-7 the why.
struct ArenaSpecials {
    static constexpr std::uint8_t kFirstAllySlot = 1, kLastAllySlot = 3;  // 0 means absent. The roster checks occupancy.
    std::array<std::uint8_t, 2> stacks{};
    std::uint32_t guestAck = 0;
    std::uint8_t ally = 0;
    std::uint8_t ally2 = 0;
    std::uint8_t refusedHost = 0;   // 0/1, flips with each of the host's own calls refused
    std::uint8_t refusedGuest = 0;  // 0/1, the same for the guest's
    std::uint8_t refusedSeat = 0;   // the last refusal's: 0 the host's own call, 1 the guest's
    std::uint8_t refusedWhy = 0;    // the last refusal's, 0..15 (BackupWhyCode)
    // A group identifies the caller of each helper and sends the host's world poses
    // only for helpers beyond the game's four native players.
    std::array<std::uint8_t, 2> callers{};
    std::array<backup_ai::Pose, 2> poses{};
    bool Joined(int which, int seat, int players, std::uint8_t previous) const {
        const auto slot = which ? ally2 : ally;
        return slot && slot != previous && (players == 2 || callers[which] == seat);
    }
    bool operator==(const ArenaSpecials&) const = default;
};
inline bool ValidAllySlot(std::uint8_t slot) {
    return slot == 0 || (slot >= ArenaSpecials::kFirstAllySlot && slot <= ArenaSpecials::kLastAllySlot);
}
inline bool ValidAllies(std::uint8_t ally, std::uint8_t ally2) {
    return ValidAllySlot(ally) && ValidAllySlot(ally2) && (ally == 0 || ally != ally2);
}
inline std::uint8_t AlliesByte(std::uint8_t ally, std::uint8_t ally2) { return static_cast<std::uint8_t>((ally & 0x0F) | (ally2 << 4)); }
constexpr int NextBackup(bool sheva, bool jill) { return !sheva ? 0 : !jill ? 1 : -1; }
constexpr std::uint8_t FighterToken(int which) { return static_cast<std::uint8_t>(5 + which); }

// Preserve the pair's original slot numbers. In a trio, tokens 1..4 identify slots 0..3
// and each caller has four consecutive codes. Zero always means absent.
constexpr std::uint8_t BackupToken(int players, int slot) {
    return static_cast<std::uint8_t>(players == 3 ? slot + 1 : slot);
}
constexpr int NativeBackupSlot(int players, std::uint8_t token) {
    return token ? (players == 3 ? token - 1 : token) : -1;
}
inline std::uint8_t BackupNibble(const ArenaSpecials& s, int players, int which) {
    const auto slot = which ? s.ally2 : s.ally;
    if (backup_ai::Independent(players, which)) return slot ? s.callers[which] + 1 : 0;
    return static_cast<std::uint8_t>(players == 3 && slot ? slot + 4 * s.callers[which] : slot);
}
inline void ReadBackup(ArenaSpecials& s, int players, std::uint8_t packed) {
    for (int which = 0; which < 2; ++which) {
        const auto field = (packed >> (which * 4)) & 15;
        if (backup_ai::Independent(players, which) && field) {
            (which ? s.ally2 : s.ally) = FighterToken(which);
            s.callers[which] = static_cast<std::uint8_t>(field - 1);
            continue;
        }
        const int caller = players == 3 && field ? (field - 1) / 4 : 0;
        (which ? s.ally2 : s.ally) = static_cast<std::uint8_t>(field - 4 * caller);
        s.callers[which] = static_cast<std::uint8_t>(caller);
    }
}
inline int BackupLoads(int players, int knownCallers) {
    // P3/P4 can be missing from the preload picks. Load both bodies on every machine.
    return players == 3 || players == 4 ? 2 : knownCallers;
}
inline bool ValidBackup(const ArenaSpecials& s, int players) {
    if (players == 2) return ValidAllies(s.ally, s.ally2) && !s.callers[0] && !s.callers[1] && s.poses == decltype(s.poses){};
    if (players < 3 || players > 4) return false;
    for (int which = 0; which < 2; ++which) {
        const auto token = which ? s.ally2 : s.ally;
        if (s.callers[which] >= players || (!token && s.callers[which])) return false;
        if (token && backup_ai::Independent(players, which)) {
            if (token != FighterToken(which) || !backup_ai::Unpack(s.poses[which])) return false;
        } else if (token > 4 || s.poses[which] != backup_ai::Pose{}) return false;
    }
    return true;
}
inline bool ValidRefusals(const ArenaSpecials& s) {
    return s.refusedHost <= 1 && s.refusedGuest <= 1 && s.refusedSeat <= 1 && s.refusedWhy <= 15;
}
inline std::uint8_t SpecialsFlagByte(const ArenaSpecials& s) {
    return static_cast<std::uint8_t>(1u | (s.refusedHost & 1u) << 1 | (s.refusedGuest & 1u) << 2 | (s.refusedSeat & 1u) << 3 |
                                     (s.refusedWhy & 15u) << 4);
}
// Why a backup call brought nobody (the screen's words, mod.cpp HostAddsAlly and AddPartner), as one half byte on the wire: 0
// none, 15 words not in the list (BackupWhyWords names it THE HOST'S GAME REFUSED).
inline constexpr std::array<const char*, 12> kBackupWhy = {"",
                                                           "NO ONLINE ARENA",
                                                           "THE ARENA IS NOT ON",
                                                           "THE CALLER IS NOT KNOWN HERE",
                                                           "BOTH ARE HERE",
                                                           "NOT READY YET",
                                                           "NOT LOADED HERE",
                                                           "NO FREE SLOT",
                                                           "THE GAME REFUSED",
                                                           "NOT POSSIBLE HERE",
                                                           "SHE IS HERE",
                                                           "NO ROOM BESIDE YOU"};
inline constexpr std::uint8_t kBackupWhyOther = 15;
inline std::uint8_t BackupWhyCode(std::string_view words) {
    if (words.empty()) return kBackupWhyOther;
    for (std::size_t i = 1; i < kBackupWhy.size(); ++i) {
        if (words == kBackupWhy[i]) return static_cast<std::uint8_t>(i);
    }
    return kBackupWhyOther;
}
inline const char* BackupWhyWords(std::uint8_t code) {
    return code > 0 && code < kBackupWhy.size() ? kBackupWhy[code] : "THE HOST'S GAME REFUSED";
}
// Only a summon or an explicit refusal advances a guest's ordered action stream. A busy native
// add remains at the head of that guest's inbox. Retrying the same completed request is harmless.
struct BackupReplies {
    struct Call {
        std::uint32_t revision = 0;
        double since = 0.0;
        std::optional<std::uint8_t> result;  // empty while waiting, 0 summoned, otherwise BackupWhyCode
    };
    std::uint64_t epoch = 0;
    std::array<Call, 4> calls{};
    std::array<std::uint8_t, 4> flips{}, reasons{};
    int last = 0;

    void Refused(std::uint64_t arena, int seat, std::uint8_t code) {
        if (!arena || seat < 0 || seat >= 4) return;
        if (epoch != arena) { *this = {}; epoch = arena; }
        flips[seat] ^= 1u;
        reasons[seat] = code;
        last = seat;
    }
    template<class Summon>
    std::optional<std::uint8_t> Try(std::uint64_t arena, int players, int seat, std::uint32_t revision,
                                    double now, Summon&& summon) {
        if (!arena || !revision || players < 2 || players > 4 || seat < 1 || seat >= players) return std::nullopt;
        if (epoch != arena) { *this = {}; epoch = arena; }
        auto& call = calls[seat];
        if (revision < call.revision) return std::nullopt;
        if (revision != call.revision) call = {revision, now, {}};
        if (call.result) return call.result;
        call.result = summon(seat);
        if (!call.result && now - call.since < 3.0) return std::nullopt;
        if (!call.result) call.result = BackupWhyCode("NOT READY YET");
        if (*call.result) Refused(arena, seat, *call.result);
        return call.result;
    }
    void ForGuest(std::uint64_t arena, int seat, ArenaSpecials& view) const {
        if (!arena || epoch != arena || seat < 1 || seat >= 4) return;
        view.refusedHost = flips[0];
        view.refusedGuest = flips[seat];
        view.refusedSeat = last == seat || (last != 0 && reasons[seat]) ? 1 : 0;
        view.refusedWhy = reasons[view.refusedSeat ? seat : 0];
    }
};

struct BackupTicket {
    std::uint64_t epoch = 0;
    std::uint32_t revision = 0;
    int button = 0;
    double calledAt = -1.0;
    // Resolve against the old shadow arena, before MirrorOnlineArena replaces its charge state.
    bool RefundAtEnd(std::uint64_t arena, bool ended) {
        if (calledAt < 0.0 || !arena || (epoch == arena && !ended)) return false;
        calledAt = -1.0;
        return true;
    }
};

// A champion fight (2026-11-29, the user's pick for online runs until bosses are seen there): the champion (its index in
// economy.json's champions), its phase of its phases, and its health on the host.
// The online boss probe's boss (M11b B8, 2026-12-06) is no class of that list: this kind, named from the guest's probe.
inline constexpr std::uint8_t kBossChampionKind = 0xFF;
// Real bosses online (2026-12-09, the Online: What's Next workshop, q-bosses "first", N1 "own"): the arena's own boss, which
// both machines name from the stage's boss (maps.json); its phase of its phases as solo counts them.
inline constexpr std::uint8_t kRealBossKind = 0xFE;
struct ArenaChampion {
    std::uint8_t kind = 0, phase = 0, phases = 0;
    std::uint32_t hp = 0, max = 0;  // at most 65535 on the wire (the game's health is 16-bit)
    // Since 2026-12-21 (the Online: the next steps workshop's B, online_champion.h): its affixes (online_champion::kAffixes'
    // bits), its state (kTitled, kEnraged, kPaused), its armor left in 255ths and its network id (0: not known).
    std::uint8_t affixes = 0, state = 0, armor = 0;
    std::uint16_t enemy = 0;
    bool operator==(const ArenaChampion&) const = default;
};
// NIGHTMARE online (2026-12-23, online_nightmare.h): the host's Nightmare boss fight, for the guest's copies of its two bosses:
// its traits (online_nightmare::TraitMask), its states (kBossFell, kSecondFell, kSecondGone, kScene, kEnraged), the boss's and
// the second boss's network ids (0: not known, none), the second's health and its most.
struct ArenaNightmare {
    std::uint8_t traits = 0, state = 0;
    std::uint16_t boss = 0, second = 0;
    std::uint16_t secondHp = 0, secondMax = 0;
    bool operator==(const ArenaNightmare&) const = default;
};
inline bool ValidNightmare(const ArenaNightmare& n) {
    return n.traits && online_nightmare::ValidMask(n.traits) && (n.state & ~online_nightmare::kAllStates) == 0 && n.secondHp <= n.secondMax &&
           (n.second || (!n.secondHp && !n.secondMax));
}
// M11b B6 (2026-11-30): the enemies the host's elements hold, for the guest's tints (the host applies the elements): each
// one's network id (the same on both machines), its status and the tenths of a second it has left when sent.
struct ArenaStatus {
    std::uint16_t enemy = 0;
    std::uint8_t kind = 0;    // 1 burning, 2 poisoned, 3 frozen
    std::uint8_t tenths = 0;  // 1..255
    bool operator==(const ArenaStatus&) const = default;
};
struct ArenaStatuses {
    static constexpr std::size_t kMax = 15;
    std::uint8_t count = 0;
    std::array<ArenaStatus, kMax> list{};
    bool operator==(const ArenaStatuses&) const = default;
};
inline bool ValidStatuses(const ArenaStatuses& s) {
    if (s.count > ArenaStatuses::kMax) return false;
    for (std::size_t i = 0; i < ArenaStatuses::kMax; ++i) {
        const auto& e = s.list[i];
        if (i >= s.count ? !(e == ArenaStatus{}) : (!e.enemy || e.kind < 1 || e.kind > 3 || !e.tenths)) return false;
    }
    return true;
}
// A guest's rounds back from its headshots (M11b B3, 2026-11-30): its hits land on the host, which sees the head reaction
// and rolls the round; the guest's grid is its own, so the host counts them by gun (the game item, counted on: it may wrap)
// and sends the guns changed last; the guest adds what is new to its own magazine of that gun.
struct ArenaRound {
    std::uint16_t item = 0;   // the gun's game item
    std::uint16_t total = 0;  // its rounds back this run so far
    bool operator==(const ArenaRound&) const = default;
};
struct ArenaRounds {
    static constexpr std::size_t kMax = 4;
    std::uint8_t count = 0;
    std::array<ArenaRound, kMax> list{};
    bool operator==(const ArenaRounds&) const = default;
};
// M11b B6 (2026-11-30): the host's live elites, for the guest's copies (their looks, the mini-boss's tag, the threats to its
// own player): each one's network id, its kind (online_elites: an element or a mini-boss's affix), and as the host reads
// them its health and an armored one's armor left, as shares of 255 (online_elites::Share255; armor 0: none or broken).
struct ArenaElite {
    std::uint16_t enemy = 0;
    std::uint8_t kind = 0;
    std::uint8_t health = 0;
    std::uint8_t armor = 0;
    bool operator==(const ArenaElite&) const = default;
};
struct ArenaElites {
    // 6 until 2026-12-20; an online Elite Ambush keeps co-op's crowd of elites (rm::kOnlineAmbushMostAlive).
    static constexpr std::size_t kMax = 16;
    std::uint8_t count = 0;
    std::array<ArenaElite, kMax> list{};
    bool operator==(const ArenaElites&) const = default;
};
inline bool ValidElites(const ArenaElites& s) {
    if (s.count > ArenaElites::kMax) return false;
    for (std::size_t i = 0; i < ArenaElites::kMax; ++i) {
        const auto& e = s.list[i];
        if (i >= s.count ? !(e == ArenaElite{})
                         : (!e.enemy || e.kind < 1 || e.kind > online_elites::kLastKind || !e.health ||
                            (e.armor && online_elites::NameOf(e.kind) != "armored"))) return false;
        for (std::size_t j = 0; j < i && i < s.count; ++j)
            if (s.list[j].enemy == e.enemy) return false;  // each enemy once
    }
    return true;
}
// The character skills (the Character Skills workshop, 2026-12-10): the host counts the guest's kills and the damage it takes, so
// it sends what the guest's skill holds (RunController::MirrorSkill on the guest's shadow run): its charges, the way to the
// next (of 255), its shop level and a long clock's seconds left; and its own Field Surgery's heals of the guest, counted on,
// with the last one's percent.
struct ArenaSkills {
    std::uint8_t charges = 0;
    std::uint8_t fill = 0;          // of 255
    std::uint8_t level = 0;         // 0..2
    std::uint8_t longLeft = 0;      // seconds (G-Virus Surge's: its time left in tenths)
    std::uint8_t healSerial = 0;    // counted on (it may wrap)
    std::uint8_t healPercent = 0;   // 1..100 once there was one; + kHealGuards: the heal keeps the guest untouchable 5 s too
    // Each move's level (the Skills Upgrade workshop, 2026-12-27): two bits a button, 0..2 (RunController::PackedMoveLevels).
    std::uint8_t moveLevels = 0;
    // Up to three teammates can cast between two heartbeats. Keep each share and guard separately.
    std::array<std::uint8_t, 2> previousHeals{};  // newest first, group packets only
    bool operator==(const ArenaSkills&) const = default;
    static constexpr std::uint8_t kHealGuards = 0x80;  // Field Surgery at Lv 2
    [[nodiscard]] std::uint8_t HealShare() const { return static_cast<std::uint8_t>(healPercent & 0x7F); }
};
inline bool MoveLevelsValid(std::uint8_t packed) {
    for (int slot = 0; slot < 4; ++slot)
        if (((packed >> (slot * 2)) & 3) > 2) return false;
    return true;
}
inline bool ValidSkills(const ArenaSkills& s) {
    if (s.previousHeals[1] && !s.previousHeals[0]) return false;
    for (const auto heal : s.previousHeals) {
        if (heal && (!s.healSerial || !(heal & 0x7f) || (heal & 0x7f) > 100)) return false;
    }
    return s.level <= 2 && s.charges <= 9 && s.HealShare() <= 100 && (s.healSerial == 0 || s.HealShare() > 0) &&
           (s.healPercent & ArenaSkills::kHealGuards ? s.healSerial != 0 : true) && MoveLevelsValid(s.moveLevels);
}
// Each guest has its own heal counter. The caster already applied the move locally.
struct FieldSurgery {
    std::uint64_t epoch = 0;
    std::array<std::uint8_t, 4> serial{}, amount{};
    std::array<std::array<std::uint8_t, 2>, 4> previous{};
    void Cast(std::uint64_t arena, int players, int caster, int percent, bool guard) {
        if (!arena || players < 2 || players > 4 || caster < 0 || caster >= players || percent < 1 || percent > 100) return;
        if (arena != epoch) { *this = {}; epoch = arena; }
        for (int seat = 1; seat < players; ++seat) {
            if (seat == caster) continue;
            if (players > 2) previous[seat] = {amount[seat], previous[seat][0]};
            if (++serial[seat] == 0) ++serial[seat];
            amount[seat] = static_cast<std::uint8_t>(percent | (guard ? ArenaSkills::kHealGuards : 0));
        }
    }
    bool ForGuest(std::uint64_t arena, int seat, ArenaSkills& view) const {
        if (!arena || arena != epoch || seat < 1 || seat >= 4 || !serial[seat]) return false;
        view.healSerial = serial[seat];
        view.healPercent = amount[seat];
        view.previousHeals = previous[seat];
        return true;
    }
};

struct SurgeryReceipt {
    std::uint8_t seen = 0;
    static constexpr double kGuardSeconds = 5.0;
    bool guarded = false;
    template<class Shadow, class Heal>
    bool Apply(const ArenaSkills& view, double now, Shadow& shadow, Heal&& heal) {
        if (!ValidSkills(view) || !view.healSerial || view.healSerial == seen) return false;
        // A nonzero counter wraps 255 -> 1. Old heartbeats must not renew the five-second guard.
        const int distance = seen ? (view.healSerial + 255 - seen) % 255 : view.healSerial;
        if (seen && distance > 127) return false;
        seen = view.healSerial;
        guarded = false;
        // Apply only the unseen suffix, including earlier casts when a heartbeat was lost.
        for (int back = std::min(distance - 1, 2); back >= 0; --back) {
            const auto effect = back ? view.previousHeals[back - 1] : view.healPercent;
            if (!effect) continue;
            heal(effect & 0x7f);
            guarded |= (effect & ArenaSkills::kHealGuards) != 0;
        }
        if (guarded) shadow.GuardUntil(now + kGuardSeconds);
        return true;
    }
};

// The "?" stops online (2026-12-20, the Online: Next Moves workshop, "the other 8 '?' stops online"): the arena's stop fight
// (its kind, its time limit and the time left when sent: the host's clock ends it on both PCs), its contract (the team's melee
// kills toward the target, or a no-hit one lost), Hunted's big one in, and each seat's max health as a share of the game's
// (per mille: a stop's Uroboros Strain), which each PC sets on its own player. The Executioner's Promise (2026-12-22, card E)
// rides in the contract's place, which its arena never has: kGuards, the count his men left (standing or still to come; 0
// once they are down and he falls to one hit), the target his men in all. So does the Quartermaster's Bet (2026-12-22, card E):
// kRounds, the count the team's rounds kept at the host's last count (all bags), the target the Naira a round pays; its
// drops off in the flags (8 no ammo, 16 no herbs), which each PC keeps out of its own ground items.
using WalletParts = std::array<std::uint32_t, 2>;  // host and addressed guest

inline std::optional<WalletParts> WalletPartsFor(const std::array<std::int64_t, 4>& paid, std::int64_t total,
                                                 int players, int recipient) {
    if (players < 2 || players > 4 || recipient < 1 || recipient >= players || total <= 0) return std::nullopt;
    std::int64_t sum = 0;
    for (int i = 0; i < players; ++i) {
        if (paid[i] < 0 || paid[i] > INT32_MAX) return std::nullopt;
        sum += paid[i];
    }
    if (sum != total || (players == 2 && paid[0] == paid[1])) return std::nullopt;  // old saves or a normal even pair
    return WalletParts{static_cast<std::uint32_t>(paid[0]), static_cast<std::uint32_t>(paid[recipient])};
}

struct ArenaStop {
    static constexpr std::uint16_t kFullHealth = 1000;
    static constexpr std::uint16_t kMaxRoundPay = 1000;  // stops.json round_pay limit in the content loader
    // A bet uses 10 bits for the rate. Its other 6 bits carry the high part of the team's count.
    static constexpr int kMaxRounds = (1 << 22) - 1;
    static_assert(kMaxRoundPay < (1 << 10) && kMaxRounds <= UINT32_MAX / kMaxRoundPay);
    enum Fight : std::uint8_t { kNoFight = 0, kAmbush = 1, kChampion = 2, kSwarm = 3, kHold = 4 };
    // kFlare (the Signal Flare, 2026-12-22, card E; online_flare.h): in a hold (kHold) contractTarget is the ring's spot
    // (online_flare::SpotCode, 0 none known) and contractCount 1 while someone stands in it; with no fight, contractTarget is
    // the crate's spot (1 and up) and contractCount its state (online_flare::Crate), or contractTarget 0 for the blinding at
    // the start and contractCount the Majini blinded so far.
    enum Contract : std::uint8_t { kNoContract = 0, kMelee = 1, kNoHit = 2, kGuards = 3, kRounds = 4, kFlare = 5 };
    std::uint8_t fight = kNoFight;
    std::uint8_t contract = kNoContract;
    bool contractLost = false;           // a no-hit contract: a player was hit
    bool hunterIn = false;               // Hunted's big one has broken in
    bool gift = false;                   // a boss arena's gift came with it (the soldier you helped; its text is stops.json's)
    std::uint16_t timeLimit = 0;         // seconds; a timed fight's (an ambush, a swarm; the flare's hold: its clock in all)
    std::uint16_t timeLeftTenths = 0;    // its time left when sent
    int contractCount = 0;               // kMelee: team kills, kGuards: men left, kRounds: all bags combined
    std::uint16_t contractTarget = 0;    // ... and its target; kGuards: his men in all; kRounds: Naira a round
    std::array<std::uint16_t, 2> maxHealth{kFullHealth, kFullHealth};
    bool noAmmo = false;                 // the Quartermaster's Bet: no ammo drops in this arena
    bool noHerbs = false;                // ... no herb drops (Double or nothing)
    std::uint8_t rule = 0;               // Wesker's Test: what the hands may hold (online_rule::Wire: 1 the knife, 2 handguns)
    // A stop's supply drop came with this arena (Josh on the Radio, 2026-12-28, Online: the next batch: each player's in their
    // bag at its start, the host's HostSession::TakeGifts): each PC says so. The flag byte's 128.
    bool drop = false;
    std::optional<WalletParts> deposits;
    bool operator==(const ArenaStop&) const = default;
};
inline bool ValidStop(const ArenaStop& s) {
    const bool timed = s.fight == ArenaStop::kAmbush || s.fight == ArenaStop::kSwarm || s.fight == ArenaStop::kHold;
    if (s.fight > ArenaStop::kHold || s.contract > ArenaStop::kFlare || timed != (s.timeLimit > 0) || s.timeLimit > 600 ||
        s.timeLeftTenths > s.timeLimit * 10u || s.rule > 2) return false;
    if (s.contractCount < 0 || s.contractCount > ArenaStop::kMaxRounds) return false;
    const bool bet = s.contract == ArenaStop::kRounds;
    const bool counted = s.contract == ArenaStop::kMelee || s.contract == ArenaStop::kGuards || bet;
    if (s.contract == ArenaStop::kFlare) {
        // The flare's (online_flare.h): a hold's ring and whether someone stands in it, the crate's spot and state, or the
        // blinding's count.
        if (s.contractLost || s.contractTarget > 500 ||
            (s.fight == ArenaStop::kHold ? s.contractCount > 1
                                         : s.fight != ArenaStop::kNoFight || s.contractCount > (s.contractTarget > 0 ? 3 : 1000)))
            return false;
    } else if (s.fight == ArenaStop::kHold || counted != (s.contractTarget > 0) ||
               s.contractTarget > (bet ? ArenaStop::kMaxRoundPay : 500) || (!bet && s.contractCount > 1000) ||
               (!counted && s.contractCount) || (s.contractLost && s.contract != ArenaStop::kNoHit)) {
        return false;  // a hold always says its ring (kFlare)
    }
    // His men: a champion fight's, never more left than he had.
    if (s.contract == ArenaStop::kGuards && (s.fight != ArenaStop::kChampion || s.contractCount > s.contractTarget)) return false;
    return std::all_of(s.maxHealth.begin(), s.maxHealth.end(), [](std::uint16_t h) { return h >= 100 && h <= 4000; });
}
// The guest's perks at work (the Custom UI workshop, 2026-12-20: "a perk's icon shows beside your health while it's doing
// something"): its run is the host's, so the host says which of its perks do something right now (RunController::ActivePerks):
// each one's place in perks.json from 1 (the file is in the handshake's content hash) and what it adds, in percent (0: none
// to say). The perk that keeps the guest standing is the guest's own to show: it counts that itself.
struct ArenaPerks {
    static constexpr std::size_t kMax = 4;
    std::array<std::uint8_t, kMax> perk{};
    std::array<std::uint8_t, kMax> percent{};
    bool operator==(const ArenaPerks&) const = default;
};
inline bool ValidPerks(const ArenaPerks& p) {
    for (std::size_t i = 0; i < ArenaPerks::kMax; ++i) {
        if (p.perk[i] == 0 && (p.percent[i] != 0 || (i + 1 < ArenaPerks::kMax && p.perk[i + 1] != 0))) return false;  // no gaps
    }
    return true;
}
// What the guest's perks and outfit did on the host (2026-12-21, the "Online: the next steps" workshop: "the 29 perks and 7
// outfits that do less online"). Its kills and hits are the host's to count, but its bag, its guns and its body are its own
// PC's, so the host says what they earned and the guest gives it to its player (online_traits.h): the items (each one's total
// this run, counted on, those changed last), the gun refills and reloads, the grabs the host broke for it, its move speed as a
// share of the game's (per mille), whether its next shot is overcharged, and its last bolt with the enemy it went through.
struct ArenaTraits {
    static constexpr std::size_t kMax = 6;
    static constexpr std::uint16_t kGameSpeed = 1000;
    std::uint8_t count = 0;
    std::array<ArenaRound, kMax> items{};
    std::uint16_t refills = 0, reloads = 0;   // counted on (they may wrap)
    std::uint8_t grabs = 0, bolts = 0;        // ... and these
    std::uint16_t boltEnemy = 0;              // its network id
    std::uint16_t moveSpeed = kGameSpeed;
    bool charged = false;
    bool operator==(const ArenaTraits&) const = default;
};
inline bool ValidTraits(const ArenaTraits& t) {
    if (t.count > ArenaTraits::kMax || t.moveSpeed < 100 || t.moveSpeed > 4000) return false;
    for (std::size_t i = 0; i < ArenaTraits::kMax; ++i) {
        if (i >= t.count ? !(t.items[i] == ArenaRound{}) : t.items[i].item == 0) return false;
        for (std::size_t j = 0; j < i && i < t.count; ++j)
            if (t.items[j].item == t.items[i].item) return false;  // each item once
    }
    return true;
}
// The new enemies online (2026-12-23, desk new-enemies-online): the host's live variants, enemies from the mods folder and big
// ones breaking in, for the guest's copies (their size, their speed, a Bomber's blast, a Leech's bite, the banners): each one's
// network id, its variant (its place in economy.json's variants.kinds plus one; 0 none), its mod (its place in enemy_mods from
// 1; 0 none), whether it breaks in, and a big one's class as its place in champions.classes plus one (its name; 0 none).
struct ArenaUnit {
    std::uint16_t enemy = 0;
    std::uint8_t variant = 0;
    std::uint8_t mod = 0;
    bool breakIn = false;
    std::uint8_t kind = 0;
    bool operator==(const ArenaUnit&) const = default;
};
struct ArenaUnits {
    static constexpr std::size_t kMax = 16;
    std::uint8_t count = 0;
    std::array<ArenaUnit, kMax> list{};
    bool operator==(const ArenaUnits&) const = default;
};
inline bool ValidUnits(const ArenaUnits& s) {
    if (s.count > ArenaUnits::kMax) return false;
    for (std::size_t i = 0; i < ArenaUnits::kMax; ++i) {
        const ArenaUnit& u = s.list[i];
        if (i >= s.count ? !(u == ArenaUnit{})
                         : (!u.enemy || u.variant > online_new_enemies::kMaxVariants || u.mod > online_new_enemies::kMaxMods ||
                            (u.kind && !u.breakIn) || (!u.variant && !u.mod && !u.breakIn))) return false;
        for (std::size_t j = 0; j < i && i < s.count; ++j)
            if (s.list[j].enemy == u.enemy) return false;  // each enemy once
    }
    return true;
}

// Use the same share for live stop terms and the stage summary. A shared purse shows the whole team's terms.
inline std::uint32_t WalletShares(bool own, int players) {
    return own ? static_cast<std::uint32_t>(std::clamp(players, 2, 4)) : 1u;
}

// The host finishes the arena in seat zero. CreditTeam gives that seat the remainder of each clear payment.
template<class Amount>
inline Amount ClearPayment(Amount total, std::uint32_t shares, bool host) {
    return total / shares + (host ? total % shares : 0);
}
inline std::int64_t ContractDeposit(std::int64_t total, std::uint32_t shares, bool host, const std::optional<WalletParts>& paid) {
    return paid && shares > 1 ? (*paid)[host ? 0 : 1] : total / shares;
}

struct ArenaHud {
    std::int64_t supplies = 0, creditsPending = 0;
    // 2026-12-21: with own wallets the guest's Naira (`supplies` is the host's then); none: `supplies` is both players' purse.
    std::optional<std::int64_t> guestSupplies;
    /// What this PC's player has.
    std::int64_t Naira(bool host) const { return host ? supplies : guestSupplies.value_or(supplies); }
    std::int32_t keys = 0;
    std::uint32_t elapsedSeconds = 0, parSeconds = 0;
    std::optional<rm::Rating> rating;
    std::array<ArenaSeatHud, 2> seats{};
    std::optional<ArenaIncoming> guestIncoming;
    std::optional<ArenaScore> score;
    std::optional<ArenaSpecials> specials;
    std::optional<ArenaChampion> champion;
    std::optional<ArenaStatuses> statuses;
    // 2026-11-30 (Midnight Wesker's rework): how the host's own player looks, for the guest's copy of him (his form, his
    // borrowed move, his bursts); the guest's goes the other way in its specials message.
    std::optional<wesker::Look> look;
    // 2026-11-30 (Krauser's arrows online, the user's pick): the arrows the guest's melee kills and clears have earned on the
    // host this run, counted on (it may wrap): the guest adds what is new to its own bow.
    std::optional<std::uint16_t> guestArrows;
    // 2026-11-30 (M11b B3): the guest's rounds back from its headshots, by gun (ArenaRounds).
    std::optional<ArenaRounds> guestRounds;
    // 2026-11-30 (M11b B6): the host's live elites (ArenaElites).
    std::optional<ArenaElites> elites;
    // 2026-12-10: the guest's skill as the host counts it (ArenaSkills).
    std::optional<ArenaSkills> skills;
    // 2026-12-20: the arena's "?" stop fight and contract, and each seat's max health share (ArenaStop).
    std::optional<ArenaStop> stop;
    // 2026-12-20 (what your partner sees of you, o-looks): each seat's named guns, a mask over weapons.json's "named" list
    // (online_gun_looks.h), so each PC dresses both players' guns in their mods' models.
    std::array<std::uint32_t, 2> named{};
    // 2026-12-20 (the Custom UI workshop): the guest's perks at work (ArenaPerks).
    ArenaPerks perks;
    // 2026-12-21: what the guest's perks and outfit did on the host (ArenaTraits).
    std::optional<ArenaTraits> traits;
    // 2026-12-21: what the host's player's last skill shows on the guest's screen (skill_cues.h; none yet: Kind::None).
    skillcue::Cue cue{};
    // RMA3 active group frames only. Entry i comes from guest seat i+1, never the recipient's own cast.
    std::array<skillcue::Cue, 3> guestCues{};
    // 2026-12-23 (desk new-enemies-online): the host's variants, mod enemies and break-ins (ArenaUnits).
    std::optional<ArenaUnits> units;
    // 2026-12-23 (NIGHTMARE online): the host's Nightmare boss fight (ArenaNightmare).
    std::optional<ArenaNightmare> nightmare;
    bool operator==(const ArenaHud&) const = default;
};

// Bonus Time's cards in the arena (the Hourglasses online workshop, 2026-12-17), for the BONUS TIME row of the stage's end on
// both screens: how many came, were done and were missed, the score and the Naira the done ones brought.
struct ArenaClearBonus {
    std::uint8_t given = 0, done = 0, missed = 0;
    std::uint32_t points = 0, naira = 0;
    std::optional<WalletParts> credits;  // the sum of individual cards, each rounded separately
    bool operator==(const ArenaClearBonus&) const = default;
};

// The stage's end as solo's (2026-12-21, the "Online: the same run as solo" workshop's V): the host's result's best chain, hits
// taken, deaths and melee kills, and the stop's contract (its kind, target, pay, deposit, the pick's tier, met or not, and
// whether a reward screen follows), so both PCs' WHAT YOU DID has solo's rows and its CONTRACT line. Bytes 132..155 of a
// clear's packet (the HUD's incoming block, which a clear has not), zero until then. Since 2026-12-21 (the workshop's L) each
// player's kills by kind and whether they were hit (bytes 156..175), for CAREER's counts and the run's end's feats on each PC.
struct ArenaSeatKills {
    std::uint16_t headshots = 0, melee = 0, explosive = 0, handgun = 0;
    bool other = false;  // a kill with another gun or a blast
    bool hit = false;    // this player took damage
    bool climbed = false;  // this player climbed El Gigante in this arena (Project Bingo online, GIANT SLAYERS; 2026-12-25)
    // Every achievement online (2026-12-28, desk next-things-for-online's A): this player's most kills by one grenade or rocket
    // (Five for One), their hits on the boss by the knife and by anything else (Sharp), and their build's stats all at their
    // caps and their uncapped gun's level at this clear (All of It, Old Reliable at the run's end).
    std::uint8_t bestBlast = 0;
    bool bossKnife = false, bossOther = false, statsFull = false;
    std::uint8_t topLevel = 0;
    bool operator==(const ArenaSeatKills&) const = default;
};
// The Quartermaster's Bet on the stage's end (2026-12-22, card E) rides in the contract's place, which its arena never has:
// contract 3, contractTarget the team's rounds kept, contractNaira what they paid (0 for an arena ended early), contractDeposit
// the Naira a round (ClearFor shows this player's share of each).
inline constexpr std::uint8_t kBetDetail = 3;
// Wesker's Test on the stage's end (2026-12-22, card E), in the contract's place too: contract 4, contractTarget its rule
// (online_rule::Wire: 1 the knife, 2 handguns), contractDone passed (the arena not ended early), contractNaira what its clear
// paid (0 unless passed). Its perk is the stop's own (this PC's stops.json).
inline constexpr std::uint8_t kRuleDetail = 4;
// The Signal Flare on the stage's end (2026-12-22, card E), in the contract's place too: contract 5, contractTarget what it
// was (1 the ring's hold, 2 the crate that stood, 3 the crate that never did), contractDone the ring held or the crate taken,
// contractPick its pick comes (the hold's in place of the reward, the crate's after it). No Naira, no deposit, no tier.
inline constexpr std::uint8_t kFlareDetail = 5;
struct ArenaClearDetail {
    std::uint16_t bestChain = 0, hits = 0, meleeKills = 0;
    std::uint8_t deaths = 0;
    std::uint8_t contract = 0;  // 0 none, 1 "melee", 2 "no_hit", 3 the Quartermaster's Bet (kBetDetail), 4 Wesker's Test (kRuleDetail),
                                // 5 the Signal Flare (kFlareDetail)
    bool contractDone = false, contractPick = false;
    std::uint32_t contractTarget = 0;  // the bet's count can exceed 16 bits
    std::uint8_t contractReward = 0;  // its pick's rm::Rarity plus one (0: none)
    std::uint32_t contractNaira = 0, contractDeposit = 0;
    std::array<ArenaSeatKills, 2> seats{};  // the host's, the guest's
    bool halfPar = false;  // cleared in half its par time or less (Blitz, the team's; 2026-12-28)
    std::optional<WalletParts> deposits;
    bool operator==(const ArenaClearDetail&) const = default;
};

inline void SetBetClear(ArenaClearDetail& detail, int rounds, std::int64_t rate, std::int64_t paid) {
    detail.contract = kBetDetail;
    detail.contractTarget = static_cast<std::uint32_t>(std::clamp(rounds, 0, ArenaStop::kMaxRounds));
    detail.contractDeposit = static_cast<std::uint32_t>(std::clamp<std::int64_t>(rate, 0, ArenaStop::kMaxRoundPay));
    detail.contractNaira = static_cast<std::uint32_t>(std::clamp<std::int64_t>(paid, 0, UINT32_MAX));
}

struct ArenaClear {
    rm::Rating rating = rm::Rating::C;
    std::uint32_t seconds = 0, kills = 0, damage = 0;
    std::int64_t supplies = 0, credits = 0;
    std::optional<ArenaClearScore> score;
    // Ended by END THIS ARENA, both players agreeing (the Online: What's Next workshop, 2026-12-09, N2 "agree"): the kills
    // pay, no clear part, a C (byte 76 of the result block, which was zero).
    bool cut = false;
    std::optional<ArenaClearBonus> bonus;  // bytes 77..87 of the result block, zero until 2026-12-17
    std::optional<ArenaClearDetail> detail;  // bytes 132..175 (arena_wire::kClearDetailAt), zero until 2026-12-21
    // With own wallets: each player's part of `supplies` (bytes 176..184, arena_wire::kClearOwnAt), zero until 2026-12-21.
    std::optional<std::array<std::uint32_t, 2>> own;
    bool groupContinues = false;  // the live run has another arena, even if the finale extended the lobby length
    bool nativeBackup = false;    // a same-map continuation needs a stage reload to dismiss a native partner
    bool operator==(const ArenaClear&) const = default;
};

// The clear as this PC's player sees it: with own wallets its Naira is their part (the arena's, Bonus Time's cards' and a
// contract's pay: each was split as it was earned).
inline ArenaClear ClearFor(ArenaClear clear, bool host, int players = 2) {
    if (!clear.own) return clear;
    const auto shares = WalletShares(true, players);
    clear.supplies = (*clear.own)[host ? 0 : 1];
    if (clear.bonus) {
        auto& b = *clear.bonus;
        b.naira = b.credits ? (*b.credits)[host ? 0 : 1] : b.naira / shares;
    }
    if (clear.detail) {
        auto& d = *clear.detail;
        d.contractNaira = ClearPayment(d.contractNaira, shares, host);
        d.contractDeposit = static_cast<std::uint32_t>(ContractDeposit(d.contractDeposit, shares, host, d.deposits));
    }
    return clear;
}

struct ArenaWipe {
    std::uint32_t kills = 0;
    std::int64_t credits = 0;
    std::uint32_t seconds = 0;  // how long the arena went (2026-12-21, the workshop's L: the boards' unfinished arena)
    bool operator==(const ArenaWipe&) const = default;
};

// Personal totals on the final packet, after the last live heartbeat. All members
// receive the same run-seat order regardless of the native order on their PC.
struct TeamRound {
    struct Member {
        std::uint32_t damage = 0, naira = 0, bonus = 0;
        std::uint16_t kills = 0, assists = 0, rescues = 0, downs = 0, missions = 0;
        bool operator==(const Member&) const = default;
    };
    std::array<Member, 4> people{};
    bool harder = false;
    bool operator==(const TeamRound&) const = default;
};

struct ArenaSnapshot {
    std::uint64_t epoch = 0;    // nonzero arena ID, advanced only after both route votes
    std::uint32_t sequence = 0; // strictly increasing, including refreshes
    std::uint32_t target = 0;
    std::uint32_t remaining = 0;
    ArenaPhase phase = ArenaPhase::Active;
    int stage = 0; // the loaded map's online key (online_maps.h: a Duo row, or a campaign area's stage number); one byte on the wire
    bool playerDied = false; // Aborted with a native player death
    std::optional<ArenaHud> hud; // populated by the host while combat is active
    // Active: confirmed deaths. Cleared: owners needing revival on replay,
    // including anyone still in the rescue window when the last enemy died.
    std::uint8_t fallenSeats = 0;
    std::optional<ArenaClear> result;
    std::optional<ArenaWipe> wipe; // unbanked partial earnings from this arena only
    std::array<std::uint32_t, 2> earnedHealHp{}; // cumulative owner HP earned on counted kills
    // The look the arena is fought in (night, fog: rm/map_looks.h), so both PCs dress their stage alike: its place in
    // economy.json's map_looks from 1 (scenelook::CodeOf; the file is in the handshake's content hash); 0: the map as it
    // is, or not known yet while the arena is prepared. Byte 95, zero until 2026-12-15.
    std::uint8_t look = 0;
    // Byte 94 keeps the pair's original low bits. The high nibble counts the additional players.
    std::uint8_t players = 2;
    std::array<std::uint16_t, 2> aheri{};  // this recipient's cumulative slime and tentacle awards
    std::shared_ptr<const TeamRound> team;
    unsigned SeatMask() const { return players >= 2 && players <= 4 ? (1u << players) - 1 : 0; }
    bool AllDown() const { return fallenSeats && fallenSeats == SeatMask(); }
    bool NeedsPlayerReset() const { return fallenSeats || (result && result->nativeBackup); }
};

namespace arena_wire {
constexpr std::size_t kIncomingAt = 132;  // 132 bytes until 2026-11-29; then the guest's incoming damage:
constexpr std::size_t kIncomingSize = 64;  // flags 4, base, bonus, leave, explosion 16, low health 2 x 4 x 4, heals 12
constexpr std::size_t kScoreAt = kIncomingAt + kIncomingSize;  // 196 until 2026-11-29; then Score climb's block:
constexpr std::size_t kScoreSize = 28;  // flags, marks, chain, S+ 4; three numbers 12; live: 2 clean, gain, serial 8; clear: 2 more 8
constexpr std::size_t kAheriAt = kScoreAt + 24;  // group packets use the score block's reserved tail, including on clear
constexpr std::size_t kSpecialsAt = kScoreAt + kScoreSize;  // 224 until 2026-11-29; then the specials' block (M11b B6):
constexpr std::size_t kSpecialsSize = 8;                    // flag, two seats' stacks, the backup partner's slot (0 until 2026-12-20); the guest's applied use 4
constexpr std::size_t kChampionAt = kSpecialsAt + kSpecialsSize;  // 232 until 2026-11-29; then a champion fight's block:
constexpr std::size_t kChampionSize = 12;  // flag, kind, phase and phases (a nibble each), armor; health 2, its most 2; affixes, state, id 2
                                           // (until 2026-12-21: flag, kind, phase, phases; health 4, its most 4)
constexpr std::size_t kStatusAt = kChampionAt + kChampionSize;  // 244 until 2026-11-30; then the elements' statuses:
constexpr std::size_t kStatusSize = 4 + ArenaStatuses::kMax * 4;  // flag, count, 0, 0; each enemy 2, kind, tenths
constexpr std::size_t kLookAt = kStatusAt + kStatusSize;  // 308 until 2026-11-30; then the host player's look:
constexpr std::size_t kLookSize = 8;                     // flag, form, move, serial, bursts, 0, 0, 0
constexpr std::size_t kArrowsAt = kLookAt + kLookSize;   // 316 until 2026-11-30; then the guest's arrows:
constexpr std::size_t kArrowsSize = 4;                   // flag, 0, the count so far 2
constexpr std::size_t kRoundsAt = kArrowsAt + kArrowsSize;  // 320 until 2026-11-30; then the guest's rounds back:
constexpr std::size_t kRoundsSize = 4 + ArenaRounds::kMax * 4;  // flag, count, 0, 0; each gun's item 2, its total 2
constexpr std::size_t kElitesAt = kRoundsAt + kRoundsSize;  // 340 until 2026-11-30; then the host's elites (M11b B6):
constexpr std::size_t kElitesSize = 4 + ArenaElites::kMax * 6;  // flag, count, 0, 0; each enemy 2, kind, health, armor, 0 (6 until 2026-12-20)
// Group heartbeats use the two reserved bytes in the elite header, including when there are no elites.
constexpr std::size_t kEarlierHealsAt = kElitesAt + 2;
constexpr std::size_t kSkillsAt = kElitesAt + kElitesSize;  // 380 until 2026-12-10 (440 since sixteen elites); then the guest's skill:
constexpr std::size_t kSkillsSize = 8;                      // flag, charges, fill, level, long seconds, heal serial, percent, move levels
constexpr std::size_t kStopAt = kSkillsAt + kSkillsSize;    // 388 until 2026-12-20 (448 since sixteen elites); then the stop (ArenaStop):
constexpr std::size_t kStopSize = 16;  // flag, fight, contract, lost 1 | hunter 2 | gift 4 | no ammo 8 | no herbs 16 | knife 32 | handguns 64; time limit 2, time left 2, melee kills 2, target 2, max health 2 x 2
constexpr std::size_t kGunsAt = kStopAt + kStopSize;  // 464 until 2026-12-20 (o-looks); then each seat's named guns:
constexpr std::size_t kGunsSize = 8;                  // the host's mask 4, the guest's 4 (online_gun_looks.h)
constexpr std::size_t kPerksAt = kGunsAt + kGunsSize;  // 472 until 2026-12-20 (the Custom UI workshop); then the guest's perks at work:
constexpr std::size_t kPerksSize = ArenaPerks::kMax * 2;  // each one's place in perks.json from 1, then each one's percent
constexpr std::size_t kTraitsAt = kPerksAt + kPerksSize;  // 480 until 2026-12-21; then what the guest's traits did (ArenaTraits):
constexpr std::size_t kTraitsSize = 16 + ArenaTraits::kMax * 4;  // flag, count, charged, grabs; refills 2, reloads 2; speed 2, bolts, 0; bolt's enemy 2, 0, 0; each item 2, its total 2
constexpr std::size_t kCueAt = kTraitsAt + kTraitsSize;  // 520 until 2026-12-21; then what the host's last skill shows (skill_cues.h):
constexpr std::size_t kUnitsAt = kCueAt + skillcue::kSize;  // 540 until 2026-12-23; then the host's new enemies (ArenaUnits):
constexpr std::size_t kUnitsSize = 4 + ArenaUnits::kMax * 6;   // flag, count, 0, 0; each enemy 2, variant, mod, flags (1 breaks in), kind
constexpr std::size_t kNightmareAt = kUnitsAt + kUnitsSize;  // 640 until 2026-12-23 (NIGHTMARE online); then the host's Nightmare (ArenaNightmare):
constexpr std::size_t kNightmareSize = 12;  // flag, traits, state, 0; the boss's id 2, the second's 2; its health 2, its most 2
constexpr std::size_t kPacketSize = kNightmareAt + kNightmareSize;
static_assert(kPacketSize == 652, "the arena packet's size (net_probe.cpp checks it)");
// A readiness pulse's (phase Ready: no HUD, no result) loads since 2026-12-23 (desk new-enemies-online): flag 1 at kLoadsAt, then
// what the sender's PC holds of the new enemies (online_new_enemies::Extras, 8 bytes) at kLoadsAt + 4.
constexpr std::size_t kLoadsAt = 48;
constexpr std::size_t kLoadsEnd = kLoadsAt + 4 + online_new_enemies::kBytes;
// A clear's packet (no HUD) since 2026-12-21: the stage's end's details where the HUD's incoming block goes (ArenaClearDetail):
// flag 1, deaths, contract kind, flags (1 met, 2 a pick follows, 4 half the par time: 2026-12-28); best chain, hits, melee
// kills, target 2 each; the pick's tier, each seat's best blast (2026-12-28), 0; pay 4, deposit 4; then each seat's kills (10
// each): headshots, melee, explosive, handgun 2 each, flags (1 another gun's or a blast's kill, 2 hit, 4 climbed, 8 the knife on
// the boss, 16 another hit on the boss, 32 the build's stats full), its uncapped gun's level.
constexpr std::size_t kClearDetailAt = kIncomingAt;
constexpr std::size_t kClearSeatsAt = 24;
constexpr std::size_t kClearSeatSize = 10;
constexpr std::size_t kClearDetailSize = kClearSeatsAt + 2 * kClearSeatSize;
// Each player's part of a clear's Naira (own wallets): one, then the host's and the guest's.
constexpr std::size_t kClearOwnAt = kClearDetailAt + kClearDetailSize;
constexpr std::size_t kClearOwnSize = 9;
constexpr std::size_t kClearDepositsAt = kClearOwnAt + kClearOwnSize;
static_assert(kClearDepositsAt + 8 <= kScoreAt);
// The heartbeat's flag byte (92): own wallets, so the purse's eight bytes are the host's four and the guest's four.
constexpr std::uint8_t kOwnWallets = 32;
constexpr std::int64_t kMostOwnNaira = INT32_MAX;
static_assert(36 + ArenaIncoming::kLowHp * 4 + 12 == kIncomingSize, "the incoming block's last field ends it");
constexpr std::uint32_t kMaxEnemies = 1000;
// A boss's or a champion's arena is over with that one's death (its target is 1), but the adds it calls are kills too, for who
// made them, their rewards and their heals: past the target. Until 2026-12-21 the host's own message was refused once the
// players had killed more adds than the target had enemies, and the run stopped for both ("Arena state could not be sent.",
// the user's Aheri arena at 15:42:15, two kills after the champion's stand-in came).
constexpr std::uint32_t kMostAddKills = kMaxEnemies;
using Packet = std::array<std::uint8_t, kPacketSize>;
// A result has no live HUD. Preserve the existing bonus wallet area at +0..7.
constexpr std::size_t kTeamAt = kSpecialsAt + 8, kMemberBytes = 22;
constexpr std::size_t kTeamEnd = kTeamAt + 2 + 4 * kMemberBytes;
static_assert(kTeamEnd <= kPacketSize);
constexpr std::size_t kGroupDepositsAt = kPacketSize + 3 * skillcue::kSize;
constexpr std::size_t kFightersAt = kGroupDepositsAt + 8;
constexpr std::size_t kGroupPacketSize = kFightersAt + 2 * backup_ai::Pose{}.size();
using GroupPacket = std::array<std::uint8_t, kGroupPacketSize>;

struct Message {
    std::uint8_t slot = 0xFF;
    bool senderIsHost = false;
    bool resourcesReady = false;
    std::uint64_t senderChallenge = 0;
    std::uint64_t recipientChallenge = 0;
    ArenaSnapshot snapshot{};
    bool rematch = false;  // the host confirmed all seats on this return
    bool returning = false; // Ready carrying the cleared epoch whose party is leaving
    // Ready only (2026-12-23, desk new-enemies-online): what the sender's PC holds of the new enemies (kLoadsAt); the host
    // makes a class, a plaga form or a variant's weapon from elsewhere only when the guest's says it holds it too.
    std::optional<online_new_enemies::Extras> loads;
};

inline std::uint64_t Read64(const std::uint8_t* p) {
    std::uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= static_cast<std::uint64_t>(p[i]) << (8 * i);
    return v;
}
inline std::uint32_t Read32(const std::uint8_t* p) {
    std::uint32_t v = 0;
    for (int i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(p[i]) << (8 * i);
    return v;
}
inline void Write64(std::uint8_t* p, std::uint64_t v) {
    for (int i = 0; i < 8; ++i) p[i] = static_cast<std::uint8_t>(v >> (8 * i));
}
inline void Write32(std::uint8_t* p, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) p[i] = static_cast<std::uint8_t>(v >> (8 * i));
}
inline std::uint16_t Read16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>(p[0] | (static_cast<unsigned>(p[1]) << 8));
}
inline void Write16(std::uint8_t* p, std::uint16_t value) {
    p[0] = static_cast<std::uint8_t>(value);
    p[1] = static_cast<std::uint8_t>(value >> 8);
}

inline std::uint32_t FloatBits(float v) { return std::bit_cast<std::uint32_t>(v); }
inline float BitsFloat(std::uint32_t v) { return std::bit_cast<float>(v); }

inline bool ValidIncoming(const ArenaIncoming& in) {
    const auto within = [](float v, float lo, float hi) { return std::isfinite(v) && v >= lo && v <= hi; };
    if (!within(in.base, 0.0f, 100.0f) || !within(in.bonus, -10.0f, 10.0f) || !within(in.leaveFraction, 0.0f, 1.0f) ||
        !within(in.explosion, 0.0f, 10.0f) || !within(in.healMult, 0.0f, 10.0f) || !within(in.healBuffFraction, 0.0f, 1.0f) ||
        !within(in.healUntouchable, 0.0f, 60.0f) || in.cheatDeathsLeft > 16 || in.lowHpCount > ArenaIncoming::kLowHp) return false;
    for (std::size_t i = 0; i < ArenaIncoming::kLowHp; ++i) {
        if (i < in.lowHpCount ? !within(in.lowHpBelow[i], 0.0f, 1.0f) || !within(in.lowHpValue[i], -10.0f, 10.0f)
                              : in.lowHpBelow[i] != 0.0f || in.lowHpValue[i] != 0.0f) return false;
    }
    return true;
}

// Whether this heartbeat says what its arena is seen in (ArenaSnapshot::look), `known` being the arena whose look this match
// has already (0: none yet). An arena is told while it is prepared, or with its fight at the latest (the first heartbeats are
// before its run is made: no look in them says nothing), and then stays: the end of an arena says nothing about the next, nor
// does the last match's, still there when a new one begins.
inline bool SaysLook(const ArenaSnapshot& s, std::uint64_t known) {
    if (s.epoch == 0) return false;
    if (s.look != 0) return s.epoch == known || s.phase == ArenaPhase::Preparing || s.phase == ArenaPhase::Active;
    return s.epoch != known && s.phase == ArenaPhase::Active;
}

// Both fields zero means no breakdown. Add one to each amount so two real zeros survive.
inline void WriteWalletParts(std::uint8_t* p, const WalletParts& paid) {
    Write32(p, paid[0] + 1);
    Write32(p + 4, paid[1] + 1);
}
inline WalletParts ReadWalletParts(const std::uint8_t* p) {
    return {Read32(p) - 1u, Read32(p + 4) - 1u};
}
inline bool ValidDeposits(const WalletParts& paid, int players, bool own, int contract) {
    return players >= 2 && own && (contract == ArenaStop::kMelee || contract == ArenaStop::kNoHit) &&
           paid[0] <= kMostOwnNaira && paid[1] <= kMostOwnNaira;
}

inline bool Valid(const Message& m) {
    const auto& s = m.snapshot;
    if (s.hud && s.hud->guestIncoming && !ValidIncoming(*s.hud->guestIncoming)) return false;
    if (s.look > rm::EconomyConfig::MapLooks::kMost || (s.look && s.phase == ArenaPhase::Ready)) return false;
    if (m.slot >= 16 || !m.senderChallenge || !m.recipientChallenge || !s.sequence) return false;
    if (s.playerDied && s.phase != ArenaPhase::Aborted) return false;
    const auto hp = static_cast<std::uint64_t>(s.earnedHealHp[0]) + s.earnedHealHp[1];
    // The most kills the arena can count so far: those of its target already gone, and adds.
    const std::uint64_t mostKills = (s.remaining <= s.target ? static_cast<std::uint64_t>(s.target - s.remaining) : 0u) + kMostAddKills;
    const std::uint64_t mostInAll = static_cast<std::uint64_t>(s.target) + kMostAddKills;
    if (hp && ((s.phase != ArenaPhase::Active && s.phase != ArenaPhase::Cleared) ||
               s.remaining > s.target || hp > mostKills * INT16_MAX)) return false;
    if (s.team) {
        if (s.players < 3 || s.players > 4 || (!s.result && !s.wipe)) return false;
        for (int i = 0; i < 4; ++i) {
            const auto& member = s.team->people[i];
            if (i >= s.players && member != TeamRound::Member{}) return false;
            if (member.kills > mostInAll || member.assists > mostInAll || member.downs > 10000 ||
                member.rescues > 10000 || member.missions > 10000) return false;
        }
    }
    if (s.wipe && (s.phase != ArenaPhase::Aborted || !s.playerDied || !s.AllDown() ||
                   s.wipe->kills > mostInAll || s.wipe->credits < 0)) return false;
    if (s.result && s.result->groupContinues && s.players <= 2) return false;
    if (s.result && s.result->nativeBackup && s.players == 4) return false;
    if (s.result && (s.phase != ArenaPhase::Cleared || s.result->rating < rm::Rating::S ||
        s.result->rating > rm::Rating::C || s.result->kills > mostInAll ||
        s.result->credits < 0 || s.result->supplies < 0 || (s.result->cut && s.result->rating != rm::Rating::C))) return false;
    if (s.result && s.result->bonus) {
        const ArenaClearBonus& b = *s.result->bonus;
        if (b.credits && (!s.result->own || !b.naira || (*b.credits)[0] > kMostOwnNaira || (*b.credits)[1] > kMostOwnNaira ||
                          (*b.credits)[0] + (*b.credits)[1] > b.naira)) return false;
        if (!b.given || b.done + b.missed > b.given || (!b.done && (b.points || b.naira))) return false;
    }
    if (s.result && s.result->detail) {  // the stage's end's details (2026-12-21): a contract's numbers only with a contract
        const ArenaClearDetail& d = *s.result->detail;
        if (d.deposits && (!ValidDeposits(*d.deposits, s.players, s.result->own.has_value(), d.contract) ||
                           (*d.deposits)[0] + (*d.deposits)[1] > d.contractDeposit)) return false;
        if (d.contract > kFlareDetail || d.contractReward > rm::kRarityCount ||
            d.contractTarget > static_cast<std::uint32_t>(d.contract == kBetDetail ? ArenaStop::kMaxRounds : UINT16_MAX) ||
            (!d.contract && (d.contractDone || d.contractPick || d.contractTarget || d.contractReward || d.contractNaira ||
                             d.contractDeposit))) return false;
        // The bet's: its rounds, their pay and the Naira a round; nothing of a contract's (no pick, no "done").
        if (d.contract == kBetDetail &&
            (d.contractDone || d.contractPick || d.contractReward || !d.contractDeposit || d.contractDeposit > ArenaStop::kMaxRoundPay ||
             (d.contractNaira != 0 && d.contractNaira != static_cast<std::uint64_t>(d.contractTarget) * d.contractDeposit))) return false;
        // The rule's: which one, passed or not, its Naira only when passed; nothing of a contract's pick or deposit.
        if (d.contract == kRuleDetail && (d.contractTarget < 1 || d.contractTarget > 2 || d.contractPick || d.contractReward ||
                                          d.contractDeposit || (!d.contractDone && d.contractNaira))) return false;
        // The flare's: the hold or the crate, done or not, a pick only when done; no Naira, tier or deposit.
        if (d.contract == kFlareDetail && (d.contractTarget < 1 || d.contractTarget > 3 || d.contractReward || d.contractNaira ||
                                           d.contractDeposit || (d.contractPick && !d.contractDone) ||
                                           (d.contractTarget == 3 && d.contractDone))) return false;
        for (const ArenaSeatKills& k : d.seats)  // each player's kinds of kill: none above the team's kills
            if (k.headshots > s.result->kills || k.melee > s.result->kills || k.explosive > s.result->kills ||
                k.handgun > s.result->kills) return false;
    }
    if ((s.aheri[0] || s.aheri[1]) &&
        (s.players <= 2 || (s.phase != ArenaPhase::Active && s.phase != ArenaPhase::Cleared))) return false;
    if (!s.SeatMask() || (s.phase == ArenaPhase::Ready && s.players != 2) ||
        s.fallenSeats > s.SeatMask() || (s.fallenSeats && (s.phase == ArenaPhase::Ready || s.phase == ArenaPhase::Preparing)) ||
        (s.AllDown() && s.phase != ArenaPhase::Cleared && (!s.playerDied || s.phase != ArenaPhase::Aborted))) return false;
    if (s.hud) {
        const auto& h = *s.hud;
        for (const auto& seat : h.seats) {
            const auto& stats = seat.offense;
            if (stats.recentDamage > stats.damageDealt || stats.chain > stats.bestChain ||
                stats.bestChain > seat.creditedKills || stats.chainLeftMs > kMostChainMs ||
                (stats.chain == 0) != (stats.chainLeftMs == 0)) return false;
        }
        if (h.score && (h.score->marks > 5 || (h.score->marks == 5) != (h.score->next == 0 && h.score->par > 0))) return false;
        if (h.champion && (!h.champion->max || h.champion->hp > h.champion->max || h.champion->max > 0xFFFF || !h.champion->phase ||
                           h.champion->phase > h.champion->phases || h.champion->phases > 8 ||
                           (h.champion->affixes & ~online_champion::kAllAffixes) || (h.champion->state & ~online_champion::kAllStates))) return false;
        if (h.statuses && !ValidStatuses(*h.statuses)) return false;
        if (h.elites && !ValidElites(*h.elites)) return false;
        if (h.skills && (!ValidSkills(*h.skills) || (s.players == 2 && h.skills->previousHeals[0]))) return false;
        if (h.stop && !ValidStop(*h.stop)) return false;
        if (h.stop && h.stop->deposits && !ValidDeposits(*h.stop->deposits, s.players, h.guestSupplies.has_value(), h.stop->contract))
            return false;
        if (!ValidPerks(h.perks)) return false;
        if (h.traits && !ValidTraits(*h.traits)) return false;
        if (h.units && !ValidUnits(*h.units)) return false;
        if (h.specials && (!ValidBackup(*h.specials, s.players) || !ValidRefusals(*h.specials))) return false;
        if (h.look && !wesker::Valid(*h.look)) return false;
        if (!skillcue::Valid(h.cue)) return false;
        for (std::size_t i = 0; i < h.guestCues.size(); ++i) {
            if (!skillcue::Valid(h.guestCues[i])) return false;
            if ((s.players <= 2 || i + 1 >= s.players) && h.guestCues[i].kind != skillcue::Kind::None) return false;
        }
        if (h.nightmare && !ValidNightmare(*h.nightmare)) return false;
        if (h.guestSupplies && (*h.guestSupplies < 0 || *h.guestSupplies > kMostOwnNaira || h.supplies > kMostOwnNaira)) return false;
        if (s.phase != ArenaPhase::Active || h.keys < 0 || h.supplies < 0 || h.creditsPending < 0 ||
            (h.rating && (*h.rating < rm::Rating::S || *h.rating > rm::Rating::C)) ||
            static_cast<std::uint64_t>(h.seats[0].creditedKills) + h.seats[1].creditedKills > mostKills) return false;
    }
    if (m.rematch && (!m.returning || !m.senderIsHost)) return false;
    if (m.loads && (s.phase != ArenaPhase::Ready || m.loads->mod > online_new_enemies::kMaxMods)) return false;
    if (s.phase == ArenaPhase::Ready)
        return (m.returning == (s.epoch != 0)) && !s.target && !s.remaining && !s.stage;
    if (m.returning) return false;
    if (!online_maps::Supported(s.stage)) return false;
    if (!m.senderIsHost || !s.epoch || !s.target || s.target > kMaxEnemies || s.remaining > s.target) return false;
    if (s.phase == ArenaPhase::Preparing) return m.resourcesReady && s.remaining == s.target;
    if (s.phase == ArenaPhase::Active) return m.resourcesReady && s.remaining > 0;
    if (s.phase == ArenaPhase::Cleared) return s.remaining == 0;
    return s.phase == ArenaPhase::Aborted;
}

// This binds a packet to the peer and challenge pair established by the current
// cooperative handshake. The packet's slot is self-reported, not authenticated.
inline bool MatchesPeer(const Message& m, bool localIsHost, std::uint8_t localSlot,
                        std::uint8_t peerSlot, std::uint64_t localChallenge, std::uint64_t peerChallenge) {
    return Valid(m) && localSlot < 16 && peerSlot < 16 && localSlot != peerSlot &&
           m.slot == peerSlot && m.senderIsHost != localIsHost &&
           m.senderChallenge == peerChallenge && m.recipientChallenge == localChallenge;
}

// Unsigned subtraction preserves a short timeout across the Win32 tick rollover.
inline bool Fresh(bool value, std::uint32_t at, std::uint32_t now, std::uint32_t timeout) {
    return value && now - at <= timeout;
}

template <std::size_t Size>
inline bool Encode(const Message& m, std::array<std::uint8_t, Size>& out) {
    static_assert(Size == kPacketSize || Size == kGroupPacketSize);
    if (!Valid(m)) return false;
    if constexpr (Size == kGroupPacketSize) {
        if (!m.snapshot.hud || (m.snapshot.players <= 2 && !(m.snapshot.hud->stop && m.snapshot.hud->stop->deposits))) return false;
    } else if (m.snapshot.hud && (m.snapshot.hud->guestCues != std::array<skillcue::Cue, 3>{} ||
                                  (m.snapshot.hud->specials && m.snapshot.hud->specials->poses != std::array<backup_ai::Pose, 2>{}) ||
                                  (m.snapshot.hud->stop && m.snapshot.hud->stop->deposits))) return false;
    out.fill(0);
    out[0] = 15; out[1] = m.slot; out[2] = 4;
    out[4] = 'R'; out[5] = 'M'; out[6] = 'A'; out[7] = '2';
    Write64(out.data() + 8, m.senderChallenge);
    Write64(out.data() + 16, m.recipientChallenge);
    Write64(out.data() + 24, m.snapshot.epoch);
    Write32(out.data() + 32, m.snapshot.sequence);
    Write32(out.data() + 36, m.snapshot.target);
    Write32(out.data() + 40, m.snapshot.remaining);
    out[44] = static_cast<std::uint8_t>(m.snapshot.phase);
    out[45] = static_cast<std::uint8_t>((m.senderIsHost ? 1 : 0) | (m.resourcesReady ? 2 : 0) | (m.returning ? 4 : 0) | (m.rematch ? 8 : 0));
    out[46] = online_maps::WireCode(m.snapshot.stage);
    out[47] = m.snapshot.playerDied ? 1 : 0;
    out[94] = static_cast<std::uint8_t>(m.snapshot.fallenSeats | ((m.snapshot.players - 2) << 4));
    out[95] = m.snapshot.look;
    Write16(out.data() + kAheriAt, m.snapshot.aheri[0]);
    Write16(out.data() + kAheriAt + 2, m.snapshot.aheri[1]);
    Write32(out.data() + 124, m.snapshot.earnedHealHp[0]);
    Write32(out.data() + 128, m.snapshot.earnedHealHp[1]);
    if (m.snapshot.hud) {
        const auto& h = *m.snapshot.hud;
        if (h.guestSupplies) {
            Write32(out.data() + 48, static_cast<std::uint32_t>(h.supplies));
            Write32(out.data() + 52, static_cast<std::uint32_t>(*h.guestSupplies));
        } else {
            Write64(out.data() + 48, h.supplies);
        }
        Write64(out.data() + 56, h.creditsPending);
        Write32(out.data() + 64, h.keys);
        Write32(out.data() + 68, h.elapsedSeconds);
        Write32(out.data() + 72, h.parSeconds);
        out[92] = static_cast<std::uint8_t>(1 | (h.guestSupplies ? kOwnWallets : 0));
        for (std::size_t i = 0; i < h.seats.size(); ++i) {
            Write32(out.data() + 76 + i * 8, h.seats[i].creditedKills);
            Write32(out.data() + 80 + i * 8, h.seats[i].damageTaken);
            auto* p = out.data() + 96 + i * 14;
            const auto& stats = h.seats[i].offense;
            Write32(p, stats.damageDealt);
            Write32(p + 4, stats.recentDamage);
            Write16(p + 8, stats.chain);
            Write16(p + 10, stats.bestChain);
            Write16(p + 12, stats.chainLeftMs);
            if (h.seats[i].keysNeeded) out[92] |= static_cast<std::uint8_t>(2u << i);
        }
        if (h.rating) out[93] = static_cast<std::uint8_t>(1 + static_cast<int>(*h.rating));
        if (h.guestIncoming) {
            const auto& in = *h.guestIncoming;
            auto* p = out.data() + kIncomingAt;
            p[0] = 1;
            p[1] = in.cheatDeathsLeft;
            p[2] = in.lowHpCount;
            Write32(p + 4, FloatBits(in.base));
            Write32(p + 8, FloatBits(in.bonus));
            Write32(p + 12, FloatBits(in.leaveFraction));
            Write32(p + 16, FloatBits(in.explosion));
            for (std::size_t i = 0; i < ArenaIncoming::kLowHp; ++i) {
                Write32(p + 20 + i * 4, FloatBits(in.lowHpBelow[i]));
                Write32(p + 36 + i * 4, FloatBits(in.lowHpValue[i]));
            }
            Write32(p + 52, FloatBits(in.healMult));
            Write32(p + 56, FloatBits(in.healBuffFraction));
            Write32(p + 60, FloatBits(in.healUntouchable));
        }
        if (h.specials) {
            auto* p = out.data() + kSpecialsAt;
            p[0] = SpecialsFlagByte(*h.specials);
            p[1] = h.specials->stacks[0];
            p[2] = h.specials->stacks[1];
            p[3] = AlliesByte(BackupNibble(*h.specials, m.snapshot.players, 0), BackupNibble(*h.specials, m.snapshot.players, 1));
            Write32(p + 4, h.specials->guestAck);
        }
        if (h.champion) {
            auto* p = out.data() + kChampionAt;
            p[0] = 1;
            p[1] = h.champion->kind;
            p[2] = static_cast<std::uint8_t>((h.champion->phase << 4) | h.champion->phases);
            p[3] = h.champion->armor;
            Write16(p + 4, static_cast<std::uint16_t>(h.champion->hp));
            Write16(p + 6, static_cast<std::uint16_t>(h.champion->max));
            p[8] = h.champion->affixes;
            p[9] = h.champion->state;
            Write16(p + 10, h.champion->enemy);
        }
        if (h.guestArrows) {
            auto* p = out.data() + kArrowsAt;
            p[0] = 1;
            p[2] = static_cast<std::uint8_t>(*h.guestArrows & 0xFF);
            p[3] = static_cast<std::uint8_t>(*h.guestArrows >> 8);
        }
        if (h.guestRounds) {
            if (h.guestRounds->count > ArenaRounds::kMax) return false;
            auto* p = out.data() + kRoundsAt;
            p[0] = 1;
            p[1] = h.guestRounds->count;
            for (std::size_t i = 0; i < h.guestRounds->count; ++i) {
                const ArenaRound& r = h.guestRounds->list[i];
                if (r.item == 0) return false;
                auto* e = p + 4 + i * 4;
                e[0] = static_cast<std::uint8_t>(r.item & 0xFF);
                e[1] = static_cast<std::uint8_t>(r.item >> 8);
                e[2] = static_cast<std::uint8_t>(r.total & 0xFF);
                e[3] = static_cast<std::uint8_t>(r.total >> 8);
            }
        }
        if (h.elites) {
            auto* p = out.data() + kElitesAt;
            p[0] = 1;
            p[1] = h.elites->count;
            for (std::size_t i = 0; i < h.elites->count; ++i) {
                const ArenaElite& e = h.elites->list[i];
                auto* q = p + 4 + i * 6;
                Write16(q, e.enemy);
                q[2] = e.kind;
                q[3] = e.health;
                q[4] = e.armor;
            }
        }
        if (h.skills) {
            auto* p = out.data() + kSkillsAt;
            p[0] = 1;
            p[1] = h.skills->charges;
            p[2] = h.skills->fill;
            p[3] = h.skills->level;
            p[4] = h.skills->longLeft;
            p[5] = h.skills->healSerial;
            p[6] = h.skills->healPercent;
            p[7] = h.skills->moveLevels;
            out[kEarlierHealsAt] = h.skills->previousHeals[0];
            out[kEarlierHealsAt + 1] = h.skills->previousHeals[1];
        }
        if (h.stop) {
            const ArenaStop& st = *h.stop;
            auto* p = out.data() + kStopAt;
            p[0] = 1;
            p[1] = st.fight;
            p[2] = st.contract;
            p[3] = static_cast<std::uint8_t>((st.contractLost ? 1 : 0) | (st.hunterIn ? 2 : 0) | (st.gift ? 4 : 0) | (st.noAmmo ? 8 : 0) |
                                             (st.noHerbs ? 16 : 0) | (st.rule == 1 ? 32 : 0) | (st.rule == 2 ? 64 : 0) |
                                             (st.drop ? 128 : 0));
            Write16(p + 4, st.timeLimit);
            Write16(p + 6, st.timeLeftTenths);
            Write16(p + 8, static_cast<std::uint16_t>(st.contractCount));
            // Counts through 65535 keep their original bytes for every contract.
            const int high = st.contract == ArenaStop::kRounds ? (st.contractCount >> 16) << 10 : 0;
            Write16(p + 10, static_cast<std::uint16_t>(st.contractTarget | high));
            Write16(p + 12, st.maxHealth[0]);
            Write16(p + 14, st.maxHealth[1]);
        }
        Write32(out.data() + kGunsAt, h.named[0]);
        Write32(out.data() + kGunsAt + 4, h.named[1]);
        for (std::size_t i = 0; i < ArenaPerks::kMax; ++i) {
            out[kPerksAt + i] = h.perks.perk[i];
            out[kPerksAt + ArenaPerks::kMax + i] = h.perks.percent[i];
        }
        if (h.traits) {
            const ArenaTraits& t = *h.traits;
            auto* p = out.data() + kTraitsAt;
            p[0] = 1;
            p[1] = t.count;
            p[2] = t.charged ? 1 : 0;
            p[3] = t.grabs;
            Write16(p + 4, t.refills);
            Write16(p + 6, t.reloads);
            Write16(p + 8, t.moveSpeed);
            p[10] = t.bolts;
            Write16(p + 12, t.boltEnemy);
            for (std::size_t i = 0; i < t.count; ++i) {
                Write16(p + 16 + i * 4, t.items[i].item);
                Write16(p + 18 + i * 4, t.items[i].total);
            }
        }
        skillcue::Write(out.data() + kCueAt, h.cue);
        if constexpr (Size == kGroupPacketSize) {
            out[7] = '3';
            if (h.specials) {
                for (std::size_t i = 0; i < h.specials->poses.size(); ++i) {
                    const auto& pose = h.specials->poses[i];
                    std::copy(pose.begin(), pose.end(), out.data() + kFightersAt + i * pose.size());
                }
            }
            if (h.stop && h.stop->deposits) WriteWalletParts(out.data() + kGroupDepositsAt, *h.stop->deposits);
            for (std::size_t i = 0; i < h.guestCues.size(); ++i)
                skillcue::Write(out.data() + kPacketSize + i * skillcue::kSize, h.guestCues[i]);
        }
        if (h.units) {
            auto* p = out.data() + kUnitsAt;
            p[0] = 1;
            p[1] = h.units->count;
            for (std::size_t i = 0; i < h.units->count; ++i) {
                const ArenaUnit& u = h.units->list[i];
                auto* q = p + 4 + i * 6;
                Write16(q, u.enemy);
                q[2] = u.variant;
                q[3] = u.mod;
                q[4] = u.breakIn ? 1 : 0;
                q[5] = u.kind;
            }
        }
        if (h.nightmare) {
            auto* p = out.data() + kNightmareAt;
            p[0] = 1;
            p[1] = h.nightmare->traits;
            p[2] = h.nightmare->state;
            Write16(p + 4, h.nightmare->boss);
            Write16(p + 6, h.nightmare->second);
            Write16(p + 8, h.nightmare->secondHp);
            Write16(p + 10, h.nightmare->secondMax);
        }
        if (h.look) {
            auto* p = out.data() + kLookAt;
            p[0] = 1;
            p[1] = h.look->form;
            p[2] = static_cast<std::uint8_t>(h.look->move);
            p[3] = h.look->serial;
            p[4] = h.look->bursts;
        }
        if (h.statuses) {
            auto* p = out.data() + kStatusAt;
            p[0] = 1;
            p[1] = h.statuses->count;
            for (std::size_t i = 0; i < h.statuses->count; ++i) {
                const auto& e = h.statuses->list[i];
                Write16(p + 4 + i * 4, e.enemy);
                p[4 + i * 4 + 2] = e.kind;
                p[4 + i * 4 + 3] = e.tenths;
            }
        }
        if (h.score) {
            const auto& sc = *h.score;
            auto* p = out.data() + kScoreAt;
            p[0] = 1;
            p[1] = sc.marks;
            p[2] = sc.chain;
            Write32(p + 4, sc.score);
            Write32(p + 8, sc.par);
            Write32(p + 12, sc.next);
            Write16(p + 16, sc.cleanTenths[0]);
            Write16(p + 18, sc.cleanTenths[1]);
            Write16(p + 20, sc.lastGain);
            Write16(p + 22, sc.gainSerial);
        }
    } else if (m.snapshot.result) {
        const auto& r = *m.snapshot.result;
        Write64(out.data() + 48, r.supplies);
        Write64(out.data() + 56, r.credits);
        Write32(out.data() + 64, r.seconds);
        Write32(out.data() + 68, r.kills);
        Write32(out.data() + 72, r.damage);
        out[88] = static_cast<std::uint8_t>((r.groupContinues ? 1 : 0) | (r.nativeBackup ? 2 : 0));
        out[76] = r.cut ? 1 : 0;  // END THIS ARENA online (2026-12-09)
        if (r.bonus) {
            out[77] = r.bonus->given;
            out[78] = r.bonus->done;
            out[79] = r.bonus->missed;
            Write32(out.data() + 80, r.bonus->points);
            Write32(out.data() + 84, r.bonus->naira);
            // The live specials block is free on a clear.
            if (r.bonus->credits) WriteWalletParts(out.data() + kSpecialsAt, *r.bonus->credits);
        }
        if (r.own) {
            out[kClearOwnAt] = 1;
            Write32(out.data() + kClearOwnAt + 1, (*r.own)[0]);
            Write32(out.data() + kClearOwnAt + 5, (*r.own)[1]);
        }
        if (r.detail) {
            const auto& d = *r.detail;
            auto* p = out.data() + kClearDetailAt;
            p[0] = 1;
            p[1] = d.deaths;
            p[2] = d.contract;
            p[3] = static_cast<std::uint8_t>((d.contractDone ? 1 : 0) | (d.contractPick ? 2 : 0));
            Write16(p + 4, d.bestChain);
            Write16(p + 6, d.hits);
            Write16(p + 8, d.meleeKills);
            Write16(p + 10, static_cast<std::uint16_t>(d.contractTarget));
            if (d.contract == kBetDetail) p[15] = static_cast<std::uint8_t>(d.contractTarget >> 16);
            p[12] = d.contractReward;
            Write32(p + 16, d.contractNaira);
            Write32(p + 20, d.contractDeposit);
            if (d.deposits) WriteWalletParts(out.data() + kClearDepositsAt, *d.deposits);
            if (d.halfPar) p[3] |= 4;
            p[13] = d.seats[0].bestBlast;
            p[14] = d.seats[1].bestBlast;
            for (std::size_t i = 0; i < d.seats.size(); ++i) {
                const ArenaSeatKills& k = d.seats[i];
                auto* q = p + kClearSeatsAt + i * kClearSeatSize;
                Write16(q, k.headshots);
                Write16(q + 2, k.melee);
                Write16(q + 4, k.explosive);
                Write16(q + 6, k.handgun);
                q[8] = static_cast<std::uint8_t>((k.other ? 1 : 0) | (k.hit ? 2 : 0) | (k.climbed ? 4 : 0) | (k.bossKnife ? 8 : 0) |
                                                 (k.bossOther ? 16 : 0) | (k.statsFull ? 32 : 0));
                q[9] = k.topLevel;
            }
        }
        out[92] = 8;
        out[93] = static_cast<std::uint8_t>(1 + static_cast<int>(r.rating));
        if (r.score) {
            const auto& sc = *r.score;
            auto* p = out.data() + kScoreAt;
            p[0] = 2;
            p[3] = sc.plus ? 1 : 0;
            Write32(p + 4, sc.score);
            Write32(p + 8, sc.par);
            Write32(p + 12, sc.untouched);
            Write32(p + 16, sc.quick);
            Write32(p + 20, sc.finisher);
        }
    } else if (m.snapshot.wipe) {
        Write64(out.data() + 48, m.snapshot.wipe->credits);
        Write32(out.data() + 56, m.snapshot.wipe->kills);
        Write32(out.data() + 60, m.snapshot.wipe->seconds);
        out[92] = 16;
    } else if (m.loads) {
        out[kLoadsAt] = 1;
        online_new_enemies::Put(out.data() + kLoadsAt + 4, *m.loads);
    }
    if (m.snapshot.team) {
        const auto& report = *m.snapshot.team;
        out[kTeamAt] = 1;
        out[kTeamAt + 1] = report.harder ? 1 : 0;
        for (int i = 0; i < m.snapshot.players; ++i) {
            auto* p = out.data() + kTeamAt + 2 + i * kMemberBytes;
            const auto& row = report.people[i];
            Write32(p, row.damage); Write32(p+4, row.naira); Write32(p+8, row.bonus);
            Write16(p+12, row.kills); Write16(p+14, row.assists); Write16(p+16, row.rescues);
            Write16(p+18, row.downs); Write16(p+20, row.missions);
        }
    }
    return true;
}

inline bool Decode(const std::uint8_t* bytes, std::size_t size, Message& out) {
    const bool extended = size == kGroupPacketSize;
    if (!bytes || (!extended && size != kPacketSize) || bytes[0] != 15 || bytes[2] != 4 || bytes[3] != 0 ||
        bytes[4] != 'R' || bytes[5] != 'M' || bytes[6] != 'A' || bytes[7] != (extended ? '3' : '2') ||
        (extended && (!(bytes[92] & 1u) || (!(bytes[94] >> 4) && !Read64(bytes + kGroupDepositsAt)))) ||
        (bytes[45] & 0xF0) != 0 || bytes[47] > 1 ||
        ((bytes[92] & ~(7u | kOwnWallets)) && bytes[92] != 8 && bytes[92] != 16) || ((bytes[92] & kOwnWallets) && !(bytes[92] & 1u)) || bytes[93] > 4 ||
        (bytes[94] >> 4) > 2) return false;  // low bits are checked against the declared group in Valid
    Message value;
    value.slot = bytes[1];
    value.senderIsHost = (bytes[45] & 1) != 0;
    value.resourcesReady = (bytes[45] & 2) != 0;
    value.returning = (bytes[45] & 4) != 0;
    value.rematch = (bytes[45] & 8) != 0;
    value.senderChallenge = Read64(bytes + 8);
    value.recipientChallenge = Read64(bytes + 16);
    value.snapshot.epoch = Read64(bytes + 24);
    value.snapshot.sequence = Read32(bytes + 32);
    value.snapshot.target = Read32(bytes + 36);
    value.snapshot.remaining = Read32(bytes + 40);
    value.snapshot.phase = static_cast<ArenaPhase>(bytes[44]);
    value.snapshot.stage = online_maps::FromWire(bytes[46]);
    value.snapshot.playerDied = bytes[47] != 0;
    value.snapshot.fallenSeats = bytes[94] & 15u;
    value.snapshot.players = static_cast<std::uint8_t>(2 + (bytes[94] >> 4));
    value.snapshot.look = bytes[95];
    value.snapshot.aheri = {Read16(bytes + kAheriAt), Read16(bytes + kAheriAt + 2)};
    value.snapshot.earnedHealHp = {Read32(bytes + 124), Read32(bytes + 128)};
    {
        // Score climb's block: live with the HUD (flag 1), the clear's with a result (flag 2), else zero.
        const auto* p = bytes + kScoreAt;
        const bool live = p[0] == 1 && (bytes[92] & 1u), clear = p[0] == 2 && bytes[92] == 8;
        if (!live && !clear) {
            for (std::size_t i = kScoreAt; i < kAheriAt; ++i) if (bytes[i]) return false;
        } else if ((live && (p[3] || p[1] > 5)) || (clear && (p[1] || p[2] || p[3] > 1))) {
            return false;
        }
    }
    if (!(bytes[92] & 1u)) {
        for (std::size_t i = 96; i < 124; ++i) if (bytes[i]) return false;
        // A clear's details (2026-12-21) where the HUD's incoming block goes: checked with the clear below.
        const bool detail = bytes[92] == 8 && bytes[kClearDetailAt] == 1;
        const bool own = bytes[92] == 8 && bytes[kClearOwnAt] == 1;
        for (std::size_t i = detail ? kClearOwnAt : kIncomingAt; i < kScoreAt; ++i)
            if (bytes[i] && !(own && i >= kClearOwnAt && i < kClearDepositsAt) &&
                !(own && detail && i >= kClearDepositsAt && i < kClearDepositsAt + 8)) return false;
        const bool bonusParts = own && bytes[77];
        if (bytes[kTeamAt]) {
            if (bytes[kTeamAt] != 1 || bytes[kTeamAt+1] > 1 || (bytes[92] != 8 && bytes[92] != 16) ||
                value.snapshot.players < 3) return false;
            auto report = std::make_shared<TeamRound>();
            report->harder = bytes[kTeamAt+1] != 0;
            for (int i = 0; i < 4; ++i) {
                const auto* p = bytes + kTeamAt + 2 + i * kMemberBytes;
                report->people[i] = {Read32(p), Read32(p+4), Read32(p+8), Read16(p+12),
                                      Read16(p+14), Read16(p+16), Read16(p+18), Read16(p+20)};
            }
            value.snapshot.team = std::move(report);
        }
        for (std::size_t i = kSpecialsAt + (bonusParts ? 8 : 0); i < kPacketSize; ++i)
            if (bytes[i] && !(value.snapshot.team && i >= kTeamAt && i < kTeamEnd)) return false;
    }
    if (bytes[92] & 1u) {
        auto& h = value.snapshot.hud.emplace();
        const bool own = (bytes[92] & kOwnWallets) != 0;
        const auto supplies = own ? Read32(bytes + 48) : Read64(bytes + 48), credits = Read64(bytes + 56);
        const auto keys = Read32(bytes + 64);
        if (supplies > INT64_MAX || credits > INT64_MAX || keys > INT32_MAX) return false;
        h.supplies = static_cast<std::int64_t>(supplies);
        if (own) h.guestSupplies = static_cast<std::int64_t>(Read32(bytes + 52));
        h.creditsPending = static_cast<std::int64_t>(credits);
        h.keys = static_cast<std::int32_t>(keys);
        h.elapsedSeconds = Read32(bytes + 68);
        h.parSeconds = Read32(bytes + 72);
        for (std::size_t i = 0; i < h.seats.size(); ++i) {
            h.seats[i].keysNeeded = (bytes[92] & (2u << i)) != 0;
            h.seats[i].creditedKills = Read32(bytes + 76 + i * 8);
            h.seats[i].damageTaken = Read32(bytes + 80 + i * 8);
            const auto* p = bytes + 96 + i * 14;
            h.seats[i].offense = {Read32(p), Read32(p + 4), Read16(p + 8), Read16(p + 10), Read16(p + 12)};
        }
        if (bytes[93]) h.rating = static_cast<rm::Rating>(bytes[93] - 1);
        if (const auto* sp = bytes + kSpecialsAt; sp[0] & 1u) {
            h.specials = ArenaSpecials{{sp[1], sp[2]}, Read32(sp + 4), 0, 0, static_cast<std::uint8_t>(sp[0] >> 1 & 1u),
                                       static_cast<std::uint8_t>(sp[0] >> 2 & 1u), static_cast<std::uint8_t>(sp[0] >> 3 & 1u),
                                       static_cast<std::uint8_t>(sp[0] >> 4)};
            ReadBackup(*h.specials, value.snapshot.players, sp[3]);
            if (extended) {
                for (std::size_t i = 0; i < h.specials->poses.size(); ++i) {
                    auto& pose = h.specials->poses[i];
                    std::copy_n(bytes + kFightersAt + i * pose.size(), pose.size(), pose.begin());
                }
            }
            if (!ValidBackup(*h.specials, value.snapshot.players)) return false;
        } else if (sp[0] || sp[1] || sp[2] || sp[3] || Read32(sp + 4) ||
                   (extended && std::any_of(bytes + kFightersAt, bytes + size, [](std::uint8_t b) { return b != 0; }))) {
            return false;
        }
        if (const auto* cp = bytes + kChampionAt; cp[0] == 1) {
            h.champion = ArenaChampion{cp[1], static_cast<std::uint8_t>(cp[2] >> 4), static_cast<std::uint8_t>(cp[2] & 0x0F), Read16(cp + 4),
                                       Read16(cp + 6), cp[8], cp[9], cp[3], Read16(cp + 10)};
        } else if (std::any_of(cp, cp + kChampionSize, [](std::uint8_t b) { return b != 0; })) {
            return false;
        }
        if (const auto* st = bytes + kStatusAt; st[0] == 1 && !st[2] && !st[3] && st[1] <= ArenaStatuses::kMax) {
            auto& statuses = h.statuses.emplace();
            statuses.count = st[1];
            for (std::size_t i = 0; i < ArenaStatuses::kMax; ++i) {
                const auto* e = st + 4 + i * 4;
                statuses.list[i] = ArenaStatus{Read16(e), e[2], e[3]};
            }
            if (!ValidStatuses(statuses)) return false;
        } else if (std::any_of(st, st + kStatusSize, [](std::uint8_t b) { return b != 0; })) {
            return false;
        }
        if (const auto* ap = bytes + kArrowsAt; ap[0] == 1 && !ap[1]) {
            h.guestArrows = static_cast<std::uint16_t>(ap[2] | (ap[3] << 8));
        } else if (std::any_of(ap, ap + kArrowsSize, [](std::uint8_t b) { return b != 0; })) {
            return false;
        }
        if (const auto* rp = bytes + kRoundsAt; rp[0] == 1 && !rp[2] && !rp[3] && rp[1] <= ArenaRounds::kMax) {
            auto& rounds = h.guestRounds.emplace();
            rounds.count = rp[1];
            for (std::size_t i = 0; i < ArenaRounds::kMax; ++i) {
                const auto* e = rp + 4 + i * 4;
                const ArenaRound r{static_cast<std::uint16_t>(e[0] | (e[1] << 8)), static_cast<std::uint16_t>(e[2] | (e[3] << 8))};
                if (i < rounds.count ? r.item == 0 : (r.item != 0 || r.total != 0)) return false;  // a gun each, then nothing
                if (i < rounds.count) rounds.list[i] = r;
            }
        } else if (std::any_of(rp, rp + kRoundsSize, [](std::uint8_t b) { return b != 0; })) {
            return false;
        }
        if (const auto* ep = bytes + kElitesAt; ep[0] == 1 && ep[1] <= ArenaElites::kMax) {
            auto& elites = h.elites.emplace();
            elites.count = ep[1];
            for (std::size_t i = 0; i < ArenaElites::kMax; ++i) {
                const auto* q = ep + 4 + i * 6;
                if (q[5]) return false;
                elites.list[i] = ArenaElite{Read16(q), q[2], q[3], q[4]};
            }
            if (!ValidElites(elites)) return false;
        } else if (ep[0] || ep[1] || std::any_of(ep + 4, ep + kElitesSize, [](std::uint8_t b) { return b != 0; })) {
            return false;
        }
        if (const auto* kp = bytes + kSkillsAt; kp[0] == 1) {
            h.skills = ArenaSkills{kp[1], kp[2], kp[3], kp[4], kp[5], kp[6], kp[7],
                                   {bytes[kEarlierHealsAt], bytes[kEarlierHealsAt + 1]}};
            if (!ValidSkills(*h.skills)) return false;
        } else if (bytes[kEarlierHealsAt] || bytes[kEarlierHealsAt + 1] ||
                   std::any_of(kp, kp + kSkillsSize, [](std::uint8_t b) { return b != 0; })) {
            return false;
        }
        if (const auto* tp = bytes + kStopAt; tp[0] == 1 && (tp[3] & 96) != 96) {
            h.stop = ArenaStop{tp[1], tp[2], (tp[3] & 1) != 0, (tp[3] & 2) != 0, (tp[3] & 4) != 0, Read16(tp + 4), Read16(tp + 6),
                               Read16(tp + 8), Read16(tp + 10), {Read16(tp + 12), Read16(tp + 14)}, (tp[3] & 8) != 0, (tp[3] & 16) != 0,
                               static_cast<std::uint8_t>((tp[3] & 32) ? 1 : (tp[3] & 64) ? 2 : 0), (tp[3] & 128) != 0};
            if (h.stop->contract == ArenaStop::kRounds) {
                h.stop->contractCount |= (h.stop->contractTarget >> 10) << 16;
                h.stop->contractTarget &= 0x03FF;
            }
            if (!ValidStop(*h.stop)) return false;
        } else if (std::any_of(tp, tp + kStopSize, [](std::uint8_t b) { return b != 0; })) {
            return false;
        }
        h.named = {Read32(bytes + kGunsAt), Read32(bytes + kGunsAt + 4)};
        for (std::size_t i = 0; i < ArenaPerks::kMax; ++i) {
            h.perks.perk[i] = bytes[kPerksAt + i];
            h.perks.percent[i] = bytes[kPerksAt + ArenaPerks::kMax + i];
        }
        if (!ValidPerks(h.perks)) return false;
        if (const auto* tp = bytes + kTraitsAt; tp[0] == 1 && tp[1] <= ArenaTraits::kMax && tp[2] <= 1 && !tp[11] && !tp[14] && !tp[15]) {
            auto& t = h.traits.emplace();
            t.count = tp[1];
            t.charged = tp[2] == 1;
            t.grabs = tp[3];
            t.refills = Read16(tp + 4);
            t.reloads = Read16(tp + 6);
            t.moveSpeed = Read16(tp + 8);
            t.bolts = tp[10];
            t.boltEnemy = Read16(tp + 12);
            for (std::size_t i = 0; i < ArenaTraits::kMax; ++i) t.items[i] = ArenaRound{Read16(tp + 16 + i * 4), Read16(tp + 18 + i * 4)};
            if (!ValidTraits(t)) return false;
        } else if (std::any_of(tp, tp + kTraitsSize, [](std::uint8_t b) { return b != 0; })) {
            return false;
        }
        if (!skillcue::Read(bytes + kCueAt, h.cue)) return false;
        if (extended && Read64(bytes + kGroupDepositsAt)) {
            if (!h.stop) return false;
            h.stop->deposits = ReadWalletParts(bytes + kGroupDepositsAt);
        }
        if (extended)
            for (std::size_t i = 0; i < h.guestCues.size(); ++i)
                if (!skillcue::Read(bytes + kPacketSize + i * skillcue::kSize, h.guestCues[i])) return false;
        if (const auto* up = bytes + kUnitsAt; up[0] == 1 && !up[2] && !up[3] && up[1] <= ArenaUnits::kMax) {
            auto& units = h.units.emplace();
            units.count = up[1];
            for (std::size_t i = 0; i < ArenaUnits::kMax; ++i) {
                const auto* q = up + 4 + i * 6;
                if (q[4] > 1) return false;
                units.list[i] = ArenaUnit{Read16(q), q[2], q[3], q[4] == 1, q[5]};
            }
            if (!ValidUnits(units)) return false;
        } else if (std::any_of(up, up + kUnitsSize, [](std::uint8_t b) { return b != 0; })) {
            return false;
        }
        if (const auto* np = bytes + kNightmareAt; np[0] == 1 && !np[3]) {
            auto& n = h.nightmare.emplace();
            n.traits = np[1];
            n.state = np[2];
            n.boss = Read16(np + 4);
            n.second = Read16(np + 6);
            n.secondHp = Read16(np + 8);
            n.secondMax = Read16(np + 10);
            if (!ValidNightmare(n)) return false;
        } else if (std::any_of(np, np + kNightmareSize, [](std::uint8_t b) { return b != 0; })) {
            return false;
        }
        if (const auto* lp = bytes + kLookAt; lp[0] == 1 && !lp[5] && !lp[6] && !lp[7]) {
            h.look = wesker::Look{lp[1], static_cast<wesker::Move>(lp[2]), lp[3], lp[4]};
            if (!wesker::Valid(*h.look)) return false;
        } else if (std::any_of(lp, lp + kLookSize, [](std::uint8_t b) { return b != 0; })) {
            return false;
        }
        if (const auto* sp = bytes + kScoreAt; sp[0] == 1) {
            auto& sc = h.score.emplace();
            sc.marks = sp[1];
            sc.chain = sp[2];
            sc.score = Read32(sp + 4);
            sc.par = Read32(sp + 8);
            sc.next = Read32(sp + 12);
            sc.cleanTenths = {Read16(sp + 16), Read16(sp + 18)};
            sc.lastGain = Read16(sp + 20);
            sc.gainSerial = Read16(sp + 22);
        }
        const auto* p = bytes + kIncomingAt;
        if (p[0] > 1 || p[3]) return false;
        if (p[0] == 1) {
            auto& in = h.guestIncoming.emplace();
            in.cheatDeathsLeft = p[1];
            in.lowHpCount = p[2];
            in.base = BitsFloat(Read32(p + 4));
            in.bonus = BitsFloat(Read32(p + 8));
            in.leaveFraction = BitsFloat(Read32(p + 12));
            in.explosion = BitsFloat(Read32(p + 16));
            for (std::size_t i = 0; i < ArenaIncoming::kLowHp; ++i) {
                in.lowHpBelow[i] = BitsFloat(Read32(p + 20 + i * 4));
                in.lowHpValue[i] = BitsFloat(Read32(p + 36 + i * 4));
            }
            in.healMult = BitsFloat(Read32(p + 52));
            in.healBuffFraction = BitsFloat(Read32(p + 56));
            in.healUntouchable = BitsFloat(Read32(p + 60));
        } else {
            for (std::size_t i = kIncomingAt; i < kScoreAt; ++i) if (bytes[i]) return false;
        }
    } else if (bytes[92] == 8) {
        const auto supplies = Read64(bytes + 48), credits = Read64(bytes + 56);
        if (!bytes[93] || supplies > INT64_MAX || credits > INT64_MAX) return false;
        if (bytes[76] > 1 || bytes[88] > 3) return false;
        for (std::size_t i = bytes[77] ? 88 : 77; i < 92; ++i) if (i != 88 && bytes[i]) return false;
        value.snapshot.result = ArenaClear{static_cast<rm::Rating>(bytes[93] - 1), Read32(bytes + 64),
            Read32(bytes + 68), Read32(bytes + 72), static_cast<std::int64_t>(supplies), static_cast<std::int64_t>(credits)};
        value.snapshot.result->groupContinues = (bytes[88] & 1) != 0;
        value.snapshot.result->nativeBackup = (bytes[88] & 2) != 0;
        value.snapshot.result->cut = bytes[76] == 1;  // END THIS ARENA online (2026-12-09)
        if (bytes[77]) {
            auto& bonus = value.snapshot.result->bonus;
            bonus = ArenaClearBonus{bytes[77], bytes[78], bytes[79], Read32(bytes + 80), Read32(bytes + 84)};
            if (Read64(bytes + kSpecialsAt)) bonus->credits = ReadWalletParts(bytes + kSpecialsAt);
        }
        if (const auto* sp = bytes + kScoreAt; sp[0] == 2) {
            value.snapshot.result->score = ArenaClearScore{Read32(sp + 4), Read32(sp + 8), Read32(sp + 12), Read32(sp + 16),
                                                           Read32(sp + 20), sp[3] != 0};
        }
        if (const auto* p = bytes + kClearDetailAt; p[0] == 1) {
            // Its kind and flags known, the pick's tier one of the content's, no contract's numbers without one.
            if (p[2] > kFlareDetail || (p[3] & ~7u) || p[12] > rm::kRarityCount || (p[15] && p[2] != kBetDetail) ||
                (!p[2] && ((p[3] & 3) || Read16(p + 10) || p[12] || Read32(p + 16) || Read32(p + 20)))) return false;
            ArenaClearDetail d;
            d.deaths = p[1];
            d.contract = p[2];
            d.contractDone = (p[3] & 1) != 0;
            d.contractPick = (p[3] & 2) != 0;
            d.bestChain = Read16(p + 4);
            d.hits = Read16(p + 6);
            d.meleeKills = Read16(p + 8);
            d.contractTarget = Read16(p + 10) | (static_cast<std::uint32_t>(p[15]) << 16);
            d.contractReward = p[12];
            d.contractNaira = Read32(p + 16);
            d.contractDeposit = Read32(p + 20);
            if (Read64(bytes + kClearDepositsAt)) d.deposits = ReadWalletParts(bytes + kClearDepositsAt);
            d.halfPar = (p[3] & 4) != 0;
            for (std::size_t i = 0; i < d.seats.size(); ++i) {
                const auto* q = p + kClearSeatsAt + i * kClearSeatSize;
                if (q[8] & ~63u) return false;
                d.seats[i] = ArenaSeatKills{Read16(q), Read16(q + 2), Read16(q + 4), Read16(q + 6), (q[8] & 1) != 0, (q[8] & 2) != 0, (q[8] & 4) != 0,
                                            p[13 + i], (q[8] & 8) != 0, (q[8] & 16) != 0, (q[8] & 32) != 0, q[9]};
            }
            value.snapshot.result->detail = d;
        }
        if (bytes[kClearOwnAt] == 1) value.snapshot.result->own = {{Read32(bytes + kClearOwnAt + 1), Read32(bytes + kClearOwnAt + 5)}};
    } else if (bytes[92] == 16) {
        const auto credits = Read64(bytes + 48);
        if (credits > INT64_MAX || bytes[93]) return false;
        for (std::size_t i = 64; i < 92; ++i) if (bytes[i]) return false;
        value.snapshot.wipe = ArenaWipe{Read32(bytes + 56), static_cast<std::int64_t>(credits), Read32(bytes + 60)};
    } else {
        std::size_t from = 48;
        if (bytes[44] == static_cast<std::uint8_t>(ArenaPhase::Ready) && bytes[kLoadsAt] == 1) {  // a pulse's loads (2026-12-23)
            if (bytes[kLoadsAt + 1] || bytes[kLoadsAt + 2] || bytes[kLoadsAt + 3]) return false;
            value.loads = online_new_enemies::Get(bytes + kLoadsAt + 4);
            if (!value.loads) return false;
            from = kLoadsEnd;
        }
        for (std::size_t i = from; i < 94; ++i) if (bytes[i]) return false;
    }
    if (!Valid(value)) return false;
    out = value;
    return true;
}

// An ordinary heartbeat cannot switch epochs. Only the explicit post-vote
// transition takes Cleared to the next Preparing epoch in this same session.
struct ReplayWindow {
    std::uint32_t readinessSequence = 0;
    bool hasSnapshot = false;
    ArenaSnapshot lastSnapshot{};
    // Cleared has no HUD. Keep the final receipt locally if both packets arrive between ticks.
    std::uint32_t guestAck = 0, guestDamage = 0;
    bool HasFreshWipe(std::uint32_t at, std::uint32_t now, std::uint32_t timeout) const {
        return Fresh(hasSnapshot, at, now, timeout) && lastSnapshot.phase == ArenaPhase::Aborted &&
               lastSnapshot.playerDied && lastSnapshot.AllDown() && lastSnapshot.wipe.has_value();
    }
    bool CanReturn(std::uint64_t epoch) const {
        return epoch && hasSnapshot && lastSnapshot.epoch == epoch && lastSnapshot.phase == ArenaPhase::Cleared;
    }
    bool BeginContinuation(const Message& m) {
        const auto& s = m.snapshot;
        if (!hasSnapshot || lastSnapshot.phase != ArenaPhase::Cleared || !Valid(m) ||
            s.phase != ArenaPhase::Preparing || lastSnapshot.epoch == UINT64_MAX ||
            s.epoch != lastSnapshot.epoch + 1 || s.stage != lastSnapshot.stage || s.players != lastSnapshot.players) return false;
        guestAck = guestDamage = 0;
        lastSnapshot = s;
        return true;
    }
    bool Accept(const Message& m) {
        if (!Valid(m)) return false;
        const auto& s = m.snapshot;
        if (s.phase == ArenaPhase::Ready) {
            if (s.sequence <= readinessSequence) return false;
            readinessSequence = s.sequence;
            return true;
        }
        if (!hasSnapshot) {
            // The older opt-in wave sends Active first. The full-stage startup
            // requires Preparing at its own boundary; do not break legacy runs.
            if (s.phase != ArenaPhase::Preparing && s.phase != ArenaPhase::Active) return false;
        } else {
            const auto& prev = lastSnapshot;
            if (s.phase == ArenaPhase::Active || s.phase == ArenaPhase::Cleared) {
                for (int seat = 0; seat < 2; ++seat)
                    if (s.earnedHealHp[seat] < prev.earnedHealHp[seat] ||
                        (prev.phase == ArenaPhase::Cleared && s.earnedHealHp[seat] != prev.earnedHealHp[seat]))
                        return false;
            }
            if (prev.result && s.result != prev.result) return false;
            if (prev.team && (!s.team || *prev.team != *s.team)) return false;
            if (prev.wipe && s.wipe != prev.wipe) return false;
            if (prev.hud && s.phase == ArenaPhase::Active) {
                if (!s.hud) return false;
                for (std::size_t i = 0; i < 2; ++i) {
                    const auto& before = prev.hud->seats[i];
                    const auto& after = s.hud->seats[i];
                    if (after.creditedKills < before.creditedKills || after.offense.damageDealt < before.offense.damageDealt ||
                        after.offense.bestChain < before.offense.bestChain) return false;
                }
            }
            if (s.epoch != prev.epoch || s.players != prev.players || s.stage != prev.stage || s.sequence <= prev.sequence || s.target != prev.target ||
                s.remaining > prev.remaining || (s.fallenSeats & prev.fallenSeats) != prev.fallenSeats) return false;
            if (prev.phase == ArenaPhase::Preparing) {
                if (s.phase != ArenaPhase::Preparing && s.phase != ArenaPhase::Active && s.phase != ArenaPhase::Aborted) return false;
            } else if (prev.phase == ArenaPhase::Active) {
                if (s.phase != ArenaPhase::Active && s.phase != ArenaPhase::Cleared && s.phase != ArenaPhase::Aborted) return false;
            } else if (s.phase != prev.phase) {
                return false;
            }
        }
        if (s.hud && s.hud->specials) {
            guestAck = s.hud->specials->guestAck;
            guestDamage = s.hud->seats[1].offense.damageDealt;
        }
        lastSnapshot = s;
        hasSnapshot = true;
        return true;
    }
};
}  // namespace arena_wire
}  // namespace rmre5::netprobe
