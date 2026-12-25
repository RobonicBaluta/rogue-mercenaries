// Enemies leave a fallen co-op player for the one standing (coop_targets.h, 2026-11-29; the brains' view 2026-12-25).
#include <catch_amalgamated.hpp>

#include <string>

#include "../adapters/re5/src/coop_targets.h"

using namespace rmre5;

TEST_CASE("An enemy after a fallen co-op player goes for the one standing", "[coop]") {
    constexpr std::uintptr_t one = 0x1000, two = 0x2000;
    CHECK(StandingInstead(two, one, false, two, true) == one);   // player 2 fell: its enemies go for player 1
    CHECK(StandingInstead(one, one, true, two, false) == two);
    CHECK(StandingInstead(one, one, false, two, true) == 0);     // its target stands: left as it is
    CHECK(StandingInstead(two, one, true, two, true) == 0);      // both down: nobody to go for
    CHECK(StandingInstead(0, one, false, two, true) == 0);       // no target
    CHECK(StandingInstead(0x3000, one, false, two, true) == 0);  // not a player
    CHECK(StandingInstead(two, one, false, 0, true) == 0);       // one player only
}

TEST_CASE("The brains see the person standing in a fallen player's place", "[coop]") {
    constexpr std::uintptr_t one = 0x1000, two = 0x2000, sheva = 0x3000;

    SECTION("player 2 fell: his place answers player 1, player 1's own place is left") {
        const FallenView v = ChooseFallenView({{{one, false, true}, {two, true, true}, {}, {}}});
        REQUIRE(v.Active());
        CHECK(v.standing == one);
        CHECK(v.standingNumber == 1);
        CHECK(v.fallen[0] == two);
        CHECK(v.fallenNumber[0] == 2);
        CHECK(v.fallen[1] == 0);
        CHECK(v.Instead(two) == one);
        CHECK(v.Instead(one) == 0);
        CHECK(v.Instead(0) == 0);
        CHECK(v.Instead(0x4000) == 0);  // not a player
        CHECK(v.FallenIndex(two) == 0);
        CHECK(v.FallenIndex(one) == -1);
    }
    SECTION("player 1 fell (the host online, or split screen's first)") {
        const FallenView v = ChooseFallenView({{{one, true, true}, {two, false, true}, {}, {}}});
        CHECK(v.standing == two);
        CHECK(v.standingNumber == 2);
        CHECK(v.Instead(one) == two);
    }
    SECTION("nobody down, or nobody standing: the brains' own way") {
        CHECK_FALSE(ChooseFallenView({{{one, false, true}, {two, false, true}, {}, {}}}).Active());
        CHECK_FALSE(ChooseFallenView({{{one, true, true}, {two, true, true}, {}, {}}}).Active());
        CHECK(ChooseFallenView({{{one, true, true}, {two, true, true}, {}, {}}}).Instead(one) == 0);
        CHECK_FALSE(ChooseFallenView({{{one, false, true}, {}, {}, {}}}).Active());
        CHECK_FALSE(ChooseFallenView({}).Active());
    }
    SECTION("a person standing comes before a computer partner") {
        const FallenView v = ChooseFallenView({{{sheva, false, false}, {one, true, true}, {two, false, true}, {}}});
        CHECK(v.standing == two);
        CHECK(v.Instead(one) == two);
        CHECK(v.Instead(sheva) == 0);
    }
    SECTION("a computer partner stands for the brains when no person does") {
        const FallenView v = ChooseFallenView({{{one, true, true}, {sheva, false, false}, {}, {}}});
        CHECK(v.standing == sheva);
        CHECK(v.Instead(one) == sheva);
    }
    SECTION("a fallen computer partner's place answers the person standing (solo with the backup Sheva)") {
        const FallenView v = ChooseFallenView({{{one, false, true}, {sheva, true, false}, {}, {}}});
        CHECK(v.standing == one);
        CHECK(v.Instead(sheva) == one);
    }
    SECTION("two fallen, one standing: both places answer him") {
        const FallenView v = ChooseFallenView({{{one, true, true}, {sheva, true, false}, {two, false, true}, {}}});
        CHECK(v.standing == two);
        CHECK(v.Instead(one) == two);
        CHECK(v.Instead(sheva) == two);
        CHECK(v.fallenNumber[0] == 1);
        CHECK(v.fallenNumber[1] == 2);
    }
}

TEST_CASE("A player is fallen for the enemies at 0 health, or marked dead at the dying line", "[coop]") {
    CHECK(DownForTargets(true, 0, false));     // a co-op fall: kept in the world at 0
    CHECK(DownForTargets(true, -40, false));
    CHECK(DownForTargets(true, 1, true));      // marked dead at the dying line
    CHECK(DownForTargets(true, 0, true));
    CHECK(DownForTargets(false, 0, false));    // health unread
    CHECK_FALSE(DownForTargets(true, 1, false));    // bleeding out: still the enemies' (the game's own way)
    CHECK_FALSE(DownForTargets(true, 387, true));   // alive but still marked (the Volcano's stage change): not looked past
    CHECK_FALSE(DownForTargets(true, 2, true));
    CHECK_FALSE(DownForTargets(true, 1000, false));
}

TEST_CASE("A held player's action names his hold", "[coop]") {
    CHECK(IsHeldAction("cEm30PlEvent_NeckBiteFinTH"));  // a dog's killing bite
    CHECK(IsHeldAction("cEm20ActAtkExecKill_PL"));      // an Executioner's kill
    CHECK(IsHeldAction("cEm10ActBackHold_PL"));
    CHECK(IsHeldAction("cEm34ActAtkDeath_PL"));         // the Reaper's
    CHECK(IsHeldAction("cEm43ActCatchKill_Pl"));        // U-8's
    CHECK(IsHeldAction("cEm8ePlEvent_Tornado"));        // Uroboros Wesker's tornado
    CHECK(IsHeldAction("cEm80ActInjection_PL2"));
    CHECK_FALSE(IsHeldAction("cPlAction_pl_act_die_blow"));  // shot dead: nobody holds him
    CHECK_FALSE(IsHeldAction("cEm30PlEvent"));                // the events' base, no hold
    CHECK_FALSE(IsHeldAction("cEm30ActNeckBiteFinTH"));       // the dog's own side
    CHECK_FALSE(IsHeldAction(""));
    CHECK_FALSE(IsHeldAction("cEm3"));
    CHECK(HeldPart("cEm20ActAtkHanging_PL").family == "20");
    CHECK(HeldPart("cEm20ActAtkHanging_PL").hold == "Hanging");
    CHECK(HeldPart("cEm30PlEvent_NeckBiteHitTH").hold == "NeckBiteHitTH");
    CHECK(HeldPart("cEm80ActInjection_PL2").hold == "Injection");
    // The view keeps a copy of the name (no allocation on a brain's update).
    const ActionName copy("cEm20ActAtkExecKill_PL");
    CHECK(copy.View() == "cEm20ActAtkExecKill_PL");
    CHECK(ActionName().Empty());
    CHECK(ActionName(std::string(80, 'x')).View().size() == 47);
}

TEST_CASE("Only the enemy in its own side of a fallen player's hold is left on him", "[coop]") {
    // The grabbers, in their holds.
    CHECK(HoldsFallen("cEm30ActNeckBiteFinTH", "cEm30PlEvent_NeckBiteFinTH"));  // the 24 Dec dog, turned mid-kill before
    CHECK(HoldsFallen("cEm30ActNeckBiteHitTH", "cEm30PlEvent_NeckBiteHitTH"));
    CHECK(HoldsFallen("cEm20ActAtkExecKill", "cEm20ActAtkExecKill_PL"));
    CHECK(HoldsFallen("cEm20ActAtkExecCatch", "cEm20ActAtkExecCatch_PL"));
    CHECK(HoldsFallen("cEm20ActAtkHanging", "cEm20ActAtkHanging_PL"));
    CHECK(HoldsFallen("cEm20ActAtkHangingSkewer", "cEm20ActAtkHanging_PL"));  // the hanging's own kill
    CHECK(HoldsFallen("cEm10ActNeckHangDmg", "cEm10ActNeckHang_PL"));
    CHECK(HoldsFallen("cEm10ActBackHold", "cEm10ActBackHold_PL"));
    CHECK(HoldsFallen("cEm10ActAtkPlagaEat", "cEm10ActAtkPlagaEat_PL"));
    CHECK(HoldsFallen("cEm22ActAtkCutting", "cEm22ActAtkCutting_PL"));
    CHECK(HoldsFallen("cEm22ActAtkCutsDown", "cEm22ActAtkCutsDown_PL"));
    CHECK(HoldsFallen("cEm43ActCatchKill", "cEm43ActCatchKill_Pl"));    // U-8 (boss_holds.h)
    CHECK(HoldsFallen("cEm43ActShakeAttack", "cEm43ActShakeAttack_Pl"));
    CHECK(HoldsFallen("cEm80ActAtkSyutoDie", "cEm80ActSyutoDie_PL"));   // Wesker's sides add Atk, SH_
    CHECK(HoldsFallen("cEm80ActAtkSH_NeeOk", "cEm80ActNeeOk_PL"));
    CHECK(HoldsFallen("cEm80ActInjection", "cEm80ActInjection_PL2"));
    CHECK(HoldsFallen("cEm82AtkDrillDie", "cEm82AtkDrillDie_PL"));
    CHECK(HoldsFallen("cEm40ActNearCatchOk", "cEm40ActNearCatch_PL"));
    // The holds whose two sides are named apart.
    CHECK(HoldsFallen("cEm82AtkTornado", "cEm8ePlEvent_Tornado"));       // Uroboros Wesker's tornado
    CHECK(HoldsFallen("cEm34ActAtkCatch", "cEm34ActAtkDeath_PL"));       // the Reaper
    CHECK(HoldsFallen("cEm0bActAtkCatchLoop", "cEm0bActAtkCatchHit_PL")); // the Bui Kichwa, all through its catch
    CHECK(HoldsFallen("cEm0bActAtkCatchEnd", "cEm0bActAtkCatchHit_PL"));
    CHECK(HoldsFallen("cEm41ActNearCatchOk", "cEm40ActNearCatch_PL"));   // Uroboros Mkono's near grab
    // The rest of the pack is free: it goes for the one standing (the 24 Dec online dog, cEm30ActWait).
    CHECK_FALSE(HoldsFallen("cEm30ActWait", "cEm30PlEvent_NeckBiteFinTH"));
    CHECK_FALSE(HoldsFallen("cEm30ActRun", "cEm30PlEvent_NeckBiteFinTH"));
    CHECK_FALSE(HoldsFallen("cEm30ActNeckBite", "cEm30PlEvent_NeckBiteFinTH"));       // another dog lunging at the body
    CHECK_FALSE(HoldsFallen("cEm30ActNeckBiteMissTH", "cEm30PlEvent_NeckBiteFinTH")); // or missing it
    CHECK_FALSE(HoldsFallen("cEm30ActNeckBiteHitTH", "cEm30PlEvent_NeckBiteFinTH"));  // a bite's other part
    CHECK_FALSE(HoldsFallen("cEm20ActWalk", "cEm20ActAtkExecKill_PL"));  // the Executioner turned back to the body 4 times in 20 s
    CHECK_FALSE(HoldsFallen("cEm20ActAtkCatch", "cEm20ActAtkExecKill_PL"));  // reaching for him: no hold yet
    CHECK_FALSE(HoldsFallen("cEm20ActAtkCatch", "cEm20ActAtkHanging_PL"));
    CHECK_FALSE(HoldsFallen("cEm20ActDmgHoldCeil", "cEm20ActAtkHanging_PL"));
    CHECK_FALSE(HoldsFallen("cEm20ActAtkExecCatch", "cEm20ActAtkExecKill_PL"));
    CHECK_FALSE(HoldsFallen("cEm10ActHangWall2", "cEm10ActNeckHang_PL"));  // a Majini climbing a wall holds nobody
    CHECK_FALSE(HoldsFallen("cEm10ActCatch", "cEm10ActBackHold_PL"));
    CHECK_FALSE(HoldsFallen("cEm22ActAtkCut", "cEm22ActAtkCutting_PL"));   // a plain swing
    CHECK_FALSE(HoldsFallen("cEm34ActHang", "cEm34ActAtkDeath_PL"));
    CHECK_FALSE(HoldsFallen("cEm82ActWait", "cEm8ePlEvent_Tornado"));      // the tornado over: he goes for the one standing
    CHECK_FALSE(HoldsFallen("cEm80ActAtkSH_Nee", "cEm80ActNeeOk_PL"));
    // Another family's hold, or no hold at all.
    CHECK_FALSE(HoldsFallen("cEm30ActNeckBiteFinTH", "cEm20ActAtkExecKill_PL"));
    CHECK_FALSE(HoldsFallen("cEm20ActAtkExecKill", "cEm30PlEvent_NeckBiteFinTH"));
    CHECK_FALSE(HoldsFallen("cEm30ActNeckBiteFinTH", "cPlAction_pl_act_die_blow"));
    CHECK_FALSE(HoldsFallen("cEm30ActNeckBiteFinTH", ""));
    CHECK_FALSE(HoldsFallen("", "cEm30PlEvent_NeckBiteFinTH"));
}
