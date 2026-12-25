// Enemies and a fallen co-op player (2026-11-29, the user: "check why some enemies get stuck on the dead coop player").
// A co-op fall keeps the fallen player in the world until the next arena (the game over held back), and an enemy whose
// target (uEnemy +0x1BA4) is that player stays on the body: a tester's 28 Nov split-screen run, the Majini that downed
// player 2 stood 2 m from the body for 111 s, moved away it walked back and stood there again. Its target goes to the
// player still standing; a new enemy sent for a fallen player goes for the standing one too.
//
// The enemies' brains (2026-12-25, the user: "Some enemies like executioners or dogs have a tendency to go for dead players,
// we already had this issue..."). Turning an enemy's target twice a second did not hold: its brain (uEmIntel*, the AI object
// at uEnemy +0x1B68) keeps its own copy of the target (+0x2C) and searches the player list again on its own timer, and
// most searches take the nearest player with no health check (the Executioner's on 24 Dec online, turned back four times in
// 20 s; a tester's split-screen Executioner four times in 10 s). Every brain's update is one game function (0x00963290,
// research/re5-engine-map.md "Enemy brains and a fallen player"), and brains read the players only through sPlayer's
// getters: while a brain updates, the fallen player's place in the list answers the one standing (director.cpp), and its
// target is moved off the body before and after. These are the pure decisions (tests/test_coop_targets.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>

namespace rmre5 {

// The player an enemy targeting `target` should go for instead, given the two human players and whether each is down;
// 0 to leave it as it is (its target stands, or nobody stands to go for).
inline std::uintptr_t StandingInstead(std::uintptr_t target, std::uintptr_t one, bool oneDown, std::uintptr_t two, bool twoDown) {
    if (!target || !one || !two) return 0;
    if (target == one && oneDown && !twoDown) return two;
    if (target == two && twoDown && !oneDown) return one;
    return 0;
}

// Whether a player counts as fallen for the enemies: 0 health, or the death mark at the dying line or under (health 0 or
// 1). Health unread counts as fallen. The mark alone is not enough: a living player can keep it. On a stage change out of
// the Volcano a player at 387 health still had it (mod.cpp LiftFromLastPoint), and every enemy would have looked past
// him. Bleeding out (health 1, no mark) is not fallen either: the enemies may still finish him, as the game has it.
inline bool DownForTargets(bool healthRead, int hp, bool deathMark) {
    return !healthRead || hp <= 0 || (deathMark && hp <= 1);
}

// A short copy of an action's name: the view is copied on every brain update, with no allocation.
struct ActionName {
    std::array<char, 47> text{};
    std::uint8_t size = 0;
    ActionName() = default;
    explicit ActionName(std::string_view name) {
        size = static_cast<std::uint8_t>(std::min(name.size(), text.size()));
        std::copy_n(name.data(), size, text.data());
    }
    std::string_view View() const { return {text.data(), size}; }
    bool Empty() const { return size == 0; }
};

// One of the game's four player places as the brains' view is made from it.
struct TargetPlayer {
    std::uintptr_t object = 0;
    bool down = false;   // DownForTargets
    bool human = false;  // a person's (this PC's or the online partner's), not a computer partner
};

// What the enemies' brains see while a player is down: each fallen player's place answers `standing`. `held` is the
// enemy's hold the fallen player is in (IsHeldAction; empty when none), so its grabber is left to finish (HoldsFallen).
struct FallenView {
    std::uintptr_t standing = 0;
    int standingNumber = 0;  // 1-based place, for the logs
    std::array<std::uintptr_t, 4> fallen{};
    std::array<int, 4> fallenNumber{};
    std::array<ActionName, 4> held{};

    bool Active() const { return standing != 0 && fallen[0] != 0; }
    // The fallen player's index in `fallen`, -1 when `p` is not one.
    int FallenIndex(std::uintptr_t p) const {
        if (!p || !standing) return -1;
        for (std::size_t i = 0; i < fallen.size(); ++i) {
            if (fallen[i] == p) return static_cast<int>(i);
        }
        return -1;
    }
    // The player to answer for `p`: the one standing for a fallen player, else 0 (leave it).
    std::uintptr_t Instead(std::uintptr_t p) const { return FallenIndex(p) >= 0 ? standing : 0; }
};

// The view from the four places: every fallen player, and the first person standing (a computer partner only when no
// person stands). Nobody standing or nobody down: an empty view (the brains' own way).
inline FallenView ChooseFallenView(const std::array<TargetPlayer, 4>& players) {
    FallenView view;
    for (int pass = 0; pass < 2 && !view.standing; ++pass) {
        for (std::size_t i = 0; i < players.size(); ++i) {
            const TargetPlayer& p = players[i];
            if (p.object && !p.down && (pass == 1 || p.human)) {
                view.standing = p.object;
                view.standingNumber = static_cast<int>(i) + 1;
                break;
            }
        }
    }
    if (!view.standing) return {};
    std::size_t n = 0;
    for (std::size_t i = 0; i < players.size(); ++i) {
        if (players[i].object && players[i].down && players[i].object != view.standing) {
            view.fallen[n] = players[i].object;
            view.fallenNumber[n] = static_cast<int>(i) + 1;
            ++n;
        }
    }
    if (n == 0) return {};
    return view;
}

// ---- A fallen player's grabber -------------------------------------------------------------------------------------
// A player held by an enemy is in an action named for that hold: cEm<family>, then PlEvent_<hold> (a dog's bite,
// cEm30PlEvent_NeckBiteFinTH) or <hold>_PL / _Pl (an Executioner's kill, cEm20ActAtkExecKill_PL; U-8's cEm43ActCatchKill_Pl;
// Wesker's cEm80ActInjection_PL2). The grabber is in its own action of the same name (cEm30ActNeckBiteFinTH,
// cEm20ActAtkExecKill; Wesker's cEm80ActAtkSyutoDie for cEm80ActSyutoDie_PL, his cEm80ActAtkSH_NeeOk for cEm80ActNeeOk_PL)
// or a longer one of it (cEm20ActAtkHangingSkewer for cEm20ActAtkHanging_PL; uEm40's cEm40ActNearCatchOk). Only such a
// pair is left on a fallen player. A pack's other dog lunging at him (cEm30ActNeckBite) or missing (cEm30ActNeckBiteMissTH),
// and an Executioner reaching for him (cEm20ActAtkCatch), are not: their brains see the player standing. Names: the
// game's class names.

// The hold's own word: without a leading PlEvent_, Act, Atk or SH_ (the two sides spell these differently).
inline std::string_view HoldCore(std::string_view name) {
    constexpr std::string_view kWords[] = {"PlEvent_", "Act", "Atk", "SH_"};
    for (const std::string_view word : kWords) {
        if (name.substr(0, word.size()) == word) name.remove_prefix(word.size());
    }
    return name;
}

// The holds whose two sides are named apart (each player's action and the start of its grabber's).
struct CrossHold {
    std::string_view player;
    std::string_view enemy;
};
inline constexpr CrossHold kCrossHolds[] = {
    {"cEm8ePlEvent_Tornado", "cEm82AtkTornado"},     // Uroboros Wesker's tornado (boss_holds.h kHeldKills)
    {"cEm34ActAtkDeath_PL", "cEm34ActAtkCatch"},     // the Reaper's catch
    {"cEm0bActAtkCatchHit_PL", "cEm0bActAtkCatch"},  // the Bui Kichwa's: its AtkCatchLoop and AtkCatchEnd hold him too
    {"cEm40ActNearCatch_PL", "cEm41ActNearCatch"},   // Uroboros Mkono's near grab (uEm40's hold; boss_holds.h)
};

// The held side of a player's action: its enemy family's two characters and the hold's word; an empty word when it is not
// a hold (the player's own action, his death, an enemy family's action of no hold).
struct HeldSide {
    std::string_view family;
    std::string_view hold;
};
inline HeldSide HeldPart(std::string_view playerAction) {
    if (playerAction.size() <= 5 || playerAction.substr(0, 3) != "cEm") return {};
    std::string_view rest = playerAction.substr(5);
    const bool event = rest.substr(0, 8) == "PlEvent_";
    std::size_t cut = rest.find("_PL");
    if (cut == std::string_view::npos) cut = rest.find("_Pl");
    if (!event && cut == std::string_view::npos) return {};
    if (cut != std::string_view::npos) rest = rest.substr(0, cut);
    return {playerAction.substr(3, 2), HoldCore(rest)};
}
inline bool IsHeldAction(std::string_view playerAction) { return !HeldPart(playerAction).hold.empty(); }

// True when an enemy in `enemyAction` is the one holding a player in `playerAction`: its own side of that hold.
inline bool HoldsFallen(std::string_view enemyAction, std::string_view playerAction) {
    const HeldSide held = HeldPart(playerAction);
    if (held.hold.empty()) return false;
    for (const CrossHold& pair : kCrossHolds) {
        if (playerAction == pair.player && enemyAction.substr(0, pair.enemy.size()) == pair.enemy) return true;
    }
    if (enemyAction.size() <= 5 || enemyAction.substr(0, 3) != "cEm" || enemyAction.substr(3, 2) != held.family) return false;
    return HoldCore(enemyAction.substr(5)).substr(0, held.hold.size()) == held.hold;
}

}  // namespace rmre5
