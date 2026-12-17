// The stage's end screen (the user's Stage Clear Screen page, 2026-12-01: "Build it as shown", and "also add the points and
// rank bar on normal runs"): its data from a stage's result, offline and online, and B's reel of loot on the box screen.
#include <array>
#include <cstdint>
#include <set>
#include <string>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/loot_reel.h"
#include "../adapters/re5/src/online_stage_ui.h"
#include "../adapters/re5/src/stage_clear.h"
#include "test_support.h"

using namespace rmre5;

TEST_CASE("an arena's end: its lines, its score's parts, the marks on its par, the rank and how far the next mark was", "[stage_clear]") {
    stageclear::ArenaInputs in;
    in.seconds = 112.4;
    in.kills = 23;
    in.bestChain = 6;
    in.hits = 2;
    in.naira = 1200;
    in.credits = 55;
    in.score = 9000;
    in.par = 10000;
    in.quick = 300;
    in.finisher = 500;
    in.rating = rm::Rating::A;
    const nativemenu::StageClear s = stageclear::Arena(in, 7);
    CHECK(s.id == 7);
    CHECK_FALSE(s.timeUp);
    CHECK_FALSE(s.byLetter);
    REQUIRE(s.did.size() == 6);
    CHECK(s.did[0].label == "TIME");
    CHECK(s.did[0].value == "1:52");
    CHECK(s.did[1].label == "KILLS");
    CHECK(s.did[1].number == 23);
    CHECK(s.did[2].label == "BEST CHAIN");
    CHECK(s.did[2].sub == "kills 3.5 seconds apart or less");
    CHECK(s.did[2].number == 6);
    CHECK(s.did[3].label == "HITS TAKEN");
    CHECK(s.did[3].number == 2);
    CHECK(s.did[4].naira);
    CHECK(s.did[4].number == 1200);
    CHECK(s.did[5].prefix == "+");
    CHECK(s.did[5].number == 55);
    REQUIRE(s.parts.size() == 4);
    CHECK(s.parts[0].points == 8200);  // the kills' own: the score less its bonuses
    CHECK(s.parts[1].points == 0);
    CHECK(s.parts[2].points == 300);
    CHECK(s.parts[3].points == 500);
    CHECK(s.points == 9000);
    CHECK(s.marks == std::array<std::int64_t, 5>{4000, 6000, 8000, 10000, 13000});
    CHECK(s.passed == 3);
    CHECK(s.rank == "A");
    CHECK(s.rankArgb == stageclear::kRankArgb[3]);
    CHECK(s.note == "1,000 short of S");

    // Bonus Time's cards (the user's quick pick, 2026-12-15): a row once one was given, its points a part of the score.
    stageclear::ArenaInputs timed = in;
    timed.bonusGiven = 3;
    timed.bonusDone = 2;
    timed.bonusMissed = 1;
    timed.bonusPoints = 2000;
    timed.bonusNaira = 600;
    const nativemenu::StageClear t = stageclear::Arena(timed, 7);
    REQUIRE(t.did.size() == 7);
    CHECK(t.did[6].label == "BONUS TIME");
    CHECK(t.did[6].value == "2 OF 3");
    CHECK(t.did[6].number == -1);
    CHECK(t.did[6].sub == "1 missed, +2,000 points, +" + rm::NairaText(600));
    REQUIRE(t.parts.size() == 5);
    CHECK(t.parts[0].points == 6200);
    CHECK(t.parts[4].label == "BONUS TIME");
    CHECK(t.parts[4].points == 2000);

    in.score = 14204;
    in.plus = true;
    in.rating = rm::Rating::S;
    const nativemenu::StageClear plus = stageclear::Arena(in, 7);
    CHECK(plus.rank == "S+");
    CHECK(plus.passed == 5);
    CHECK(plus.rankArgb == stageclear::kRankArgb[5]);
    CHECK(plus.note == "1,204 past S+");
    // A death keeps the rank at C, whatever the points passed.
    in.deaths = 1;
    in.plus = false;
    in.rating = rm::Rating::C;
    const nativemenu::StageClear died = stageclear::Arena(in, 7);
    CHECK(died.rank == "C");
    CHECK(died.passed == 5);
    CHECK(died.note == "A death keeps the rank at C");

    // Online: no hits or chain known, the damage taken instead.
    stageclear::ArenaInputs online;
    online.kills = 30;
    online.damage = 17.2;
    online.score = 500;
    online.par = 1000;
    const nativemenu::StageClear o = stageclear::Arena(online, 9);
    REQUIRE(o.did.size() == 5);
    CHECK(o.did[2].label == "DAMAGE TAKEN");
    CHECK(o.did[2].number == 18);
    // No par (Score climb off): no parts, no bar.
    stageclear::ArenaInputs off;
    const nativemenu::StageClear none = stageclear::Arena(off, 3);
    CHECK(none.parts.empty());
    CHECK(none.marks[0] == 0);
    CHECK(none.passed == 0);
    CHECK(none.note.empty());
}

TEST_CASE("a style stage's end: TIME UP, the best letter's chip, the points by letter, no rank after a death", "[stage_clear]") {
    stageclear::StyleInputs in;
    in.kills = 30;
    in.melee = 4;
    in.big = 4;
    in.bestChain = 5;
    in.peak = 2;
    in.hits = 1;
    in.letterKills = {17, 10, 3, 0, 0};
    in.letterPoints = {2561, 3254, 798, 0, 0};
    in.points = 6613;
    in.par = 8250;
    in.rankMarks = 3;
    const nativemenu::StageClear s = stageclear::Style(in, 5);
    CHECK(s.timeUp);
    CHECK(s.byLetter);
    REQUIRE(s.did.size() == 6);
    CHECK(s.did[0].number == 30);
    CHECK(s.did[1].label == "IN MELEE");
    CHECK(s.did[2].label == "BIG ONES");
    CHECK(s.did[2].sub == "elites, or 2,000 health and up");
    CHECK(s.did[4].label == "BEST LETTER");
    CHECK(s.did[4].letter == 2);
    CHECK(s.did[4].number < 0);
    CHECK(s.did[5].number == 1);
    CHECK(s.letterKills == in.letterKills);
    CHECK(s.letterPoints == in.letterPoints);
    CHECK(s.letterMult[1] == Catch::Approx(1.5));
    CHECK(s.marks == std::array<std::int64_t, 5>{3300, 4950, 6600, 8250, 10725});
    CHECK(s.passed == 3);
    CHECK(s.rank == "A");
    CHECK(s.rankArgb == stageclear::kRankArgb[3]);
    CHECK(s.note == "1,637 short of S");
    in.deaths = 1;
    in.rankMarks = 0;
    const nativemenu::StageClear died = stageclear::Style(in, 5);
    CHECK(died.rank.empty());
    CHECK(died.passed == 3);  // the bar still fills to the points
    CHECK(died.rankArgb == stageclear::kRankArgb[0]);
    CHECK(died.note == "A death takes the stage's rank away");
    // Its missions (rm/missions.h; the user's answer: a MISSIONS row, done of given and what they paid).
    CHECK(died.did.size() == 6);  // none given: no row
    in.missionsGiven = 4;
    in.missionsDone = 3;
    in.missionPoints = 2475;
    const nativemenu::StageClear withMissions = stageclear::Style(in, 5);
    REQUIRE(withMissions.did.size() == 7);
    CHECK(withMissions.did[6].label == "MISSIONS");
    CHECK(withMissions.did[6].number == 3);
    CHECK(withMissions.did[6].sub == "of 4, 2,475 points");
}

TEST_CASE("an online arena's results play the same end once its clear is known", "[stage_clear][online]") {
    auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    online_stage_ui::Model ui;
    ui.SetArenaContext(loaded.content, "P1  Chris", 2, "");
    REQUIRE(ui.BeginResults(70, 5, 70, "Choose a reward."));
    CHECK(ui.Build(nativemenu::ScreenId::MatchResults).stageClear.id == 0);  // the host's text alone: nothing to play yet
    netprobe::ArenaClear clear{rm::Rating::A, 46, 30, 18, 50, 4};
    clear.score = netprobe::ArenaClearScore{9000, 10000, 0, 300, 500, false};
    REQUIRE(ui.ShowClear(70, clear));
    const nativemenu::Screen screen = ui.Build(nativemenu::ScreenId::MatchResults);
    CHECK(screen.stageClear.id != 0);
    CHECK(screen.stageClear.points == 9000);
    CHECK(screen.stageClear.par == 10000);
    CHECK(screen.stageClear.passed == 3);
    CHECK(screen.stageClear.rank == "A");
    REQUIRE(screen.stageClear.parts.size() == 4);
    CHECK(screen.stageClear.parts[0].points == 8200);
    REQUIRE(screen.items.size() == 1);  // CONTINUE still goes on
}

TEST_CASE("an online arena's Bonus Time cards have their row at its end too", "[stage_clear][online][online_bonus]") {
    auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto rows = [&](bool cards) {
        online_stage_ui::Model ui;
        ui.SetArenaContext(loaded.content, "P2  Sheva", 2, "");
        REQUIRE(ui.BeginResults(70, 5, 70, "Choose a reward."));
        netprobe::ArenaClear clear{rm::Rating::A, 46, 30, 18, 50, 4};
        clear.score = netprobe::ArenaClearScore{9000, 10000, 0, 300, 500, false};
        if (cards) clear.bonus = netprobe::ArenaClearBonus{3, 2, 1, 1000, 3200};
        REQUIRE(ui.ShowClear(70, clear));
        return ui.Build(nativemenu::ScreenId::MatchResults).stageClear.did;
    };
    const auto row = [](const auto& did) { return std::find_if(did.begin(), did.end(), [](const auto& l) { return l.label == "BONUS TIME"; }); };
    const auto with = rows(true), without = rows(false);
    CHECK(row(without) == without.end());
    REQUIRE(row(with) != with.end());
    CHECK(row(with)->sub.find("1 missed") != std::string::npos);
}

TEST_CASE("B's reel lands on the boxes' best reward, its other cards from the stage's wheel, the same on every build", "[stage_clear]") {
    auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    const rm::Content& content = *loaded.content;
    rm::RunSnapshot s;
    s.style_tiers = {"common", "uncommon", "rare", "epic", "legendary"};
    s.style_wheel = {0, 1, 1, 2, 2, 2, 3, 3, 0, 2};
    rm::RunSnapshot::BoxView box;
    box.tier = 3;
    box.rarity = "epic";
    rm::OfferView item;
    item.kind = "item";
    item.id = "hand_grenade";
    item.title = "Hand Grenade x2";
    item.rarity = "common";
    rm::OfferView naira;
    naira.kind = "supplies";
    naira.id = "supplies";
    naira.rarity = "epic";
    naira.amount = 6250;
    rm::OfferView more = naira;
    more.amount = 9375;
    box.loot = {item, naira, more};
    s.style_boxes.push_back(box);

    nativemenu::Roulette wheel;
    wheel.id = 0x1234567u;
    lootreel::Fill(wheel, s, content);
    REQUIRE(wheel.reel.size() == static_cast<std::size_t>(lootreel::kCards));
    REQUIRE(wheel.reelStop == lootreel::kStop);
    const nativemenu::Roulette::Card& won = wheel.reel[static_cast<std::size_t>(lootreel::kStop)];
    CHECK(won.naira);
    CHECK(won.label == rm::NairaText(9375));  // the larger of the two Epic Naira
    CHECK(won.sub == "EPIC");
    CHECK(won.argb == intermission::RarityColour("epic"));
    // The same roulette draws the same cards; the others are of its wheel's rarities.
    nativemenu::Roulette again;
    again.id = wheel.id;
    lootreel::Fill(again, s, content);
    REQUIRE(again.reel.size() == wheel.reel.size());
    const std::set<std::uint32_t> wheelColours{lootreel::kCommonArgb, intermission::RarityColour("uncommon"), intermission::RarityColour("rare"),
                                               intermission::RarityColour("epic")};
    int guns = 0, items = 0, nairas = 0;
    for (std::size_t i = 0; i < wheel.reel.size(); ++i) {
        CHECK(again.reel[i].label == wheel.reel[i].label);
        CHECK(again.reel[i].argb == wheel.reel[i].argb);
        if (static_cast<int>(i) == lootreel::kStop) continue;
        CHECK(wheelColours.count(wheel.reel[i].argb) == 1);
        if (wheel.reel[i].naira) ++nairas;
        else if (wheel.reel[i].sub.rfind("X", 0) == 0) ++items;
        else ++guns;
        if (!wheel.reel[i].naira) CHECK(wheel.reel[i].gameItem != 0);  // a gun's or an item's own picture
    }
    CHECK(guns > 0);
    CHECK(items > 0);
    CHECK(nairas > 0);
    // No card going by is a gun still locked behind its Credits (none unlocked here); unlocked, they can be.
    std::set<std::string> priced;
    for (const rm::WeaponBaseDef& w : content.weapons()) {
        if (w.unlock_cost_credits > 0) priced.insert(lootreel::Caps(w.name));
    }
    REQUIRE(priced.size() >= 10);
    for (std::size_t i = 0; i < wheel.reel.size(); ++i) {
        if (static_cast<int>(i) != lootreel::kStop) CHECK(priced.count(wheel.reel[i].label) == 0);
    }
    rm::StringSet all;
    for (const rm::WeaponBaseDef& w : content.weapons()) all.insert(w.id);
    int pricedShown = 0;
    for (std::uint32_t seed = 1; seed <= 20; ++seed) {
        nativemenu::Roulette open;
        open.id = seed * 7919u;
        lootreel::Fill(open, s, content, &all);
        for (const auto& card : open.reel) pricedShown += static_cast<int>(priced.count(card.label));
    }
    CHECK(pricedShown > 0);
    // A Legendary gun beats any Naira: the reel lands on it, its own picture and name.
    rm::OfferView gun;
    gun.kind = "weapon";
    gun.id = "m92f";
    gun.title = "M92F (legendary)";
    gun.rarity = "legendary";
    s.style_boxes[0].loot.push_back(gun);
    lootreel::Fill(wheel, s, content);
    CHECK(wheel.reel[static_cast<std::size_t>(lootreel::kStop)].label == "M92F");
    CHECK(wheel.reel[static_cast<std::size_t>(lootreel::kStop)].sub == "LEGENDARY");
    CHECK(wheel.reel[static_cast<std::size_t>(lootreel::kStop)].gameItem != 0);
    // S+: no wheel, the S wheel's tiers; no loot: no reel.
    s.style_wheel.clear();
    lootreel::Fill(wheel, s, content);
    CHECK(wheel.reel.size() == static_cast<std::size_t>(lootreel::kCards));
    const rm::RunSnapshot empty;
    lootreel::Fill(wheel, empty, content);
    CHECK(wheel.reel.empty());
    CHECK(wheel.reelStop == -1);
}
