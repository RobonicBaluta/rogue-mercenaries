// Enemies at zero health still standing (2026-11-22, moved from mod.cpp's DriveZeroHealth 2026-12-09 so the tests run it).
// The flamethrower's flame (and the game's damage with reactions off) takes health outside a hit, and only the hit that
// kills starts a death: a Majini at zero drops when its current action ends (a walk never does), the other classes walk on
// (Popokarimu did after SubHp, 2026-11-08). One at zero for kZeroHealthGrace doing anything but dying gets its death: a
// Majini its blow-away reaction, any other class the death in its own action table (DieNormal, else Die, else Dead);
// kZeroHealthTakeOut on and still not dying, it is taken out (it was counted dead at zero already). A player's hold (the
// neck snap, Excella's finisher, up to 440 frames) ends in the enemy's death by itself: it is left kHoldGrace (the user's
// style run, 2026-12-03: HUNK's three neck snaps were blown away 1 s in).
//
// The dogs (uEm30, 2026-12-16, a tester's "skinny adjule" in split screen, 0.3.9b): they need the game's own death mark with
// it. A hit that kills marks its enemy dead in the same frame (0x00963DF4 -> 0x009636C0 -> 0x00963660, the brain's) and the
// brain then leaves it alone; the mod's damage is no hit, so nothing marked the dog. Its brain took it out of the death it was
// given (in every log so far 439 of the 537 dogs given one on their feet had to be taken out; of the 569 already knocked down
// or flying, most by a hit, 3), and now and then picked cEm30ActTearHead, which gives a dog all its health back: 800 of 800, not counted, with the hit shapes the death
// action had switched off (+0x12AC), so nothing could hit it while it went on biting. A dog at zero without the mark is now
// marked and given its death at once (kUnmarkedDogGrace), and one that tore its head all the same is put back to zero.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace rmre5 {

inline constexpr double kZeroHealthGrace = 1.0;
inline constexpr double kHoldGrace = 8.0;          // in a player's hold (kill_credit.h)
inline constexpr double kZeroHealthTakeOut = 5.0;  // after its death was asked, still not dying: taken out
// A dog counted dead without the game's death mark: no hit killed it, so there is no death of the game's own to wait for, and
// its brain may tear its head open any moment (a tester's was back at full health 0.5 s after it was counted).
inline constexpr double kUnmarkedDogGrace = 0.1;

// The class whose brain tears its head open for all its health (cEm30ActTearHead).
inline bool TearsHeadForHealth(std::string_view cls) { return cls == "uEm30"; }

// A dog thrown or lying from a hit: once it is marked dead its brain ends that fall in its death by itself (0x00986340), so
// the mark is all it needs; a death started over it would lay it down in mid-air.
inline bool DogKnockedDown(std::string_view action) {
    return action == "cEm30ActDmgButtobi" || action == "cEm30ActDmgDown" || action == "cEm30ActDmgRunA";
}

// An action that is a death already (or no action any more). The Reaper's blown-apart death, cEm34ActDisrupted (start
// 0x008A6300: its health 0 through vtable +0x10C, +0x1910 set, its pieces uEm3402/3403), is one: a tester's rocket kill
// (2026-12-12 17:22:35) had cEm34ActDie started over it a second later ("still in cEm34ActDisrupted 1 s at zero").
inline bool DyingAction(std::string_view action) {
    if (action.empty()) return true;
    for (const char* d : {"Die", "Dead", "Death", "Erase", "Flyoff", "HeadExplosion", "Disrupted"}) {
        if (action.find(d) != std::string_view::npos) return true;
    }
    return false;
}

// A unit the mod counted dead at zero health seen again at `hp` of `max` (`deadMax` its maximum when it was counted,
// `sameClass` its class then): health 1 is the game's floor, uEnemy::OnHit's damage (ApplyDamage 0x009DEA50, and 0x009DEE50)
// setting an enemy at zero back to 1 when it may not die then, so it is the same unit come back (the Very Invisible Reaper,
// 2026-12-12: a Reaper the Overcharge bolt took to zero was at 1 of 1500 after a blast, uncounted, and its grab killed).
// Full health is another unit at that address, or the game's own next form (a Majini's plaga at 3000 of 3000), but for a dog
// with its head torn open (`tornHead`): tearing it gave the dead dog its health back, and a new dog's head is whole.
inline bool BackFromZero(int hp, int max, int deadMax, bool sameClass, bool tornHead = false) {
    if (!sameClass || max <= 1 || max != deadMax) return false;
    return hp == 1 || (tornHead && hp > 1);
}

// A death action's rank in a unit's action table: 0 DieNormal, 1 Die, 2 Dead (not a head's), 99 none.
inline int DeathActionRank(std::string_view name) {
    if (name.find("DieNormal") != std::string_view::npos) return 0;
    if (name.find("Die") != std::string_view::npos) return 1;
    if (name.find("Dead") != std::string_view::npos && name.find("Head") == std::string_view::npos) return 2;
    return 99;
}

// The best death in an action table: its index, -1 without one.
inline int BestDeathAction(const std::vector<std::string>& names) {
    int best = -1, bestRank = 99;
    for (std::size_t i = 0; i < names.size(); ++i) {
        const int rank = DeathActionRank(names[i]);
        if (rank < bestRank) {
            best = static_cast<int>(i);
            bestRank = rank;
        }
    }
    return best;
}

enum class ZeroHealthStep { Wait, StartDeath, TakeOut };

// How long an enemy at zero is left to die by itself (`unmarkedDog`: a dog counted dead without the game's death mark).
inline double ZeroHealthGraceFor(bool held, bool unmarkedDog) {
    return held ? kHoldGrace : unmarkedDog ? kUnmarkedDogGrace : kZeroHealthGrace;
}

// One enemy `atZeroFor` seconds at zero health, in `action` (`held`: a player's hold), `canReact` (not holding the player,
// climbing or jumping), its death asked already (`tried`).
inline ZeroHealthStep ZeroHealthStepFor(double atZeroFor, bool held, std::string_view action, bool canReact, bool tried,
                                        bool unmarkedDog = false) {
    const double grace = ZeroHealthGraceFor(held, unmarkedDog);
    if (DyingAction(action) || !canReact || atZeroFor < grace) return ZeroHealthStep::Wait;
    if (!tried) return ZeroHealthStep::StartDeath;
    return atZeroFor >= grace + kZeroHealthTakeOut ? ZeroHealthStep::TakeOut : ZeroHealthStep::Wait;
}

// Online the host has no zero-health watch (its arena counts an enemy at zero and lets it go), so its dogs have their own: one
// dog each tick. It must have been seen alive first (an enemy just made may read 0 for a moment).
//
// A dog that goes for a player is that player's PC's for the while (0x009DB0A0, a neck bite): the host's death would not reach
// the other PC (the game tells of an enemy only from its owner's), where the dog would bite on with the host turning that
// player's hits away. So one at zero that is the guest's (`ownedHere` false) waits; the guest's PC hands it back with the
// health it has there (its notice 3, 0x0078CA00: alive again), and it is put back to zero and given its death then.
struct OnlineDog {
    std::uint32_t id = 0;  // its network id: another one at that address starts anew
    bool seenAlive = false;
    double zeroSince = -1.0;
    int max = 0;
    bool away = false;       // at zero while the guest's
    double askedAt = -1.0;   // its death asked: asked again kZeroHealthGrace later while it does not die (a refused action)
};
enum class OnlineDogStep { None, StartDeath, BackToZero };

inline OnlineDogStep OnlineDogNext(OnlineDog& dog, std::uint32_t id, int hp, int max, bool marked, bool ownedHere, bool tornHead, bool held,
                                   std::string_view action, bool canReact, double now) {
    if (dog.id != id) dog = OnlineDog{id};
    if (hp > 0) {
        if (dog.zeroSince >= 0.0 && dog.away && !ownedHere) return OnlineDogStep::None;
        if (dog.zeroSince >= 0.0 && (BackFromZero(hp, max, dog.max, true, tornHead) || (dog.away && max == dog.max))) {
            dog.zeroSince = now;
            dog.away = false;
            dog.askedAt = -1.0;
            return OnlineDogStep::BackToZero;
        }
        dog = OnlineDog{id, true, -1.0, max};
        return OnlineDogStep::None;
    }
    if (!dog.seenAlive) return OnlineDogStep::None;
    if (marked && dog.askedAt < 0.0) return OnlineDogStep::None;  // a hit's kill: the game's own death
    if (dog.zeroSince < 0.0) dog.zeroSince = now;
    if (!ownedHere) {
        dog.away = true;
        return OnlineDogStep::None;
    }
    if (dog.askedAt >= 0.0 && now - dog.askedAt < kZeroHealthGrace) return OnlineDogStep::None;
    if (ZeroHealthStepFor(now - dog.zeroSince, held, action, canReact, false, true) != ZeroHealthStep::StartDeath) return OnlineDogStep::None;
    dog.askedAt = now;
    return OnlineDogStep::StartDeath;
}

}  // namespace rmre5
