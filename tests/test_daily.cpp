// The daily run (rm/daily.h; the user's pick on the Content Roadmap, 2026-11-30: "one seed a day for everyone, its
// character and route fixed, your best score kept"): the day and its seed, the plan the seed draws, one attempt a day,
// the day's record and the best, the ladder left alone, solo only, kept across a resume and in the profile file.
#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "rm/daily.h"
#include "rm/profile.h"
#include "rm/receipt.h"
#include "test_support.h"

using namespace rm;

namespace {

constexpr const char* kMaps = R"({"schema_version": 1, "maps": [
  {"id": "a0", "name": "Arena Zero", "stage": 0, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
  {"id": "a1", "name": "Arena One", "stage": 1, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
  {"id": "a2", "name": "Arena Two", "stage": 2, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
  {"id": "a3", "name": "Arena Three", "stage": 103, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
  {"id": "lair", "name": "Lair", "stage": 200, "points": [[0, 0, 0]], "boss": {"class": "uEm40", "name": "Beast", "hp": 5000}},
  {"id": "dome", "name": "Dome", "stage": 201, "points": [[0, 0, 0]], "boss": {"class": "uEm43", "name": "Giant", "hp": 8000}}]})";

struct Options {
    bool fixed = true;
    bool fixed_perks = false;
    bool retries = false;
    bool ladder = false;
    int keep_days = 30;
    std::vector<std::string> exclude;
    std::string mods_from;  // "": the mods' outfits never drawn
};

// The ladder of test_ladder (short: 3 arenas, the Beast, then the Beast or the Giant; long: 4, opened by short's hard
// boss) with a daily drawing either length; alpha and beta are open, gamma is locked, delta disabled. Alpha also has a
// mod's outfit, which a day draws only from mods_from on.
ContentSources DailySources(const Options& o = {}) {
    ContentSources src = test::EditFixture([&](nlohmann::json&, nlohmann::json&, nlohmann::json& characters, nlohmann::json&,
                                               nlohmann::json& economy) {
        for (auto& c : characters["characters"]) {
            if (c["id"] == "alpha") {
                c["skins"] = nlohmann::json::array(
                    {{{"id", "alpha_plain"}, {"name", "Plain"}, {"costume_index", 0}},
                     {{"id", "alpha_mod"},
                      {"name", "Modded"},
                      {"costume_index", 0},
                      {"mod", {{"name", "A Mod"}, {"url", "https://www.nexusmods.com/residentevil5/mods/1"},
                               {"files", {{{"name", "a.arc"}, {"sizes", {1}}}}}}}}});
            }
        }
        economy["ladder"] = {
            {"enabled", true},
            {"lengths",
             {{{"id", "short"}, {"name", "Short"}, {"arenas", 3}, {"easy_boss", 200}, {"hard_boss", 201}},
              {{"id", "long"}, {"name", "Long"}, {"arenas", 4}, {"easy_boss", 200}, {"hard_boss", 201}, {"unlocked_by", "short:hard"}}}}};
        economy["daily"] = {{"enabled", true},       {"fixed_character", o.fixed}, {"retries", o.retries},
                            {"ladder", o.ladder},    {"lengths", {{"short", 1}, {"long", 1}}},
                            {"exclude", o.exclude},  {"keep_days", o.keep_days}, {"fixed_perks", o.fixed_perks}};
        if (!o.mods_from.empty()) economy["daily"]["mods_from"] = o.mods_from;
    });
    src.maps = kMaps;
    return src;
}

// The first day from 2026-11-30 on whose plan `pick` accepts.
std::string DayWhere(const RunController& rc, const std::function<bool(const DailyPlan&)>& pick) {
    for (std::int64_t day = 0; day < 4000; ++day) {
        const std::string date = DailyDate(1796042096 + day * 86400);
        if (pick(rc.Daily(date))) return date;
    }
    FAIL("no day found");
    return {};
}

// Plays the active run to its end: regular arenas cleared at once, the boss killed; returns the summary.
RunSummary PlayDaily(test::Harness& h, double& t) {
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

}  // namespace

TEST_CASE("the daily run's day is the UTC date, its seed the same everywhere", "[daily]") {
    CHECK(DailyDate(0) == "1970-01-01");
    CHECK(DailyDate(-1) == "1969-12-31");
    CHECK(DailyDate(951782400) == "2000-02-29");
    CHECK(DailyDate(1709251199) == "2024-02-29");
    CHECK(DailyDate(1796042096) == "2026-11-30");
    CHECK(DailyDate(1798761599) == "2026-12-31");
    CHECK(DailyDate(1798761600) == "2027-01-01");
    CHECK(ValidDailyDate("2026-11-30"));
    CHECK(ValidDailyDate("2028-02-29"));
    CHECK_FALSE(ValidDailyDate("2026-02-29"));
    CHECK_FALSE(ValidDailyDate("2026-13-01"));
    CHECK_FALSE(ValidDailyDate("2026-11-31"));
    CHECK_FALSE(ValidDailyDate("2026-1-01"));
    CHECK_FALSE(ValidDailyDate("1969-12-31"));
    CHECK_FALSE(ValidDailyDate("2026/11/30"));
    // Pinned: a day's seed must never change between versions (players compare the same day).
    CHECK(DailySeed("2026-11-30") == 0xbc93d80769b032bdull);
    CHECK(DailySeed("2026-12-01") == 0x5403136cde1a2252ull);
    CHECK(DailyLabel("2026-11-30") == "30 NOV 2026");
    CHECK(DailyLabel("2027-01-05") == "5 JAN 2027");
    CHECK(DailyLabel("nonsense") == "nonsense");
}

TEST_CASE("a day draws the same character, outfit and length on every machine, never a mod's or a disabled one", "[daily]") {
    const auto content = test::Load(DailySources());
    const DailyPlan a = PlanDaily(*content, "2026-11-30");
    const DailyPlan b = PlanDaily(*content, "2026-11-30");
    REQUIRE(a.valid());
    CHECK(a.seed == DailySeed("2026-11-30"));
    CHECK(a.character_id == b.character_id);
    CHECK(a.skin_id == b.skin_id);
    CHECK(a.length_id == b.length_id);
    CHECK_FALSE(PlanDaily(*content, "2026-02-30").valid());
    std::set<std::string> who, outfits, lengths;
    for (std::int64_t day = 0; day < 400; ++day) {
        const DailyPlan p = PlanDaily(*content, DailyDate(1796042096 + day * 86400));
        REQUIRE(p.valid());
        who.insert(p.character_id);
        outfits.insert(p.skin_id);
        lengths.insert(p.length_id);
    }
    // Locked gamma too (everyone gets the same); disabled delta and alpha's mod outfit never.
    CHECK(who == std::set<std::string>{"alpha", "beta", "gamma"});
    CHECK(outfits.count("alpha_plain") == 1);
    CHECK(outfits.count("alpha_mod") == 0);
    CHECK(lengths == std::set<std::string>{"long", "short"});

    Options o;
    o.exclude = {"gamma", "alpha_plain"};  // alpha keeps only its mod's outfit: alpha goes too
    const auto excluded = test::Load(DailySources(o));
    for (std::int64_t day = 0; day < 100; ++day) {
        CHECK(PlanDaily(*excluded, DailyDate(1796042096 + day * 86400)).character_id == "beta");
    }
}

TEST_CASE("from mods_from on a day draws the mods' outfits too; the days before draw as they did", "[daily]") {
    // The Daily Run with Modded Characters workshop (2026-12-27): "pool=all" from the day the version ships, "odds=even".
    const auto before = test::Load(DailySources());
    Options o;
    o.mods_from = "2027-01-01";
    const auto content = test::Load(DailySources(o));
    CHECK_FALSE(DailyDrawsMods(*content, "2026-12-31"));
    CHECK(DailyDrawsMods(*content, "2027-01-01"));
    CHECK(DailyDrawsMods(*content, "2027-06-30"));
    CHECK_FALSE(DailyDrawsMods(*content, "nonsense"));
    CHECK_FALSE(DailyDrawsMods(*before, "2027-06-30"));
    std::set<std::string> outfits;
    int alpha = 0, days = 0;
    for (std::int64_t day = 0; day < 600; ++day) {
        const std::string date = DailyDate(1796042096 + day * 86400);
        INFO(date);
        const DailyPlan was = PlanDaily(*before, date);
        const DailyPlan now = PlanDaily(*content, date);
        REQUIRE(now.valid());
        // The same on every machine.
        CHECK(PlanDaily(*content, date).skin_id == now.skin_id);
        if (date < o.mods_from) {
            // The days before: exactly what they drew without mods_from (YOUR DAYS, the boards and a resumed run keep them).
            CHECK(now.character_id == was.character_id);
            CHECK(now.skin_id == was.skin_id);
            CHECK(now.length_id == was.length_id);
            CHECK(now.partner_character_id == was.partner_character_id);
            CHECK(now.partner_skin_id == was.partner_skin_id);
            CHECK(now.skin_id != "alpha_mod");
            CHECK(now.partner_skin_id != "alpha_mod");
            continue;
        }
        ++days;
        outfits.insert(now.skin_id);
        if (now.character_id == "alpha") ++alpha;
        // The character first, from the same characters as before (alpha had a game outfit): the same one.
        CHECK(now.character_id == was.character_id);
    }
    CHECK(outfits.count("alpha_mod") == 1);
    CHECK(outfits.count("alpha_plain") == 1);
    // A character as likely as another, its outfits or not (alpha, beta, gamma: a third each).
    CHECK(alpha > days / 5);
    CHECK(alpha < days / 2);
    // A mod's outfit drawn by the day plays as the day's run, its mod here or not (worn in its costume slot's own model).
    test::Harness h(test::Load(DailySources(o)));
    h.rc.SetArenaPool({0, 1, 2, 103, 200, 201}, 0);
    const std::string day = DayWhere(h.rc, [](const DailyPlan& p) { return p.skin_id == "alpha_mod"; });
    CHECK(day >= o.mods_from);
    REQUIRE(h.rc.StartDailyRun(day).ok());
    CHECK(h.rc.state().character_id == "alpha");
    CHECK(h.rc.state().skin_id == "alpha_mod");
    const DailyRecord* record = h.rc.profile().DailyFor(day);
    REQUIRE(record != nullptr);
    CHECK(record->skin_id == "alpha_mod");
    // mods_from must be a day.
    ContentSources src = DailySources();
    nlohmann::json eco = nlohmann::json::parse(src.economy);
    eco["daily"]["mods_from"] = "2027-13-01";
    src.economy = eco.dump();
    CHECK_FALSE(Content::LoadFromStrings(src).ok());
    eco["daily"]["mods_from"] = 20270101;
    src.economy = eco.dump();
    CHECK_FALSE(Content::LoadFromStrings(src).ok());
    eco["daily"]["mods_from"] = "";  // as if it were not there: never a mod's
    src.economy = eco.dump();
    const ContentLoadResult never = Content::LoadFromStrings(src);
    REQUIRE(never.ok());
    CHECK_FALSE(DailyDrawsMods(*never.content, "2030-01-01"));
}

TEST_CASE("DAILY FOR TWO's partner never shares the day's costume slot once the mods are drawn", "[daily][daily-two]") {
    // A mod's outfit takes its slot's file: the day's and the partner's would wear one model (the workshop's "online=same").
    // Beta's own outfit stands in alpha_plain's slot here, as Claire's Degeneration stands in Sheva's.
    Options o;
    o.mods_from = "2026-11-30";
    ContentSources src = DailySources(o);
    nlohmann::json chars = nlohmann::json::parse(src.characters);
    for (auto& c : chars["characters"]) {
        if (c["id"] == "beta") {
            c["skins"] = nlohmann::json::array(
                {{{"id", "beta_mod"},
                  {"name", "Beta Mod"},
                  {"costume_index", 0},
                  {"mod", {{"name", "B Mod"}, {"url", "https://www.nexusmods.com/residentevil5/mods/2"},
                           {"files", {{{"name", "b.arc"}, {"sizes", {2}}}}}}}},
                 {{"id", "beta_plain"}, {"name", "Plain"}, {"costume_index", 7}}});
        }
    }
    src.characters = chars.dump();
    const auto content = test::Load(src);
    const auto slotOf = [&](const std::string& who, const std::string& skin) {
        const CharacterDef* c = content->FindCharacter(who);
        REQUIRE(c != nullptr);
        const SkinDef* s = FindSkin(*c, skin);
        REQUIRE(s != nullptr);
        return s->costume_index >= 0 ? s->costume_index : c->costume_index;
    };
    int apart = 0;
    for (std::int64_t day = 0; day < 400; ++day) {
        const DailyPlan plan = PlanDaily(*content, DailyDate(1796042096 + day * 86400));
        REQUIRE(plan.has_partner());
        CHECK(slotOf(plan.character_id, plan.skin_id) != slotOf(plan.partner_character_id, plan.partner_skin_id));
        if (plan.character_id == "alpha" && plan.partner_character_id == "beta") {
            ++apart;
            CHECK(plan.partner_skin_id == "beta_plain");
        }
    }
    CHECK(apart > 0);
}

TEST_CASE("the content checks the daily's lengths and that it has someone to draw", "[daily]") {
    ContentSources src = DailySources();
    nlohmann::json eco = nlohmann::json::parse(src.economy);
    eco["daily"]["lengths"] = {{"short", 1}, {"endless", 1}};
    src.economy = eco.dump();
    CHECK_FALSE(Content::LoadFromStrings(src).ok());
    eco["daily"]["lengths"] = {{"short", 1}};
    eco["daily"]["exclude"] = {"alpha", "beta", "gamma"};
    src.economy = eco.dump();
    CHECK_FALSE(Content::LoadFromStrings(src).ok());
    // Without the ladder the content loads (other tests turn it off) and no day can be drawn.
    eco["daily"]["exclude"] = nlohmann::json::array();
    eco["ladder"]["enabled"] = false;
    src.economy = eco.dump();
    const ContentLoadResult noLadder = Content::LoadFromStrings(src);
    REQUIRE(noLadder.ok());
    CHECK_FALSE(PlanDaily(*noLadder.content, "2026-11-30").valid());
    // The shipped configs carry a daily that loads.
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : shipped.errors) UNSCOPED_INFO(e);
    REQUIRE(shipped.ok());
    CHECK(shipped.content->economy().daily.enabled);
    CHECK(PlanDaily(*shipped.content, "2026-11-30").valid());
}

TEST_CASE("the daily run plays the day's character and length, open or not, once a day", "[daily]") {
    test::Harness h(test::Load(DailySources()));
    h.rc.SetArenaPool({0, 1, 2, 103, 200, 201}, 0);
    const std::string day = DayWhere(h.rc, [](const DailyPlan& p) { return p.character_id == "gamma" && p.length_id == "long"; });
    const DailyPlan plan = h.rc.Daily(day);
    CHECK(h.rc.StartRun("gamma", 1).code == ErrorCode::Locked);
    CHECK(h.rc.StartRun("alpha", 1, "", "long").code == ErrorCode::Locked);
    REQUIRE(h.rc.DailyOpen(day));
    // Another character is refused while the day fixes who.
    CHECK(h.rc.StartDailyRun(day, "alpha").code == ErrorCode::NotEligible);
    REQUIRE(h.rc.StartDailyRun(day).ok());
    CHECK(h.rc.DailyRun());
    CHECK(h.rc.state().daily_date == day);
    CHECK(h.rc.state().seed == plan.seed);
    CHECK(h.rc.state().character_id == "gamma");
    CHECK(h.rc.state().length_id == "long");
    CHECK(h.rc.state().arena_count == 4);
    // The run map offers every boss of each tier, whatever this profile beat, and no finale.
    const RunMap& map = h.rc.state().run_map;
    REQUIRE(map.layers.size() == 4);
    std::set<int> last;
    for (const auto& node : map.layers.back()) last.insert(node.map_key);
    CHECK(last == std::set<int>{200, 201});
    // Solo only.
    CHECK(h.rc.AddSeat("beta", "").code == ErrorCode::NotEligible);
    // The attempt counts at once.
    const DailyRecord* record = h.rc.profile().DailyFor(day);
    REQUIRE(record != nullptr);
    CHECK(record->attempts == 1);
    CHECK_FALSE(record->finished);
    CHECK(record->character_id == "gamma");

    double t = 0.0;
    const RunSummary s = PlayDaily(h, t);
    CHECK(s.completed);
    CHECK(s.daily_date == day);
    CHECK(s.daily_score > 0);
    CHECK(s.daily_day_best_before == 0);
    CHECK(s.daily_best_before == 0);
    // The boss counts as beaten; the ladder opens nothing.
    CHECK(h.rc.profile().stats.bosses_beaten.count("boss:uEm40") == 1);
    CHECK(h.rc.profile().stats.bosses_beaten.count("short:easy") == 0);
    CHECK(h.rc.profile().stats.bosses_beaten.count("long:easy") == 0);
    CHECK(s.ladder_unlocks.empty());
    record = h.rc.profile().DailyFor(day);
    REQUIRE(record != nullptr);
    CHECK(record->finished);
    CHECK(record->completed);
    CHECK(record->score == s.daily_score);
    CHECK(record->arenas_cleared == 4);
    REQUIRE(h.rc.profile().daily_best.has_value());
    CHECK(h.rc.profile().daily_best->date == day);
    CHECK(h.rc.profile().daily_best->score == s.daily_score);
    // Once a day.
    CHECK_FALSE(h.rc.DailyOpen(day));
    CHECK(h.rc.StartDailyRun(day).code == ErrorCode::NotEligible);
    // Gamma is still locked outside the daily.
    CHECK(h.rc.StartRun("gamma", 2).code == ErrorCode::Locked);
}

TEST_CASE("with the daily's ladder on, its boss wins open the ladder as a run's do", "[daily]") {
    Options o;
    o.ladder = true;
    test::Harness h(test::Load(DailySources(o)));
    h.rc.SetArenaPool({0, 1, 2, 103, 200, 201}, 0);
    const std::string day = DayWhere(h.rc, [](const DailyPlan& p) { return p.length_id == "short" && p.character_id != "gamma"; });
    REQUIRE(h.rc.StartDailyRun(day).ok());
    double t = 0.0;
    (void)PlayDaily(h, t);
    CHECK(h.rc.profile().stats.bosses_beaten.count("short:easy") == 1);
}

TEST_CASE("with retries the day can be played again; its best attempt is the day's record", "[daily]") {
    Options o;
    o.retries = true;
    test::Harness h(test::Load(DailySources(o)));
    h.rc.SetArenaPool({0, 1, 2, 103, 200, 201}, 0);
    const std::string day = DayWhere(h.rc, [](const DailyPlan& p) { return p.length_id == "short"; });
    REQUIRE(h.rc.StartDailyRun(day).ok());
    double t = 0.0;
    const RunSummary first = PlayDaily(h, t);
    REQUIRE(first.daily_score > 0);
    REQUIRE(h.rc.DailyOpen(day));
    // The second attempt dies in its first arena with nothing scored: the first stays the day's.
    REQUIRE(h.rc.StartDailyRun(day).ok());
    REQUIRE(h.rc.BeginArena(t).ok());
    REQUIRE(h.rc.OnPlayerDied(t + 1.0).ok());
    const auto second = h.rc.EndRun();
    REQUIRE(second.ok());
    CHECK(second.value().daily_score < first.daily_score);
    CHECK(second.value().daily_day_best_before == first.daily_score);
    CHECK(second.value().daily_best_before == first.daily_score);
    const DailyRecord* record = h.rc.profile().DailyFor(day);
    REQUIRE(record != nullptr);
    CHECK(record->attempts == 2);
    CHECK(record->score == first.daily_score);
    CHECK(record->completed);
    CHECK(h.rc.profile().daily_best->score == first.daily_score);
}

TEST_CASE("without a fixed character the player picks who, gated as START RUN gates it", "[daily]") {
    Options o;
    o.fixed = false;
    test::Harness h(test::Load(DailySources(o)));
    h.rc.SetArenaPool({0, 1, 2, 103, 200, 201}, 0);
    const std::string day = DayWhere(h.rc, [](const DailyPlan& p) { return p.length_id == "long"; });
    CHECK(h.rc.StartDailyRun(day, "gamma").code == ErrorCode::Locked);
    REQUIRE(h.rc.StartDailyRun(day, "beta").ok());
    CHECK(h.rc.state().character_id == "beta");
    CHECK(h.rc.state().length_id == "long");  // the day's, though long is locked
    CHECK(h.rc.state().seed == DailySeed(day));
}

TEST_CASE("a daily run is the same run map on two profiles", "[daily]") {
    Profile veteran;
    veteran.stats.bosses_beaten = {"short:easy", "short:hard", "long:easy"};
    test::Harness fresh(test::Load(DailySources()));
    test::Harness old(test::Load(DailySources()), veteran);
    fresh.rc.SetArenaPool({0, 1, 2, 103, 200, 201}, 0);
    old.rc.SetArenaPool({0, 1, 2, 103, 200, 201}, 0);
    const std::string day = DayWhere(fresh.rc, [](const DailyPlan& p) { return p.length_id == "long" && p.character_id != "gamma"; });
    REQUIRE(fresh.rc.StartDailyRun(day).ok());
    REQUIRE(old.rc.StartDailyRun(day).ok());
    const RunMap& a = fresh.rc.state().run_map;
    const RunMap& b = old.rc.state().run_map;
    REQUIRE(a.layers.size() == b.layers.size());
    for (std::size_t i = 0; i < a.layers.size(); ++i) {
        REQUIRE(a.layers[i].size() == b.layers[i].size());
        for (std::size_t j = 0; j < a.layers[i].size(); ++j) CHECK(a.layers[i][j].map_key == b.layers[i][j].map_key);
    }
}

TEST_CASE("a daily run keeps its day through a resume; the profile file keeps the days and the best", "[daily][persistence]") {
    test::Harness h(test::Load(DailySources()));
    h.rc.SetArenaPool({0, 1, 2, 103, 200, 201}, 0);
    const std::string day = DayWhere(h.rc, [](const DailyPlan& p) { return p.length_id == "long"; });
    REQUIRE(h.rc.StartDailyRun(day).ok());
    test::ClearArena(h.rc, 0.0);
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    REQUIRE(h.rc.SaveResumePoint("{}").ok());
    REQUIRE(h.rc.BeginArena(10.0).ok());
    REQUIRE(h.rc.SuspendRun(11.0).ok());
    REQUIRE(h.rc.ResumeRun().ok());
    CHECK(h.rc.DailyRun());
    CHECK(h.rc.state().daily_date == day);

    Profile p = h.rc.profile();
    DailyRecord best;
    best.date = "2026-11-29";
    best.character_id = "beta";
    best.skin_id = "beta";
    best.length_id = "short";
    best.score = 12345;
    best.arenas_cleared = 3;
    best.arena_count = 3;
    best.completed = true;
    best.finished = true;
    best.attempts = 1;
    p.daily.insert(p.daily.begin(), best);
    p.daily_best = best;
    const auto parsed = ParseProfile(SerializeProfile(p));
    INFO(parsed.status().message);
    REQUIRE(parsed.ok());
    CHECK(parsed.value().profile.daily == p.daily);
    REQUIRE(parsed.value().profile.daily_best.has_value());
    CHECK(*parsed.value().profile.daily_best == best);
    // A profile without daily runs writes none and reads back none.
    const auto plain = ParseProfile(SerializeProfile(Profile{}));
    REQUIRE(plain.ok());
    CHECK(plain.value().profile.daily.empty());
    CHECK_FALSE(plain.value().profile.daily_best.has_value());
}

TEST_CASE("the profile keeps the newest keep_days days", "[daily]") {
    Options o;
    o.keep_days = 2;
    test::Harness h(test::Load(DailySources(o)));
    h.rc.SetArenaPool({0, 1, 2, 103, 200, 201}, 0);
    std::vector<std::string> days;
    for (std::int64_t day = 0; day < 30 && days.size() < 3; ++day) {
        const std::string date = DailyDate(1796042096 + day * 86400);
        if (h.rc.Daily(date).character_id != "gamma") days.push_back(date);
    }
    REQUIRE(days.size() == 3);
    for (const std::string& date : days) {
        REQUIRE(h.rc.StartDailyRun(date).ok());
        REQUIRE(h.rc.AbandonRun(0.0).ok());
        REQUIRE(h.rc.EndRun().ok());
    }
    REQUIRE(h.rc.profile().daily.size() == 2);
    CHECK(h.rc.profile().daily[0].date == days[1]);
    CHECK(h.rc.profile().daily[1].date == days[2]);
    CHECK(h.rc.profile().DailyFor(days[0]) == nullptr);
}

// The user's pick on the leaderboards plan, 2026-12-02: "The day draws the perks too" (everyone the same build).
TEST_CASE("with fixed_perks a day draws one perk a slot for its character, the same everywhere, its draw kept", "[daily]") {
    Options on;
    on.fixed_perks = true;
    const auto with = test::Load(DailySources(on));
    const auto without = test::Load(DailySources());
    const std::vector<PerkCategory> slots = {PerkCategory::Style, PerkCategory::Supply, PerkCategory::Support};
    std::set<std::string> seen;
    for (std::int64_t day = 0; day < 200; ++day) {
        const std::string date = DailyDate(1796042096 + day * 86400);
        const DailyPlan a = PlanDaily(*with, date);
        const DailyPlan b = PlanDaily(*without, date);
        REQUIRE(a.valid());
        // The character, outfit and length each day drew before.
        CHECK(a.character_id == b.character_id);
        CHECK(a.skin_id == b.skin_id);
        CHECK(a.length_id == b.length_id);
        CHECK(b.perks.empty());
        CHECK(PlanDaily(*with, date).perks == a.perks);  // the same on every machine
        REQUIRE(a.perks.size() == slots.size());
        const CharacterDef* who = with->FindCharacter(a.character_id);
        REQUIRE(who != nullptr);
        for (std::size_t i = 0; i < a.perks.size(); ++i) {
            const PerkDef* p = with->FindPerk(a.perks[i]);
            REQUIRE(p != nullptr);
            CHECK(p->category == slots[i]);
            CHECK(p->enabled);
            CHECK(p->id != who->starting_passive);
            CHECK((p->characters.empty() ||
                   std::find(p->characters.begin(), p->characters.end(), a.character_id) != p->characters.end()));
            seen.insert(p->id);
        }
        // Never two that exclude each other (the fixture's Berserk and Turtle).
        const bool berserk = std::find(a.perks.begin(), a.perks.end(), "berserk") != a.perks.end();
        const bool turtle = std::find(a.perks.begin(), a.perks.end(), "turtle") != a.perks.end();
        CHECK_FALSE((berserk && turtle));
    }
    CHECK(seen.size() > 6);  // the days vary
    // The shipped daily draws them.
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    CHECK(shipped.content->economy().daily.fixed_perks);
    CHECK(PlanDaily(*shipped.content, "2026-12-02").perks.size() == slots.size());
}

TEST_CASE("a daily run with the day's perks starts with them, whatever the menu's", "[daily]") {
    Options on;
    on.fixed_perks = true;
    test::Harness h(test::Load(DailySources(on)));
    const std::string day = DayWhere(h.rc, [](const DailyPlan& p) { return p.character_id == "alpha"; });
    const DailyPlan plan = h.rc.Daily(day);
    REQUIRE(plan.perks.size() == 3);
    // The menu's Style pick for alpha: one the day did not draw.
    std::string mine;
    for (const PerkDef& p : h.rc.content().perks()) {
        const bool alphas = p.characters.empty() || std::find(p.characters.begin(), p.characters.end(), "alpha") != p.characters.end();
        if (p.enabled && p.category == PerkCategory::Style && alphas && p.unlock_cost_credits == 0 &&
            std::find(plan.perks.begin(), plan.perks.end(), p.id) == plan.perks.end()) {
            mine = p.id;
            break;
        }
    }
    REQUIRE_FALSE(mine.empty());
    REQUIRE(h.rc.EquipPerk("alpha", mine).ok());
    REQUIRE(h.rc.StartDailyRun(day).ok());
    for (const std::string& id : plan.perks) CHECK(h.rc.state().perks.count(id) == 1);
    CHECK(h.rc.state().perks.count(mine) == 0);
    // A run of any other kind still plays the menu's.
    REQUIRE(h.rc.AbandonRun(0.0).ok());
    REQUIRE(h.rc.EndRun().ok());
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    CHECK(h.rc.state().perks.count(mine) == 1);
    // A day of a character with a trait: the trait beside the day's perks (the day never draws it, the run has it), whatever
    // style perk the menu holds (2026-12-08: elsewhere another style perk takes the trait's place).
    test::Harness b(test::Load(DailySources(on)));
    const std::string betaDay = DayWhere(b.rc, [](const DailyPlan& p) { return p.character_id == "beta"; });
    const DailyPlan betaPlan = b.rc.Daily(betaDay);
    REQUIRE(betaPlan.perks.size() == 3);
    REQUIRE(b.rc.EquipPerk("beta", "dmg_up").ok());
    REQUIRE(b.rc.StartDailyRun(betaDay).ok());
    CHECK(b.rc.state().perks.count("beta_passive") == 1);
    for (const std::string& id : betaPlan.perks) CHECK(b.rc.state().perks.count(id) == 1);
}

TEST_CASE("an UNRANKED daily uses the day's try, keeps its score here and never goes in the outbox", "[daily][unranked]") {
    // UNRANKED (the Unranked runs for mods workshop, 2026-12-24): RANKING's pick on DAILY RUN.
    test::Harness h(test::Load(DailySources()));
    h.rc.SetReceiptContext(ReceiptContext{"0.3.9q", false});
    h.rc.SetArenaPool({0, 1, 2, 103, 200, 201}, 0);
    const std::string day = DayWhere(h.rc, [](const DailyPlan& p) { return p.character_id == "alpha" && p.length_id == "short"; });
    REQUIRE(h.rc.SetUnrankedPick(true).ok());
    REQUIRE(h.rc.StartDailyRun(day).ok());
    CHECK(h.rc.state().unranked);
    double t = 0.0;
    const RunSummary s = PlayDaily(h, t);
    CHECK(s.unranked);
    CHECK(s.receipt_refusal == "unranked");
    CHECK(h.rc.profile().leaderboard_outbox.empty());
    const DailyRecord* record = h.rc.profile().DailyFor(day);
    REQUIRE(record != nullptr);
    CHECK(record->finished);
    CHECK(record->unranked);
    CHECK(record->score == s.daily_score);
    CHECK_FALSE(h.rc.DailyOpen(day));  // the day's one try
    const auto loaded = ParseProfile(SerializeProfile(h.rc.profile()));
    REQUIRE(loaded.ok());
    const DailyRecord* back = loaded->profile.DailyFor(day);
    REQUIRE(back != nullptr);
    CHECK(back->unranked);
}
