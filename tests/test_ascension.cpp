// Ascension (rm/ascension.h; the user's Ascension Workshop, answered 2026-12-07, https://claude.ai/artifact/1ekgJvztxGBpNhNhN2qHPm,
// and on the desk 2026-12-08: "yeah make it 15"): levels after Uroboros Wesker, each adding a debuff and keeping those below
// it; one ladder for the profile, climbed only by a Marathon win at its top level; the level a run plays at, kept through a
// resume, in the profile file and in the run's record; never in a daily; +10% Credits a level.
#include <algorithm>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "rm/ascension.h"
#include "rm/daily.h"
#include "rm/profile.h"
#include "rm/receipt.h"
#include "rm/run_resume.h"
#include "rm/unlock_all.h"
#include "test_support.h"

using namespace rm;
using nlohmann::json;

namespace {

constexpr const char* kMaps = R"({"schema_version": 1, "maps": [
  {"id": "a0", "name": "Arena Zero", "stage": 0, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
  {"id": "a1", "name": "Arena One", "stage": 1, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
  {"id": "a2", "name": "Arena Two", "stage": 2, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
  {"id": "a3", "name": "Arena Three", "stage": 103, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
  {"id": "lair", "name": "Lair", "stage": 200, "points": [[0, 0, 0]], "boss": {"class": "uEm40", "name": "Beast", "hp": 5000}},
  {"id": "dome", "name": "Dome", "stage": 201, "points": [[0, 0, 0]], "boss": {"class": "uEm43", "name": "Giant", "hp": 8000}}]})";

// Five levels: Thin wallet (half the Naira), Slim pickings (two choices), Dear shop (+50%), Short on herbs (25%), Empty
// start. Level 1 opens with the Beast beaten; a Short win climbs, a Long one does not.
json AscensionSection() {
    return {{"enabled", true},
            {"unlock", "boss:uEm40"},
            {"levels", 5},
            {"climb_lengths", {"short"}},
            {"endless_climb_arenas", 12},
            {"credits_per_level", 0.10},
            {"score_per_level", 0.10},
            {"debuffs",
             {{{"id", "wallet"}, {"name", "Thin wallet"}, {"text", "Less Naira."}, {"supplies_mult", 0.5}},
              {{"id", "choices"}, {"name", "Slim pickings"}, {"text", "Two choices."}, {"choices", 2}},
              {{"id", "prices"}, {"name", "Dear shop"}, {"text", "Dearer."}, {"price_mult", 1.5}},
              {{"id", "heal"}, {"name", "Short on herbs"}, {"text", "Less heal."}, {"heal_fraction", 0.25}},
              {{"id", "broke"}, {"name", "Empty start"}, {"text", "No Naira."}}}}};
}

ContentSources Sources(const std::function<void(json&)>& edit = nullptr) {
    ContentSources src = test::EditFixture([&](json&, json&, json&, json&, json& economy) {
        economy["ladder"] = {
            {"enabled", true},
            {"lengths",
             {{{"id", "short"}, {"name", "Short"}, {"arenas", 3}, {"easy_boss", 200}, {"hard_boss", 201}},
              {{"id", "long"}, {"name", "Long"}, {"arenas", 4}, {"easy_boss", 200}, {"hard_boss", 201}}}}};
        economy["daily"] = {{"enabled", true},  {"fixed_character", false}, {"retries", false}, {"ladder", false},
                            {"lengths", {{"short", 1}}}, {"exclude", json::array()}, {"keep_days", 30}, {"fixed_perks", false}};
        economy["ascension"] = AscensionSection();
        if (edit) edit(economy["ascension"]);
    });
    src.maps = kMaps;
    return src;
}

// A profile with the Beast beaten and `open` levels open.
Profile Opened(int open) {
    Profile p;
    p.stats.bosses_beaten.insert("boss:uEm40");
    p.ascension.open = open;
    return p;
}

// Plays the active run to its end: regular arenas cleared at once, the boss killed; returns the summary.
RunSummary PlayRun(test::Harness& h, double& t) {
    while (true) {
        const int planned = h.rc.PlannedMapKey();
        const MapDef* m = h.rc.content().FindMapByStage(planned);
        if (m != nullptr && m->boss) {
            h.rc.SetMapStage(planned);
            REQUIRE(h.rc.BeginArena(t).ok());
            const auto spawns = h.rc.DirectorTick(t + 1.0, std::array<double, 3>{0, 0, 0});
            REQUIRE(spawns.size() == 1);
            h.rc.DirectorSpawned(spawns[0].ticket, "boss");
            KillEvent kill;
            kill.now = t + 2.0;
            kill.by_player = true;
            kill.enemy_id = "boss";
            REQUIRE(h.rc.OnEnemyKilled(kill).counted);
            REQUIRE(h.rc.CompleteArena(t + 30.0).ok());
        } else {
            h.rc.SetMapStage(-1);
            test::ClearArena(h.rc, t);
        }
        t += 100.0;
        REQUIRE(h.rc.ContinueToRewards().ok());
        if (h.rc.state().phase == Phase::RunComplete) break;
        REQUIRE(h.rc.ChooseReward(0).ok());
        REQUIRE(h.rc.LeaveShop().ok());
        REQUIRE(h.rc.ChooseRoute(0).ok());
    }
    const auto summary = h.rc.EndRun();
    REQUIRE(summary.ok());
    return summary.value();
}

bool OpensLevel(const RunSummary& s, int level) {
    return std::any_of(s.ladder_unlocks.begin(), s.ladder_unlocks.end(),
                       [&](const LadderUnlock& u) { return u.kind == LadderUnlock::Kind::Ascension && u.level == level; });
}

}  // namespace

TEST_CASE("the shipped Ascension: 15 levels in the user's order, opened by Uroboros Wesker, climbed by a Marathon win", "[run]") {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    const EconomyConfig::Ascension& asc = shipped.content->economy().ascension;
    CHECK(asc.enabled);
    CHECK(asc.Levels() == 15);  // "yeah make it 15"
    CHECK(asc.unlock == "boss:uEm82");
    CHECK(asc.climb_lengths == std::vector<std::string>{"marathon"});
    CHECK(asc.credits_per_level == Catch::Approx(0.10));
    CHECK(asc.score_per_level == Catch::Approx(0.10));
    std::vector<std::string> order;
    for (const auto& d : asc.debuffs) order.push_back(d.id);
    // The page's answers/order: Thin wallet, Short on herbs, Elites from the start, Dear shop, Hard hitters, Crowded, Slim
    // pickings, Higher threat, Thick hides, Enraged bosses, Cursed start, Marked arenas, Swift, Rusty locks, Empty start.
    CHECK(order == std::vector<std::string>{"wallet", "heal", "elites", "prices", "hits", "crowd", "choices", "threat", "hides",
                                            "bosses", "cursed", "breakins", "swift", "keys", "broke"});
    for (const auto& d : asc.debuffs) {
        INFO(d.id);
        CHECK_FALSE(d.name.empty());
        CHECK_FALSE(d.text.empty());
    }
}

TEST_CASE("a level plays with its debuff and every one below it", "[run]") {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    const EconomyConfig::Ascension& asc = shipped.content->economy().ascension;
    const AscensionMods zero = ResolveAscension(asc, 0);
    CHECK_FALSE(zero.any());
    CHECK(zero.supplies_mult == 1.0);
    CHECK(zero.heal_fraction < 0.0);
    CHECK(zero.reward_choices == 0);
    CHECK(zero.shop_rerolls == -1);

    const AscensionMods one = ResolveAscension(asc, 1);
    CHECK(one.level == 1);
    CHECK(one.supplies_mult == Catch::Approx(0.75));
    CHECK(one.heal_fraction < 0.0);  // Short on herbs is level 2's

    const AscensionMods seven = ResolveAscension(asc, 7);
    CHECK(seven.supplies_mult == Catch::Approx(0.75));
    CHECK(seven.heal_fraction == Catch::Approx(0.30));
    CHECK(seven.elites_from_start);
    CHECK(seven.price_mult == Catch::Approx(1.25));
    CHECK(seven.incoming_mult == Catch::Approx(1.20));
    CHECK(seven.budget_mult == Catch::Approx(1.25));
    CHECK(seven.alive_add == 2);
    CHECK(seven.reward_choices == 2);
    CHECK(seven.threat_add == 0);  // level 8's
    CHECK(seven.enemy_hp_mult == 1.0);

    const AscensionMods top = ResolveAscension(asc, 15);
    CHECK(top.threat_add == 1);
    CHECK(top.enemy_hp_mult == Catch::Approx(1.25));
    CHECK(top.boss_hp_mult == Catch::Approx(1.30));
    CHECK(top.boss_adds == 4);
    CHECK(top.boss_add_at == std::vector<double>{0.66, 0.33});
    CHECK(top.cursed_start);
    CHECK(top.break_in_from_arena == 2);
    CHECK(top.break_in_chance == Catch::Approx(0.60));
    CHECK(top.enemy_speed == Catch::Approx(1.15));
    CHECK(top.key_drop_mult == Catch::Approx(0.5));
    CHECK(top.empty_start);
    CHECK(top.shop_rerolls == -1);  // the bench's "only one reroll per shop" is in no level
    // Past the top: the top.
    CHECK(ResolveAscension(asc, 99).level == 15);
}

TEST_CASE("the content refuses a debuff it does not know, one twice, a number it does not read, a length not on the ladder", "[content]") {
    CHECK(Content::LoadFromStrings(Sources()).ok());
    const auto refused = [](const std::function<void(json&)>& edit) {
        const ContentLoadResult r = Content::LoadFromStrings(Sources(edit));
        for (const std::string& e : r.errors) UNSCOPED_INFO(e);
        return !r.ok();
    };
    CHECK(refused([](json& a) { a["debuffs"].push_back({{"id", "gravity"}, {"name", "G"}, {"text", "Heavy."}}); }));
    CHECK(refused([](json& a) { a["debuffs"].push_back({{"id", "wallet"}, {"name", "W"}, {"text", "Again."}}); }));
    CHECK(refused([](json& a) { a["debuffs"][0]["price_mult"] = 2.0; }));  // a wallet reads supplies_mult only
    CHECK(refused([](json& a) { a["climb_lengths"] = {"marathon"}; }));    // no such length on this ladder
    CHECK(refused([](json& a) { a["debuffs"] = json::array(); }));
}

TEST_CASE("Ascension opens with its boss beaten; the pick stays within what is open and follows the top", "[run]") {
    test::Harness h(test::Load(Sources()));
    h.rc.SetArenaPool({0, 1, 2, 103, 200, 201}, 0);
    CHECK(h.rc.AscensionLevels() == 5);
    CHECK(h.rc.AscensionOpen() == 0);
    CHECK(h.rc.AscensionPick() == 0);
    CHECK(h.rc.SetAscensionPick(1).code == ErrorCode::Locked);

    // A Short run beating the Beast opens level 1 (its end says so), and the next run plays at it.
    REQUIRE(h.rc.StartRun("alpha", 7, "", "short").ok());
    CHECK(h.rc.RunAscension() == 0);
    double t = 0.0;
    const RunSummary first = PlayRun(h, t);
    REQUIRE(first.completed);
    CHECK(first.ascension == 0);
    CHECK(OpensLevel(first, 1));
    CHECK(h.rc.AscensionOpen() == 1);
    CHECK(h.rc.AscensionPick() == 1);  // START RUN plays at the highest open
    CHECK(h.rc.SetAscensionPick(2).code == ErrorCode::Locked);
    REQUIRE(h.rc.SetAscensionPick(0).ok());
    CHECK(h.rc.AscensionPick() == 0);
    REQUIRE(h.rc.SetAscensionPick(1).ok());
    CHECK(h.rc.profile().ascension.pick == -1);  // the highest is kept as "the highest"
}

TEST_CASE("a climbing win at the top level opens the next; a lower level, another length or a fall does not", "[run]") {
    test::Harness h(test::Load(Sources()), Opened(1));
    h.rc.SetArenaPool({0, 1, 2, 103, 200, 201}, 0);
    REQUIRE(h.rc.AscensionPick() == 1);
    double t = 0.0;

    // Short at level 1, the top: level 2 opens, alpha has won level 1.
    REQUIRE(h.rc.StartRun("alpha", 11, "", "short").ok());
    CHECK(h.rc.RunAscension() == 1);
    CHECK(h.rc.AscensionClimbRun());
    const RunSummary won = PlayRun(h, t);
    REQUIRE(won.completed);
    CHECK(won.ascension == 1);
    CHECK(won.ascension_opened == 2);
    CHECK(OpensLevel(won, 2));
    CHECK(h.rc.AscensionOpen() == 2);
    CHECK(h.rc.AscensionWon("alpha") == 1);
    CHECK(h.rc.AscensionWon("beta") == 0);
    CHECK(h.rc.AscensionPick() == 2);

    // Short at level 1 again (below the top): won, nothing opens.
    REQUIRE(h.rc.SetAscensionPick(1).ok());
    REQUIRE(h.rc.StartRun("beta", 12, "", "short").ok());
    const RunSummary lower = PlayRun(h, t);
    REQUIRE(lower.completed);
    CHECK(lower.ascension_opened == 0);
    CHECK_FALSE(OpensLevel(lower, 3));
    CHECK(h.rc.AscensionOpen() == 2);
    CHECK(h.rc.AscensionWon("beta") == 1);  // beta's tile shows the level it won

    // Long at the top: not a climbing length.
    REQUIRE(h.rc.SetAscensionPick(2).ok());
    REQUIRE(h.rc.StartRun("alpha", 13, "", "long").ok());
    CHECK_FALSE(h.rc.AscensionClimbRun());
    const RunSummary other = PlayRun(h, t);
    REQUIRE(other.completed);
    CHECK(other.ascension == 2);
    CHECK(other.ascension_opened == 0);
    CHECK(h.rc.AscensionOpen() == 2);
    CHECK(h.rc.AscensionWon("alpha") == 1);

    // A fall at the top: nothing opens, nothing is lost.
    REQUIRE(h.rc.StartRun("alpha", 14, "", "short").ok());
    h.rc.SetMapStage(-1);  // the last run ended on its boss's stage
    test::ClearArena(h.rc, t + 1000.0);
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    h.rc.SetMapStage(-1);
    REQUIRE(h.rc.BeginArena(t + 1100.0).ok());
    REQUIRE(h.rc.OnPlayerDied(t + 1110.0).ok());
    const auto fell = h.rc.EndRun();
    REQUIRE(fell.ok());
    CHECK_FALSE(fell.value().completed);
    CHECK(fell.value().ascension == 2);
    CHECK(fell.value().ascension_opened == 0);
    CHECK(h.rc.AscensionOpen() == 2);
}

TEST_CASE("a run at a level: less Naira, two choices, a dearer shop, a smaller heal, no starting Naira, more Credits", "[run]") {
    double t = 0.0;
    // The same run at level 0 and at level 1 (Thin wallet: half the Naira; +10% Credits).
    test::Harness plain(test::Load(Sources()), Opened(5));
    test::Harness thin(test::Load(Sources()), Opened(5));
    plain.rc.SetArenaPool({0, 1, 2, 103, 200, 201}, 0);
    thin.rc.SetArenaPool({0, 1, 2, 103, 200, 201}, 0);
    REQUIRE(plain.rc.SetAscensionPick(0).ok());
    REQUIRE(thin.rc.SetAscensionPick(1).ok());
    REQUIRE(plain.rc.StartRun("alpha", 21, "", "long").ok());
    REQUIRE(thin.rc.StartRun("alpha", 21, "", "long").ok());
    const std::int64_t plainStart = plain.rc.state().supplies.balance();
    const std::int64_t thinStart = thin.rc.state().supplies.balance();
    CHECK(plainStart == thinStart);  // Empty start is level 5's
    test::ClearArena(plain.rc, 0.0);
    test::ClearArena(thin.rc, 0.0);
    const std::int64_t plainEarned = plain.rc.state().supplies.balance() - plainStart;
    const std::int64_t thinEarned = thin.rc.state().supplies.balance() - thinStart;
    CHECK(plainEarned > 0);
    // Half, each kill's pay rounded on its own.
    CHECK(static_cast<double>(thinEarned) == Catch::Approx(static_cast<double>(plainEarned) * 0.5).margin(3.0));
    for (test::Harness* h : {&plain, &thin}) {
        REQUIRE(h->rc.ContinueToRewards().ok());
        REQUIRE(h->rc.ChooseReward(0).ok());
        REQUIRE(h->rc.LeaveShop().ok());
        REQUIRE(h->rc.ChooseRoute(0).ok());
    }
    const RunSummary plainEnd = PlayRun(plain, t);
    const RunSummary thinEnd = PlayRun(thin, t);
    REQUIRE(plainEnd.completed);
    REQUIRE(thinEnd.completed);
    CHECK(thinEnd.credits_banked > plainEnd.credits_banked);
    CHECK(static_cast<double>(thinEnd.credits_banked) == Catch::Approx(static_cast<double>(plainEnd.credits_banked) * 1.1).margin(4.0));
    CHECK(thin.rc.AscensionCreditsMult(15) == Catch::Approx(2.5));

    // Level 4: two reward choices, the shop 50% dearer, its heal 25%.
    test::Harness four(test::Load(Sources()), Opened(5));
    test::Harness zero(test::Load(Sources()), Opened(5));
    four.rc.SetArenaPool({0, 1, 2, 103, 200, 201}, 0);
    zero.rc.SetArenaPool({0, 1, 2, 103, 200, 201}, 0);
    REQUIRE(four.rc.SetAscensionPick(4).ok());
    REQUIRE(zero.rc.SetAscensionPick(0).ok());
    REQUIRE(four.rc.StartRun("alpha", 31, "", "long").ok());
    REQUIRE(zero.rc.StartRun("alpha", 31, "", "long").ok());
    CHECK(four.rc.RunAscension() == 4);
    test::ClearArena(four.rc, 0.0);
    test::ClearArena(zero.rc, 0.0);
    REQUIRE(four.rc.ContinueToRewards().ok());
    REQUIRE(zero.rc.ContinueToRewards().ok());
    CHECK(four.rc.RewardOffer().size() == 2);
    CHECK(zero.rc.RewardOffer().size() == 3);
    REQUIRE(four.rc.ChooseReward(0).ok());
    REQUIRE(zero.rc.ChooseReward(0).ok());
    const auto heal = [](const RunController& rc) -> const ShopOffer* {
        for (const ShopOffer& o : rc.ShopOffers()) {
            if (o.kind == ShopOfferKind::Heal) return &o;
        }
        return nullptr;
    };
    const ShopOffer* fourHeal = heal(four.rc);
    const ShopOffer* zeroHeal = heal(zero.rc);
    REQUIRE(fourHeal != nullptr);
    REQUIRE(zeroHeal != nullptr);
    CHECK(zeroHeal->heal_fraction == Catch::Approx(0.5));
    CHECK(fourHeal->heal_fraction == Catch::Approx(0.25));
    CHECK(fourHeal->price == 30);  // 20, 50% dearer
    CHECK(zeroHeal->price == 20);
    if (zero.rc.ShopRestockPrice() > 0) CHECK(four.rc.ShopRestockPrice() > zero.rc.ShopRestockPrice());

    // Level 5: Empty start.
    test::Harness broke(test::Load(Sources()), Opened(5));
    broke.rc.SetArenaPool({0, 1, 2, 103, 200, 201}, 0);
    REQUIRE(broke.rc.StartRun("alpha", 41, "", "long").ok());
    CHECK(broke.rc.RunAscension() == 5);
    CHECK(broke.rc.state().supplies.balance() == 0);
}

TEST_CASE("no level in a daily; a run's level is kept through a resume, in the profile file and in its record", "[run][persistence]") {
    test::Harness h(test::Load(Sources()), Opened(3));
    h.rc.SetArenaPool({0, 1, 2, 103, 200, 201}, 0);
    const std::string day = DailyDate(1796042096);
    REQUIRE(h.rc.StartDailyRun(day, "alpha").ok());
    CHECK(h.rc.RunAscension() == 0);
    CHECK_FALSE(h.rc.AscensionClimbRun());
    REQUIRE(h.rc.AbandonRun(1.0).ok());
    REQUIRE(h.rc.EndRun().ok());

    REQUIRE(h.rc.SetAscensionPick(2).ok());
    REQUIRE(h.rc.StartRun("alpha", 51, "", "short").ok());
    CHECK(h.rc.RunAscension() == 2);
    RunState back;
    REQUIRE(ParseRunResume(SerializeRunResume(h.rc.state()), back).ok());
    CHECK(back.ascension == 2);

    Profile p = h.rc.profile();
    p.ascension.won["alpha"] = 3;
    const auto parsed = ParseProfile(SerializeProfile(p));
    REQUIRE(parsed.ok());
    CHECK(parsed.value().profile.ascension == p.ascension);
    CHECK(parsed.value().profile.ascension.open == 3);
    CHECK(parsed.value().profile.ascension.pick == 2);
    // A profile from before 0.3.7: nothing open.
    const auto old = ParseProfile(SerializeProfile(Profile{}));
    REQUIRE(old.ok());
    CHECK(old.value().profile.ascension == AscensionRecord{});

    RunSummary s;
    s.run_id = "r1";
    s.character_id = "alpha";
    s.ascension = 7;
    const RunReceipt r = MakeReceipt(s, ReceiptContext{"0.3.7", false}, 1, false, false);
    CHECK(r.ascension == 7);
    const auto parsedReceipt = ParseReceipt(SerializeReceipt(r));
    REQUIRE(parsedReceipt.has_value());
    CHECK(parsedReceipt->ascension == 7);
    // A record from before 0.3.7 carries none: level 0.
    json j = json::parse(SerializeReceipt(r));
    j.erase("ascension");
    const auto oldReceipt = ParseReceipt(j.dump());
    REQUIRE(oldReceipt.has_value());
    CHECK(oldReceipt->ascension == 0);
}

TEST_CASE("the unlocked package opens every level and starts its runs at OFF", "[run]") {
    const auto content = test::Load(Sources());
    Profile p;
    UnlockEverything(p, *content);
    CHECK(p.ascension.open == 5);
    test::Harness h(content, p);
    CHECK(h.rc.AscensionOpen() == 5);
    CHECK(h.rc.AscensionPick() == 0);  // not the hardest by default: the player steps it up on RUN LENGTH
    REQUIRE(h.rc.SetAscensionPick(5).ok());
    CHECK(h.rc.AscensionPick() == 5);
    // A pick already made stays.
    Profile picked;
    picked.ascension.pick = 3;
    UnlockEverything(picked, *content);
    CHECK(picked.ascension.pick == 3);
}

TEST_CASE("Enraged bosses: as the boss falls past its shares it calls in the last arena's enemy, each share once", "[run]") {
    // One level: Enraged bosses, three adds at half health. uEm10 travels (a run_rosters guest from Arena Zero).
    ContentSources src = test::EditFixture([&](json&, json&, json&, json&, json& economy) {
        economy["ladder"] = {
            {"enabled", true},
            {"lengths", {{{"id", "short"}, {"name", "Short"}, {"arenas", 3}, {"easy_boss", 200}, {"hard_boss", 201}}}}};
        if (!economy.contains("run_rosters")) economy["run_rosters"] = {{"enabled", false}};
        economy["run_rosters"]["guests"] = {{"uEm10", 0}};
        json asc = AscensionSection();
        asc["levels"] = 1;
        asc["debuffs"] = json::array({{{"id", "bosses"}, {"name", "Enraged bosses"}, {"text", "Angrier."}, {"hp_mult", 1.3},
                                       {"adds", 3}, {"add_at", {0.5}}}});
        economy["ascension"] = asc;
    });
    src.maps = kMaps;
    test::Harness h(test::Load(src), Opened(1));
    h.rc.SetArenaPool({0, 1, 2, 103, 200, 201}, 0);
    REQUIRE(h.rc.StartRun("alpha", 31, "", "short").ok());
    REQUIRE(h.rc.RunAscension() == 1);
    CHECK(h.rc.Ascension().boss_adds == 3);
    CHECK_FALSE(h.rc.EnragedBossAdd().has_value());  // no regular arena played yet

    double t = 0.0;
    int unit = 0;
    while (true) {
        const int planned = h.rc.PlannedMapKey();
        const MapDef* m = h.rc.content().FindMapByStage(planned);
        REQUIRE(m != nullptr);
        if (m->boss) break;
        // A regular arena on its own map, through the director, so its result names the map.
        h.rc.SetMapStage(planned);
        REQUIRE(h.rc.BeginArena(t).ok());
        for (double now = t + 1.0; !h.rc.IsArenaComplete() && now < t + 400.0; now += 1.0) {
            for (const SpawnRequest& r : h.rc.DirectorTick(now, std::nullopt)) {
                const std::string id = "u" + std::to_string(++unit);
                h.rc.DirectorSpawned(r.ticket, id);
                KillEvent k;
                k.now = now;
                k.by_player = true;
                k.enemy_id = id;
                h.rc.OnEnemyKilled(k);
            }
        }
        REQUIRE(h.rc.CompleteArena(t + 400.0).ok());
        t += 500.0;
        REQUIRE(h.rc.ContinueToRewards().ok());
        REQUIRE(h.rc.ChooseReward(0).ok());
        REQUIRE(h.rc.LeaveShop().ok());
        REQUIRE(h.rc.ChooseRoute(0).ok());
    }
    const std::optional<MapEnemy> add = h.rc.EnragedBossAdd();
    REQUIRE(add.has_value());
    CHECK(add->unit_class == "uEm10");
    CHECK(add->home == 0);  // its travelling entry, so it loads on the boss's stage

    const int boss = h.rc.PlannedMapKey();
    h.rc.SetMapStage(boss);
    REQUIRE(h.rc.BeginArena(t).ok());
    const auto spawns = h.rc.DirectorTick(t + 1.0, std::array<double, 3>{0, 0, 0});
    REQUIRE(spawns.size() == 1);
    h.rc.DirectorSpawned(spawns[0].ticket, "boss");
    CHECK(h.rc.EnragedBossHealth(0.8, t + 2.0) == 0);  // above its share
    CHECK(h.rc.EnragedBossHealth(0.45, t + 3.0) == 3);  // past half: three come
    CHECK(h.rc.EnragedBossHealth(0.30, t + 4.0) == 0);  // once
    int called = 0;
    for (double now = t + 4.0; now < t + 60.0; now += 1.0) {
        for (const SpawnRequest& r : h.rc.DirectorTick(now, std::array<double, 3>{0, 0, 0})) {
            if (r.unit_class == "uEm10") ++called;
            h.rc.DirectorSpawned(r.ticket, "a" + std::to_string(++unit));
        }
    }
    CHECK(called == 3);
}
