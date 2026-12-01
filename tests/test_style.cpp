// The style mode (rm/style.h, EconomyConfig::Style; the user's design on the Content Roadmap's round 2, 2026-12-01: "you
// have a couple of minutes with no extension ... to accumulate rank for that stage, your style determines what upgrades you
// get in lootbox style packages ... the better the rank less worst boxes are in the roulette and on S+ you get 2 or 3 best
// loot boxes"; the card's pick "Only a style rank": no Credits): the gauge, the par and rank, the roulette, the timed
// stages, the boxes, the run's end and its best, the resume point, the director's timed arena.
#include <algorithm>
#include <functional>
#include <numeric>
#include <set>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "rm/director.h"
#include "rm/run_resume.h"
#include "rm/style.h"
#include "test_support.h"

using namespace rm;
using nlohmann::json;

namespace {

json StyleSection(int stages = 3, double seconds = 100.0) {
    return {{"enabled", true},
            {"stages", stages},
            {"seconds", seconds},
            {"step", 100},
            {"drain", {5, 7, 9, 12, 15}},
            {"mult", {1.0, 1.5, 2.0, 2.5, 3.0}},
            {"kill_gain", 30},
            {"melee_gain", 1.5},
            {"big_gain", 2.0},
            {"big_hp", 2000},
            {"repeat_gain", 0.5},
            {"variety", 2},
            {"hit_letters", 1},
            {"par_per_second", 10},
            {"par_per_level", 0.25},
            {"marks", {0.4, 0.6, 0.8, 1.0, 1.3}},
            {"tiers", {"common", "uncommon", "rare", "epic", "legendary"}},
            {"wheel", {{"none", {7, 3, 0, 0, 0}}, {"C", {5, 4, 1, 0, 0}}, {"B", {3, 4, 3, 0, 0}}, {"A", {1, 3, 4, 2, 0}}, {"S", {0, 1, 4, 4, 1}}}},
            {"splus_min", 2},
            {"splus_max", 3},
            {"loot", 3},
            {"named_chance", 0.0}};
}

ContentSources StyleSources(int stages = 3, double seconds = 100.0) {
    return test::EditFixture([&](json&, json&, json&, json&, json& economy) { economy["style"] = StyleSection(stages, seconds); });
}

EconomyConfig::Style Rules() {
    const auto content = test::Load(StyleSources());
    return content->economy().style;
}

// `n` kills by the player from `t`, a second apart, alternating two guns (varied) or with one (`same`).
void Kills(RunController& rc, int n, double t, bool same, std::vector<KillOutcome>* out = nullptr) {
    for (int i = 0; i < n; ++i) {
        KillEvent k;
        k.now = t + i;
        k.by_player = true;
        k.weapon_id = same || i % 2 == 0 ? std::string("pistol") : std::string("shotgun");
        k.target_hp_max = 600.0;
        const KillOutcome o = rc.OnEnemyKilled(k);
        if (out != nullptr) out->push_back(o);
    }
}

}  // namespace

TEST_CASE("the shipped style mode loads: six stages of two minutes, a box on every rank's wheel", "[style]") {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : shipped.errors) UNSCOPED_INFO(e);
    REQUIRE(shipped.ok());
    const EconomyConfig::Style& st = shipped.content->economy().style;
    CHECK(st.enabled);
    CHECK(st.stages == 6);
    CHECK(st.seconds == 120.0);
    for (const auto& row : st.wheel) CHECK(std::accumulate(row.begin(), row.end(), 0) > 0);
    // The better the rank, the fewer of the worst boxes on its wheel (the user's words).
    for (std::size_t r = 1; r < st.wheel.size(); ++r) CHECK(st.wheel[r][0] <= st.wheel[r - 1][0]);
    CHECK(st.tiers.back() == Rarity::Legendary);
    CHECK(st.splus_min == 2);
    CHECK(st.splus_max == 3);
}

TEST_CASE("the content refuses a style with an empty wheel, falling marks, a rank it does not know", "[style]") {
    const auto with = [](const std::function<void(json&)>& edit) {
        return Content::LoadFromStrings(test::EditFixture([&](json&, json&, json&, json&, json& economy) {
            json s = StyleSection();
            edit(s);
            economy["style"] = s;
        }));
    };
    CHECK(with([](json&) {}).ok());
    CHECK_FALSE(with([](json& s) { s["wheel"]["B"] = {0, 0, 0, 0, 0}; }).ok());
    CHECK_FALSE(with([](json& s) { s["marks"] = {0.4, 0.8, 0.6, 1.0, 1.3}; }).ok());
    CHECK_FALSE(with([](json& s) { s["wheel"]["SS"] = {1, 0, 0, 0, 0}; }).ok());
    CHECK_FALSE(with([](json& s) { s["tiers"] = {"rare", "common", "uncommon", "epic", "legendary"}; }).ok());
    CHECK_FALSE(with([](json& s) { s["splus_max"] = 1; }).ok());
    CHECK_FALSE(with([](json& s) { s.erase("wheel"); }).ok());
}

TEST_CASE("the gauge climbs with varied kills, less with the same kind, drains by its letter, drops a letter on a hit", "[style]") {
    const EconomyConfig::Style r = Rules();
    CHECK(style::GaugeMax(r) == 500.0);
    CHECK(style::LetterOf(r, 0.0) == 0);
    CHECK(style::LetterOf(r, 99.0) == 0);
    CHECK(style::LetterOf(r, 100.0) == 1);
    CHECK(style::LetterOf(r, 500.0) == 4);
    CHECK(style::FillOf(r, 250.0) == Catch::Approx(0.5));
    std::vector<std::string> recent;
    CHECK(style::KillGain(r, "handgun", false, false, recent) == Catch::Approx(30.0));
    style::Remember(r, recent, "handgun");
    CHECK(style::KillGain(r, "handgun", false, false, recent) == Catch::Approx(15.0));  // the same kind again
    CHECK(style::KillGain(r, "shotgun", false, false, recent) == Catch::Approx(30.0));
    CHECK(style::KillGain(r, "melee", true, false, recent) == Catch::Approx(45.0));
    CHECK(style::KillGain(r, "shotgun", false, true, recent) == Catch::Approx(60.0));   // a big one
    style::Remember(r, recent, "shotgun");
    style::Remember(r, recent, "melee");
    CHECK(recent == std::vector<std::string>{"shotgun", "melee"});  // the last `variety` only
    // Draining: B (200..299) at 9 a second, then C below 200 at 7.
    CHECK(style::Drained(r, 250.0, 1.0) == Catch::Approx(241.0));
    CHECK(style::Drained(r, 250.0, 10.0) == Catch::Approx(200.0 - (10.0 - 50.0 / 9.0) * 7.0));
    CHECK(style::Drained(r, 30.0, 100.0) == 0.0);
    CHECK(style::Hit(r, 250.0) == Catch::Approx(150.0));
    CHECK(style::Hit(r, 50.0) == 0.0);
}

TEST_CASE("a stage's par grows with its threat level; its rank's marks are C to S+", "[style]") {
    const EconomyConfig::Style r = Rules();
    CHECK(style::Par(r, 100.0, 1) == 1000);
    CHECK(style::Par(r, 100.0, 3) == 1500);
    const style::Grade none = style::GradeOf(r, 399, 1000);
    CHECK(none.passed == 0);
    CHECK(none.next == 400);
    CHECK_FALSE(style::RatingOf(none.passed));
    CHECK(style::GradeOf(r, 800, 1000).passed == 3);
    CHECK(style::RatingOf(3) == Rating::A);
    const style::Grade top = style::GradeOf(r, 1300, 1000);
    CHECK(top.passed == 5);
    CHECK_FALSE(top.next);
    CHECK(style::RatingOf(5) == Rating::S);
}

TEST_CASE("the roulette stops on one box of the rank's wheel; S+ gives two or three of the best", "[style]") {
    const EconomyConfig::Style r = Rules();
    for (int rank = 0; rank < 5; ++rank) {
        INFO(rank);
        Rng rng(100 + static_cast<std::uint64_t>(rank));
        const style::Draw d = style::DrawBoxes(r, rank, rng);
        int slots = 0;
        for (int n : r.wheel[static_cast<std::size_t>(rank)]) slots += n;
        CHECK(static_cast<int>(d.wheel.size()) == slots);
        REQUIRE(d.stops.size() == 1);
        REQUIRE(d.tiers.size() == 1);
        CHECK(d.tiers[0] == d.wheel[static_cast<std::size_t>(d.stops[0])]);
        // The rank's wheel: S holds no Common box, the lowest no Epic one.
        if (rank == 4) CHECK(std::count(d.wheel.begin(), d.wheel.end(), 0) == 0);
        if (rank == 0) CHECK(std::count(d.wheel.begin(), d.wheel.end(), 3) == 0);
    }
    std::set<std::size_t> counts;
    for (std::uint64_t seed = 1; seed <= 40; ++seed) {
        Rng rng(seed);
        const style::Draw d = style::DrawBoxes(r, 5, rng);
        CHECK(d.wheel.empty());
        CHECK(d.stops.empty());
        counts.insert(d.tiers.size());
        for (int t : d.tiers) CHECK(t == style::kTiers - 1);
    }
    CHECK(counts == std::set<std::size_t>{2, 3});
}

TEST_CASE("a style run: its stages end on their time, kills fill the gauge, boxes after each but the last, no Credits", "[style]") {
    test::Harness h(test::Load(StyleSources(3, 100.0)));
    REQUIRE(h.rc.StartStyleRun("alpha", 7).ok());
    CHECK(h.rc.StyleRun());
    CHECK(h.rc.state().arena_count == 3);
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.ArenaTimeLeft(10.0));
    CHECK(*h.rc.ArenaTimeLeft(10.0) == Catch::Approx(90.0));
    // Varied kills climb the gauge, and each pays its points times its letter.
    std::vector<KillOutcome> outs;
    Kills(h.rc, 20, 1.0, false, &outs);
    CHECK(h.rc.StyleGauge(21.0).letter >= 2);
    CHECK(outs.back().score_gained > outs.front().score_gained);
    CHECK_FALSE(h.rc.IsArenaComplete());  // kills never end a timed stage
    CHECK_FALSE(h.rc.CompleteArena(50.0).ok());
    // A hit drops a letter.
    const int before = h.rc.StyleGauge(21.0).letter;
    DamageEvent hit;
    hit.now = 21.0;
    hit.amount = 50.0;
    hit.hp_before = 1000.0;
    hit.hp_after = 950.0;
    hit.hp_max = 1000.0;
    h.rc.OnPlayerDamaged(hit);
    CHECK(h.rc.StyleGauge(21.0).letter == before - 1);
    // The time up: the stage ends on its points.
    CHECK_FALSE(h.rc.ArenaTimeUp(99.0));
    CHECK(h.rc.ArenaTimeUp(100.0));
    const auto r1 = h.rc.CompleteArena(100.0);
    REQUIRE(r1.ok());
    CHECK(r1->style);
    CHECK(r1->score > 0);
    CHECK(r1->score_par == 1000);
    CHECK(r1->credits_accrued == 0);
    CHECK(r1->style_peak >= 2);
    // Its boxes: the rank's draw, each with its loot.
    REQUIRE(h.rc.ContinueToRewards().ok());
    CHECK(h.rc.phase() == Phase::RewardSelection);
    const RunSnapshot snap = h.rc.Snapshot(101.0);
    REQUIRE_FALSE(snap.style_boxes.empty());
    for (const auto& box : snap.style_boxes) CHECK(box.loot.size() == 3);
    CHECK(snap.style_rank == r1->style_marks);
    CHECK(snap.style_tiers.size() == 5);
    const std::size_t perksBefore = h.rc.state().perks.size();
    const std::int64_t suppliesBefore = h.rc.state().supplies.balance();
    CHECK_FALSE(h.rc.ChooseReward(0).ok());  // a style run's reward is its boxes
    REQUIRE(h.rc.TakeStyleBoxes().ok());
    CHECK_FALSE(h.rc.TakeStyleBoxes().ok());  // once a stage
    CHECK(h.rc.phase() == Phase::Shop);
    CHECK((h.rc.state().perks.size() > perksBefore || h.rc.state().supplies.balance() > suppliesBefore ||
           h.rc.state().weapons.size() > 1));
    // Stage 2, then the last one: no box after it, the run complete.
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    REQUIRE(h.rc.BeginArena(200.0).ok());
    Kills(h.rc, 5, 201.0, true);
    REQUIRE(h.rc.CompleteArena(300.0).ok());
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.TakeStyleBoxes().ok());
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    REQUIRE(h.rc.BeginArena(400.0).ok());
    Kills(h.rc, 5, 401.0, false);
    REQUIRE(h.rc.CompleteArena(500.0).ok());
    CHECK(h.rc.state().style_boxes.empty());
    REQUIRE(h.rc.ContinueToRewards().ok());
    CHECK(h.rc.phase() == Phase::RunComplete);
    const std::int64_t credits = h.rc.profile().credits.balance();
    const auto summary = h.rc.EndRun();
    REQUIRE(summary.ok());
    CHECK(summary->credits_banked == 0);
    CHECK(h.rc.profile().credits.balance() == credits);
    CHECK(summary->style);
    std::int64_t points = 0;
    for (const ArenaResult& a : summary->arenas) points += a.score;
    CHECK(summary->style_points == points);
    CHECK(summary->style_par == 3000);
    REQUIRE(h.rc.profile().style_best);
    CHECK(h.rc.profile().style_best->points == points);
    CHECK(h.rc.profile().style_best->completed);
    CHECK(h.rc.profile().style_runs == 1);
}

TEST_CASE("a stage's end screen counts: kills in melee, big ones, hits, each letter's kills and points, kept by a save", "[style]") {
    // The user's Stage Clear Screen page (2026-12-01, "Build it as shown"): WHAT YOU DID and the POINTS by letter.
    const auto content = test::Load(StyleSources(3, 100.0));
    const EconomyConfig::Style& rules = content->economy().style;
    test::Harness h(content);
    REQUIRE(h.rc.StartStyleRun("alpha", 7).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    Kills(h.rc, 6, 1.0, false);
    const auto kill = [&](double t, bool melee, bool elite, double hp) {
        KillEvent k;
        k.now = t;
        k.by_player = true;
        if (melee) k.was_melee = true;
        else k.weapon_id = std::string("pistol");
        k.elite = elite;
        k.target_hp_max = hp;
        h.rc.OnEnemyKilled(k);
    };
    kill(7.0, true, false, 600.0);
    kill(8.0, true, false, 600.0);
    kill(9.0, false, true, 600.0);   // an elite: big
    kill(10.0, false, false, 2500.0);  // big by its health
    DamageEvent hit;
    hit.now = 11.0;
    hit.amount = 50.0;
    hit.hp_before = 1000.0;
    hit.hp_after = 950.0;
    hit.hp_max = 1000.0;
    h.rc.OnPlayerDamaged(hit);
    hit.now = 12.0;
    hit.amount = 0.0;  // no damage: not a hit
    hit.hp_before = hit.hp_after = 950.0;
    h.rc.OnPlayerDamaged(hit);
    const auto r = h.rc.CompleteArena(100.0);
    REQUIRE(r.ok());
    CHECK(r->kills == 10);
    CHECK(r->melee_kills == 2);
    CHECK(r->big_kills == 2);
    CHECK(r->hits == 1);
    CHECK(r->best_chain == h.rc.state().arenas.back().best_chain);
    CHECK(r->best_chain >= 2);
    CHECK(std::accumulate(r->letter_kills.begin(), r->letter_kills.end(), 0) == 10);
    CHECK(std::accumulate(r->letter_points.begin(), r->letter_points.end(), std::int64_t{0}) == r->score);
    CHECK(r->letter_kills[0] > 0);  // the first kills land on D
    CHECK(r->score_marks == style::GradeOf(rules, r->score, r->score_par).passed);
    // A save keeps them for the screen.
    RunState back;
    REQUIRE(ParseRunResume(SerializeRunResume(h.rc.state()), back).ok());
    REQUIRE_FALSE(back.results.empty());
    const ArenaResult& b = back.results.back();
    CHECK(b.melee_kills == 2);
    CHECK(b.big_kills == 2);
    CHECK(b.hits == 1);
    CHECK(b.best_chain == r->best_chain);
    CHECK(b.score_marks == r->score_marks);
    CHECK(b.letter_kills == r->letter_kills);
    CHECK(b.letter_points == r->letter_points);
}

TEST_CASE("a style run's shop sells no guns and no reroll: its guns come from its boxes", "[style]") {
    // The user, 2026-12-01: "You shouldn't get weapons inside the shop, only upgrades, weapons come from the loot boxes"; a
    // reroll is for a reward screen, which a style run has none of.
    const auto content = test::Load(StyleSources(3, 100.0));
    for (std::uint64_t seed = 1; seed <= 12; ++seed) {
        test::Harness h(content);
        REQUIRE(h.rc.StartStyleRun("alpha", seed).ok());
        REQUIRE(h.rc.BeginArena(0.0).ok());
        Kills(h.rc, 10, 1.0, false);
        REQUIRE(h.rc.CompleteArena(100.0).ok());
        REQUIRE(h.rc.ContinueToRewards().ok());
        REQUIRE(h.rc.TakeStyleBoxes().ok());
        REQUIRE(h.rc.phase() == Phase::Shop);
        REQUIRE_FALSE(h.rc.ShopOffers().empty());
        for (const ShopOffer& o : h.rc.ShopOffers()) {
            CHECK(o.kind != ShopOfferKind::Weapon);
            CHECK(o.kind != ShopOfferKind::RerollToken);
        }
    }
    // A normal run's shop on the same content still sells a gun.
    bool sold = false;
    for (std::uint64_t seed = 1; seed <= 12 && !sold; ++seed) {
        test::Harness h(content);
        REQUIRE(h.rc.StartRun("alpha", seed).ok());
        test::ClearArena(h.rc, 0.0);
        REQUIRE(h.rc.ContinueToRewards().ok());
        REQUIRE(h.rc.ChooseReward(0).ok());
        for (const ShopOffer& o : h.rc.ShopOffers()) sold = sold || o.kind == ShopOfferKind::Weapon;
    }
    CHECK(sold);
}

TEST_CASE("one gun alone scores less than varied kills", "[style]") {
    const auto played = [](bool same) {
        test::Harness h(test::Load(StyleSources(3, 100.0)));
        REQUIRE(h.rc.StartStyleRun("alpha", 7).ok());
        REQUIRE(h.rc.BeginArena(0.0).ok());
        Kills(h.rc, 30, 1.0, same);
        return h.rc.state().arenas.back().score;
    };
    CHECK(played(false) > played(true));
}

TEST_CASE("a style run is played alone, fights no boss, and keeps its stages through a resume", "[style]") {
    test::Harness h(test::Load(StyleSources(3, 100.0)));
    REQUIRE(h.rc.StartStyleRun("alpha", 9).ok());
    CHECK_FALSE(h.rc.AddSeat("alpha", "").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    Kills(h.rc, 12, 1.0, false);
    const auto r1 = h.rc.CompleteArena(100.0);
    REQUIRE(r1.ok());
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.TakeStyleBoxes().ok());
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    REQUIRE(h.rc.SaveResumePoint("{}").ok());
    RunState parsed;
    REQUIRE(ParseRunResume(h.rc.profile().active_run->resume, parsed).ok());
    CHECK(parsed.style);
    REQUIRE(parsed.results.size() == 1);
    CHECK(parsed.results[0].score == r1->score);
    CHECK(parsed.results[0].score_par == r1->score_par);
    CHECK(parsed.results[0].style);
    CHECK(parsed.results[0].style_marks == r1->style_marks);

    // The shipped maps with their boss arenas in the pool: a style run's map holds none of them.
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    std::shared_ptr<const Content> content = shipped.content;
    std::vector<int> pool;
    bool anyBoss = false;
    for (const MapDef& m : content->maps()) {
        pool.push_back(m.stage);
        anyBoss = anyBoss || m.boss.has_value();
    }
    REQUIRE(anyBoss);
    RunController rc(content, Profile{}, RunControllerOptions{Capabilities::All()});
    rc.SetArenaPool(pool, -1);
    const auto characters = rc.Characters();
    const auto open = std::find_if(characters.begin(), characters.end(), [](const CharacterAvailability& c) { return c.gate == CharacterGate::Selectable; });
    REQUIRE(open != characters.end());
    REQUIRE(rc.StartStyleRun(open->id, 3).ok());
    CHECK(rc.state().arena_count == content->economy().style.stages);
    for (const auto& layer : rc.state().run_map.layers) {
        for (const RunMapNode& node : layer) {
            const MapDef* m = content->FindMapByStage(node.map_key);
            CHECK((m == nullptr || !m->boss));
            CHECK_FALSE(node.champion);
        }
    }
}

TEST_CASE("a style run cannot start with the mode off", "[style]") {
    test::Harness h;  // the fixture has no style section
    CHECK_FALSE(h.rc.StartStyleRun("alpha", 1).ok());
    CHECK_FALSE(h.rc.HasActiveRun());
}

TEST_CASE("a timed arena lets its specials in and its big one break in by its time, its spawns going on past kills", "[style][director]") {
    MapDef map;
    map.id = "t";
    map.name = "T";
    map.stage = 4;
    map.max_alive = 3;
    map.points = {{0, 0, 0}, {1000, 0, 0}, {0, 0, 1000}, {2000, 0, 2000}};
    map.special_after = 0.25;
    MapEnemy special{"uEm0b", {}, {}, 1, 1.0};
    special.special = true;
    map.roster = {MapEnemy{"uEm12", {}, {}, 1, 50.0}, special};
    ArenaThreat threat;
    threat.timed_seconds = 100.0;
    ArenaThreat::BreakIn big;
    big.enemy = MapEnemy{"uEm30", {}, {}, 1, 1.0};
    big.hp = 5000;
    big.at = 0.5;
    big.name = "Big";
    threat.break_in = big;
    Director d(map, 100000, 1, 11, threat);
    double firstSpecial = -1.0, breakIn = -1.0;
    int spawned = 0;
    for (double now = 0.0; now <= 100.0; now += 1.0) {
        for (const auto& r : d.Tick(now, std::nullopt)) {
            const std::string id = "u" + std::to_string(r.ticket);
            d.Spawned(r.ticket, id);
            ++spawned;
            if (r.unit_class == "uEm0b" && firstSpecial < 0.0) firstSpecial = now;
            if (r.break_in && breakIn < 0.0) breakIn = now;
            d.Died(id);  // every one dies at once: the kills never bring the specials in early
        }
    }
    CHECK(firstSpecial >= 25.0);
    CHECK(breakIn >= 50.0);
    CHECK(breakIn < 52.0);
    CHECK(spawned > 50);  // it went on spawning
    CHECK_FALSE(d.complete());
}
