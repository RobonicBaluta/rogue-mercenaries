// The ladder (EconomyConfig::Ladder, the user's progression of 2026-11-07): run lengths that end on
// an easy boss, then a choice of easy or hard, the hard one opening the next length; a finale arena
// after the last length once the listed bosses are beaten; later arenas of a long run harder.
#include <algorithm>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "rm/routes.h"
#include "test_support.h"

using namespace rm;

namespace {

constexpr const char* kMaps = R"({"schema_version": 1, "maps": [
  {"id": "a0", "name": "Arena Zero", "stage": 0, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
  {"id": "a1", "name": "Arena One", "stage": 1, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
  {"id": "a2", "name": "Arena Two", "stage": 2, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
  {"id": "a3", "name": "Arena Three", "stage": 103, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
  {"id": "lair", "name": "Lair", "stage": 200, "points": [[0, 0, 0]], "boss": {"class": "uEm40", "name": "Beast", "hp": 5000}},
  {"id": "dome", "name": "Dome", "stage": 201, "points": [[0, 0, 0]], "boss": {"class": "uEm43", "name": "Giant", "hp": 8000}},
  {"id": "core", "name": "Core", "stage": 202, "points": [[0, 0, 0]], "boss": {"class": "uEm81", "name": "Wesker", "article": "", "hp": 9000}}]})";

// Short: 3 arenas (Beast, then Beast or Giant); long: 4 arenas, opened by the short hard boss, the
// short bosses at its arena 3, its own at 1.5x health; the finale (Wesker) after long in a run that
// beat the short hard boss.
ContentSources LadderSources() {
    ContentSources src = test::FixtureSources();
    src.maps = kMaps;
    nlohmann::json eco = nlohmann::json::parse(src.economy);
    eco["ladder"] = {
        {"enabled", true},
        {"lengths",
         {{{"id", "short"}, {"name", "Short"}, {"arenas", 3}, {"easy_boss", 200}, {"hard_boss", 201}},
          {{"id", "long"}, {"name", "Long"}, {"arenas", 4}, {"easy_boss", 200}, {"hard_boss", 201}, {"unlocked_by", "short:hard"},
           {"boss_hp_mult", 1.5}}}},
        {"finale", {{"boss", 202}, {"after", "long"}, {"needs_hard", {"short"}}, {"boss_hp_mult", 2.0}}},
        {"growth_from_arena", 3},
        {"incoming_per_arena", 0.1},
        {"toughness_per_arena", 0.2},
        {"budget_per_arena", 2}};
    src.economy = eco.dump();
    return src;
}

// Plays a run to its end, choosing the route offer `boss_choice` at the last layer.
std::string PlayToBoss(test::Harness& h, std::size_t boss_choice, double& t) {
    while (true) {
        const int index = h.rc.state().arena_index;
        const int count = h.rc.state().arena_count;
        if (index + 1 >= count) break;
        h.rc.SetMapStage(-1);  // a normal arena (not the last run's boss map)
        test::ClearArena(h.rc, t);
        REQUIRE(h.rc.ContinueToRewards().ok());
        REQUIRE(h.rc.ChooseReward(0).ok());
        REQUIRE(h.rc.LeaveShop().ok());
        const std::size_t pick = h.rc.state().arena_index + 1 == count ? boss_choice : 0;
        REQUIRE(h.rc.ChooseRoute(pick).ok());
        t += 100.0;
    }
    const int boss = h.rc.PlannedMapKey();
    h.rc.SetMapStage(boss);
    REQUIRE(h.rc.BeginArena(t).ok());
    const auto spawns = h.rc.DirectorTick(t + 1.0, std::array<double, 3>{0, 0, 0});
    REQUIRE(spawns.size() == 1);
    const std::string cls = spawns[0].unit_class;
    h.rc.DirectorSpawned(spawns[0].ticket, "boss");
    KillEvent kill;
    kill.now = t + 2.0;
    kill.by_player = true;
    kill.enemy_id = "boss";
    REQUIRE(h.rc.OnEnemyKilled(kill).counted);
    REQUIRE(h.rc.CompleteArena(t + 30.0).ok());
    t += 100.0;
    return cls + "@" + std::to_string(boss);
}

struct Played {
    std::string boss;  // "uEm40@200" for a boss arena, empty otherwise
    int hp = 0;        // the boss's health
};

// Plays the run's current arena on its planned map: a boss arena by killing the boss the director
// sends, any other cleared at once.
Played PlayPlanned(test::Harness& h, double& t) {
    const int planned = h.rc.PlannedMapKey();
    const MapDef* m = h.rc.content().FindMapByStage(planned);
    Played out;
    if (m != nullptr && m->boss) {
        h.rc.SetMapStage(planned);
        REQUIRE(h.rc.BeginArena(t).ok());
        const auto spawns = h.rc.DirectorTick(t + 1.0, std::array<double, 3>{0, 0, 0});
        REQUIRE(spawns.size() == 1);
        out.boss = spawns[0].unit_class + "@" + std::to_string(planned);
        out.hp = spawns[0].hp;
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
    return out;
}

// Whether this shop sells a reroll token.
bool ShopSellsToken(const test::Harness& h) {
    for (const ShopOffer& o : h.rc.ShopOffers()) {
        if (o.kind == ShopOfferKind::RerollToken) return true;
    }
    return false;
}

// NextArena, and whether the shop on the way sold a reroll token.
bool NextArenaToken(test::Harness& h, std::size_t pick, bool& token) {
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.phase() == Phase::Shop);
    token = ShopSellsToken(h);
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(pick).ok());
    return true;
}

// On to the next arena (the first reward, the shop left, route offer `pick`); false when the run
// is complete instead.
bool NextArena(test::Harness& h, std::size_t pick) {
    REQUIRE(h.rc.ContinueToRewards().ok());
    if (h.rc.state().phase == Phase::RunComplete) return false;
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(pick).ok());
    return true;
}

}  // namespace

TEST_CASE("the ladder: easy boss first, then a choice, the hard one opening the next length", "[ladder]") {
    test::Harness h(test::Load(LadderSources()));
    h.rc.SetArenaPool({0, 1, 2, 103, 200, 201, 202}, 0);
    auto lengths = h.rc.LadderLengths();
    REQUIRE(lengths.size() == 2);
    CHECK(lengths[0].open);
    CHECK_FALSE(lengths[0].hard_open);
    CHECK_FALSE(lengths[1].open);
    CHECK(h.rc.StartRun("alpha", 1, "", "long").code == ErrorCode::Locked);

    // Short, first time: only the easy boss ends it.
    REQUIRE(h.rc.StartRun("alpha", 1, "", "short").ok());
    CHECK(h.rc.state().arena_count == 3);
    CHECK(h.rc.state().run_map.layers.back().size() == 1);
    CHECK(h.rc.state().run_map.layers.back()[0].map_key == 200);
    double t = 0.0;
    CHECK(PlayToBoss(h, 0, t) == "uEm40@200");
    REQUIRE(h.rc.ContinueToRewards().ok());
    const auto first = h.rc.EndRun();
    REQUIRE(first.ok());
    // The results say what opened: the giant as a choice at the end of a short run.
    REQUIRE(first.value().ladder_unlocks.size() == 1);
    CHECK(first.value().ladder_unlocks[0].kind == LadderUnlock::Kind::HardBoss);
    CHECK(first.value().ladder_unlocks[0].length_id == "short");
    CHECK(first.value().ladder_unlocks[0].arenas == 3);
    CHECK(first.value().ladder_unlocks[0].boss == 201);
    CHECK(h.rc.profile().stats.bosses_beaten.count("short:easy") == 1);
    CHECK(h.rc.profile().stats.bosses_beaten.count("boss:uEm40") == 1);
    lengths = h.rc.LadderLengths();
    CHECK(lengths[0].hard_open);
    CHECK_FALSE(lengths[1].open);

    // Short again: easy or hard; the hard one opens long.
    REQUIRE(h.rc.StartRun("alpha", 2, "", "short").ok());
    REQUIRE(h.rc.state().run_map.layers.back().size() == 2);
    CHECK(h.rc.state().run_map.layers.back()[0].map_key == 200);
    CHECK(h.rc.state().run_map.layers.back()[1].map_key == 201);
    CHECK(PlayToBoss(h, 1, t) == "uEm43@201");
    REQUIRE(h.rc.ContinueToRewards().ok());
    const auto second = h.rc.EndRun();
    REQUIRE(second.ok());
    // Long opened, and how a long run earns the finale.
    REQUIRE(second.value().ladder_unlocks.size() == 2);
    CHECK(second.value().ladder_unlocks[0].kind == LadderUnlock::Kind::Length);
    CHECK(second.value().ladder_unlocks[0].length_id == "long");
    CHECK(second.value().ladder_unlocks[0].arenas == 4);
    CHECK(second.value().ladder_unlocks[0].boss == 200);
    CHECK(second.value().ladder_unlocks[1].kind == LadderUnlock::Kind::Finale);
    CHECK(second.value().ladder_unlocks[1].length_id == "long");
    CHECK(second.value().ladder_unlocks[1].boss == 202);
    CHECK(h.rc.profile().stats.bosses_beaten.count("short:hard") == 1);
    lengths = h.rc.LadderLengths();
    CHECK(lengths[1].open);
    CHECK(lengths[1].finale_possible);
    CHECK(lengths[1].arenas == 4);
    CHECK_FALSE(lengths[0].finale_possible);

    // Long: four arenas; the short bosses at arena 3; its own boss, easy only at first, at 4; the
    // finale's arena after it, played only when earned.
    REQUIRE(h.rc.StartRun("alpha", 3, "", "long").ok());
    CHECK(h.rc.state().arena_count == 4);
    const RunMap& map = h.rc.state().run_map;
    REQUIRE(map.layers.size() == 5);
    CHECK(map.layers[2].size() == 2);
    CHECK(map.layers[3].size() == 1);
    CHECK(map.layers[4].size() == 1);
}

TEST_CASE("a length can have several alternates; any of them is its hard boss", "[ladder]") {
    // The user's 8 (2026-11-08): Aheri, then Mkono or Jill.
    ContentSources src = LadderSources();
    nlohmann::json eco = nlohmann::json::parse(src.economy);
    eco["ladder"]["lengths"][0]["hard_boss"] = {201, 202};
    src.economy = eco.dump();
    Profile beaten;
    beaten.stats.bosses_beaten = {"short:easy"};
    test::Harness h(test::Load(src), beaten);
    h.rc.SetArenaPool({0, 1, 2, 103, 200, 201, 202}, 0);
    REQUIRE(h.rc.StartRun("alpha", 1, "", "short").ok());
    const auto& last = h.rc.state().run_map.layers.back();
    REQUIRE(last.size() == 3);
    CHECK(last[0].map_key == 200);
    CHECK(last[1].map_key == 201);
    CHECK(last[2].map_key == 202);
    double t = 0.0;
    CHECK(PlayToBoss(h, 2, t) == "uEm81@202");  // the second alternate
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.EndRun().ok());
    CHECK(h.rc.profile().stats.bosses_beaten.count("short:hard") == 1);  // it opens the next length
    CHECK(h.rc.LadderLengths()[1].open);
    // A list in the content: a bad entry is an error, the map keys must be boss maps.
    eco["ladder"]["lengths"][0]["hard_boss"] = {201, "x"};
    src.economy = eco.dump();
    CHECK_FALSE(Content::LoadFromStrings(src).ok());
    eco["ladder"]["lengths"][0]["hard_boss"] = {201, 0};
    src.economy = eco.dump();
    CHECK_FALSE(Content::LoadFromStrings(src).ok());
}

TEST_CASE("a longer run fights each shorter length's boss at its arena, at that length's health", "[ladder]") {
    // The user (2026-11-08): "when you go for longer runs ... you get 1 on 4 one on 8 and one on 12".
    Profile seasoned;
    seasoned.stats.bosses_beaten = {"short:easy", "short:hard", "long:easy", "long:hard"};
    test::Harness h(test::Load(LadderSources()), seasoned);
    h.rc.SetArenaPool({0, 1, 2, 103, 200, 201, 202}, 0);
    REQUIRE(h.rc.StartRun("alpha", 4, "", "long").ok());
    CHECK(h.rc.state().arena_count == 4);
    const RunMap& map = h.rc.state().run_map;
    REQUIRE(map.layers.size() == 5);
    for (const RunMapNode& n : map.layers[1]) CHECK(n.next == std::vector<int>{0, 1});  // to both short bosses
    REQUIRE(map.layers[2].size() == 2);
    CHECK(map.layers[2][0].map_key == 200);
    CHECK(map.layers[2][1].map_key == 201);
    for (const RunMapNode& n : map.layers[2]) CHECK(n.next == std::vector<int>{0, 1});  // to both long bosses
    REQUIRE(map.layers[3].size() == 2);
    CHECK(map.layers[3][0].map_key == 200);
    CHECK(map.layers[3][1].map_key == 201);
    for (const RunMapNode& n : map.layers[3]) CHECK(n.next == std::vector<int>{0});
    REQUIRE(map.layers[4].size() == 1);
    CHECK(map.layers[4][0].map_key == 202);

    double t = 0.0;
    CHECK(PlayPlanned(h, t).boss.empty());
    REQUIRE(NextArena(h, 0));
    CHECK(PlayPlanned(h, t).boss.empty());
    REQUIRE(NextArena(h, 1));  // arena 3: the short length's hard boss
    const Played third = PlayPlanned(h, t);
    CHECK(third.boss == "uEm43@201");
    CHECK(third.hp == 8000);  // the short length's health (no multiplier)
    CHECK(h.rc.state().ladder_beaten == std::vector<std::string>{"short:hard"});
    REQUIRE(NextArena(h, 0));  // arena 4: the long length's easy boss
    const Played fourth = PlayPlanned(h, t);
    CHECK(fourth.boss == "uEm40@200");
    CHECK(fourth.hp == 7500);  // Beast 5000 x the long length's 1.5
    // The run took the short hard boss: the finale's arena follows.
    CHECK(h.rc.state().arena_count == 5);
    REQUIRE(NextArena(h, 0));
    const Played fifth = PlayPlanned(h, t);
    CHECK(fifth.boss == "uEm81@202");
    CHECK(fifth.hp == 18000);  // Wesker 9000 x the finale's 2.0
    CHECK_FALSE(NextArena(h, 0));
    CHECK(h.rc.profile().stats.bosses_beaten.count("finale") == 1);
}

TEST_CASE("Without bosses (online, until they are seen there) a run of each length is regular arenas to its end",
          "[ladder][online_length]") {
    Profile seasoned;
    seasoned.stats.bosses_beaten = {"short:easy", "short:hard", "long:easy", "long:hard"};
    const auto content = test::Load(LadderSources());
    for (const char* length : {"short", "long"}) {
        INFO(length);
        RunControllerOptions options;
        options.capabilities = Capabilities::All();
        options.bosses = false;
        RunController rc(content, seasoned, options);
        rc.SetArenaPool({0, 1, 2, 103, 200, 201, 202}, 0);
        REQUIRE(rc.StartRun("alpha", 4, "", length).ok());
        const int arenas = std::string(length) == "short" ? 3 : 4;
        CHECK(rc.state().arena_count == arenas);
        REQUIRE(rc.state().run_map.layers.size() == static_cast<std::size_t>(arenas));  // no finale's layer either
        for (const auto& layer : rc.state().run_map.layers) {
            for (const RunMapNode& n : layer) CHECK_FALSE(content->FindMapByStage(n.map_key)->boss.has_value());
        }
        // Played to its end: every arena regular, the run complete after the last, no boss beaten.
        double t = 0.0;
        for (int arena = 1; arena <= arenas; ++arena) {
            rc.SetMapStage(-1);
            test::ClearArena(rc, t);
            t += 100.0;
            REQUIRE(rc.ContinueToRewards().ok());
            if (arena == arenas) break;
            REQUIRE(rc.ChooseReward(0).ok());
            REQUIRE(rc.LeaveShop().ok());
            REQUIRE(rc.ChooseRoute(0).ok());
        }
        CHECK(rc.state().phase == Phase::RunComplete);
        CHECK(rc.state().ladder_beaten.empty());
    }
}

TEST_CASE("the shop before the last arena sells a reroll token only when a reward still follows", "[ladder][shop]") {
    Profile seasoned;
    seasoned.stats.bosses_beaten = {"short:easy", "short:hard", "long:easy", "long:hard"};
    bool token = false;
    double t = 0.0;
    {
        // The short hard boss taken: the finale's arena follows arena 4, its reward screen too.
        test::Harness h(test::Load(LadderSources()), seasoned);
        h.rc.SetArenaPool({0, 1, 2, 103, 200, 201, 202}, 0);
        REQUIRE(h.rc.StartRun("alpha", 4, "", "long").ok());
        PlayPlanned(h, t);
        REQUIRE(NextArenaToken(h, 0, token));
        CHECK(token);
        PlayPlanned(h, t);
        REQUIRE(NextArenaToken(h, 1, token));  // arena 3: the short length's hard boss
        CHECK(token);
        CHECK(PlayPlanned(h, t).boss == "uEm43@201");
        REQUIRE(NextArenaToken(h, 0, token));  // before arena 4 of 4: the finale earned
        CHECK(token);
        PlayPlanned(h, t);
        REQUIRE(h.rc.state().arena_count == 5);
        REQUIRE(NextArenaToken(h, 0, token));  // before the finale: the very last arena
        CHECK_FALSE(token);
    }
    {
        // The short easy boss taken: arena 4 is the last.
        test::Harness h(test::Load(LadderSources()), seasoned);
        h.rc.SetArenaPool({0, 1, 2, 103, 200, 201, 202}, 0);
        REQUIRE(h.rc.StartRun("alpha", 5, "", "long").ok());
        PlayPlanned(h, t);
        REQUIRE(NextArenaToken(h, 0, token));
        PlayPlanned(h, t);
        REQUIRE(NextArenaToken(h, 0, token));  // arena 3: the short length's easy boss
        CHECK(PlayPlanned(h, t).boss == "uEm40@200");
        REQUIRE(NextArenaToken(h, 0, token));  // before arena 4 of 4, no finale
        CHECK_FALSE(token);
    }
}

TEST_CASE("the finale's arena only follows a run that beat the needs_hard bosses", "[ladder]") {
    // "except if you take both alternate routes, then you get 13th stage"
    Profile seasoned;
    seasoned.stats.bosses_beaten = {"short:easy", "short:hard", "long:easy"};
    test::Harness h(test::Load(LadderSources()), seasoned);
    h.rc.SetArenaPool({0, 1, 2, 103, 200, 201, 202}, 0);
    REQUIRE(h.rc.StartRun("alpha", 5, "", "long").ok());
    double t = 0.0;
    CHECK(PlayPlanned(h, t).boss.empty());
    REQUIRE(NextArena(h, 0));
    CHECK(PlayPlanned(h, t).boss.empty());
    REQUIRE(NextArena(h, 0));  // arena 3: the short length's easy boss
    CHECK(PlayPlanned(h, t).boss == "uEm40@200");
    REQUIRE(NextArena(h, 1));  // arena 4: the long length's hard boss
    CHECK(PlayPlanned(h, t).boss == "uEm43@201");
    CHECK(h.rc.state().ladder_beaten == std::vector<std::string>{"short:easy", "long:hard"});
    CHECK(h.rc.state().arena_count == 4);  // no finale: the short hard boss was not this run's
    CHECK_FALSE(NextArena(h, 0));
    const auto summary = h.rc.EndRun();
    REQUIRE(summary.ok());
    CHECK(summary.value().completed);
    CHECK(summary.value().arenas_cleared == 4);
    CHECK(h.rc.profile().stats.bosses_beaten.count("long:hard") == 1);
    CHECK(h.rc.profile().stats.bosses_beaten.count("finale") == 0);
    // A boss already beaten opens nothing new.
    REQUIRE(h.rc.StartRun("alpha", 7, "", "short").ok());
    CHECK(PlayToBoss(h, 1, t) == "uEm43@201");
    REQUIRE(h.rc.ContinueToRewards().ok());
    const auto again = h.rc.EndRun();
    REQUIRE(again.ok());
    CHECK(again.value().ladder_unlocks.empty());
}

TEST_CASE("the shipped 12-arena run: bosses on 4, 8 and 12, then the 13th arena's", "[ladder]") {
    // The user's ladder (2026-11-08; the game's names since 2026-11-19): 4 Uroboros / U-8 or
    // Popokarimu (2026-11-19), 8 Uroboros Mkono / Uroboros Aheri or Jill, 12 Uroboros Wesker, 13
    // Midnight Wesker.
    ContentLoadResult loaded = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : loaded.errors) UNSCOPED_INFO(e);
    REQUIRE(loaded.ok());
    std::vector<int> pool;
    for (const MapDef& m : loaded.content->maps()) {
        if (m.rotation || m.boss) pool.push_back(m.stage);
    }
    Profile climbed;
    climbed.stats.bosses_beaten = {"short:easy", "short:hard", "long:easy", "long:hard"};
    test::Harness h(loaded.content, climbed);
    h.rc.SetArenaPool(pool, 0);
    REQUIRE(h.rc.StartRun("chris", 9, "", "marathon").ok());
    CHECK(h.rc.state().arena_count == 12);
    const RunMap& map = h.rc.state().run_map;
    REQUIRE(map.layers.size() == 13);
    const auto keys = [&map](std::size_t layer) {
        std::vector<int> out;
        for (const RunMapNode& n : map.layers[layer]) out.push_back(n.map_key);
        return out;
    };
    // Since the Boss Alternative workshop (2026-12-17): two different bosses of the length at each, the second its Nightmare;
    // Uroboros Wesker alone at 12, as himself or as his Nightmare.
    const auto two = [&](std::size_t layer, std::vector<int> of) {
        const std::vector<int> k = keys(layer);
        REQUIRE(k.size() == 2);
        CHECK(k[0] != k[1]);
        for (const int key : k) CHECK(std::find(of.begin(), of.end(), key) != of.end());
        CHECK(map.layers[layer][0].nightmare.empty());
        CHECK_FALSE(map.layers[layer][1].nightmare.empty());
    };
    two(3, {103, 304, 108});
    two(7, {308, 511, 309});
    CHECK(keys(11) == std::vector<int>{508});  // his Nightmare once he was beaten
    CHECK(keys(12) == std::vector<int>{506});
    climbed.stats.bosses_beaten.insert("marathon:easy");
    test::Harness again(loaded.content, climbed);
    again.rc.SetArenaPool(pool, 0);
    REQUIRE(again.rc.StartRun("chris", 9, "", "marathon").ok());
    const auto& eleven = again.rc.state().run_map.layers[11];
    REQUIRE(eleven.size() == 2);
    CHECK(eleven[0].map_key == 508);
    CHECK(eleven[1].map_key == 508);
    CHECK(eleven[0].nightmare.empty());
    CHECK(eleven[1].nightmare == std::vector<std::string>{"own"});
    for (const std::size_t layer : {std::size_t{1}, std::size_t{2}, std::size_t{4}, std::size_t{10}}) {
        for (const int key : keys(layer)) {
            const MapDef* m = loaded.content->FindMapByStage(key);
            REQUIRE(m != nullptr);
            CHECK_FALSE(m->boss.has_value());
            CHECK(m->rotation);
        }
    }
}

TEST_CASE("the ladder's lengths must grow, and the finale's needs_hard name shorter lengths", "[ladder]") {
    ContentSources src = LadderSources();
    nlohmann::json eco = nlohmann::json::parse(src.economy);
    nlohmann::json bad = eco;
    bad["ladder"]["lengths"][1]["arenas"] = 3;  // as long as short
    src.economy = bad.dump();
    CHECK_FALSE(Content::LoadFromStrings(src).ok());
    bad = eco;
    bad["ladder"]["finale"]["needs_hard"] = {"long"};  // the finale's own length
    src.economy = bad.dump();
    CHECK_FALSE(Content::LoadFromStrings(src).ok());
    bad = eco;
    bad["ladder"]["finale"]["needs_hard"] = {"nope"};
    src.economy = bad.dump();
    CHECK_FALSE(Content::LoadFromStrings(src).ok());
    bad = eco;
    bad["ladder"]["finale"]["unlocked_by"] = {"short:hard"};  // the old key
    src.economy = bad.dump();
    CHECK_FALSE(Content::LoadFromStrings(src).ok());
    src.economy = eco.dump();
    CHECK(Content::LoadFromStrings(src).ok());
}

TEST_CASE("a long run's later arenas are harder, a boss's health by its length", "[ladder]") {
    Profile opened;
    opened.stats.bosses_beaten = {"short:easy", "short:hard"};
    test::Harness h(test::Load(LadderSources()), opened);
    h.rc.SetArenaPool({0, 1, 2, 103, 200, 201, 202}, 0);
    REQUIRE(h.rc.StartRun("alpha", 5, "", "long").ok());
    double t = 0.0;
    // Arenas 1 and 2: the route's budget; arena 3 (growth_from_arena): two more enemies.
    std::vector<int> budgets;
    for (int arena = 1; arena <= 3; ++arena) {
        h.rc.SetMapStage(-1);
        REQUIRE(h.rc.BeginArena(t).ok());
        budgets.push_back(h.rc.state().arenas.back().budget);
        test::KillN(h.rc, h.rc.RemainingEnemies(), t + 1.0);
        REQUIRE(h.rc.CompleteArena(t + 50.0).ok());
        REQUIRE(h.rc.ContinueToRewards().ok());
        REQUIRE(h.rc.ChooseReward(0).ok());
        REQUIRE(h.rc.LeaveShop().ok());
        REQUIRE(h.rc.ChooseRoute(0).ok());
        t += 100.0;
    }
    const RouteDef* r3 = h.rc.content().FindRoute(h.rc.state().arenas[2].route_id);
    REQUIRE(r3 != nullptr);
    CHECK(budgets[2] == r3->enemy_budget + 2);
    // The boss of a long run: 1.5x its map's health.
    const int boss = h.rc.PlannedMapKey();
    h.rc.SetMapStage(boss);
    REQUIRE(h.rc.BeginArena(t).ok());
    const auto spawns = h.rc.DirectorTick(t + 1.0, std::array<double, 3>{0, 0, 0});
    REQUIRE(spawns.size() == 1);
    CHECK(spawns[0].hp == 7500);  // Beast 5000 x 1.5
}

TEST_CASE("a boss in a sentence: its article, none for a person", "[ladder]") {
    const auto content = test::Load(LadderSources());
    const MapDef* beast = content->FindMapByStage(200);
    const MapDef* wesker = content->FindMapByStage(202);
    REQUIRE(beast != nullptr);
    REQUIRE(wesker != nullptr);
    CHECK(beast->boss->Phrase() == "the Beast");
    CHECK(wesker->boss->Phrase() == "Wesker");
}

TEST_CASE("a skin can be unlocked by beating a boss", "[ladder]") {
    ContentSources src = LadderSources();
    nlohmann::json characters = nlohmann::json::parse(src.characters);
    for (auto& c : characters["characters"]) {
        if (c["id"] != "alpha") continue;
        c["skins"] = nlohmann::json::array(
            {{{"id", "alpha_plain"}, {"name", "Plain"}},
             {{"id", "alpha_secret"}, {"name", "Secret"}, {"unlock_kind", "boss_beaten"}, {"unlock_boss", "boss:uEm81"},
              {"unlock_text", "A secret."}}});
    }
    src.characters = characters.dump();
    test::Harness locked(test::Load(src));
    CHECK(locked.rc.StartRun("alpha", 1, "alpha_secret").code == ErrorCode::Locked);
    Profile beaten;
    beaten.stats.bosses_beaten = {"boss:uEm81"};
    test::Harness h(test::Load(src), beaten);
    (void)h.rc.Characters();  // unlocks are evaluated with the profile
    REQUIRE(h.rc.StartRun("alpha", 1, "alpha_secret").ok());
}

TEST_CASE("a character whose every skin a boss locks is locked until one opens", "[ladder]") {
    ContentSources src = LadderSources();
    nlohmann::json characters = nlohmann::json::parse(src.characters);
    for (auto& c : characters["characters"]) {
        if (c["id"] != "alpha") continue;
        c["skins"] = nlohmann::json::array(
            {{{"id", "alpha_night"}, {"name", "Night"}, {"unlock_kind", "boss_beaten"}, {"unlock_boss", "boss:uEm81"},
              {"unlock_text", "Locked"}},
             {{"id", "alpha_star"}, {"name", "Star"}, {"unlock_kind", "boss_beaten"}, {"unlock_boss", "boss:uEm82"},
              {"unlock_text", "Locked"}}});
    }
    src.characters = characters.dump();
    const auto find = [](const std::vector<CharacterAvailability>& list, const std::string& id) {
        const auto it = std::find_if(list.begin(), list.end(), [&id](const CharacterAvailability& a) { return a.id == id; });
        REQUIRE(it != list.end());
        return *it;
    };
    test::Harness locked(test::Load(src));
    const CharacterAvailability before = find(locked.rc.Characters(), "alpha");
    CHECK(before.gate == CharacterGate::Locked);
    CHECK(before.unlock_text == "Locked");
    CHECK(before.challenge.target == 0);  // no "0 of 1 done": how it opens stays a secret
    CHECK(locked.rc.StartRun("alpha", 1).code == ErrorCode::Locked);

    Profile beaten;
    beaten.stats.bosses_beaten = {"boss:uEm82"};
    test::Harness h(test::Load(src), beaten);
    const CharacterAvailability after = find(h.rc.Characters(), "alpha");
    CHECK(after.gate == CharacterGate::Selectable);
    REQUIRE(after.skins.size() == 2);
    CHECK(after.skins[0].gate == CharacterGate::Locked);
    CHECK(after.skins[1].gate == CharacterGate::Selectable);
    CHECK(h.rc.StartRun("alpha", 1, "alpha_star").ok());
}

namespace {

// Endless (the user, 2026-11-19: "add endless mode"): LadderSources with an endless length opened by
// the short easy boss, a boss every 3 arenas, 50 percent stronger each round, paced as long.
ContentSources EndlessSources() {
    ContentSources src = LadderSources();
    nlohmann::json eco = nlohmann::json::parse(src.economy);
    eco["ladder"]["endless"] = {{"id", "endless"}, {"name", "Endless"}, {"unlocked_by", "short:easy"},
                                {"boss_every", 3},  {"boss_hp_per_round", 0.5}, {"paced_as", "long"}};
    src.economy = eco.dump();
    return src;
}

std::vector<int> LayerKeys(const RunMap& map, std::size_t layer) {
    std::vector<int> out;
    for (const RunMapNode& n : map.layers[layer]) out.push_back(n.map_key);
    return out;
}

}  // namespace

TEST_CASE("endless is locked until its key, and listed last", "[ladder][endless]") {
    test::Harness fresh(test::Load(EndlessSources()));
    const auto lengths = fresh.rc.LadderLengths();
    REQUIRE(lengths.size() == 3);
    CHECK(lengths.back().endless);
    CHECK(lengths.back().id == "endless");
    CHECK_FALSE(lengths.back().open);
    CHECK(lengths.back().unlocked_by == "short:easy");
    CHECK(lengths.back().boss_every == 3);
    CHECK(fresh.rc.StartRun("alpha", 1, "", "endless").code == ErrorCode::Locked);

    Profile opened;
    opened.stats.bosses_beaten = {"short:easy"};
    test::Harness h(test::Load(EndlessSources()), opened);
    CHECK(h.rc.LadderLengths().back().open);
    CHECK(h.rc.StartRun("alpha", 1, "", "endless").ok());
}

TEST_CASE("an endless run's map grows past each boss, the bosses stronger each round", "[ladder][endless]") {
    Profile opened;
    opened.stats.bosses_beaten = {"short:easy"};  // the short length's choices only: Beast or Giant
    test::Harness h(test::Load(EndlessSources()), opened);
    h.rc.SetArenaPool({0, 1, 2, 103, 200, 201, 202}, 0);
    REQUIRE(h.rc.StartRun("alpha", 7, "", "endless").ok());
    CHECK(h.rc.EndlessRun());
    CHECK(h.rc.state().arena_count == 3);
    REQUIRE(h.rc.state().run_map.layers.size() == 3);
    CHECK(LayerKeys(h.rc.state().run_map, 2) == std::vector<int>{200, 201});
    CHECK(h.rc.Snapshot(0.0).endless);
    double t = 0.0;
    // Arenas 1 and 2, then the Giant (the second choice) at arena 3.
    CHECK(PlayPlanned(h, t).boss.empty());
    REQUIRE(NextArena(h, 0));
    CHECK(PlayPlanned(h, t).boss.empty());
    REQUIRE(NextArena(h, 1));
    const Played first = PlayPlanned(h, t);
    CHECK(first.boss == "uEm43@201");
    CHECK(first.hp == 8000);  // round 0
    // Its boss down, the map reaches 3 more arenas and the run goes on.
    CHECK(h.rc.state().arena_count == 6);
    REQUIRE(h.rc.state().run_map.layers.size() == 6);
    for (const RunMapNode& n : h.rc.state().run_map.layers[2]) CHECK(n.next.size() == h.rc.state().run_map.layers[3].size());
    CHECK(LayerKeys(h.rc.state().run_map, 5) == std::vector<int>{200, 201});
    for (const int key : LayerKeys(h.rc.state().run_map, 3)) CHECK_FALSE(h.rc.content().FindMapByStage(key)->boss.has_value());
    // A boss beaten in endless counts as beaten, not for the ladder.
    CHECK(h.rc.profile().stats.bosses_beaten.count("boss:uEm43") == 1);
    CHECK(h.rc.profile().stats.bosses_beaten.count("short:hard") == 0);
    REQUIRE(NextArena(h, 0));
    CHECK(PlayPlanned(h, t).boss.empty());
    REQUIRE(NextArena(h, 0));
    CHECK(PlayPlanned(h, t).boss.empty());
    REQUIRE(NextArena(h, 0));
    const Played second = PlayPlanned(h, t);
    CHECK(second.boss == "uEm40@200");
    CHECK(second.hp == 7500);  // Beast 5000, round 1: x1.5
    CHECK(h.rc.state().arena_count == 9);
    REQUIRE(NextArena(h, 0));  // never complete
    CHECK(h.rc.state().phase != Phase::RunComplete);
}

TEST_CASE("an endless run gone on with after a break grows as one never left", "[ladder][endless]") {
    Profile opened;
    opened.stats.bosses_beaten = {"short:easy"};
    const std::vector<int> pool = {0, 1, 2, 103, 200, 201, 202};
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        INFO("seed " << seed);
        std::vector<std::string> grown;
        for (const bool left : {false, true}) {
            test::Harness h(test::Load(EndlessSources()), opened);
            h.rc.SetArenaPool(pool, 1);
            REQUIRE(h.rc.StartRun("alpha", seed, "", "endless").ok());
            double t = 0.0;
            (void)PlayPlanned(h, t);
            REQUIRE(NextArena(h, 0));
            if (left) {
                // CONTINUE RUN: the adapter names the maps again and no first one.
                REQUIRE(h.rc.SaveResumePoint("").ok());
                REQUIRE(h.rc.SuspendRun(t).ok());
                h.rc.SetArenaPool(pool, -1);
                REQUIRE(h.rc.ResumeRun().ok());
            }
            (void)PlayPlanned(h, t);
            REQUIRE(NextArena(h, 0));
            (void)PlayPlanned(h, t);  // the boss: the map grows
            REQUIRE(h.rc.state().run_map.layers.size() == 6);
            std::string text;
            for (std::size_t d = 0; d < 6; ++d)
                for (const int key : LayerKeys(h.rc.state().run_map, d)) text += std::to_string(key) + (d == 5 ? "!" : " ");
            grown.push_back(std::move(text));
        }
        CHECK(grown[0] == grown[1]);
    }
}

TEST_CASE("an endless run saved with blank arenas has its maps back from its next boss on", "[ladder][endless]") {
    // 0.3.9b and before: CONTINUE RUN in a game just started never told the run its maps, so the arenas its map grew by had
    // none (stage -1), hence no guests or big ones of other maps either (Discord "my record in the clouds", 2026-12-15).
    Profile opened;
    opened.stats.bosses_beaten = {"short:easy"};
    const std::vector<int> pool = {0, 1, 2, 103, 200, 201, 202};
    const auto blank = [](const RunMap& map, std::size_t layer) {
        const std::vector<int> keys = LayerKeys(map, layer);
        return std::count(keys.begin(), keys.end(), -1);
    };
    test::Harness first(test::Load(EndlessSources()), opened);
    first.rc.SetArenaPool(pool, 1);
    REQUIRE(first.rc.StartRun("alpha", 7, "", "endless").ok());
    double t = 0.0;
    (void)PlayPlanned(first, t);
    REQUIRE(NextArena(first, 0));
    REQUIRE(first.rc.SaveResumePoint("").ok());
    REQUIRE(first.rc.SuspendRun(t).ok());

    // The game started again: another controller, the same profile, no maps named.
    test::Harness old(test::Load(EndlessSources()), first.rc.profile());
    REQUIRE(old.rc.ResumeRun().ok());
    (void)PlayPlanned(old, t);
    REQUIRE(NextArena(old, 0));
    (void)PlayPlanned(old, t);  // the boss: the map grows
    REQUIRE(old.rc.state().run_map.layers.size() == 6);
    CHECK(blank(old.rc.state().run_map, 3) > 0);
    CHECK(blank(old.rc.state().run_map, 4) > 0);
    CHECK(blank(old.rc.state().run_map, 5) == 0);  // the boss arenas are the ladder's
    REQUIRE(NextArena(old, 0));
    REQUIRE(old.rc.SaveResumePoint("").ok());
    REQUIRE(old.rc.SuspendRun(t).ok());

    // The fixed one names them before it goes on: everything grown from here has its map.
    test::Harness fixed(test::Load(EndlessSources()), old.rc.profile());
    fixed.rc.SetArenaPool(pool, -1);
    REQUIRE(fixed.rc.ResumeRun().ok());
    for (int arena = 4; arena <= 6; ++arena) {
        (void)PlayPlanned(fixed, t);
        REQUIRE(NextArena(fixed, 0));
    }
    const RunMap& map = fixed.rc.state().run_map;
    REQUIRE(map.layers.size() == 9);
    for (std::size_t layer = 6; layer < 9; ++layer) CHECK(blank(map, layer) == 0);
}

TEST_CASE("Endless without bosses (online) grows by regular arenas only", "[ladder][endless][online_length]") {
    Profile opened;
    opened.stats.bosses_beaten = {"short:easy"};
    const auto content = test::Load(EndlessSources());
    RunControllerOptions options;
    options.capabilities = Capabilities::All();
    options.bosses = false;
    RunController rc(content, opened, options);
    rc.SetArenaPool({0, 1, 2, 103, 200, 201, 202}, 0);
    REQUIRE(rc.StartRun("alpha", 7, "", "endless").ok());
    REQUIRE(rc.state().arena_count == 3);
    double t = 0.0;
    for (int arena = 1; arena <= 4; ++arena) {
        rc.SetMapStage(-1);
        test::ClearArena(rc, t);
        t += 100.0;
        REQUIRE(rc.ContinueToRewards().ok());
        REQUIRE(rc.ChooseReward(0).ok());
        REQUIRE(rc.LeaveShop().ok());
        REQUIRE(rc.ChooseRoute(0).ok());
    }
    CHECK(rc.state().arena_count == 6);  // grown past arena 3 as after a boss
    REQUIRE(rc.state().run_map.layers.size() == 6);
    for (const auto& layer : rc.state().run_map.layers) {
        for (const RunMapNode& n : layer) CHECK_FALSE(content->FindMapByStage(n.map_key)->boss.has_value());
    }
    CHECK(rc.state().phase != Phase::RunComplete);
}

TEST_CASE("an endless run's shop before its boss still sells a reroll token", "[ladder][endless][shop]") {
    Profile opened;
    opened.stats.bosses_beaten = {"short:easy"};
    test::Harness h(test::Load(EndlessSources()), opened);
    h.rc.SetArenaPool({0, 1, 2, 103, 200, 201, 202}, 0);
    REQUIRE(h.rc.StartRun("alpha", 7, "", "endless").ok());
    REQUIRE(h.rc.state().arena_count == 3);
    double t = 0.0;
    bool token = false;
    PlayPlanned(h, t);
    REQUIRE(NextArenaToken(h, 0, token));
    CHECK(token);
    PlayPlanned(h, t);
    REQUIRE(NextArenaToken(h, 1, token));  // before arena 3 of 3: the map grows past its boss
    CHECK(token);
}

TEST_CASE("endless bosses: the open lengths in turn, then the finale's once won", "[ladder][endless]") {
    Profile opened;
    opened.stats.bosses_beaten = {"short:easy", "short:hard"};  // long open, its easy boss only
    test::Harness h(test::Load(EndlessSources()), opened);
    REQUIRE(h.rc.StartRun("alpha", 3, "", "endless").ok());
    CHECK(h.rc.EndlessBossesAt(3) == std::vector<int>{200, 201});
    CHECK(h.rc.EndlessBossesAt(6) == std::vector<int>{200});
    CHECK(h.rc.EndlessBossesAt(9) == std::vector<int>{200, 201});
    CHECK(h.rc.EndlessBossesAt(4).empty());
    CHECK(h.rc.EndlessBossHpMult(3) == Catch::Approx(1.0));
    CHECK(h.rc.EndlessBossHpMult(6) == Catch::Approx(1.5));   // long's
    CHECK(h.rc.EndlessBossHpMult(9) == Catch::Approx(1.5));   // short's, round 1
    CHECK(h.rc.EndlessBossHpMult(12) == Catch::Approx(2.25));  // long's, round 1
    CHECK(h.rc.EndlessBossHpMult(5) == Catch::Approx(1.0));

    Profile won;
    won.stats.bosses_beaten = {"short:easy", "short:hard", "long:easy", "finale"};
    test::Harness w(test::Load(EndlessSources()), won);
    REQUIRE(w.rc.StartRun("alpha", 3, "", "endless").ok());
    CHECK(w.rc.EndlessBossesAt(6) == std::vector<int>{200, 201});
    CHECK(w.rc.EndlessBossesAt(9) == std::vector<int>{202});
    CHECK(w.rc.EndlessBossHpMult(9) == Catch::Approx(2.0));
    CHECK(w.rc.EndlessBossesAt(12) == std::vector<int>{200, 201});
}

// The user, 2026-12-04: "infinite runs what are the bosses? I think after 13th stage we should just scramble them, and you get
// less and less options and they are selected at random, of course the question is, do they scale?"
TEST_CASE("endless past scramble_after: every open boss drawn at random, fewer to choose from, each with its length's health", "[ladder][endless]") {
    const auto sources = [] {
        ContentSources src = EndlessSources();
        nlohmann::json eco = nlohmann::json::parse(src.economy);
        eco["ladder"]["endless"]["scramble_after"] = 7;
        eco["ladder"]["endless"]["scramble_choices"] = {3, 2, 1};
        src.economy = eco.dump();
        return src;
    };
    Profile won;
    won.stats.bosses_beaten = {"short:easy", "short:hard", "long:easy", "finale"};  // 200 and 201 twice, the finale's 202
    test::Harness h(test::Load(sources()), won);
    REQUIRE(h.rc.StartRun("alpha", 3, "", "endless").ok());
    // Up to arena 7: the lengths in turn, as before.
    CHECK(h.rc.EndlessBossesAt(3) == std::vector<int>{200, 201});
    CHECK(h.rc.EndlessBossesAt(6) == std::vector<int>{200, 201});
    // Past it: 3, then 2, then 1 drawn among 200, 201 and 202, none twice.
    const auto drawn = [&](int arena) {
        std::vector<int> b = h.rc.EndlessBossesAt(arena);
        std::sort(b.begin(), b.end());
        CHECK(std::adjacent_find(b.begin(), b.end()) == b.end());
        for (const int k : b) CHECK((k == 200 || k == 201 || k == 202));
        return b;
    };
    CHECK(drawn(9) == std::vector<int>{200, 201, 202});
    CHECK(drawn(12).size() == 2);
    CHECK(drawn(15).size() == 1);
    CHECK(drawn(18).size() == 1);
    CHECK(drawn(30).size() == 1);
    CHECK(h.rc.EndlessBossesAt(10).empty());
    // The same for the same seed.
    test::Harness again(test::Load(sources()), won);
    REQUIRE(again.rc.StartRun("alpha", 3, "", "endless").ok());
    for (const int arena : {9, 12, 15, 18, 21}) CHECK(again.rc.EndlessBossesAt(arena) == h.rc.EndlessBossesAt(arena));
    // Each its own length's health, 50 percent more each time round (three turns: short, long, the finale).
    CHECK(h.rc.EndlessBossHpMult(9, 202) == Catch::Approx(2.0));   // the finale's, round 0
    CHECK(h.rc.EndlessBossHpMult(9, 200) == Catch::Approx(1.0));   // short's
    CHECK(h.rc.EndlessBossHpMult(12, 202) == Catch::Approx(3.0));  // round 1
    CHECK(h.rc.EndlessBossHpMult(12, 200) == Catch::Approx(1.5));
    CHECK(h.rc.EndlessBossHpMult(6, 200) == Catch::Approx(1.5));   // not scrambled: the long's turn
}

TEST_CASE("a boss scaled past the health cap has the cap and takes the player's damage divided by how far past it was", "[ladder]") {
    ContentSources src = LadderSources();
    nlohmann::json eco = nlohmann::json::parse(src.economy);
    eco["ladder"]["boss_hp_cap"] = 4000;
    src.economy = eco.dump();
    test::Harness h(test::Load(src));
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    h.rc.SetMapStage(201);  // the Giant, 8000
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.director() != nullptr);
    REQUIRE(h.rc.director()->BossHp() == 8000);
    HitContext hit;
    hit.now = 1.0;
    hit.base_damage = 100.0;
    const double plain = h.rc.ComputeOutgoingMultiplier(hit).breakdown.route_mult;
    hit.target_is_boss = true;
    CHECK(h.rc.ComputeOutgoingMultiplier(hit).breakdown.route_mult == Catch::Approx(plain * 0.5));
    // Under the cap: as it was.
    ContentSources under = LadderSources();
    nlohmann::json eco2 = nlohmann::json::parse(under.economy);
    eco2["ladder"]["boss_hp_cap"] = 32767;
    under.economy = eco2.dump();
    test::Harness u(test::Load(under));
    REQUIRE(u.rc.StartRun("alpha", 7).ok());
    u.rc.SetMapStage(201);
    REQUIRE(u.rc.BeginArena(0.0).ok());
    const double before = u.rc.ComputeOutgoingMultiplier(hit).breakdown.route_mult;
    hit.target_is_boss = false;
    CHECK(u.rc.ComputeOutgoingMultiplier(hit).breakdown.route_mult == Catch::Approx(before));
}

TEST_CASE("the shipped endless: opened by the 8-arena run, its bosses those of the open lengths", "[ladder][endless]") {
    ContentLoadResult loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& endless = loaded.content->economy().ladder.endless;
    CHECK(endless.id == "endless");
    CHECK(endless.unlocked_by == "long:easy");
    CHECK(endless.boss_every == 4);
    Profile climbed;
    climbed.stats.bosses_beaten = {"short:easy", "short:hard", "long:easy"};
    test::Harness h(loaded.content, climbed);
    REQUIRE(h.rc.StartRun("chris", 5, "", "endless").ok());
    // Since the Boss Alternative workshop (2026-12-17): two different bosses of the turn's length, the second its Nightmare.
    const auto of = [](const std::vector<int>& keys, std::vector<int> from) {
        return keys.size() == 2 && keys[0] != keys[1] &&
               std::all_of(keys.begin(), keys.end(), [&](int k) { return std::find(from.begin(), from.end(), k) != from.end(); });
    };
    CHECK(of(h.rc.EndlessBossesAt(4), {103, 304, 108}));
    CHECK(of(h.rc.EndlessBossesAt(8), {308, 511, 309}));
    CHECK(of(h.rc.EndlessBossesAt(12), {103, 304, 108}));  // marathon not open yet
    // Past the 13th: two of the six open ones; from the 24th the Nightmare alone.
    CHECK(endless.scramble_after == 13);
    CHECK(of(h.rc.EndlessBossesAt(16), {103, 304, 108, 308, 511, 309}));
    CHECK(of(h.rc.EndlessBossesAt(20), {103, 304, 108, 308, 511, 309}));
    CHECK(h.rc.EndlessBossesAt(24).size() == 1);
    CHECK(h.rc.EndlessBossesAt(28).size() == 1);
    CHECK(loaded.content->economy().ladder.boss_hp_cap == 32767);
}

namespace {

// The ladder's maps with heavyweights (Arena Zero an Executioner, Arena One a Chainsaw, Arena Two none) and champions.
ContentSources ChampionSources(ContentSources src) {
    nlohmann::json maps = nlohmann::json::parse(src.maps);
    for (auto& m : maps["maps"]) {
        if (m["stage"] == 0) m["roster"] = {{{"class", "uEm10"}}, {{"class", "uEm20"}, {"special", true}}};
        if (m["stage"] == 1) m["roster"] = {{{"class", "uEm10"}, {"weight", 3}}, {{"class", "uEm11"}}, {{"class", "uEm22"}, {"special", true}}};
    }
    src.maps = maps.dump();
    nlohmann::json eco = nlohmann::json::parse(src.economy);
    eco["champions"] = {{"hp_mult", 2.0}, {"add_at", {0.5}}, {"adds", 3},
                        {"classes", {{{"class", "uEm22"}, {"name", "Chainsaw"}, {"hp", 7000}},
                                     {{"class", "uEm20"}, {"name", "Executioner"}, {"hp", 8000}}}}};
    src.economy = eco.dump();
    return src;
}

RunControllerOptions OnlineOptions(bool champions) {
    RunControllerOptions options;
    options.capabilities = Capabilities::All();
    options.bosses = false;
    options.champions = champions;
    return options;
}

std::vector<std::size_t> ChampionLayers(const RunState& s) {
    std::vector<std::size_t> out;
    for (std::size_t l = 0; l < s.run_map.layers.size(); ++l) {
        const auto& layer = s.run_map.layers[l];
        if (std::any_of(layer.begin(), layer.end(), [](const RunMapNode& n) { return n.champion; })) out.push_back(l);
    }
    return out;
}

}  // namespace

TEST_CASE("Online champion fights stand where the bosses would be: the ladder's boss arenas, endless every boss_every",
          "[ladder][champions][online_length]") {
    Profile seasoned;
    seasoned.stats.bosses_beaten = {"short:easy", "short:hard", "long:easy", "long:hard"};
    const auto content = test::Load(ChampionSources(EndlessSources()));
    REQUIRE(content->economy().champions.classes.size() == 2);
    CHECK(content->economy().champions.hp_mult == Catch::Approx(2.0));
    // A map's champion: the first class of the list its roster holds; none on a map without one.
    CHECK(content->economy().champions.For(*content->FindMapByStage(0))->name == "Executioner");
    CHECK(content->economy().champions.For(*content->FindMapByStage(1))->name == "Chainsaw");
    CHECK(content->economy().champions.For(*content->FindMapByStage(2)) == nullptr);
    for (const auto& [length, arenas] : std::vector<std::pair<const char*, std::vector<std::size_t>>>{{"short", {2}}, {"long", {2, 3}}}) {
        INFO(length);
        RunController rc(content, seasoned, OnlineOptions(true));
        rc.SetArenaPool({0, 1}, 0);
        REQUIRE(rc.StartRun("alpha", 4, "", length).ok());
        CHECK(ChampionLayers(rc.state()) == arenas);  // short's boss arena 3; long's 3 (short's) and 4
        for (const std::size_t l : arenas) {
            for (const RunMapNode& n : rc.state().run_map.layers[l]) CHECK(n.champion);
        }
    }
    // A map without a champion stays a regular arena there.
    {
        RunController rc(content, seasoned, OnlineOptions(true));
        rc.SetArenaPool({0, 1, 2}, 0);
        REQUIRE(rc.StartRun("alpha", 9, "", "long").ok());
        for (const auto& layer : rc.state().run_map.layers) {
            for (const RunMapNode& n : layer) {
                if (n.champion) CHECK(n.map_key != 2);
            }
        }
    }
    // No champions without the option, nor with bosses.
    {
        RunController rc(content, seasoned, OnlineOptions(false));
        rc.SetArenaPool({0, 1}, 0);
        REQUIRE(rc.StartRun("alpha", 4, "", "long").ok());
        CHECK(ChampionLayers(rc.state()).empty());
    }
    {
        RunControllerOptions withBosses = OnlineOptions(true);
        withBosses.bosses = true;
        RunController rc(content, seasoned, withBosses);
        rc.SetArenaPool({0, 1, 200, 201}, 0);
        REQUIRE(rc.StartRun("alpha", 4, "", "long").ok());
        CHECK(ChampionLayers(rc.state()).empty());
    }
    // Endless: every boss_every (3), the grown arenas too.
    RunController rc(content, seasoned, OnlineOptions(true));
    rc.SetArenaPool({0, 1}, 0);
    REQUIRE(rc.StartRun("alpha", 7, "", "endless").ok());
    CHECK(ChampionLayers(rc.state()) == std::vector<std::size_t>{2});
    double t = 0.0;
    for (int arena = 1; arena <= 3; ++arena) {
        rc.SetMapStage(-1);
        test::ClearArena(rc, t);
        t += 100.0;
        REQUIRE(rc.ContinueToRewards().ok());
        REQUIRE(rc.ChooseReward(0).ok());
        REQUIRE(rc.LeaveShop().ok());
        REQUIRE(rc.ChooseRoute(0).ok());
    }
    REQUIRE(rc.state().arena_count == 6);
    CHECK(ChampionLayers(rc.state()) == std::vector<std::size_t>{2, 5});
}

TEST_CASE("A champion fight is the map's heavyweight alone at its health; it calls its adds as it falls; no boss is beaten",
          "[ladder][champions][online_length]") {
    Profile seasoned;
    seasoned.stats.bosses_beaten = {"short:easy", "short:hard", "long:easy", "long:hard"};
    const auto content = test::Load(ChampionSources(LadderSources()));
    RunController rc(content, seasoned, OnlineOptions(true));
    rc.SetArenaPool({0, 1}, 0);
    REQUIRE(rc.StartRun("alpha", 4, "", "short").ok());
    double t = 0.0;
    for (int arena = 1; arena <= 2; ++arena) {
        rc.SetMapStage(-1);
        test::ClearArena(rc, t);
        t += 100.0;
        REQUIRE(rc.ContinueToRewards().ok());
        REQUIRE(rc.ChooseReward(0).ok());
        REQUIRE(rc.LeaveShop().ok());
        if (arena == 2) {
            // The vote names the champion of each choice.
            const auto offers = rc.Snapshot(t).route_offers;
            REQUIRE_FALSE(offers.empty());
            for (const auto& o : offers) {
                CHECK_FALSE(o.boss);
                CHECK(o.detail.find("Champion fight, the ") != std::string::npos);
            }
        }
        REQUIRE(rc.ChooseRoute(0).ok());
    }
    const int stage = rc.PlannedMapKey();
    const auto* expected = content->economy().champions.For(*content->FindMapByStage(stage));
    REQUIRE(expected != nullptr);
    CHECK(rc.Snapshot(t).run_map[2][static_cast<std::size_t>(rc.state().map_node)].champion_name == expected->name);
    rc.SetMapStage(stage);
    REQUIRE(rc.BeginArena(t).ok());
    REQUIRE(rc.Champion() == expected);
    CHECK(rc.RemainingEnemies() == 1);
    CHECK(rc.ChampionPhases() == 2);
    CHECK(rc.ChampionPhase() == 1);
    const auto spawns = rc.DirectorTick(t + 1.0, std::array<double, 3>{0, 0, 0});
    REQUIRE(spawns.size() == 1);
    CHECK(spawns[0].boss);
    CHECK(spawns[0].unit_class == expected->unit_class);
    CHECK(spawns[0].hp == expected->hp * 2);  // hp_mult 2, short's boss multiplier 1, one player
    rc.DirectorSpawned(spawns[0].ticket, "champion");
    // Its health falls: past the half it calls three of the map's most common regular enemy, once.
    CHECK(rc.ChampionHealth(0.8, t + 2.0) == 0);
    CHECK(rc.ChampionHealth(0.45, t + 3.0) == 3);
    CHECK(rc.ChampionPhase() == 2);
    CHECK(rc.ChampionHealth(0.2, t + 4.0) == 0);
    const auto adds = rc.DirectorTick(t + 5.0, std::array<double, 3>{0, 0, 0});
    REQUIRE(adds.size() == 3);
    for (const auto& a : adds) {
        CHECK(a.add);
        CHECK_FALSE(a.boss);
        CHECK(a.unit_class == "uEm10");
    }
    CHECK(rc.RemainingEnemies() == 1);  // the adds are outside the arena's count
    // The champion falls: the arena is complete and the run with it (short ends here); no boss is beaten.
    KillEvent kill;
    kill.now = t + 6.0;
    kill.by_player = true;
    kill.enemy_id = "champion";
    REQUIRE(rc.OnEnemyKilled(kill).counted);
    REQUIRE(rc.IsArenaComplete());
    REQUIRE(rc.CompleteArena(t + 30.0).ok());
    CHECK(rc.Champion() == nullptr);
    CHECK(rc.state().ladder_beaten.empty());
    CHECK(rc.profile().stats.bosses_beaten.count("boss:" + expected->unit_class) == 0);
}

TEST_CASE("group bar limits compensate only the missing HP on that bar", "[ladder]") {
    CHECK(BossBarDamage(40950, 32767, false) == Catch::Approx(32767.0 / 40950));
    CHECK(BossBarDamage(50700, 32767, false) == Catch::Approx(32767.0 / 50700));
    CHECK(BossBarDamage(38025, 32767, true) == Catch::Approx(32000.0 / 38025));
    CHECK(BossBarDamage(31200, 32767, false) == 1.0);
    CHECK(BossBarDamage(18720, 32767, true) == 1.0);
}
