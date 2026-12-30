// The mod's own fight HUD (own_hud.h, own_hud_perks.h; the Custom UI workshop, 2026-12-20): the number and its tag, the ring,
// the ammo, what stays quiet, the perks at work and their way to the guest's PC.
#include <catch_amalgamated.hpp>

#include <cmath>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include "../adapters/re5/src/hud_layout.h"
#include "../adapters/re5/src/online_max_health.h"
#include "../adapters/re5/src/online_survivors.h"
#include "../adapters/re5/src/own_hud.h"
#include "../adapters/re5/src/own_hud_perks.h"
#include "../adapters/re5/src/settings.h"
#include "rm/perks.h"
#include "test_support.h"

using namespace rmre5;

TEST_CASE("Health is a number and what its maximum is worth against the usual 1,000", "[ownhud]") {
    STATIC_REQUIRE(ownhud::kUsualMax == rm::kUsualHealth);
    CHECK(ownhud::Points(0) == "0");
    CHECK(ownhud::Points(595) == "595");
    CHECK(ownhud::Points(1200) == "1,200");
    CHECK(ownhud::Points(32767) == "32,767");
    CHECK(ownhud::Points(-1200) == "-1,200");
    CHECK(ownhud::MaxTag(1500) == "x1.5");
    CHECK(ownhud::MaxTag(1250) == "x1.25");
    CHECK(ownhud::MaxTag(2000) == "x2");
    CHECK(ownhud::MaxTag(700) == "x0.7");
    CHECK(ownhud::MaxTag(595) == "x0.6");
    CHECK(ownhud::MaxTag(1000).empty());  // shown only when it isn't the usual
    CHECK(ownhud::MaxTag(1004).empty());
    CHECK(ownhud::MaxTag(0).empty());
}

TEST_CASE("A boss's health at the top is a percent of two digits, never none while it stands", "[ownhud][online]") {
    CHECK(ownhud::BossPercent(5000, 5000) == 99);
    CHECK(ownhud::BossPercent(4900, 5000) == 98);
    CHECK(ownhud::BossPercent(2500, 5000) == 50);
    CHECK(ownhud::BossPercent(2501, 5000) == 51);
    CHECK(ownhud::BossPercent(1, 5000) == 1);
    CHECK(ownhud::BossPercent(0, 5000) == 0);
    CHECK(ownhud::BossPercent(-20, 5000) == 0);
    CHECK(ownhud::BossPercent(4294967295LL, 4294967295LL) == 99);  // the heartbeat's health is 32 bits: no overflow
    CHECK(ownhud::BossPercent(3000000000LL, 4000000000LL) == 75);
    CHECK(ownhud::BossPercent(0, 0) == 99);     // not there yet
    CHECK(ownhud::BossPercent(0, 0, 0) == 0);   // fallen
}

TEST_CASE("The ring's lap is the whole of your health, whatever the maximum", "[ownhud]") {
    CHECK(ownhud::Degrees(1.0f) == 270.0f);
    for (int max : {595, 1000, 1900}) {
        const ownhud::Gauge full = ownhud::GaugeOf(max, max, max, 0.0, 0.0);
        CHECK(full.fill == 1.0f);
        CHECK(full.chip == 1.0f);
        CHECK_FALSE(full.low);
    }
    // A hit: the red reaches what the game's gauge still shows; it never falls short of the green.
    const ownhud::Gauge hit = ownhud::GaugeOf(600, 1200, 900, 0.0, 0.0);
    CHECK(hit.fill == Catch::Approx(0.5f));
    CHECK(hit.chip == Catch::Approx(0.75f));
    CHECK(ownhud::GaugeOf(600, 1200, 300, 0.0, 0.0).chip == Catch::Approx(0.5f));  // healed: the gauge climbs behind
    // A quarter or less is red.
    CHECK(ownhud::GaugeOf(300, 1200, 300, 0.0, 0.0).low);
    CHECK_FALSE(ownhud::GaugeOf(301, 1200, 301, 0.0, 0.0).low);
    // Down: the time left, not the health.
    const ownhud::Gauge down = ownhud::GaugeOf(1, 1200, 300, 6.0, 24.0);
    CHECK(down.down);
    CHECK(down.fill == Catch::Approx(0.25f));
    CHECK(down.chip == down.fill);
    CHECK(ownhud::GaugeOf(0, 1200, 0, 0.0, 0.0).fill == 0.0f);  // dead: empty, not down
    CHECK_FALSE(ownhud::GaugeOf(0, 1200, 0, 0.0, 0.0).down);
    CHECK(ownhud::GaugeOf(500, 0, 0, 0.0, 0.0).fill == 0.0f);   // a player still loading
}

TEST_CASE("A maximum that changes says by how much, for three seconds, never at a match's start", "[ownhud]") {
    ownhud::MaxWatch w;
    // The match sets its player up: 1,000, then the build's 1,200, within its first two seconds.
    w.See("run", 1, 1000, true, 0.0);
    w.See("run", 1, 1200, true, 0.5);
    w.See("run", 1, 1200, true, 2.1);
    CHECK_FALSE(w.Shown(2.1));
    // A stop's perk in the fight.
    w.See("run", 1, 1500, true, 10.0);
    CHECK(w.Shown(10.0));
    CHECK(w.Text() == "+300 MAX");
    CHECK(w.Shown(12.9));
    CHECK_FALSE(w.Shown(13.1));
    // Two in a moment add up.
    w.See("run", 1, 1600, true, 20.0);
    w.See("run", 1, 1500, true, 21.0);
    CHECK_FALSE(w.Shown(21.0));  // back where it was
    // Bought between two arenas: the next one's unit, once it has settled.
    w.See("run", 2, 1000, true, 100.0);
    CHECK_FALSE(w.Shown(100.0));
    w.See("run", 2, 1200, true, 100.5);
    w.See("run", 2, 1200, true, 102.1);
    CHECK(w.Shown(102.1));
    CHECK(w.Text() == "-300 MAX");
    // Another run starts afresh.
    w.See("next", 3, 700, true, 200.0);
    w.See("next", 3, 700, true, 203.0);
    CHECK_FALSE(w.Shown(203.0));
}

TEST_CASE("Outside a fight a maximum that changes is no news: the game's own comes back, the next arena sets its own", "[ownhud]") {
    ownhud::MaxWatch w;
    w.See("run", 1, 1200, true, 0.0);
    w.See("run", 1, 1200, true, 3.0);
    // The arena is over: the same unit has the game's 1,000 for as long as the results and the shop take.
    for (double t = 4.0; t < 30.0; t += 1.0) {
        w.See("run", 1, 1000, false, t);
        CHECK_FALSE(w.Shown(t));
    }
    // The next one waits for its start at 1,000 a while, then the build's 1,200 comes as the fight begins: nothing changed.
    w.See("run", 1, 1000, false, 35.0);
    w.See("run", 1, 1000, true, 40.0);
    w.See("run", 1, 1200, true, 40.4);
    for (double t = 40.5; t < 50.0; t += 0.5) {
        w.See("run", 1, 1200, true, t);
        CHECK_FALSE(w.Shown(t));
    }
    // Another online run by its own key, whoever the unit is.
    w.See("online 7", 1, 1000, true, 60.0);
    w.See("online 7", 1, 1000, true, 63.0);
    CHECK_FALSE(w.Shown(63.0));
}

TEST_CASE("What a shot cost rises beside the mod's ring as it does beside the game's", "[ownhud][hud]") {
    const hudlayout::Layout l = hudlayout::Defaults();
    const hudlayout::Point before = hudlayout::Place(l.toll, 50.0f, 28.0f);
    for (int size = 0; size < ownhud::kSizes; ++size) {
        const float text = ownhud::SizeScale(size);
        const hudlayout::Module ring = hudlayout::OwnScaled(l.health, text);
        const float s = ring.scale * text, box = ownhud::kRingBox * s;
        const hudlayout::Point at = hudlayout::Place(ring, box, box);
        const float left = at.x + (ownhud::kRingBox * 0.5f - ownhud::kRingOuter) * s, midY = at.y + box * 0.5f;
        const hudlayout::Point now = hudlayout::Place(hudlayout::BesideRing(l.toll, left, midY), 50.0f, 28.0f);
        CHECK(now.x - left == Catch::Approx(before.x - hudlayout::kGameRingLeft).margin(0.01));
        CHECK(now.y - midY == Catch::Approx(before.y - hudlayout::kGameRingMidY).margin(0.01));
    }
    // Placed somewhere else by hand: it stays there.
    hudlayout::Module mine = l.toll;
    mine.anchor = hudlayout::Anchor::TopLeft;
    CHECK(hudlayout::BesideRing(mine, 800.0f, 500.0f).x == mine.x);
}

TEST_CASE("A max health raised inside a match comes filled; the match's own first one keeps the health's share", "[ownhud][online]") {
    // Barry's S.T.A.R.S. outfit (x1.5) on a new run's full 1,000: a full 1,500, as a solo run starts.
    onlinemax::State s;
    auto w = s.Step(1, 1000, 1000, 1500);
    REQUIRE(w);
    CHECK(w->max == 1500);
    CHECK(w->hp == 1500);
    // Midnight Wesker's 0.7: a full 700.
    onlinemax::State low;
    w = low.Step(1, 1000, 1000, 700);
    REQUIRE(w);
    CHECK(w->max == 700);
    CHECK(w->hp == 700);
    // A perk taken later in the same match: its room comes filled (solo's own rule), the hurt stays.
    w = s.Step(1, 900, 1500, 1800);
    REQUIRE(w);
    CHECK(w->hp == 1200);
    // The next map: 900 of 1,500 goes in as 600 of the game's 1,000, and is 900 of 1,500 again.
    const int in = online_survivors::RestoredHp(false, 900, 1000, 0.5, 1500);
    CHECK(in == 600);
    onlinemax::State next;
    w = next.Step(2, in, 1000, 1500);
    REQUIRE(w);
    CHECK(w->hp == 900);
    // Saved without its maximum (an older save), or with one no larger than this one's: as it was.
    CHECK(online_survivors::RestoredHp(false, 900, 1000, 0.5) == 900);
    CHECK(online_survivors::RestoredHp(false, 650, 1000, 0.5, 700) == 650);
    CHECK(online_survivors::RestoredHp(true, 0, 1000, 0.5, 1500) == 500);
}

TEST_CASE("A max health share online is of the game's own maximum, never added twice", "[ownhud][online]") {
    onlinemax::State s;
    // Field Medkit's x1.2 on a partner's copy at 900 of 1,000: 1,200, at the same nine tenths of it.
    auto w = s.Step(1, 900, 1000, 1200);
    REQUIRE(w);
    CHECK(w->maxToo);
    CHECK(w->max == 1200);
    CHECK(w->hp == 1080);
    CHECK(s.Shared(1));
    CHECK_FALSE(s.Shared(2));
    // Every heartbeat says it again: nothing more to write.
    CHECK_FALSE(s.Step(1, 1100, 1200, 1200));
    CHECK_FALSE(s.Step(1, 300, 1200, 1200));
    // A heal past it: the health back to it, the maximum left alone.
    w = s.Step(1, 1500, 1200, 1200);
    REQUIRE(w);
    CHECK_FALSE(w->maxToo);
    CHECK(w->hp == 1200);
    // The next arena with the maximum this PC made still on the unit: of 1,000 again.
    CHECK_FALSE(s.Step(2, 1200, 1200, 1200));
    CHECK(s.baseMax == 1000);
    // With a new unit at the game's own.
    w = s.Step(3, 1000, 1000, 1200);
    REQUIRE(w);
    CHECK(w->max == 1200);
    // The share falls (Uroboros Strain's x0.8 on it): the health under the new maximum.
    w = s.Step(3, 1200, 1200, 960);
    REQUIRE(w);
    CHECK(w->max == 960);
    CHECK(w->hp == 960);
    // Gone: the game's own back.
    w = s.Step(3, 500, 960, 1000);
    REQUIRE(w);
    CHECK(w->max == 1000);
    CHECK_FALSE(s.Shared(3));
    // The game itself changes it: the share goes on from that.
    w = s.Step(3, 1400, 1400, 1200);
    REQUIRE(w);
    CHECK(w->rebased);
    CHECK(w->max == 1680);
    // Dead or still loading: left alone.
    CHECK_FALSE(s.Step(3, 0, 1680, 1000));
    CHECK_FALSE(s.Step(4, 0, 0, 1200));
}

TEST_CASE("The rounds in the ring: loaded and kept, endless as a sign, nothing with bare hands", "[ownhud]") {
    const ownhud::Ammo gun = ownhud::AmmoOf(2, true, false, 8, 15);
    CHECK(gun.loaded == "8");
    CHECK(gun.reserve == "/ 15");
    CHECK_FALSE(gun.out);
    const ownhud::Ammo out = ownhud::AmmoOf(2, true, false, 0, 15);
    CHECK(out.out);
    CHECK(out.loaded == "0");
    const ownhud::Ammo grenades = ownhud::AmmoOf(1, false, false, 3, 0);
    CHECK(grenades.loaded == "3");
    CHECK(grenades.reserve.empty());
    const ownhud::Ammo endless = ownhud::AmmoOf(2, true, true, 8, 15);
    CHECK(endless.endless);
    CHECK(endless.loaded.empty());
    const ownhud::Ammo none = ownhud::AmmoOf(0, false, false, 5, 5);
    CHECK((none.loaded.empty() && none.reserve.empty() && !none.endless));
}

TEST_CASE("MOD SETTINGS' HUD and HUD SIZE: their words in the settings file", "[ownhud]") {
    CHECK(Settings{}.hudLook == ownhud::kRogue);  // ours unless the player says otherwise
    CHECK(ownhud::LookFromKey(ownhud::LookKey(ownhud::kGame), ownhud::kRogue) == ownhud::kGame);
    CHECK(ownhud::LookFromKey(ownhud::LookKey(ownhud::kRogue), ownhud::kGame) == ownhud::kRogue);
    CHECK(ownhud::LookFromKey("", ownhud::kRogue) == ownhud::kRogue);  // a file from before
    CHECK(ownhud::SizeScale(0) == 1.0f);
    CHECK(ownhud::SizeScale(2) > ownhud::SizeScale(1));
    CHECK(ownhud::SizeScale(9) == ownhud::SizeScale(2));
}

TEST_CASE("Quiet: the clock as the par runs out, a skill's name as it gets ready", "[ownhud]") {
    CHECK_FALSE(ownhud::ClockShows(100.0, 180.0));
    CHECK(ownhud::ClockShows(144.0, 180.0));
    CHECK(ownhud::ClockShows(189.0, 180.0));
    CHECK_FALSE(ownhud::ClockShows(191.0, 180.0));
    CHECK_FALSE(ownhud::ClockShows(100.0, 0.0));  // no par
    ownhud::ReadyWatch w;
    w.See("Dash", true, 5.0);
    CHECK(w.Alpha(6.0) == 1.0f);  // the arena opens: its name once
    CHECK(w.Alpha(9.0) == 0.0f);
    w.See("Dash", false, 10.0);
    CHECK(w.Alpha(10.5) == 0.0f);
    w.See("Dash", true, 20.0);
    CHECK(w.Alpha(21.0) == 1.0f);
    CHECK(w.Alpha(24.0) == 0.0f);
    w.See("Burst", false, 30.0);  // another skill, not ready: nothing
    CHECK(w.Alpha(30.5) == 0.0f);
    CHECK(ownhud::Pop(10.0, 9.0, 3.0) == 0.0f);
}

// The four parts sit together at the bottom right, whatever HUD SIZE says, in one view and in a half of a split screen.
TEST_CASE("The ring, its tag, the perks and your partner's panel never cover each other or leave the screen", "[ownhud][hud]") {
    const hudlayout::Layout l = hudlayout::Defaults();
    struct Box { float left, top, right, bottom; };
    const auto apart = [](const Box& a, const Box& b) { return a.right <= b.left || b.right <= a.left || a.bottom <= b.top || b.bottom <= a.top; };
    for (int size = 0; size < ownhud::kSizes; ++size) {
        const float text = ownhud::SizeScale(size);
        INFO("HUD SIZE " << size);
        const auto place = [&](const hudlayout::Module& module, float w, float h) {
            const hudlayout::Module m = hudlayout::OwnScaled(module, text);
            const float s = m.scale * text;
            const hudlayout::Point at = hudlayout::Place(m, w * s, h * s);
            return std::pair<Box, float>{{at.x, at.y, at.x + w * s, at.y + h * s}, s};
        };
        const auto [ringBox, s] = place(l.health, ownhud::kRingBox, ownhud::kRingBox);
        const float midX = (ringBox.left + ringBox.right) * 0.5f, midY = (ringBox.top + ringBox.bottom) * 0.5f, outer = ownhud::kRingOuter * s;
        const Box ring{midX - outer, midY - outer, midX + outer, midY + outer};
        const float edge = hudlayout::kWidth - ownhud::kScreenEdge;
        const float chipTop = ringBox.top + (ownhud::kTagTop - 23.0f) * s;
        const Box tag{ringBox.left + ownhud::kTagX * s, chipTop, edge, ringBox.top + (ownhud::kTagTop + ownhud::kTagHeight) * s};
        const Box perks = place(l.perks, ownhud::kPerkCell * 2.0f + ownhud::kPerkGap, ownhud::kPerkRow * 2.0f).first;
        const Box partner = place(l.partnerHealth, ownhud::kPanelWidth, ownhud::kPanelHeight).first;
        CHECK(apart(perks, tag));
        CHECK(apart(perks, partner));
        CHECK(apart(partner, ring));
        CHECK(apart(partner, tag));
        // The perks beside the ring: clear of its arc at their own height.
        const float dy = std::max(0.0f, std::max(perks.top - midY, midY - perks.bottom));
        CHECK(perks.left >= midX + std::sqrt(std::max(0.0f, outer * outer - dy * dy)) - 0.5f);
        for (const Box& b : {ring, tag, perks, partner}) {
            CHECK(b.right <= hudlayout::kWidth);
            CHECK(b.bottom <= hudlayout::kHeight);
            CHECK(b.left >= 640.0f);
        }
        // Split screen's half (360 high): the same at kSplitScale, under the half's strip (its top 46: combat_hud.h's Place).
        CHECK((hudlayout::kHeight - partner.top) * ownhud::kSplitScale < 360.0f - 46.0f);
    }
}

TEST_CASE("The perks at work: an icon each, what it adds, the one that saved you named so", "[ownhud]") {
    const rm::ContentLoadResult r = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(r.ok());
    const rm::Content& c = *r.content;
    REQUIRE(c.perks().size() > 6);
    REQUIRE(c.perks().size() < 255);  // the wire's byte
    const std::string a = c.perks()[0].id, b = c.perks()[5].id;
    const std::vector<rm::ActivePerk> active{{a, 0.0, 3.0, true}, {b, 0.4, 2.0, false}, {"no_such_perk", 0.2}, {c.perks()[6].id, 0.0}};
    const auto icons = ownhud::PerkIcons(c, active);
    REQUIRE(icons.size() == 3);
    CHECK(icons[0].saved);
    CHECK(icons[0].label == "SAVED");
    CHECK(icons[1].label == "+40%");
    CHECK(icons[1].left == Catch::Approx(0.5f));  // two of its last four seconds
    CHECK(icons[2].label.empty());
    CHECK(icons[2].left < 0.0f);
    for (const auto& icon : icons) CHECK_FALSE(icon.icon.empty());
    CHECK(ownhud::PerkIcons(c, std::vector<rm::ActivePerk>(9, {b, 0.1})).size() == static_cast<std::size_t>(ownhud::kPerkIcons));

    // To the guest's PC and back: the same perks and percents; the one that saved it is the guest's own to show.
    const netprobe::ArenaPerks wire = ownhud::PerksToWire(c, active);
    CHECK(netprobe::ValidPerks(wire));
    const auto back = ownhud::PerksFromWire(c, wire);
    REQUIRE(back.size() == 2);
    CHECK(back[0].id == b);
    CHECK(back[0].bonus == Catch::Approx(0.4));
    CHECK(back[1].id == c.perks()[6].id);
    CHECK(ownhud::PerksToWire(c, std::vector<rm::ActivePerk>(9, {b, 9.0})).percent[3] == 255);  // clamped, four at most
    CHECK(ownhud::PerksFromWire(c, {}).empty());
    netprobe::ArenaPerks unknown;
    unknown.perk[0] = 255;
    CHECK(ownhud::PerksFromWire(c, unknown).size() == (c.perks().size() >= 255 ? 1u : 0u));
}

TEST_CASE("The guest's perks cross in the heartbeat; a gap or a percent of nothing is refused", "[ownhud][online]") {
    namespace aw = netprobe::arena_wire;
    aw::Message m;
    m.slot = 0;
    m.senderIsHost = true;
    m.resourcesReady = true;
    m.senderChallenge = 21;
    m.recipientChallenge = 42;
    m.snapshot.phase = netprobe::ArenaPhase::Active;
    m.snapshot.sequence = 1;
    m.snapshot.epoch = 99;
    m.snapshot.target = 30;
    m.snapshot.remaining = 30;
    netprobe::ArenaHud hud;
    hud.perks.perk = {7, 30, 0, 0};
    hud.perks.percent = {40, 0, 0, 0};
    m.snapshot.hud = hud;
    aw::Packet packet{};
    REQUIRE(aw::Encode(m, packet));
    aw::Message back;
    REQUIRE(aw::Decode(packet.data(), packet.size(), back));
    REQUIRE(back.snapshot.hud);
    CHECK(back.snapshot.hud->perks == hud.perks);
    aw::Packet bad = packet;
    bad[aw::kPerksAt] = 0;  // the first gone, the second left: a gap
    CHECK_FALSE(aw::Decode(bad.data(), bad.size(), back));
    bad = packet;
    bad[aw::kPerksAt + netprobe::ArenaPerks::kMax + 2] = 5;  // a percent with no perk
    CHECK_FALSE(aw::Decode(bad.data(), bad.size(), back));
    m.snapshot.hud->perks.perk = {0, 7, 0, 0};
    m.snapshot.hud->perks.percent = {};
    CHECK_FALSE(aw::Encode(m, packet));
}

// ---- the finish (the Refine the HUD workshop, 2026-12-25, https://claude.ai/artifact/VXAZbNqor3oPwoa4rbvLyf) ----

TEST_CASE("Health's colour is Resident Evil's Fine, Caution and Danger: two thirds, two fifths, a quarter", "[ownhud][finish]") {
    CHECK(ownhud::ShadeOf(1500, 1500) == ownhud::kFine);
    CHECK(ownhud::ShadeOf(1001, 1500) == ownhud::kFine);
    CHECK(ownhud::ShadeOf(1000, 1500) == ownhud::kCaution);  // two thirds is Caution already
    CHECK(ownhud::ShadeOf(601, 1500) == ownhud::kCaution);
    CHECK(ownhud::ShadeOf(600, 1500) == ownhud::kLateCaution);  // orange from two fifths
    CHECK(ownhud::ShadeOf(376, 1500) == ownhud::kLateCaution);
    CHECK(ownhud::ShadeOf(375, 1500) == ownhud::kDanger);  // the game's own warning, a quarter
    CHECK(ownhud::ShadeOf(1, 1000) == ownhud::kDanger);
    CHECK(ownhud::ShadeOf(0, 1000) == ownhud::kDanger);
    CHECK(ownhud::ShadeOf(500, 0) == ownhud::kFine);  // nothing read yet: no alarm
    // Danger is exactly the old red's quarter, whatever the maximum.
    for (const int max : {595, 1000, 1250, 12345}) {
        for (int hp = 0; hp <= max; hp += 7) CHECK((ownhud::ShadeOf(hp, max) == ownhud::kDanger) == (hp <= 0 || ownhud::Low(hp, max)));
    }
    CHECK(std::string(ownhud::ConditionWord(ownhud::kFine)) == "FINE");
    CHECK(std::string(ownhud::ConditionWord(ownhud::kCaution)) == "CAUTION");
    CHECK(std::string(ownhud::ConditionWord(ownhud::kLateCaution)) == "CAUTION");
    CHECK(std::string(ownhud::ConditionWord(ownhud::kDanger)) == "DANGER");
}

TEST_CASE("The ring has a notch every tenth of its lap, the half bolder", "[ownhud][finish]") {
    CHECK(ownhud::kNotches == 10);
    CHECK(ownhud::NotchDegrees(1) == Catch::Approx(27.0f));
    CHECK(ownhud::NotchDegrees(5) == Catch::Approx(ownhud::kLap * 0.5f));
    CHECK(ownhud::NotchDegrees(10) == Catch::Approx(ownhud::kLap));
    int bold = 0;
    for (int k = 1; k < ownhud::kNotches; ++k) bold += ownhud::BoldNotch(k) ? 1 : 0;
    CHECK(bold == 1);
    CHECK(ownhud::BoldNotch(5));
}

TEST_CASE("A number rolls to its new value in a third of a second; a first sight, another player or a pause start where it is", "[ownhud][finish]") {
    ownhud::Roller r;
    r.See(1, 1000, 10.0);
    CHECK(r.Shown(10.0) == 1000);  // the first sight: no roll up from nothing
    r.See(1, 730, 10.1);           // a hit of 270
    CHECK(r.Shown(10.1) == 1000);
    const int mid = r.Shown(10.1 + ownhud::Roller::kSeconds * 0.5);
    CHECK(mid < 1000);
    CHECK(mid > 730);
    CHECK(mid < 865);  // fast first, then settling
    CHECK(r.Shown(10.1 + ownhud::Roller::kSeconds + 1e-6) == 730);
    for (double t = 10.1; t < 10.5; t += 0.01) CHECK(r.Value(t + 0.01) <= r.Value(t));  // only down
    // A change while it rolls goes on from where it shows.
    r.See(1, 700, 10.2);
    const double at = r.Value(10.2);
    r.See(1, 1000, 10.2);
    CHECK(r.Value(10.2) == Catch::Approx(at));
    CHECK(r.Shown(10.2 + ownhud::Roller::kSeconds + 1e-6) == 1000);
    // Another unit (the next match's player) and a pause of more than a second show the number at once.
    r.See(2, 400, 10.3);
    CHECK(r.Shown(10.3) == 400);
    r.See(2, 900, 30.0);
    CHECK(r.Shown(30.0) == 900);
}

TEST_CASE("The ring blinks white on a hit and green on a heal, in a fight only, never as a player goes down", "[ownhud][finish]") {
    constexpr double kIn = ownhud::ChangeWatch::kSettle;
    ownhud::ChangeWatch w;
    w.See(1, 1000, true, 10.0);
    CHECK(w.Hit(10.0) == 0.0f);  // the first sight is no change
    // A fight's first moments set up a build's health (x1.5: 1,000 -> 1,500): no blink.
    w.See(1, 1500, true, 10.2);
    w.See(1, 850, true, 10.4);
    CHECK(w.Heal(10.2) == 0.0f);
    CHECK(w.Hit(10.4) == 0.0f);
    w.See(1, 850, true, 10.0 + kIn);  // settled: no change
    w.See(1, 730, true, 10.1 + kIn);
    CHECK(w.Hit(10.1 + kIn) == 1.0f);
    CHECK(w.Hit(10.1 + kIn + ownhud::ChangeWatch::kHit + 1e-6) == 0.0f);
    CHECK(w.Heal(10.1 + kIn) == 0.0f);
    w.See(1, 900, true, 11.0 + kIn);
    CHECK(w.Heal(11.0 + kIn) == 1.0f);
    CHECK(w.Heal(11.0 + kIn + ownhud::ChangeWatch::kHeal + 1e-6) == 0.0f);
    // Outside a fight the game and the mod set health up: no blink; the next fight settles again.
    w.See(1, 500, false, 20.0);
    w.See(1, 1500, false, 20.1);
    CHECK(w.Hit(20.0) == 0.0f);
    CHECK(w.Heal(20.1) == 0.0f);
    w.See(1, 1500, true, 21.0);
    w.See(1, 1000, true, 21.5);
    CHECK(w.Hit(21.5) == 0.0f);
    // Down: the game moves the health between 1 and 2; up again is health coming back.
    const double t = 21.0 + kIn;
    w.See(1, 2, true, t);
    CHECK(w.Hit(t) == 0.0f);
    w.See(1, 1, true, t + 0.5);
    w.See(1, 2, true, t + 1.0);
    CHECK(w.Hit(t + 0.5) == 0.0f);
    CHECK(w.Heal(t + 1.0) == 0.0f);
    w.See(1, 300, true, t + 2.0);
    CHECK(w.Heal(t + 2.0) == 1.0f);
    // Another unit is a new player, not a change, and settles as a fight's start.
    w.See(2, 100, true, t + 3.0);
    w.See(2, 50, true, t + 3.5);
    CHECK(w.Hit(t + 3.5) == 0.0f);
    w.See(2, 20, true, t + 3.0 + kIn);
    CHECK(w.Hit(t + 3.0 + kIn) == 1.0f);
}

TEST_CASE("A part slides in as it comes, stays put while it shows (a slow frame too), and slides in again after it was away", "[ownhud][finish]") {
    ownhud::AppearWatch w;
    CHECK(w.See(10.0, 500) == 1.0f);  // all the way out as it first comes
    const float half = w.See(10.0 + ownhud::kSlide * 0.5, 501);
    CHECK(half > 0.0f);
    CHECK(half < 0.2f);  // fast, then settling
    CHECK(w.See(10.0 + ownhud::kSlide + 1e-6, 502) == 0.0f);
    int frame = 502;
    for (double t = 10.3; t < 20.0; t += 0.016) REQUIRE(w.See(t, ++frame) == 0.0f);  // drawn every frame: in its place
    CHECK(w.See(21.5, ++frame) == 0.0f);  // a hitch of a second and a half: the next frame, still in place
    CHECK(w.See(21.5, frame) == 0.0f);    // twice in one frame
    frame += 30;                          // a frame without it (the pause): it comes again
    CHECK(w.See(22.0, frame) == 1.0f);
    CHECK(ownhud::SlideOut(5.0, 4.0) == 1.0f);
    CHECK(ownhud::SlideOut(5.0, 9.0) == 0.0f);
}

TEST_CASE("The heartbeat on the tag: slow when Fine, faster in Caution, racing in Danger, its spike never sampled away", "[ownhud][finish]") {
    CHECK(ownhud::BeatsPerSecond(ownhud::kFine) < ownhud::BeatsPerSecond(ownhud::kCaution));
    CHECK(ownhud::BeatsPerSecond(ownhud::kCaution) == ownhud::BeatsPerSecond(ownhud::kLateCaution));
    CHECK(ownhud::BeatsPerSecond(ownhud::kCaution) < ownhud::BeatsPerSecond(ownhud::kDanger));
    CHECK(ownhud::Heartbeat(0.32) == Catch::Approx(1.0f));
    CHECK(ownhud::Heartbeat(5.32) == Catch::Approx(1.0f));
    CHECK(ownhud::Heartbeat(0.9) == 0.0f);
    CHECK(ownhud::Heartbeat(-0.68) == Catch::Approx(1.0f));
    for (double t = 0.0; t < 3.0; t += 0.003) {
        REQUIRE(ownhud::Heartbeat(t) >= -1.0f);
        REQUIRE(ownhud::Heartbeat(t) <= 1.0f);
    }
    for (const ownhud::Shade s : {ownhud::kFine, ownhud::kCaution, ownhud::kDanger}) {
        for (double now = 100.0; now < 103.0; now += 0.0137) {
            const std::vector<ownhud::LinePoint> line = ownhud::HeartbeatLine(now, s);
            REQUIRE(line.size() >= 2);
            CHECK(line.front().x == 0.0f);
            CHECK(line.back().x == 1.0f);
            for (std::size_t i = 1; i < line.size(); ++i) REQUIRE(line[i].x >= line[i - 1].x);
            // Every point is on the beat it draws.
            const double end = now * ownhud::BeatsPerSecond(s);
            for (const auto& q : line) REQUIRE(q.y == Catch::Approx(ownhud::Heartbeat(end - (1.0 - q.x) * ownhud::kBeatsShown)).margin(1e-4));
            // A spike in view is drawn at its full height, however the line falls on the frame.
            const double start = end - ownhud::kBeatsShown;
            bool spike = false;
            for (double beat = std::floor(start); beat < end; beat += 1.0) spike = spike || (beat + 0.32 > start && beat + 0.32 < end);
            bool drawn = false;
            for (const auto& q : line) drawn = drawn || q.y == 1.0f;
            REQUIRE(drawn == spike);
        }
    }
}

TEST_CASE("The counter knocks down on each kill and turns gold at three enemies or fewer; a boss's percent and a clock do neither", "[ownhud][finish]") {
    ownhud::CountWatch w;
    w.See("12", true, 10.0);
    CHECK(w.Jolt(10.0) == 0.0f);  // the arena's first count
    w.See("11", true, 11.0);
    CHECK(w.Jolt(11.0) == 1.0f);
    CHECK(w.Jolt(11.0 + ownhud::CountWatch::kJolt + 1e-6) == 0.0f);
    w.See("14", true, 12.0);  // more came: no knock
    CHECK(w.Jolt(12.0) == 0.0f);
    w.See("87%", false, 13.0);
    w.See("86%", false, 13.5);
    CHECK(w.Jolt(13.5) == 0.0f);
    w.See("20", false, 14.0);
    w.See("19", false, 15.0);  // a clock's seconds
    CHECK(w.Jolt(15.0) == 0.0f);
    w.See("6", true, 16.0);  // from a clock to enemies: a new count, no knock
    CHECK(w.Jolt(16.0) == 0.0f);
    w.See("", true, 17.0);
    w.See("5", true, 18.0);
    CHECK(w.Jolt(18.0) == 0.0f);
    CHECK(ownhud::CountGold("3", true));
    CHECK(ownhud::CountGold("1", true));
    CHECK(ownhud::CountGold("0", true));
    CHECK_FALSE(ownhud::CountGold("4", true));
    CHECK_FALSE(ownhud::CountGold("3", false));
    CHECK_FALSE(ownhud::CountGold("3%", false));
    CHECK_FALSE(ownhud::CountGold("", true));
}

TEST_CASE("The partner's face is the head out of their costume's bust, whatever its shape; the panel keeps its plate", "[ownhud][finish]") {
    CHECK(ownhud::kPanelPlate == 190.0f);  // the number and the bar keep today's room
    const ownhud::FaceCrop square = ownhud::FaceOf(224.0f, 224.0f);
    CHECK(square.u0 == Catch::Approx(0.12f));
    CHECK(square.u1 == Catch::Approx(0.88f));
    CHECK(square.v0 == 0.0f);
    CHECK(square.v1 == Catch::Approx(0.76f));
    const ownhud::FaceCrop tall = ownhud::FaceOf(256.0f, 512.0f);  // a bust taller than wide: its top square
    CHECK(tall.v1 == Catch::Approx(0.38f));
    CHECK(tall.u1 - tall.u0 == Catch::Approx(0.76f));
    const ownhud::FaceCrop wide = ownhud::FaceOf(512.0f, 256.0f);  // wider: its middle square
    CHECK(wide.u0 == Catch::Approx(0.31f));
    CHECK(wide.u1 == Catch::Approx(0.69f));
    CHECK(wide.v1 == Catch::Approx(0.76f));
    // The crop is square on the screen, as the face's frame is.
    for (const auto& [w, h] : {std::pair{224.0f, 224.0f}, std::pair{256.0f, 512.0f}, std::pair{512.0f, 256.0f}, std::pair{300.0f, 340.0f}}) {
        const ownhud::FaceCrop f = ownhud::FaceOf(w, h);
        CHECK((f.u1 - f.u0) * w == Catch::Approx((f.v1 - f.v0) * h));
    }
    const ownhud::FaceCrop none = ownhud::FaceOf(0.0f, 224.0f);
    CHECK(none.u1 == none.u0);
}

TEST_CASE("three and four player partner panels keep their run-seat order from every point of view", "[own_hud]") {
    for (int players : {3, 4}) for (int local = 0; local < players; ++local) {
        int row = 0;
        for (int i = 0; i < 4; ++i) {
            const int expected = i >= players || i == local ? -1 : row++;
            CHECK(rmre5::ownhud::PartnerRow(players, local, i) == expected);
        }
        CHECK(row == players - 1);
    }
}
