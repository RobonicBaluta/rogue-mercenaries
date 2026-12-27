// The QoL Ideas workshop (2026-12-14; MrPatriot's Discord suggestion 1578320266856108152): the daily run's countdown, the
// health in the run's shop and on the "?" stops, the chest card.
#include <catch_amalgamated.hpp>

#include <string>

#include <nlohmann/json.hpp>

#include "../adapters/re5/src/daily_clock.h"
#include "../adapters/re5/src/health_bar.h"
#include "../adapters/re5/src/hud_layout.h"
#include "../adapters/re5/src/loot_cards.h"
#include "../adapters/re5/src/online_stage_ui.h"
#include "../adapters/re5/src/run_end.h"
#include "test_support.h"

using namespace rmre5;

TEST_CASE("The daily countdown runs to midnight UTC: 8H 54M, the seconds in the last hour", "[qol]") {
    // 2026-12-14 15:06:00 UTC is 1797260760.
    constexpr std::int64_t kAfternoon = 1797260760;
    CHECK(dailyclock::SecondsLeft(kAfternoon) == 8 * 3600 + 54 * 60);
    CHECK(dailyclock::Text(dailyclock::SecondsLeft(kAfternoon)) == "8H 54M");
    CHECK(dailyclock::Text(8 * 3600 + 5 * 60 + 59) == "8H 05M");  // minutes down, two digits
    CHECK(dailyclock::Text(54 * 60 + 12) == "54M 12S");
    CHECK(dailyclock::Text(3600) == "1H 00M");
    CHECK(dailyclock::Text(9) == "9S");
    // Midnight itself: a whole day to the next one, never zero.
    CHECK(dailyclock::SecondsLeft(kAfternoon - (kAfternoon % 86400)) == 86400);
    CHECK(dailyclock::SecondsLeft(kAfternoon - (kAfternoon % 86400) - 1) == 1);
    CHECK(dailyclock::Line(true, kAfternoon) == "ENDS IN 8H 54M");
    CHECK(dailyclock::Line(false, kAfternoon) == "NEXT IN 8H 54M");
    CHECK(dailyclock::NextSentence(kAfternoon) == "Next daily in 8H 54M.");
    // A daily run's end: its own day still today, the countdown; past midnight UTC, the next one is already out.
    CHECK(dailyclock::AfterRun("2026-12-14", "2026-12-14", kAfternoon) == "Next daily in 8H 54M.");
    CHECK(dailyclock::AfterRun("2026-12-13", "2026-12-14", kAfternoon) == "A new daily is out now.");
}

TEST_CASE("NEW on DAILY RUN from midnight until it is opened, never on one started", "[qol]") {
    CHECK(dailyclock::IsNew("2026-12-14", "", true, false));            // never opened
    CHECK(dailyclock::IsNew("2026-12-14", "2026-12-13", true, false));  // a new day
    CHECK_FALSE(dailyclock::IsNew("2026-12-14", "2026-12-14", true, false));  // opened today
    CHECK_FALSE(dailyclock::IsNew("2026-12-14", "2026-12-13", true, true));   // started (from CONTINUE RUN)
    CHECK_FALSE(dailyclock::IsNew("2026-12-14", "2026-12-13", false, false)); // none to play
}

TEST_CASE("The shop's heal says what it gives now and what is lost past full", "[qol]") {
    const healthbar::Change at62 = healthbar::OfHeal(0.62f, 0.5f);
    CHECK(at62.gain == Catch::Approx(0.38f));
    CHECK(at62.lost == Catch::Approx(0.12f));
    CHECK(healthbar::Range(at62) == "62% TO 100%");
    CHECK(healthbar::Summary(at62) == "+38%   12% LOST");
    const healthbar::Change at30 = healthbar::OfHeal(0.30f, 0.5f);
    CHECK(healthbar::Summary(at30) == "+50%");
    CHECK(healthbar::Range(at30) == "30% TO 80%");
    const healthbar::Change full = healthbar::OfHeal(1.0f, 0.5f);
    CHECK(full.gain == 0.0f);
    CHECK(healthbar::Summary(full) == "FULL HEALTH: NOTHING TO HEAL");
    CHECK(healthbar::Range(full) == "100%");
    CHECK_FALSE(healthbar::OfHeal(-1.0f, 0.5f).Shown());  // no reading: no bar
    // A point short of full is not 100%.
    CHECK(healthbar::Percent(healthbar::Share(999, 1000)) == 99);
    CHECK(healthbar::Percent(healthbar::Share(1000, 1000)) == 100);
    CHECK(healthbar::Share(5, 0) < 0.0f);
    // The most known (the Custom UI workshop, 2026-12-20): points, as the fight's ring has them.
    const healthbar::Change points = healthbar::OfHeal(healthbar::Share(744, 1200), 0.5f, 1200);
    CHECK(healthbar::Range(points) == "744 TO 1,200");
    CHECK(healthbar::Summary(points) == "+456   144 LOST");
    CHECK(healthbar::Whole(healthbar::Share(744, 1200), 1200) == "744 / 1,200");
    CHECK(healthbar::Whole(healthbar::Share(744, 1200), 0) == "62%");
    CHECK(healthbar::Summary(healthbar::OfStop(0.8f, 0.0f, 0.25f, true, 1500)) == "-375 IF IT GOES WRONG");
    // What it takes is what lies between the two numbers shown (30 percent of 595 alone would round to 179).
    const healthbar::Change odd = healthbar::OfStop(0.8f, 0.0f, 0.3f, false, 595);
    CHECK(healthbar::Range(odd) == "476 TO 298");
    CHECK(healthbar::Summary(odd) == "-178");
    for (int max : {595, 700, 1000, 1250, 1900}) {  // every health reads back as it is
        for (int hp = 1; hp <= max; ++hp) {
            if (healthbar::Amount(healthbar::Share(hp, max), max) != ownhud::Points(hp)) FAIL(hp << " of " << max);
        }
    }
}

TEST_CASE("A skin's and a perk's health in words, for the game's own menu", "[qol]") {
    CHECK(healthbar::RowsText({}).empty());
    CHECK(healthbar::RowsText({{"HEALTH", 700}, {"WITH PREDATOR", 595}}) == "HEALTH 700. WITH PREDATOR 595. The usual is 1,000.");
}

TEST_CASE("The heal's share comes from its title, offline and online", "[qol]") {
    CHECK(healthbar::HealShare("Heal 50%") == Catch::Approx(0.5f));
    CHECK(healthbar::HealShare("Heal 30%") == Catch::Approx(0.3f));
    CHECK(healthbar::HealShare("Heal") == 0.0f);
    CHECK(healthbar::HealShare("%") == 0.0f);
}

TEST_CASE("A stop's choice shows its heal, its sure hurt and its risky one", "[qol]") {
    const healthbar::Change rest = healthbar::OfStop(0.4f, 1.0f, 0.0f, false);  // the ruins' Rest: health to full
    CHECK(healthbar::Range(rest) == "40% TO 100%");
    CHECK(healthbar::Summary(rest) == "+60%   40% LOST");
    const healthbar::Change slip = healthbar::OfStop(0.8f, 0.0f, 0.25f, false);  // the ambush's Slip away
    CHECK(healthbar::Range(slip) == "80% TO 55%");
    CHECK(healthbar::Summary(slip) == "-25%");
    const healthbar::Change force = healthbar::OfStop(0.8f, 0.0f, 0.25f, true);  // the case's Force it open, when it goes wrong
    CHECK(healthbar::Summary(force) == "-25% IF IT GOES WRONG");
    // Never the last point: at 10% a quarter's hurt leaves a sliver.
    const healthbar::Change low = healthbar::OfStop(0.1f, 0.0f, 0.25f, false);
    CHECK(low.hurt < 0.1f);
    CHECK(healthbar::After(low) > 0.0f);
    // At full health a choice that heals and can hurt says both.
    const healthbar::Change both = healthbar::OfStop(1.0f, 0.5f, 0.25f, true);
    CHECK(healthbar::Summary(both) == "FULL HEALTH: NOTHING TO HEAL   -25% IF IT GOES WRONG");
}

TEST_CASE("The heal's square: YOU 62%, and at full health it can't be bought", "[qol]") {
    nativemenu::Item item;
    item.help = "Restores half of your health.";
    healthbar::OnHealSquare(item, 0.62f, 0.5f);
    CHECK(item.level == "YOU 62%");
    CHECK_FALSE(item.locked);
    CHECK(item.health.Shown());
    healthbar::OnHealSquare(item, 0.62f, 0.5f, 1200);
    CHECK(item.level == "YOU 744 / 1,200");
    nativemenu::Item full;
    healthbar::OnHealSquare(full, 1.0f, 0.5f);
    CHECK(full.level == "FULL HEALTH");
    CHECK(full.locked);
    CHECK(full.help == "You are at full health: nothing to heal.");
    nativemenu::Item unknown;
    healthbar::OnHealSquare(unknown, -1.0f, 0.5f);
    CHECK(unknown.level.empty());
    CHECK_FALSE(unknown.locked);
}

TEST_CASE("The online shop shows this PC's health and refuses the heal at full", "[qol][online]") {
    namespace oi = rmre5::online_intermission;
    online_stage_ui::Model ui;
    float health = 0.62f;
    ui.SetHealth([&] { return health; });
    REQUIRE(ui.BeginResults(10, 1, 20, "CLEAR"));
    REQUIRE(ui.EnableIntermission(10, 1));
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.ConfirmResultsReady(10, 1, 20));
    const std::array<online_reward::Offer, online_reward::kMaxChoices> offers{{{"item", "ammo", "AMMO X30", "Handgun ammunition", "Common"},
                                                       {"perk", "speed", "SPEED", "Move faster", "Rare"},
                                                       {"supplies", "supplies", "50 SUPPLIES", "", ""}}};
    REQUIRE(ui.SetOffers(10, 1, 30, offers, 3));
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchRewards, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.ResolveReward(10, 1, 30, 0, true));
    oi::View view;
    view.epoch = 10; view.revision = 1; view.phase = oi::Phase::Shop; view.supplies = 5000;
    view.count = 2;
    view.rows[0] = {oi::Kind::BuyHeal, 0, true, "Heal 50%", "Saves the heal until you are alive and injured.", "", 1000};
    view.rows[1] = {oi::Kind::LeaveShop, 0, true, "LEAVE SHOP", "Continue"};
    REQUIRE(ui.ShowIntermission(10, 1, view));
    auto screen = ui.Build(nativemenu::ScreenId::MatchShop);
    CHECK(screen.health == Catch::Approx(0.62f));
    REQUIRE(screen.items[0].key == "offer/heal/heal");
    CHECK(screen.items[0].level == "YOU 62%");
    CHECK(screen.items[0].health.gain == Catch::Approx(0.38f));
    CHECK_FALSE(screen.items[0].locked);
    ui.SetHealth([&] { return healthbar::Reading(health, 1200); });  // the most known: points
    screen = ui.Build(nativemenu::ScreenId::MatchShop);
    CHECK(screen.healthMax == 1200);
    CHECK(screen.items[0].level == "YOU 744 / 1,200");
    health = 1.0f;
    screen = ui.Build(nativemenu::ScreenId::MatchShop);
    CHECK(screen.items[0].locked);
    CHECK(screen.items[0].level == "FULL HEALTH");
    CHECK(ui.Decide(nativemenu::ScreenId::MatchShop, 0).outcome == nativemenu::Outcome::Denied);
    CHECK_FALSE(ui.PendingIntermissionAction());
    health = 0.5f;
    ui.Build(nativemenu::ScreenId::MatchShop);
    CHECK(ui.Decide(nativemenu::ScreenId::MatchShop, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.PendingIntermissionAction());
    CHECK(ui.PendingIntermissionAction()->kind == oi::Kind::BuyHeal);
}

TEST_CASE("The chest cards: the newest first, three at most, each 3.5 s then a fade", "[qol]") {
    lootcard::Stack stack;
    for (int i = 0; i < 4; ++i) {
        lootcard::Card card;
        card.title = "CHEST " + std::to_string(i + 1);
        card.at = 10.0 + i;
        stack.Push(card);
    }
    REQUIRE(stack.Cards().size() == 3);
    CHECK(stack.Cards().front().title == "CHEST 4");
    CHECK(stack.Cards().back().title == "CHEST 2");
    const lootcard::Card& newest = stack.Cards().front();
    CHECK(lootcard::Alpha(newest, 13.0 + 3.0) == 1.0f);
    CHECK(lootcard::Alpha(newest, 13.0 + 3.75) == Catch::Approx(0.5f));
    CHECK(lootcard::Alpha(newest, 13.0 + 4.0) == 0.0f);
    CHECK(lootcard::In(newest, 13.0) == 0.0f);
    CHECK(lootcard::In(newest, 13.5) == 1.0f);
    stack.Drop(15.5);  // CHEST 2 came at 11: over at 15
    REQUIRE(stack.Cards().size() == 2);
    stack.Drop(17.0);
    CHECK(stack.Cards().empty());
    // A clock that went back (a new match's) drops what is left.
    lootcard::Card late;
    late.at = 50.0;
    stack.Push(late);
    stack.Drop(10.0);
    CHECK(stack.Cards().empty());
}

// BonesKel on Discord (2026-12-14): Fourth Survivor's kill refills get a card; one kill in four (Shotgun Rush's one in two)
// would push a chest's or a key's card away, so a refill takes the last refill's place.
TEST_CASE("The kill refill's card: one at a time, never pushing a chest or a key away", "[qol]") {
    lootcard::Stack stack;
    auto card = [](lootcard::Kind kind, const std::string& title, double at) {
        lootcard::Card c;
        c.kind = kind;
        c.title = title;
        c.at = at;
        return c;
    };
    stack.Push(card(lootcard::Kind::Chest, "CHEST 1", 10.0));
    stack.Push(card(lootcard::Kind::Refill, "FOURTH SURVIVOR", 10.5));
    stack.Push(card(lootcard::Kind::Key, "KEY FOUND", 11.0));
    stack.Push(card(lootcard::Kind::Refill, "FOURTH SURVIVOR", 11.5));
    stack.Push(card(lootcard::Kind::Refill, "FOURTH SURVIVOR", 12.0));
    REQUIRE(stack.Cards().size() == 3);
    CHECK(stack.Cards()[0].kind == lootcard::Kind::Refill);
    CHECK(stack.Cards()[0].at == 12.0);  // the newest refill's
    CHECK(stack.Cards()[1].title == "KEY FOUND");
    CHECK(stack.Cards()[2].title == "CHEST 1");
    // Other cards still stack as before.
    stack.Push(card(lootcard::Kind::Crate, "SUPPLY CRATE", 12.5));
    REQUIRE(stack.Cards().size() == 3);
    CHECK(stack.Cards()[0].title == "SUPPLY CRATE");
    CHECK(stack.Cards()[2].title == "KEY FOUND");
}

TEST_CASE("The chest card's words: keys left, counts, a build's gain", "[qol]") {
    CHECK(lootcard::KeysLeft(0) == "NO KEYS LEFT");
    CHECK(lootcard::KeysLeft(1) == "1 KEY LEFT");
    CHECK(lootcard::KeysLeft(3) == "3 KEYS LEFT");
    CHECK(lootcard::ChestNote(true, 1, "") == "KEY USED \xC2\xB7 1 KEY LEFT");
    CHECK(lootcard::ChestNote(false, 1, "") == "");
    CHECK(lootcard::ChestNote(false, 0, "FIDELITY CARD") == "FIDELITY CARD");
    CHECK(lootcard::ChestNote(true, 0, "FIDELITY CARD") == "FIDELITY CARD   KEY USED \xC2\xB7 NO KEYS LEFT");
    CHECK(lootcard::Count(30) == "x30");
    CHECK(lootcard::Count(1).empty());
    CHECK(lootcard::StatGain("DAMAGE", 0.05) == "DAMAGE +5%");
}

TEST_CASE("The HUD layout has the chest card at the top middle, under the line and above the boss bar", "[qol][hud]") {
    const hudlayout::Layout l = hudlayout::Defaults();
    CHECK(l.loot.on);
    CHECK(l.loot.anchor == hudlayout::Anchor::TopCenter);
    CHECK(l.loot.y == 58.0f);
    CHECK(l.loot.y < l.boss.y);
    std::vector<std::string> notes;
    const auto moved = hudlayout::Parse(nlohmann::json{{"modules", {{"loot", {{"y", 90}}}}}}, &notes);
    CHECK(moved.loot.y == 90.0f);
    CHECK(notes.empty());
}

TEST_CASE("A daily run's end says when the next one comes", "[qol]") {
    rm::RunSummary s;
    s.run_id = "run_daily";
    s.daily_date = "2026-12-14";
    s.daily_score = 48210;
    s.daily_best_before = 50000;
    runend::Inputs in;
    in.dailyNext = dailyclock::NextSentence(1797260760);
    const nativemenu::RunEnd e = runend::Build(s, in);
    bool found = false;
    for (const auto& chip : e.badges) {
        if (chip.title.rfind("DAILY RUN", 0) != 0) continue;
        found = true;
        CHECK(chip.sub == "Your best daily run: 50,000.  Next daily in 8H 54M.");
    }
    CHECK(found);
    // A day in a mod's outfit (the Daily Run with Modded Characters workshop's qp-credit): the mod and its makers too.
    in.dailyMod = "LEON DEFINITIVE EDITION";
    in.dailyModBy = "kreed, izacky";
    const nativemenu::RunEnd modded = runend::Build(s, in);
    found = false;
    for (std::size_t i = 0; i < modded.badges.size(); ++i) {
        if (modded.badges[i].title != "MOD   LEON DEFINITIVE EDITION") continue;
        found = true;
        CHECK(modded.badges[i].sub == "Made by kreed, izacky.");
        REQUIRE(i > 0);
        CHECK(modded.badges[i - 1].title.rfind("DAILY RUN", 0) == 0);  // beside the daily's own chip
    }
    CHECK(found);
    // Not a daily: no MOD chip.
    rm::RunSummary run = s;
    run.daily_date.clear();
    for (const auto& chip : runend::Build(run, in).badges) CHECK(chip.title.rfind("MOD", 0) != 0);
}
