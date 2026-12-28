// The Executioner's Promise (configs/stops.json "executioner"; the Next Improvements workshop, 2026-12-10: "An Executioner who
// can't be hurt while one of his men stands", kept with 12 men; decided "Take the bet: kill his 12 men, then he falls to one
// hit; 9,000 Naira + an epic pick", "Go for him alone: no men, double health; a champion's reward x1.5", "Slip away: he breaks
// into your next arena (the Marked curse for one arena)", "Public Assembly"). The shipped stop, a champion fight with men (the
// run counts them; the adapter refuses his damage while one stands and drops him to one hit after), one alone, the big one who
// follows you, the save in between, the loader's checks, and the arena's card (guards_card.h).
#include <algorithm>
#include <array>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "../adapters/re5/src/guards_card.h"
#include "rm/run_resume.h"
#include "rm/stops.h"
#include "test_support.h"

using namespace rm;
using namespace rmre5;

namespace {

constexpr int kPublicAssembly = 0;

// The shipped content with The Executioner's Promise as the only stop, on every layer one can be (`edit` changes stops.json).
std::shared_ptr<const Content> PromiseContent(const std::function<void(nlohmann::json&)>& edit = {}) {
    std::vector<std::string> errors;
    ContentSources src = ReadContentSources(test::ConfigDir(), &errors);
    REQUIRE(errors.empty());
    nlohmann::json stops = nlohmann::json::parse(src.stops);
    nlohmann::json only = nlohmann::json::array();
    for (const nlohmann::json& s : stops["stops"]) {
        if (s["id"] == "executioner") only.push_back(s);
    }
    REQUIRE(only.size() == 1);
    stops["stops"] = only;
    stops["layer_chance"] = 1.0;
    if (edit) edit(stops);
    src.stops = stops.dump();
    return test::Load(src);
}

// ... with economy.json changed too.
std::shared_ptr<const Content> PromiseContentEconomy(const std::function<void(nlohmann::json&)>& economy) {
    std::vector<std::string> errors;
    ContentSources src = ReadContentSources(test::ConfigDir(), &errors);
    REQUIRE(errors.empty());
    nlohmann::json stops = nlohmann::json::parse(src.stops);
    nlohmann::json only = nlohmann::json::array();
    for (const nlohmann::json& s : stops["stops"]) {
        if (s["id"] == "executioner") only.push_back(s);
    }
    stops["stops"] = only;
    stops["layer_chance"] = 1.0;
    src.stops = stops.dump();
    nlohmann::json eco = nlohmann::json::parse(src.economy);
    economy(eco);
    src.economy = eco.dump();
    return test::Load(src);
}

// The Naira the run was paid for `reason` (CurrencyChanged).
std::int64_t NairaFor(const MemorySink& sink, const std::string& reason) {
    std::int64_t sum = 0;
    for (const Event& e : sink.events) {
        if (e.type != EventType::CurrencyChanged) continue;
        const FieldValue* r = e.Find("reason");
        const std::string* v = r != nullptr ? std::get_if<std::string>(r) : nullptr;
        const FieldValue* d = e.Find("delta");
        const std::int64_t* n = d != nullptr ? std::get_if<std::int64_t>(d) : nullptr;
        if (v != nullptr && *v == reason && n != nullptr) sum += *n;
    }
    return sum;
}

// How many of the offer's choices are of `rarity`.
int OfferOf(const RunController& rc, Rarity rarity) {
    return static_cast<int>(std::count_if(rc.state().reward_offer.begin(), rc.state().reward_offer.end(),
                                          [&](const RewardChoice& c) { return c.rarity == rarity; }));
}

// The route choice that leads to the next layer's "?" node (-1: none).
int StopChoiceIndex(const RunController& rc) {
    const auto& layers = rc.state().run_map.layers;
    const auto& next = layers[static_cast<std::size_t>(rc.state().map_layer + 1)];
    const auto& choices = rc.RouteChoices();
    for (std::size_t i = 0; i < choices.size(); ++i) {
        if (choices[i].node >= 0 && next[static_cast<std::size_t>(choices[i].node)].stop) return static_cast<int>(i);
    }
    return -1;
}

// A run whose second layer has the stop: its first arena cleared (no map stage: plain kills), its reward and shop, then the
// stop's scene. The seed it took.
template <class H>  // test::Harness, or one of other options (NoElites)
std::uint64_t ToTheStop(H& h, double& t, std::uint64_t from = 1) {
    std::vector<int> pool;
    for (const MapDef& m : h.rc.content().maps()) {
        if (m.rotation) pool.push_back(m.stage);
    }
    for (std::uint64_t seed = from; seed < from + 60; ++seed) {
        h.rc.SetArenaPool(pool, pool[seed % pool.size()]);
        REQUIRE(h.rc.StartRun("chris", seed).ok());
        t = 0.0;
        test::ClearArena(h.rc, t);
        t += 100.0;
        REQUIRE(h.rc.ContinueToRewards().ok());
        REQUIRE(h.rc.ChooseReward(0).ok());
        REQUIRE(h.rc.LeaveShop().ok());
        const int stop = StopChoiceIndex(h.rc);
        if (stop >= 0) {
            REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(stop), t).ok());
            REQUIRE(h.rc.phase() == Phase::Stop);
            REQUIRE(h.rc.CurrentStop() != nullptr);
            REQUIRE(h.rc.CurrentStop()->id == "executioner");
            return seed;
        }
        REQUIRE(h.rc.AbandonRun(t).ok());
        REQUIRE(h.rc.EndRun().ok());
    }
    FAIL("no seed put the stop on the second layer");
    return 0;
}

// The stop's events of `trigger` (PerkTriggered, source "stop").
int StopEvents(const MemorySink& sink, const std::string& trigger) {
    int n = 0;
    for (const Event& e : sink.events) {
        if (e.type != EventType::PerkTriggered) continue;
        const FieldValue* f = e.Find("trigger");
        const std::string* v = f != nullptr ? std::get_if<std::string>(f) : nullptr;
        if (v != nullptr && *v == trigger) ++n;
    }
    return n;
}

// A number field of the last ArenaStarted event (-1: none).
double ArenaStartedField(const MemorySink& sink, std::string_view key) {
    for (auto it = sink.events.rbegin(); it != sink.events.rend(); ++it) {
        if (it->type != EventType::ArenaStarted) continue;
        const FieldValue* f = it->Find(key);
        if (f == nullptr) return -1.0;
        if (const auto* i = std::get_if<std::int64_t>(f)) return static_cast<double>(*i);
        if (const auto* d = std::get_if<double>(f)) return *d;
        return -1.0;
    }
    return -1.0;
}

std::string ArenaStartedText(const MemorySink& sink, std::string_view key) {
    for (auto it = sink.events.rbegin(); it != sink.events.rend(); ++it) {
        if (it->type != EventType::ArenaStarted) continue;
        const FieldValue* f = it->Find(key);
        const std::string* v = f != nullptr ? std::get_if<std::string>(f) : nullptr;
        return v != nullptr ? *v : std::string();
    }
    return {};
}

void Kill(RunController& rc, const std::string& id, double now, bool boss = false) {
    KillEvent k;
    k.now = now;
    k.by_player = true;
    k.enemy_id = id;
    k.target_is_boss = boss;
    const KillOutcome out = rc.OnEnemyKilled(k);
    CHECK_FALSE(out.ignored);
}

// What the director asked for: the champion and his men, each answered as spawned.
struct Spawned {
    std::string boss;
    std::vector<std::string> men;
    std::set<std::string> classes;
};

void Answer(RunController& rc, const std::vector<SpawnRequest>& asked, Spawned& out, int& serial) {
    for (const SpawnRequest& r : asked) {
        const std::string id = (r.boss ? "boss" : "man") + std::to_string(++serial);
        rc.DirectorSpawned(r.ticket, id);
        if (r.boss) {
            out.boss = id;
        } else {
            CHECK(r.add);  // his men are his adds: the arena clears on him
            out.men.push_back(id);
            out.classes.insert(r.unit_class);
        }
    }
}

}  // namespace

TEST_CASE("the shipped Executioner's Promise: appended, on Public Assembly, 12 men or him alone at double health, or he follows",
          "[stops][promise]") {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : shipped.errors) UNSCOPED_INFO(e);
    REQUIRE(shipped.ok());
    const Content& c = *shipped.content;
    const StopDef* stop = c.stops().Find("executioner");
    REQUIRE(stop != nullptr);
    CHECK(c.stops().stops.back().id == "executioner");  // appended: the online wire names a stop by its place
    CHECK(stop->title == "The Executioner's Promise");
    CHECK(stop->map == kPublicAssembly);  // the picture behind its scene
    REQUIRE(stop->choices.size() == 3);
    // Take the bet.
    const StopChoice& bet = stop->choices[0];
    CHECK(bet.chance == 1.0);
    CHECK(bet.win.next.fight == "champion");
    CHECK(bet.win.next.guards == 12);
    CHECK(bet.win.next.map == kPublicAssembly);
    CHECK_FALSE(bet.win.next.no_adds);
    CHECK(bet.win.next.champion_hp_mult == 1.0);
    CHECK(bet.fight_win.naira == 9000);
    CHECK(bet.fight_win.reward == "epic");
    // Go for him alone: a champion's reward (The Champion's Legendary pick and 30 Credits) x1.5.
    const StopChoice& alone = stop->choices[1];
    CHECK(alone.win.next.fight == "champion");
    CHECK(alone.win.next.no_adds);
    CHECK(alone.win.next.guards == 0);
    CHECK(alone.win.next.champion_hp_mult == 2.0);
    CHECK(alone.win.next.map == kPublicAssembly);
    const StopDef* champion = c.stops().Find("champion");
    REQUIRE(champion != nullptr);
    CHECK(alone.fight_win.reward == champion->choices[0].fight_win.reward);
    CHECK(alone.fight_win.credits * 2 == champion->choices[0].fight_win.credits * 3);
    // Slip away: no fight, he breaks into the next arena midway (the Marked curse's way), not at its start.
    const StopChoice& slip = stop->choices[2];
    CHECK(slip.win.next.fight.empty());
    CHECK(slip.win.next.break_in_class == "uEm20");
    CHECK_FALSE(slip.win.next.break_in_start);
    // Public Assembly's champion is the Executioner, and he is one of the big ones that break in.
    const MapDef* pa = c.FindMapByStage(kPublicAssembly);
    REQUIRE(pa != nullptr);
    CHECK(pa->name == "Public Assembly");
    CHECK_FALSE(pa->boss.has_value());
    const auto* heavy = c.economy().champions.For(*pa);
    REQUIRE(heavy != nullptr);
    CHECK(heavy->unit_class == "uEm20");
    const auto& big = c.economy().break_ins.classes;
    CHECK(std::find(big.begin(), big.end(), "uEm20") != big.end());
    // Online since 2026-12-22 (card E): his 18 men between you, him alone; slipping away as solo's since 2026-12-28 (Online: the
    // next batch, R: the Executioner himself breaks in, a big one both PCs load with the stage as any break-in's).
    CHECK(StopOnlineGap(c, *stop).empty());
    const StopDef online = OnlineVersion(*stop);
    CHECK(online.choices[0].win.next.guards == 18);
    CHECK(online.choices[1].win.next.no_adds);
    CHECK(online.choices[2].win.next.break_in_class == "uEm20");
    CHECK_FALSE(online.choices[2].win.next.break_in_start);
    CHECK_FALSE(stop->choices[2].online.has_value());  // solo's own
}

TEST_CASE("Take the bet: his 12 men from the map's regulars, refilled to the alive cap; he takes nothing until the last falls",
          "[stops][promise]") {
    test::Harness h(PromiseContent());
    double t = 0.0;
    ToTheStop(h, t);
    REQUIRE(h.rc.ChooseStop(0, false, t).ok());
    CHECK(h.rc.phase() == Phase::RouteSelection);
    CHECK(h.rc.PlannedMapKey() == kPublicAssembly);  // the fight is on Public Assembly whatever the node was
    CHECK(h.rc.state().stop_next.guards == 12);

    // A save in between keeps his men.
    RunState back;
    REQUIRE(ParseRunResume(SerializeRunResume(h.rc.state()), back).ok());
    CHECK(back.stop_next.fight == "champion");
    CHECK(back.stop_next.guards == 12);
    CHECK(back.stop_next.map == kPublicAssembly);
    CHECK(back.stop_next.fight_stop == "executioner");
    CHECK(back.stop_next.fight_choice == 0);

    h.rc.SetMapStage(kPublicAssembly);
    h.sink.Clear();
    REQUIRE(h.rc.BeginArena(t).ok());
    REQUIRE(h.rc.Champion() != nullptr);
    CHECK(h.rc.Champion()->unit_class == "uEm20");
    CHECK(h.rc.ChampionGuards() == 12);
    CHECK(h.rc.ChampionGuardsLeft() == 12);  // none asked for yet: all still to come
    CHECK(h.rc.ChampionPhases() == 1);       // his men are his adds: no phases of adds as his health falls
    const int atOnce = static_cast<int>(ArenaStartedField(h.sink, "stop_guards_at_once"));
    CHECK(ArenaStartedField(h.sink, "stop_guards") == 12.0);
    CHECK(atOnce >= 6);
    CHECK(atOnce <= 12);
    // A Bonus Time picked up now starts at once: a kills' card against his men (a boss's would wait for hits he never takes).
    REQUIRE(h.rc.OnBonusTime(t + 0.5, {}) == 1.0);
    const auto card = h.rc.BonusMission(t + 0.5);
    REQUIRE(card);
    const MissionDef* mission = h.rc.content().missions().Find(card->state.id);
    REQUIRE(mission != nullptr);
    CHECK_FALSE(IsBossKind(mission->kind));

    // The first ticks: him and as many of his men as the arena holds at once, the map's regulars.
    Spawned out;
    int serial = 0;
    double now = t + 1.0;
    for (int i = 0; i < 20; ++i, now += 0.5) Answer(h.rc, h.rc.DirectorTick(now, std::nullopt), out, serial);
    CHECK_FALSE(out.boss.empty());
    CHECK(static_cast<int>(out.men.size()) == atOnce);
    // The map's regulars: its Majini and their Kijuju look (MapEnemy::look; online too since 2026-12-28).
    for (const std::string& cls : out.classes) CHECK((cls == "uEm10" || cls == "uEm11" || cls == "uEm1d"));
    CHECK(h.rc.ChampionGuardsLeft() == 12);
    // His health falling calls no adds (he cannot be hurt now anyway: the adapter refuses it).
    CHECK(h.rc.ChampionHealth(0.2, now) == 0);

    // Each man down is one fewer; one more comes while some are still to come.
    std::size_t killed = 0;
    Kill(h.rc, out.men[killed++], now);
    CHECK(h.rc.ChampionGuardsLeft() == 11);
    const std::size_t before = out.men.size();
    for (int i = 0; i < 6; ++i, now += 0.5) Answer(h.rc, h.rc.DirectorTick(now, std::nullopt), out, serial);
    if (atOnce < 12) {
        CHECK(out.men.size() == before + 1);
    } else {
        CHECK(out.men.size() == before);  // all 12 were out at once
    }

    // All of them: then (once, said as an event) he falls to one hit, and his death clears the arena with its prize.
    for (int guard = 0; guard < 40 && h.rc.ChampionGuardsLeft() > 0; ++guard) {
        while (killed < out.men.size()) Kill(h.rc, out.men[killed++], now);
        for (int i = 0; i < 4; ++i, now += 0.5) Answer(h.rc, h.rc.DirectorTick(now, std::nullopt), out, serial);
    }
    CHECK(out.men.size() == 12);
    CHECK(h.rc.ChampionGuardsLeft() == 0);
    CHECK(StopEvents(h.sink, "guards_down") == 1);
    for (int i = 0; i < 4; ++i, now += 0.5) CHECK(h.rc.DirectorTick(now, std::nullopt).empty());  // no thirteenth
    CHECK(StopEvents(h.sink, "guards_down") == 1);
    CHECK_FALSE(h.rc.IsArenaComplete());
    Kill(h.rc, out.boss, now, true);
    CHECK(h.rc.IsArenaComplete());
    const Result<ArenaResult> done = h.rc.CompleteArena(now);
    REQUIRE(done.ok());
    CHECK(done->stop_title == "The Executioner's Promise");
    CHECK(NairaFor(h.sink, "stop_fight") == 9000);
    CHECK(StopEvents(h.sink, "fight_cut") == 0);
    CHECK(OfferOf(h.rc, Rarity::Epic) >= 1);  // the stop's Epic pick (a box of Epic loot)
}

TEST_CASE("Take the bet, ended from the RUN card: no 9,000 and no Epic pick (END THIS ARENA opens a minute in)", "[stops][promise]") {
    test::Harness h(PromiseContent());
    double t = 0.0;
    ToTheStop(h, t);
    REQUIRE(h.rc.ChooseStop(0, false, t).ok());
    h.rc.SetMapStage(kPublicAssembly);
    h.sink.Clear();
    REQUIRE(h.rc.BeginArena(t).ok());
    Spawned out;
    int serial = 0;
    double now = t + 1.0;
    for (int i = 0; i < 10; ++i, now += 0.5) Answer(h.rc, h.rc.DirectorTick(now, std::nullopt), out, serial);
    Kill(h.rc, out.men[0], now);
    CHECK(h.rc.ChampionGuardsLeft() == 11);
    const Result<ArenaResult> cut = h.rc.CompleteArena(now + 70.0, ArenaEnd::Cut);
    REQUIRE(cut.ok());
    CHECK(cut->cut);
    CHECK(NairaFor(h.sink, "stop_fight") == 0);
    CHECK(StopEvents(h.sink, "fight_cut") == 1);
}

TEST_CASE("Take the bet: men who can never come leave him to one hit, never immune for good", "[stops][promise]") {
    test::Harness h(PromiseContent());
    double t = 0.0;
    ToTheStop(h, t);
    REQUIRE(h.rc.ChooseStop(0, false, t).ok());
    h.rc.SetMapStage(kPublicAssembly);
    REQUIRE(h.rc.BeginArena(t).ok());
    CHECK(h.rc.ChampionGuardsLeft() == 12);
    // The stage never loaded his men's classes (the adapter says so): none of them can come.
    h.rc.DirectorClassUnavailable("uEm10");
    h.rc.DirectorClassUnavailable("uEm11");
    h.rc.DirectorClassUnavailable("uEm1d");
    Spawned out;
    int serial = 0;
    double now = t + 1.0;
    for (int i = 0; i < 10; ++i, now += 0.5) Answer(h.rc, h.rc.DirectorTick(now, std::nullopt), out, serial);
    CHECK(out.men.empty());
    CHECK_FALSE(out.boss.empty());
    CHECK(h.rc.ChampionGuardsLeft() == 0);
    CHECK(StopEvents(h.sink, "guards_unavailable") == 1);
    CHECK(StopEvents(h.sink, "guards_down") == 1);
}

TEST_CASE("Go for him alone: twice his health, no adds as it falls, a Legendary pick and 45 Credits", "[stops][promise]") {
    // The same seed both ways: his health alone is twice his health with his men.
    int withMen = 0;
    std::uint64_t seed = 0;
    {
        test::Harness h(PromiseContent());
        double t = 0.0;
        seed = ToTheStop(h, t);
        REQUIRE(h.rc.ChooseStop(0, false, t).ok());
        h.rc.SetMapStage(kPublicAssembly);
        REQUIRE(h.rc.BeginArena(t).ok());
        REQUIRE(h.rc.director() != nullptr);
        withMen = h.rc.director()->BossHp();
    }
    test::Harness h(PromiseContent());
    double t = 0.0;
    REQUIRE(ToTheStop(h, t, seed) == seed);
    REQUIRE(h.rc.ChooseStop(1, false, t).ok());
    CHECK(h.rc.PlannedMapKey() == kPublicAssembly);
    RunState back;
    REQUIRE(ParseRunResume(SerializeRunResume(h.rc.state()), back).ok());
    CHECK(back.stop_next.no_adds);
    CHECK(back.stop_next.champion_hp_mult == 2.0);
    CHECK(back.stop_next.guards == 0);
    h.rc.SetMapStage(kPublicAssembly);
    REQUIRE(h.rc.BeginArena(t).ok());
    REQUIRE(h.rc.Champion() != nullptr);
    CHECK(h.rc.Champion()->unit_class == "uEm20");
    REQUIRE(h.rc.director() != nullptr);
    CHECK(h.rc.director()->BossHp() == Catch::Approx(2.0 * withMen).margin(2.0));
    CHECK(h.rc.ChampionGuardsLeft() == -1);  // no men: he can be hurt from the start
    CHECK(h.rc.ChampionGuards() == 0);
    CHECK(h.rc.ChampionPhases() == 1);
    Spawned out;
    int serial = 0;
    double now = t + 1.0;
    for (int i = 0; i < 10; ++i, now += 0.5) Answer(h.rc, h.rc.DirectorTick(now, std::nullopt), out, serial);
    REQUIRE_FALSE(out.boss.empty());
    // Past each of a champion's add shares, nobody comes.
    CHECK(h.rc.ChampionHealth(0.5, now) == 0);
    CHECK(h.rc.ChampionHealth(0.1, now) == 0);
    for (int i = 0; i < 10; ++i, now += 0.5) Answer(h.rc, h.rc.DirectorTick(now, std::nullopt), out, serial);
    CHECK(out.men.empty());
    const std::int64_t credits = h.rc.state().credits_pending;
    Kill(h.rc, out.boss, now, true);
    REQUIRE(h.rc.IsArenaComplete());
    const Result<ArenaResult> done = h.rc.CompleteArena(now);
    REQUIRE(done.ok());
    CHECK(h.rc.state().credits_pending == credits + done->credits_accrued + 45);  // the clear's own, then the stop's
    CHECK(OfferOf(h.rc, Rarity::Legendary) >= 1);  // the stop's Legendary pick
}

TEST_CASE("Go for him alone past the game's health: his hits take their share, so he still lasts twice as long",
          "[stops][promise]") {
    // A heavier Executioner (20000, times the champions' 1.5): doubled he is more than the game's health holds (32000).
    const auto heavy = [](nlohmann::json& eco) {
        for (nlohmann::json& c : eco["champions"]["classes"]) {
            if (c["class"] == "uEm20") c["hp"] = 20000;
        }
    };
    int withMen = 0;
    std::uint64_t seed = 0;
    {
        test::Harness h(PromiseContentEconomy(heavy));
        double t = 0.0;
        seed = ToTheStop(h, t);
        REQUIRE(h.rc.ChooseStop(0, false, t).ok());
        h.rc.SetMapStage(kPublicAssembly);
        REQUIRE(h.rc.BeginArena(t).ok());
        REQUIRE(h.rc.director() != nullptr);
        withMen = h.rc.director()->BossHp();
        CHECK(h.rc.ChampionDamageScale() == 1.0);  // no stop health: all of every hit
    }
    test::Harness h(PromiseContentEconomy(heavy));
    double t = 0.0;
    REQUIRE(ToTheStop(h, t, seed) == seed);
    REQUIRE(h.rc.ChooseStop(1, false, t).ok());
    h.rc.SetMapStage(kPublicAssembly);
    h.sink.Clear();
    REQUIRE(h.rc.BeginArena(t).ok());
    REQUIRE(h.rc.director() != nullptr);
    const int hp = h.rc.director()->BossHp();
    CHECK(hp <= 32000);
    CHECK(hp < 2 * withMen);  // the game's health could not hold twice
    const double scale = h.rc.ChampionDamageScale();
    CHECK(scale < 1.0);
    CHECK(hp / scale == Catch::Approx(2.0 * withMen).epsilon(0.002));  // what his hits take: twice as long all the same
    CHECK(ArenaStartedField(h.sink, "champion_damage_scale") == Catch::Approx(scale));
}

TEST_CASE("Slip away: the Executioner breaks into the next arena midway, as the Marked curse's big one, or comes with a boss",
          "[stops][promise]") {
    test::Harness h(PromiseContent());
    double t = 0.0;
    ToTheStop(h, t);
    REQUIRE(h.rc.ChooseStop(2, false, t).ok());
    CHECK(h.rc.state().stop_next.break_in_class == "uEm20");
    CHECK_FALSE(h.rc.state().stop_next.break_in_start);
    RunState back;
    REQUIRE(ParseRunResume(SerializeRunResume(h.rc.state()), back).ok());
    CHECK(back.stop_next.break_in_class == "uEm20");
    // The stop was its layer's; then the next route (no pick).
    REQUIRE(h.rc.phase() == Phase::RouteSelection);
    // A route to a node that can have a big one (not a champion fight's).
    const auto& next = h.rc.state().run_map.layers[static_cast<std::size_t>(h.rc.state().map_layer + 1)];
    const auto& choices = h.rc.RouteChoices();
    std::size_t pick = choices.size();
    for (std::size_t i = 0; i < choices.size(); ++i) {
        if (choices[i].node >= 0 && !next[static_cast<std::size_t>(choices[i].node)].champion) pick = i;
    }
    REQUIRE(pick < choices.size());
    REQUIRE(h.rc.ChooseRoute(pick, t).ok());
    const RunMapNode& node = h.rc.state().run_map.layers[static_cast<std::size_t>(h.rc.state().map_layer)]
                                                        [static_cast<std::size_t>(h.rc.state().map_node)];
    CHECK(node.break_in == "uEm20");
    h.rc.SetMapStage(node.map_key);
    h.sink.Clear();
    REQUIRE(h.rc.BeginArena(t).ok());
    CHECK(ArenaStartedText(h.sink, "stop_break_in_class") == "uEm20");
    const MapDef* map = h.rc.content().FindMapByStage(node.map_key);
    REQUIRE(map != nullptr);
    if (!map->boss) {
        CHECK(ArenaStartedText(h.sink, "break_in") == "uEm20");
        // Not at the start: the first ticks ask for no big one breaking in.
        Spawned out;
        int serial = 0;
        double now = t + 1.0;
        for (int i = 0; i < 6; ++i, now += 0.5) {
            for (const SpawnRequest& r : h.rc.DirectorTick(now, std::nullopt)) {
                CHECK_FALSE(r.break_in);
                h.rc.DirectorSpawned(r.ticket, "u" + std::to_string(++serial));
            }
        }
    }
    CHECK(h.rc.state().stop_next.break_in_class.empty());
    // Once: the arena after gets its own planned big one (or none), not him again.
    test::KillN(h.rc, h.rc.RemainingEnemies(), t + 2.0);
    if (h.rc.IsArenaComplete() && h.rc.CompleteArena(t + 30.0).ok() && h.rc.ContinueToRewards().ok() &&
        (h.rc.state().reward_offer.empty() || h.rc.ChooseReward(0).ok()) && h.rc.LeaveShop().ok() &&
        h.rc.phase() == Phase::RouteSelection && !h.rc.RouteChoices().empty()) {
        const auto& after = h.rc.state().run_map.layers[static_cast<std::size_t>(h.rc.state().map_layer + 1)];
        const RouteChoice& c = h.rc.RouteChoices()[0];
        const std::string planned = c.node >= 0 ? after[static_cast<std::size_t>(c.node)].break_in : std::string();
        REQUIRE(h.rc.ChooseRoute(0, t + 40.0).ok());
        const RunMapNode& then = h.rc.state().run_map.layers[static_cast<std::size_t>(h.rc.state().map_layer)]
                                                            [static_cast<std::size_t>(h.rc.state().map_node)];
        CHECK(then.break_in == planned);
    }
}

TEST_CASE("Slip away into a champion's arena: he comes with the champion, an elite add", "[stops][promise]") {
    test::Harness h(PromiseContent());
    double t = 0.0;
    std::size_t pick = 0;
    bool found = false;
    for (std::uint64_t from = 1; from < 2000 && !found;) {
        const std::uint64_t seed = ToTheStop(h, t, from);
        from = seed + 1;
        REQUIRE(h.rc.ChooseStop(2, false, t).ok());
        const auto& next = h.rc.state().run_map.layers[static_cast<std::size_t>(h.rc.state().map_layer + 1)];
        const auto& choices = h.rc.RouteChoices();
        for (std::size_t i = 0; i < choices.size() && !found; ++i) {
            if (choices[i].node >= 0 && next[static_cast<std::size_t>(choices[i].node)].champion) {
                pick = i;
                found = true;
            }
        }
        if (!found) {
            REQUIRE(h.rc.AbandonRun(t).ok());
            REQUIRE(h.rc.EndRun().ok());
        }
    }
    REQUIRE(found);
    REQUIRE(h.rc.ChooseRoute(pick, t).ok());
    const RunMapNode& node = h.rc.state().run_map.layers[static_cast<std::size_t>(h.rc.state().map_layer)]
                                                        [static_cast<std::size_t>(h.rc.state().map_node)];
    CHECK(node.champion);
    CHECK(node.break_in == "uEm20");  // the stop said he follows: a champion's node takes him too
    h.rc.SetMapStage(node.map_key);
    h.sink.Clear();
    REQUIRE(h.rc.BeginArena(t).ok());
    REQUIRE(h.rc.Champion() != nullptr);
    CHECK(ArenaStartedText(h.sink, "break_in") == "uEm20");
    bool came = false;
    double now = t + 1.0;
    int serial = 0;
    for (int i = 0; i < 10; ++i, now += 0.5) {
        for (const SpawnRequest& r : h.rc.DirectorTick(now, std::nullopt)) {
            // One of the champion's adds from the start (not the arena's midway break-in), an elite, with his banner.
            if (r.add && r.unit_class == "uEm20" && !r.elite.empty() && r.break_in && !r.break_in_name.empty()) came = true;
            h.rc.DirectorSpawned(r.ticket, "u" + std::to_string(++serial));
        }
    }
    CHECK(came);
}

// Where no elites are played (RunControllerOptions::elites: an online run's, whose arena stops on an elite add) he comes with the
// champion at his own health without an affix (2026-12-28, Online: the next batch, R: Slip away online; the online arena makes
// him a big add as Nightmare's hunter).
TEST_CASE("Slip away into a champion's arena where no elites are played (online): his own health, no affix", "[stops][promise]") {
    struct NoElites {
        MemorySink sink;
        RunController rc;
        NoElites() : rc(PromiseContent(), Profile{}, Options(sink)) {}
        static RunControllerOptions Options(MemorySink& s) {
            RunControllerOptions o{Capabilities::All(), &s, nullptr, 50};
            o.elites = false;
            return o;
        }
    } h;
    double t = 0.0;
    std::size_t pick = 0;
    bool found = false;
    for (std::uint64_t from = 1; from < 2000 && !found;) {
        const std::uint64_t seed = ToTheStop(h, t, from);
        from = seed + 1;
        REQUIRE(h.rc.ChooseStop(2, false, t).ok());
        const auto& next = h.rc.state().run_map.layers[static_cast<std::size_t>(h.rc.state().map_layer + 1)];
        const auto& choices = h.rc.RouteChoices();
        for (std::size_t i = 0; i < choices.size() && !found; ++i) {
            if (choices[i].node >= 0 && next[static_cast<std::size_t>(choices[i].node)].champion) {
                pick = i;
                found = true;
            }
        }
        if (!found) {
            REQUIRE(h.rc.AbandonRun(t).ok());
            REQUIRE(h.rc.EndRun().ok());
        }
    }
    REQUIRE(found);
    REQUIRE(h.rc.ChooseRoute(pick, t).ok());
    const RunMapNode& node = h.rc.state().run_map.layers[static_cast<std::size_t>(h.rc.state().map_layer)]
                                                        [static_cast<std::size_t>(h.rc.state().map_node)];
    REQUIRE(node.champion);
    CHECK(node.break_in == "uEm20");
    h.rc.SetMapStage(node.map_key);
    REQUIRE(h.rc.BeginArena(t).ok());
    REQUIRE(h.rc.Champion() != nullptr);
    bool came = false;
    double now = t + 1.0;
    int serial = 0;
    for (int i = 0; i < 10; ++i, now += 0.5) {
        for (const SpawnRequest& r : h.rc.DirectorTick(now, std::nullopt)) {
            CHECK(r.elite.empty());  // none at all
            if (r.add && r.unit_class == "uEm20" && r.break_in && !r.break_in_name.empty() && r.hp > 0) came = true;
            h.rc.DirectorSpawned(r.ticket, "u" + std::to_string(++serial));
        }
    }
    CHECK(came);
}

TEST_CASE("the Executioner's Promise's rules are checked when stops.json loads", "[stops][promise]") {
    const auto loads = [](const std::string& next, const std::string& fightWin = R"({"naira": 1, "text": "Won."})") {
        std::vector<std::string> errors;
        ContentSources src = ReadContentSources(test::ConfigDir(), &errors);
        nlohmann::json stops = nlohmann::json::parse(src.stops);
        stops["stops"] = nlohmann::json::parse(R"([{"id": "s", "kind": "BET", "title": "S", "scene": "S.",
          "choices": [{"label": "Go", "win": {"next": )" + next + R"(, "text": "Go."}, "fight_win": )" + fightWin + R"(},
                      {"label": "Leave", "win": {"text": "Gone."}}]}])");
        src.stops = stops.dump();
        const ContentLoadResult r = Content::LoadFromStrings(src);
        for (const std::string& e : r.errors) UNSCOPED_INFO(e);
        return r.ok();
    };
    CHECK(loads(R"({"fight": "champion", "guards": 12, "map": 0})"));
    CHECK(loads(R"({"fight": "champion", "no_adds": true, "champion_hp_mult": 2.0, "map": 0})"));
    CHECK(loads(R"({"break_in_class": "uEm20"})"));
    CHECK(loads(R"({"break_in_class": "uEm22", "break_in_start": true})"));
    CHECK_FALSE(loads(R"({"fight": "ambush", "time_limit": 60, "guards": 12})"));      // men go with a champion fight
    CHECK_FALSE(loads(R"({"guards": 12})"));                                            // ... not with no fight
    CHECK_FALSE(loads(R"({"fight": "champion", "guards": 12, "no_adds": true})"));      // his men are his adds
    CHECK_FALSE(loads(R"({"fight": "champion", "guards": 0})"));                        // 1 to 40
    CHECK_FALSE(loads(R"({"fight": "champion", "guards": 41})"));
    CHECK_FALSE(loads(R"({"fight": "champion", "champion_hp_mult": 9.0})"));            // 0.25 to 4
    CHECK_FALSE(loads(R"({"enemy_mult": 2.0, "champion_hp_mult": 2.0})"));
    CHECK_FALSE(loads(R"({"break_in_class": "uEm10"})"));                               // not a big one
    CHECK_FALSE(loads(R"({"fight": "champion", "map": 0, "break_in_class": "uEm20"})"));  // the next arena's, not the fight's
    // A champion fight on a named map needs a map with a champion.
    std::vector<std::string> errors;
    const ContentSources shipped = ReadContentSources(test::ConfigDir(), &errors);
    const ContentLoadResult content = Content::LoadFromStrings(shipped);
    REQUIRE(content.ok());
    int plain = -1;
    for (const MapDef& m : content.content->maps()) {
        if (!m.boss && content.content->economy().champions.For(m) == nullptr) plain = m.stage;
    }
    REQUIRE(plain >= 0);
    CHECK_FALSE(loads(R"({"fight": "champion", "map": )" + std::to_string(plain) + "}"));
}

TEST_CASE("the Executioner's Promise's card: MEN LEFT and a bar of the men down, then ONE HIT LEFT, met", "[stops][promise]") {
    guards::Terms t;
    t.naira = 9000;
    t.reward = "epic";
    const contract::Card open = guards::Live(t, 7, 12);
    CHECK(open.head == "THE PROMISE");
    CHECK(open.goal == "MEN LEFT 7");
    CHECK(open.status == "HE CANT BE HURT");
    CHECK(open.target == 12);
    CHECK(open.progress == 5);
    CHECK(open.state == contract::State::Open);
    CHECK(open.pay == "+" + rm::NairaText(9000) + "  EPIC PICK");
    const contract::Card one = guards::Live(t, 1, 12);
    CHECK(one.goal == "MEN LEFT 1");
    CHECK(one.progress == 11);
    const contract::Card met = guards::Live(t, 0, 12);
    CHECK(met.goal == "ONE HIT LEFT");
    CHECK(met.state == contract::State::Met);
    CHECK(met.target == 0);  // no bar once they are down
    // His health once they are down: one hit (2: the mod counts a boss dead at 1), never raised.
    CHECK(guards::FallTo(24000) == guards::kOneHitHealth);
    CHECK(guards::FallTo(2) == 2);
    CHECK(guards::FallTo(1) == 1);
    CHECK(guards::kOneHitHealth == 2);
}

// Online (2026-12-22, card E): the host's stuck rules count his men as solo's do, and the guest's PC reads them from the host's
// stop block.
TEST_CASE("the Executioner's Promise online: the stuck rules' count and last one, the guest's men", "[stops][promise][online]") {
    // While his men stand they are the count and only the very last of them is "the last one"; him never.
    CHECK(guards::RescueCount(5, 1) == 5);
    CHECK(guards::RescueCount(0, 1) == 1);
    CHECK(guards::RescueCount(-1, 7) == 7);
    CHECK(guards::LastOne(1, 1, true, false));
    CHECK_FALSE(guards::LastOne(1, 1, true, true));   // him
    CHECK_FALSE(guards::LastOne(2, 1, true, false));  // another still stands or is to come
    CHECK_FALSE(guards::LastOne(0, 1, true, false));  // his men down: a champion fight has no last-one rescue
    CHECK_FALSE(guards::LastOne(-1, 1, true, false));
    CHECK(guards::LastOne(-1, 1, false, false));      // any other arena's last enemy
    CHECK_FALSE(guards::LastOne(-1, 2, false, false));
    // The guest: the fight's start once, each change, his men down once; a fight first seen with none left says nothing.
    guards::GuestMen men;
    CHECK_FALSE(men.Guarded());
    auto seen = men.Observe(18, 18);
    CHECK(seen.start);
    CHECK_FALSE(seen.down);
    CHECK(men.Guarded());
    seen = men.Observe(18, 18);
    CHECK_FALSE(seen.start);
    CHECK_FALSE(seen.changed);
    seen = men.Observe(17, 18);
    CHECK(seen.changed);
    CHECK(men.Guarded());
    seen = men.Observe(0, 18);
    CHECK(seen.down);
    CHECK_FALSE(men.Guarded());
    seen = men.Observe(0, 18);
    CHECK_FALSE(seen.down);  // once
    seen = men.Observe(-1, 0);  // the block gone: the next fight starts over
    CHECK_FALSE(men.Guarded());
    CHECK(men.left == -1);
    seen = men.Observe(0, 18);
    CHECK_FALSE(seen.start);
    CHECK_FALSE(seen.down);
    seen = men.Observe(3, 12);  // another fight's men
    CHECK(seen.start);
    CHECK(men.Guarded());
    // The prize on the card: the online version of the choice with that many men.
    const auto content = PromiseContent();
    CHECK(guards::OnlineTerms(content->stops(), 18).naira == 9000);
    CHECK(guards::OnlineTerms(content->stops(), 18).reward == "epic");
    CHECK(guards::OnlineTerms(content->stops(), 12).naira == 0);
}
