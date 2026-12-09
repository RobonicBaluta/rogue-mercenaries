// The arena's tags and cards in the menus' look, sized by MENU TEXT (arena_tags.h; U6 of the Smaller Improvements
// workshop, 2026-12-09: "Anton names, Barlow text, the menus' colours and slanted slabs, all sized by MENU TEXT").
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/arena_tags.h"

using namespace rmre5;
using Catch::Approx;

TEST_CASE("MENU TEXT sizes the arena's tags in the HUD's steps", "[arena-tags]") {
    CHECK(arenatags::TextScale(0) == Approx(1.0f));
    CHECK(arenatags::TextScale(1) == Approx(1.12f));
    CHECK(arenatags::TextScale(2) == Approx(1.24f));
    // A value from a file out of range is the nearest step.
    CHECK(arenatags::TextScale(-3) == Approx(1.0f));
    CHECK(arenatags::TextScale(9) == Approx(1.24f));
}

TEST_CASE("A mini-boss's tag sits over its head: the name's slab, the armor, then the health on the point", "[arena-tags]") {
    const arenatags::EliteTag plain = arenatags::MakeEliteTag(400.0f, 300.0f, 60.0f, 1.0f, false);
    CHECK(plain.health.bottom == Approx(300.0f));
    CHECK(plain.health.MidX() == Approx(400.0f));
    CHECK(plain.health.Width() == Approx(arenatags::kBarWidth));
    CHECK(plain.slab.MidX() == Approx(400.0f));
    CHECK(plain.slab.bottom < plain.health.top);  // the name above the bar, a gap between
    CHECK(plain.armor.Width() == Approx(0.0f));    // no armor bar
    CHECK(plain.title == Approx(arenatags::kTagTitle));

    const arenatags::EliteTag armored = arenatags::MakeEliteTag(400.0f, 300.0f, 60.0f, 1.0f, true);
    CHECK(armored.armor.bottom < armored.health.top);
    CHECK(armored.slab.bottom < armored.armor.top);
    CHECK(armored.armor.Width() == Approx(armored.health.Width()));

    // A long name widens the bars under it rather than spilling past them.
    const arenatags::EliteTag wide = arenatags::MakeEliteTag(400.0f, 300.0f, 160.0f, 1.0f, false);
    CHECK(wide.health.Width() >= 160.0f);
    CHECK(wide.slab.Width() >= 160.0f + 2.0f * arenatags::kTagPadX);
}

TEST_CASE("EXTRA LARGE grows the tag and its words together", "[arena-tags]") {
    const float big = arenatags::TextScale(2);
    const arenatags::EliteTag standard = arenatags::MakeEliteTag(400.0f, 300.0f, 60.0f, 1.0f, false);
    const arenatags::EliteTag large = arenatags::MakeEliteTag(400.0f, 300.0f, 60.0f * big, big, false);
    CHECK(large.title == Approx(standard.title * big));
    CHECK(large.health.Width() == Approx(standard.health.Width() * big));
    CHECK(large.slab.Height() == Approx(standard.slab.Height() * big));
    CHECK(large.slab.Width() == Approx(standard.slab.Width() * big));
}

TEST_CASE("A tag near the view's edge slides in whole", "[arena-tags]") {
    const arenatags::Box out{-20.0f, 10.0f, 80.0f, 40.0f};
    const arenatags::Box in = arenatags::KeepInside(out, 0.0f, 0.0f, 640.0f, 360.0f);
    CHECK(in.left == Approx(0.0f));
    CHECK(in.Width() == Approx(out.Width()));
    CHECK(in.top == Approx(10.0f));
    const arenatags::Box low = arenatags::KeepInside({600.0f, 350.0f, 700.0f, 380.0f}, 0.0f, 0.0f, 640.0f, 360.0f);
    CHECK(low.right == Approx(640.0f));
    CHECK(low.bottom == Approx(360.0f));
    // Split screen's lower half: the view starts at 360.
    const arenatags::Box half = arenatags::KeepInside({100.0f, 340.0f, 200.0f, 370.0f}, 0.0f, 360.0f, 1280.0f, 720.0f);
    CHECK(half.top == Approx(360.0f));
    // Already inside: unchanged.
    const arenatags::Box same = arenatags::KeepInside({10.0f, 10.0f, 50.0f, 30.0f}, 0.0f, 0.0f, 640.0f, 360.0f);
    CHECK(same.left == Approx(10.0f));
    CHECK(same.top == Approx(10.0f));
}

TEST_CASE("A mini-boss's tag at the view's edge slides in whole, its bars with it", "[arena-tags]") {
    // A short name: the bars are wider than its slab, so they set the tag's edge.
    const arenatags::EliteTag edge = arenatags::MakeEliteTag(630.0f, 300.0f, 30.0f, 1.0f, true);
    CHECK(edge.health.Width() > edge.slab.Width());
    CHECK(arenatags::Bounds(edge).right == Approx(edge.health.right));
    const arenatags::EliteTag in = arenatags::KeepTagInside(edge, 0.0f, 0.0f, 640.0f, 360.0f);
    CHECK(in.health.right <= 640.0f + 0.01f);
    CHECK(in.armor.right <= 640.0f + 0.01f);
    CHECK(in.slab.right <= 640.0f);
    // Moved together: the slab still centred over the bars, the stack unchanged.
    CHECK(in.slab.MidX() == Approx(in.health.MidX()));
    CHECK(in.health.bottom - in.slab.top == Approx(edge.health.bottom - edge.slab.top));
    // Over the top of split screen's lower half: pushed down into it.
    const arenatags::EliteTag high = arenatags::KeepTagInside(arenatags::MakeEliteTag(300.0f, 370.0f, 60.0f, 1.0f, false), 0.0f, 360.0f, 1280.0f, 720.0f);
    CHECK(high.slab.top == Approx(360.0f));
    CHECK(high.armor.Width() == Approx(0.0f));  // no armor bar stays none
}

TEST_CASE("A last enemy's marker: the pointer's tip on it, its distance's chip above", "[arena-tags]") {
    const arenatags::Marker m = arenatags::MakeMarker(500.0f, 200.0f, 30.0f, 1.0f);
    CHECK(m.tipX == Approx(500.0f));
    CHECK(m.tipY == Approx(200.0f));
    CHECK(m.chip.bottom < m.tipY - m.tall);
    CHECK(m.chip.MidX() == Approx(500.0f));
    CHECK(m.chip.Width() >= 30.0f);
    const arenatags::Marker big = arenatags::MakeMarker(500.0f, 200.0f, 30.0f * 1.24f, 1.24f);
    CHECK(big.tall == Approx(m.tall * 1.24f));
    CHECK(big.chip.Height() == Approx(m.chip.Height() * 1.24f));
}

TEST_CASE("An enemy off the screen: its arrow on the ring round the view's middle, inside the view", "[arena-tags]") {
    // Straight ahead (up on the screen).
    const arenatags::EdgeArrow up = arenatags::MakeEdgeArrow(0.0f, -1.0f, 0.0f, 0.0f, 1280.0f, 720.0f, 30.0f);
    CHECK(up.x == Approx(640.0f));
    CHECK(up.y < 360.0f);
    CHECK(up.y >= 30.0f);
    // To the right, on split screen's lower half.
    const arenatags::EdgeArrow right = arenatags::MakeEdgeArrow(1.0f, 0.0f, 0.0f, 360.0f, 1280.0f, 360.0f, 30.0f);
    CHECK(right.x > 640.0f);
    CHECK(right.x <= 1280.0f - 30.0f);
    CHECK(right.y == Approx(540.0f));
    // A big margin keeps it further in.
    const arenatags::EdgeArrow tight = arenatags::MakeEdgeArrow(1.0f, 0.0f, 0.0f, 0.0f, 400.0f, 300.0f, 120.0f);
    CHECK(tight.x <= 400.0f - 120.0f);
}

TEST_CASE("YOUR MOVES grows with MENU TEXT from its top right corner and stays on the screen", "[arena-tags]") {
    const arenatags::MovesCard standard = arenatags::MakeMovesCard(3, 1.0f);
    CHECK(standard.card.right == Approx(1256.0f));
    CHECK(standard.card.top == Approx(140.0f));
    CHECK(standard.scale == Approx(1.0f));
    const arenatags::MovesCard large = arenatags::MakeMovesCard(3, arenatags::TextScale(2));
    CHECK(large.card.right == Approx(standard.card.right));
    CHECK(large.card.top == Approx(standard.card.top));
    CHECK(large.card.Width() == Approx(standard.card.Width() * 1.24f));
    CHECK(large.row == Approx(standard.row * 1.24f));
    // The form's seven moves at EXTRA LARGE still end above the screen's foot.
    const arenatags::MovesCard form = arenatags::MakeMovesCard(7, arenatags::TextScale(2));
    CHECK(form.card.bottom <= 700.0f);
    CHECK(form.card.left >= 0.0f);
    // Rows one under the other inside the card.
    CHECK(form.Row(0).top == Approx(form.card.top + form.head));
    CHECK(form.Row(6).bottom <= form.card.bottom);
    CHECK(form.Row(1).top == Approx(form.Row(0).top + form.row));
    // Too many rows to fit: it shrinks rather than run off the screen.
    const arenatags::MovesCard many = arenatags::MakeMovesCard(20, 1.24f);
    CHECK(many.scale < 1.24f);
    CHECK(many.card.bottom <= 700.0f + 0.01f);
}
