// A skill's buttons beside the game's own and the skill rings two by two (skill_keys.h; Discord #bug-reports "Jill Battlesuit's
// Stream Ability" 1583200344048148520, MrPatriot, 2026-12-17: V, her stream's key, is the dying state's button too, and her
// four rings in a row covered what she picked up).
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/combo_hold.h"
#include "../adapters/re5/src/hud_layout.h"
#include "../adapters/re5/src/skill_keys.h"

using namespace rmre5;

namespace {
constexpr const char* kHold = "cPlAction_pl_act_test";            // mod.cpp kHoldClass
constexpr const char* kHitBlip = "cPlAction_pl_act_setEventAct_wait";  // mod.cpp kHitBlipClass
bool GameHas(const char* blocked, bool movePlaying = false) { return skillkeys::GameHasButtons(blocked, movePlaying, kHold, kHitBlip); }
}  // namespace

TEST_CASE("A dying player's skill buttons are the game's (her V reaches the dying state)", "[skill_keys]") {
    CHECK(GameHas("dying"));
    CHECK(GameHas("down"));
    // Held, hit, an item or a story action: the player's action class.
    CHECK(GameHas("cEm20ActAtkCatch_PL"));
    CHECK(GameHas("cPlAction_pl_act_damage_s"));
}

TEST_CASE("Skill buttons stay the mod's while a skill could start, on the screens and through a move of the mod's", "[skill_keys]") {
    CHECK_FALSE(GameHas(""));  // standing, free: the skill's
    CHECK_FALSE(GameHas("no player"));
    CHECK_FALSE(GameHas("a mod screen"));
    CHECK_FALSE(GameHas("paused"));
    CHECK_FALSE(GameHas("the item screen"));
    // The move's own hold and hit classes, and anything while one of its moves plays (a press kept for its end).
    CHECK_FALSE(GameHas(kHold));
    CHECK_FALSE(GameHas(kHitBlip));
    CHECK_FALSE(GameHas("dying", true));
    CHECK_FALSE(GameHas("cEm20ActAtkCatch_PL", true));
}

TEST_CASE("Three or four skill rings sit two by two, as wide as two", "[skill_keys]") {
    using skillkeys::CellOf;
    // Two (every build's count at least): one row, as before.
    CHECK(skillkeys::Rows(2) == 1);
    CHECK(CellOf(0, 2).column == 0);
    CHECK(CellOf(1, 2).column == 1);
    CHECK(CellOf(1, 2).row == 0);
    // Battle Suit Jill's four: the first two on top, the next two under them.
    CHECK(skillkeys::Rows(4) == 2);
    CHECK((CellOf(0, 4).column == 0 && CellOf(0, 4).row == 0));
    CHECK((CellOf(1, 4).column == 1 && CellOf(1, 4).row == 0));
    CHECK((CellOf(2, 4).column == 0 && CellOf(2, 4).row == 1));
    CHECK((CellOf(3, 4).column == 1 && CellOf(3, 4).row == 1));
    // A transformation's own third: under the first.
    CHECK((CellOf(2, 3).column == 0 && CellOf(2, 3).row == 1));
    // The block keeps two rings' width (it was 412 for four in a row) and takes a second row.
    CHECK(skillkeys::BlockWidth(4) == Catch::Approx(204.0f));
    CHECK(skillkeys::BlockWidth(2) == Catch::Approx(204.0f));
    CHECK(skillkeys::BlockHeight(2, 114.0f) == Catch::Approx(114.0f));
    CHECK(skillkeys::BlockHeight(4, 114.0f) == Catch::Approx(114.0f * 2 + skillkeys::kRowGap));
}

TEST_CASE("The virus meter over the rings goes up by their second row", "[skill_keys]") {
    const hudlayout::Layout l = hudlayout::Defaults();
    const float vw = l.virus.width * l.virus.scale;
    const skillkeys::Block four{204.0f, 114.0f, 114.0f * 2 + skillkeys::kRowGap};
    const skillkeys::Block two{204.0f, 114.0f, 114.0f};
    // The default layout: the virus at the bottom left over the rings, up by the second row; two rings: where it was.
    CHECK(skillkeys::LiftOver(l.virus, vw, l.specials, four) == Catch::Approx(114.0f + skillkeys::kRowGap));
    CHECK(skillkeys::LiftOver(l.virus, vw, l.specials, two) == Catch::Approx(0.0f));
    hudlayout::Module elsewhere = l.virus;
    elsewhere.anchor = hudlayout::Anchor::TopLeft;  // moved away on the HUD Builder page: left there
    CHECK(skillkeys::LiftOver(elsewhere, vw, l.specials, four) == Catch::Approx(0.0f));
    hudlayout::Module under = l.virus;
    under.y = 20.0f;  // nearer the edge than the rings: not in their way
    CHECK(skillkeys::LiftOver(under, vw, l.specials, four) == Catch::Approx(0.0f));
    hudlayout::Module high = l.virus;
    high.y = 400.0f;  // above where the second row reaches
    CHECK(skillkeys::LiftOver(high, vw, l.specials, four) == Catch::Approx(0.0f));
    hudlayout::Module aside = l.virus;
    aside.x = 300.0f;  // beside the block (46..250), not over it
    CHECK(skillkeys::LiftOver(aside, vw, l.specials, four) == Catch::Approx(0.0f));
    hudlayout::Module off = l.virus;
    off.on = false;
    CHECK(skillkeys::LiftOver(off, vw, l.specials, four) == Catch::Approx(0.0f));
    // Both at the top: the rings grow down, the meter under them moves down (y from the top edge) by the same.
    hudlayout::Module topRings = l.specials, topVirus = l.virus;
    topRings.anchor = topVirus.anchor = hudlayout::Anchor::TopLeft;
    CHECK(skillkeys::LiftOver(topVirus, vw, topRings, four) == Catch::Approx(114.0f + skillkeys::kRowGap));
    // Centred on the bottom: the spans compared about the centre line.
    hudlayout::Module midRings = l.specials, midVirus = l.virus;
    midRings.anchor = midVirus.anchor = hudlayout::Anchor::BottomCenter;
    midRings.x = 0.0f;
    midVirus.x = 0.0f;
    CHECK(skillkeys::LiftOver(midVirus, vw, midRings, four) == Catch::Approx(114.0f + skillkeys::kRowGap));
    midVirus.x = 300.0f;
    CHECK(skillkeys::LiftOver(midVirus, vw, midRings, four) == Catch::Approx(0.0f));
}

TEST_CASE("Just up from the dying state, a skill press is still the game's button for a moment", "[skill_keys]") {
    CHECK(skillkeys::DyingReason("dying"));
    CHECK(skillkeys::DyingReason("down"));
    CHECK_FALSE(skillkeys::DyingReason("cPlAction_pl_act_damage_s"));
    CHECK_FALSE(skillkeys::DyingReason(""));
    CHECK(skillkeys::kBackFromDyingGrace == Catch::Approx(1.0));
}

TEST_CASE("A binding taken while its lead is held leaves it to the game until let go", "[skill_keys]") {
    constexpr unsigned kLB = 0x0100, kB = 0x2000, kStream = kLB | kB;
    // LB held through a hit reaction (the knife out), her LB+B taken back as she stands: LB stays the game's.
    combo::Hold h = combo::TakenHold(kStream, kLB);
    CHECK(combo::Hide(kStream, kLB, 0, h, 1000, 250, nullptr, kLB) == 0);
    CHECK(combo::Hide(kStream, kLB, 0, h, 1100, 250, nullptr, kLB) == 0);
    // B with it after all: the stream's, as a combo completed late.
    CHECK(combo::Hide(kStream, kLB | kB, 0, h, 1200, 250, nullptr, kLB) == kStream);
    // Let go: a fresh press of LB waits for B again (its window).
    CHECK(combo::Hide(kStream, 0, 0, h, 1300, 250, nullptr, kLB) == 0);
    CHECK(combo::Hide(kStream, kLB, 0, h, 1400, 250, nullptr, kLB) == kLB);
    // Nothing held as it is taken: the plain hold, LB waits for the rest.
    combo::Hold fresh = combo::TakenHold(kStream, 0);
    CHECK(combo::Hide(kStream, kLB, 0, fresh, 1000, 250, nullptr, kLB) == kLB);
}
