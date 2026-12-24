// Night and fog versions of today's maps (the New Maps and Arenas workshop, 2026-12-15): planned with the run and nothing else
// of it moved, kept in its save, shown on its map, named to the partner's PC, and laid over the game's own light.
#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <string>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/intermission_screens.h"
#include "../adapters/re5/src/map_picture.h"
#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/online_intermission_codec.h"
#include "../adapters/re5/src/online_intermission_run.h"
#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_stage_ui.h"
#include "../adapters/re5/src/run_map_view.h"
#include "../adapters/re5/src/scene_look_math.h"
#include "rm/map_looks.h"
#include "rm/run_resume.h"
#include "test_support.h"

using namespace rm;
using nlohmann::json;
using Catch::Approx;
namespace sl = rmre5::scenelook;

namespace {

std::shared_ptr<const Content> ShippedWith(const std::function<void(json& economy)>& edit = {}) {
    ContentSources src = ReadContentSources(test::ConfigDir());
    if (edit) {
        json economy = json::parse(src.economy);
        edit(economy);
        src.economy = economy.dump();
    }
    return test::Load(src);
}

std::vector<std::string> ErrorsWith(const std::function<void(json& looks)>& edit) {
    ContentSources src = ReadContentSources(test::ConfigDir());
    json economy = json::parse(src.economy);
    edit(economy["map_looks"]);
    src.economy = economy.dump();
    return Content::LoadFromStrings(src).errors;
}

bool Mentions(const std::vector<std::string>& errors, const std::string& text) {
    return std::any_of(errors.begin(), errors.end(), [&](const std::string& e) { return e.find(text) != std::string::npos; });
}

std::vector<int> Pool(const Content& c) {
    std::vector<int> out;
    for (const MapDef& m : c.maps()) {
        if (m.rotation && !m.boss) out.push_back(m.stage);
    }
    return out;
}

std::string LongestLength(const Content& c) { return c.economy().ladder.lengths.back().id; }

}  // namespace

TEST_CASE("night and fog are planned on the maps that take them, never on a boss or a stop", "[map_looks]") {
    const auto content = ShippedWith();
    const auto& cfg = content->economy().map_looks;
    REQUIRE(cfg.enabled);
    REQUIRE(cfg.Find("night") != nullptr);
    REQUIRE(cfg.Find("fog") != nullptr);
    const std::vector<int> pool = Pool(*content);
    std::map<std::string, int> seen;
    int fit = 0, dressed = 0, stops = 0;
    Profile p;  // every length open
    for (const auto& l : content->economy().ladder.lengths) {
        p.stats.bosses_beaten.insert(l.id + ":easy");
        p.stats.bosses_beaten.insert(l.id + ":hard");
    }
    for (std::uint64_t seed = 1; seed <= 300; ++seed) {
        INFO("seed " << seed);
        test::Harness h(content, p);
        h.rc.SetArenaPool(pool, -1);
        REQUIRE(h.rc.StartRun("chris", seed, "", LongestLength(*content)).ok());
        for (const auto& layer : h.rc.state().run_map.layers) {
            for (const RunMapNode& n : layer) {
                const MapDef* m = content->FindMapByStage(n.map_key);
                REQUIRE(m != nullptr);
                const bool fits = std::any_of(cfg.looks.begin(), cfg.looks.end(), [&](const auto& l) {
                    return std::find(l.maps.begin(), l.maps.end(), n.map_key) != l.maps.end();
                });
                if (n.stop) ++stops;
                if (n.stop || m->boss || !fits) {
                    CHECK(n.look.empty());
                    CHECK(LookOf(*content, n) == nullptr);
                    continue;
                }
                ++fit;
                if (n.look.empty()) continue;
                ++dressed;
                ++seen[n.look];
                const auto* look = LookOf(*content, n);
                REQUIRE(look != nullptr);
                CHECK(look->id == n.look);
                CHECK(std::find(look->maps.begin(), look->maps.end(), n.map_key) != look->maps.end());
            }
        }
    }
    REQUIRE(stops > 50);
    REQUIRE(fit > 1000);
    CHECK(static_cast<double>(dressed) / fit == Approx(cfg.chance).margin(0.04));
    CHECK(seen["night"] > dressed / 5);
    CHECK(seen["fog"] > dressed / 5);
}

TEST_CASE("a run is the same run with and without its looks", "[map_looks]") {
    const auto with = ShippedWith();
    const auto without = ShippedWith([](json& e) { e["map_looks"]["enabled"] = false; });
    const std::vector<int> pool = Pool(*with);
    int looks = 0;
    for (std::uint64_t seed = 1; seed <= 60; ++seed) {
        INFO("seed " << seed);
        test::Harness a(with), b(without), again(with);
        for (auto* h : {&a, &b, &again}) {
            h->rc.SetArenaPool(pool, -1);
            REQUIRE(h->rc.StartRun("chris", seed).ok());
        }
        const auto& la = a.rc.state().run_map.layers;
        const auto& lb = b.rc.state().run_map.layers;
        const auto& lc = again.rc.state().run_map.layers;
        REQUIRE(la.size() == lb.size());
        for (std::size_t d = 0; d < la.size(); ++d) {
            REQUIRE(la[d].size() == lb[d].size());
            for (std::size_t n = 0; n < la[d].size(); ++n) {
                CHECK(la[d][n].map_key == lb[d][n].map_key);
                CHECK(la[d][n].route_id == lb[d][n].route_id);
                CHECK(la[d][n].guests == lb[d][n].guests);
                CHECK(la[d][n].break_in == lb[d][n].break_in);
                CHECK(la[d][n].stop == lb[d][n].stop);
                CHECK(la[d][n].plagas == lb[d][n].plagas);
                CHECK(la[d][n].variants == lb[d][n].variants);
                CHECK(lb[d][n].look.empty());
                CHECK(la[d][n].look == lc[d][n].look);  // the seed's own
                looks += la[d][n].look.empty() ? 0 : 1;
            }
        }
    }
    CHECK(looks > 20);
}

TEST_CASE("planning looks for a map that grew leaves the arenas already there alone", "[map_looks]") {
    const auto content = ShippedWith([](json& e) { e["map_looks"]["chance"] = 1.0; });
    RunMap map;
    for (const int key : {2, 113, 2, 105, 1}) {
        RunMapNode n;
        n.map_key = key;
        map.layers.push_back({n});
    }
    Rng first = Rng::Derive(5, streams::kLook);
    PlanLooks(*content, first, map);
    for (int d = 0; d < 4; ++d) CHECK_FALSE(map.layers[static_cast<std::size_t>(d)][0].look.empty());
    CHECK(map.layers[4][0].look.empty());  // The Mines: no sky
    RunMap grown = map;
    grown.layers[0][0].look.clear();           // played as it was
    grown.layers[1][0].look = "from_before";
    grown.layers[2][0].look.clear();
    grown.layers[3][0].look.clear();
    Rng again = Rng::Derive(5, streams::kLook);
    PlanLooks(*content, again, grown, 2);
    CHECK(grown.layers[0][0].look.empty());
    CHECK(grown.layers[1][0].look == "from_before");
    CHECK(grown.layers[2][0].look == map.layers[2][0].look);  // the same draws as a plan made whole
    CHECK(grown.layers[3][0].look == map.layers[3][0].look);
    // A stop earlier on the way moves nothing after it; it has no look, nor has a map the look does not fit.
    RunMap stopped = map;
    stopped.layers[0][0].stop = true;
    Rng third = Rng::Derive(5, streams::kLook);
    PlanLooks(*content, third, stopped);
    CHECK(stopped.layers[0][0].look.empty());
    for (int d = 1; d < 4; ++d) CHECK(stopped.layers[static_cast<std::size_t>(d)][0].look == map.layers[static_cast<std::size_t>(d)][0].look);
    RunMapNode moved = map.layers[0][0];
    REQUIRE(LookOf(*content, moved) != nullptr);
    moved.map_key = 1;
    CHECK(LookOf(*content, moved) == nullptr);
    moved = map.layers[0][0];
    moved.stop = true;
    CHECK(LookOf(*content, moved) == nullptr);
    CHECK(LookOf(*content, grown.layers[1][0]) == nullptr);  // a look the file no longer has
    // A weight of its own: one look far likelier than the other.
    const auto heavy = ShippedWith([](json& e) {
        e["map_looks"]["chance"] = 1.0;
        e["map_looks"]["looks"][0]["weight"] = 99.0;
    });
    int night = 0;
    for (std::uint64_t seed = 0; seed < 200; ++seed) {
        RunMap one;
        one.layers = {{map.layers[0][0]}};
        Rng rng = Rng::Derive(seed, streams::kLook);
        PlanLooks(*heavy, rng, one);
        night += one.layers[0][0].look == "night" ? 1 : 0;
    }
    CHECK(night > 190);
}

TEST_CASE("the arena's look is kept in the save, told by the run and shown on its map", "[map_looks]") {
    const auto content = ShippedWith([](json& e) {
        e["map_looks"]["chance"] = 1.0;
        e["map_looks"]["looks"][1]["maps"] = {6};  // the rest is night
    });
    test::Harness h(content);
    h.rc.SetArenaPool({2, 113, 105, 100, 104}, 2);
    REQUIRE(h.rc.StartRun("chris", 11).ok());
    REQUIRE(h.rc.PlannedLook() != nullptr);
    CHECK(h.rc.PlannedLook()->id == "night");
    RunState back;
    REQUIRE(ParseRunResume(SerializeRunResume(h.rc.state()), back).ok());
    REQUIRE(back.run_map.layers.size() == h.rc.state().run_map.layers.size());
    for (std::size_t d = 0; d < back.run_map.layers.size(); ++d) {
        for (std::size_t n = 0; n < back.run_map.layers[d].size(); ++n) CHECK(back.run_map.layers[d][n].look == h.rc.state().run_map.layers[d][n].look);
    }
    h.rc.SetMapStage(2);
    REQUIRE(h.rc.BeginArena(1.0).ok());
    const auto started = std::find_if(h.sink.events.begin(), h.sink.events.end(), [](const Event& e) { return e.type == EventType::ArenaStarted; });
    REQUIRE(started != h.sink.events.end());
    const FieldValue* look = started->Find("look");
    REQUIRE(look != nullptr);
    CHECK(std::get<std::string>(*look) == "night");
    // Fought on another map than the planned one (a dev's pick): that one as it is, and the run says none.
    test::Harness other(content);
    other.rc.SetArenaPool({2, 113, 105, 100, 104}, 2);
    REQUIRE(other.rc.StartRun("chris", 11).ok());
    other.rc.SetMapStage(6);
    REQUIRE(other.rc.BeginArena(1.0).ok());
    const auto elsewhere = std::find_if(other.sink.events.begin(), other.sink.events.end(), [](const Event& e) { return e.type == EventType::ArenaStarted; });
    REQUIRE(elsewhere != other.sink.events.end());
    REQUIRE(elsewhere->Find("look") != nullptr);
    CHECK(std::get<std::string>(*elsewhere->Find("look")).empty());
    const RunSnapshot s = h.rc.Snapshot(2.0);
    CHECK(s.run_map[0][0].look == "Night");
    const auto map = rmre5::runmapview::Make(s.run_map, {}, {});
    CHECK(map.layers[0][0].look == "NIGHT");
    int tagged = 0;
    for (std::size_t d = 0; d < s.run_map.size(); ++d) {
        for (std::size_t n = 0; n < s.run_map[d].size(); ++n) {
            const RunMapNode& node = h.rc.state().run_map.layers[d][n];
            CHECK(map.layers[d][n].look == (LookOf(*content, node) != nullptr ? "NIGHT" : ""));
            tagged += map.layers[d][n].look.empty() ? 0 : 1;
        }
    }
    CHECK(tagged > 1);
    CHECK(rmre5::runmapview::LookDetail("TIER 2", "NIGHT") == "TIER 2   NIGHT");
    CHECK(rmre5::runmapview::LookDetail("", "FOG") == "FOG");
    // A save from before the looks: every map as it is.
    json old = json::parse(SerializeRunResume(h.rc.state()));
    const std::function<void(json&)> strip = [&](json& j) {
        if (j.is_object()) j.erase("look");
        if (j.is_structured()) {
            for (json& v : j) strip(v);
        }
    };
    strip(old);
    RunState before;
    REQUIRE(ParseRunResume(old.dump(), before).ok());
    for (const auto& layer : before.run_map.layers) {
        for (const RunMapNode& n : layer) CHECK(n.look.empty());
    }
}

TEST_CASE("the content refuses a look that can not work", "[map_looks][content]") {
    CHECK(ErrorsWith([](json&) {}).empty());
    CHECK(Mentions(ErrorsWith([](json& m) { m["chance"] = 1.5; }), "chance"));
    CHECK(Mentions(ErrorsWith([](json& m) { m["looks"][0]["maps"].push_back(506); }), "no regular arena"));  // the Hangar is a boss's
    CHECK(Mentions(ErrorsWith([](json& m) { m["looks"][0]["maps"].push_back(9999); }), "no regular arena"));
    CHECK(Mentions(ErrorsWith([](json& m) { m["looks"][1]["id"] = "night"; }), "twice"));
    CHECK(Mentions(ErrorsWith([](json& m) { m["looks"][0]["light"] = 0.0; }), "light"));
    CHECK(Mentions(ErrorsWith([](json& m) { m["looks"][0]["tint"] = {1.0, 1.0}; }), "tint"));
    CHECK(Mentions(ErrorsWith([](json& m) { m["looks"][0]["fog"]["end"] = 100; m["looks"][0]["fog"]["start"] = 100; }), "past its start"));
    CHECK(Mentions(ErrorsWith([](json& m) { m["looks"][0]["fog"]["most"] = 1.2; }), "most"));
    CHECK(Mentions(ErrorsWith([](json& m) { m["looks"][0].erase("fog"); }), "needs its fog"));
    CHECK(Mentions(ErrorsWith([](json& m) { m["looks"][0]["name"] = "A very dark night"; }), "12 letters"));
    CHECK(Mentions(ErrorsWith([](json& m) { m["looks"][0]["dim"] = {{"100", 0.05}}; }), "0.1..1"));
    CHECK(Mentions(ErrorsWith([](json& m) { m["looks"][0]["dim"] = {{"100", 1.5}}; }), "0.1..1"));
    CHECK(Mentions(ErrorsWith([](json& m) { m["looks"][0]["dim"] = {{"Checkpoint", 0.5}}; }), "no map key"));
    CHECK(Mentions(ErrorsWith([](json& m) { m["looks"][0]["dim"] = {{"-1", 0.5}}; }), "no map key"));
    CHECK(Mentions(ErrorsWith([](json& m) { m["looks"][0]["dim"] = {{"02", 0.5}}; }), "no map key"));  // beside "2", never found
    CHECK(Mentions(ErrorsWith([](json& m) { m["looks"][0]["dim"] = json::array({0.5}); }), "dim"));
    CHECK(Mentions(ErrorsWith([](json& m) { m["looks"] = json::array(); }), "at least one look"));
    CHECK(Mentions(ErrorsWith([](json& m) {
                       const json one = m["looks"][0];
                       for (int i = 0; i < 8; ++i) {
                           m["looks"].push_back(one);
                           m["looks"].back()["id"] = "n" + std::to_string(i);
                       }
                   }),
                   "at most 8"));
}

TEST_CASE("a look is laid over the game's light from nothing to whole", "[map_looks][scene_look]") {
    const auto content = ShippedWith();
    const auto& night = *content->economy().map_looks.Find("night");
    const auto& fog = *content->economy().map_looks.Find("fog");
    // Village's own, as its light file has it: a yellowish haze (research/re5-engine-map.md).
    const sl::Picture village{0.45f, 0.1f, 2.0f, 0.0f, 6000.0f, {0.71f, 0.74f, 0.36f, 0.55f}};
    CHECK(sl::Apply(village, night, 0.0f) == village);
    CHECK(sl::StepsOf(night, 0.0f) == sl::Steps{});
    const sl::Picture dark = sl::Apply(village, night, 1.0f);
    CHECK(dark.midGray == Approx(0.45 / night.light));  // more grey: darker
    CHECK(dark.leastLight == Approx(std::max(0.1, night.least_light)));
    CHECK(dark.mostLight == 2.0f);
    CHECK(dark.fogStart == Approx(night.fog_start));
    CHECK(dark.fogEnd == Approx(night.fog_end));
    CHECK(dark.fog[3] == Approx(night.fog_most));
    for (int i = 0; i < 3; ++i) CHECK(dark.fog[static_cast<std::size_t>(i)] < 0.1f);
    CHECK(dark.fog[2] > dark.fog[0]);  // blue
    const sl::Picture thick = sl::Apply(village, fog, 1.0f);
    CHECK(thick.midGray == village.midGray);
    CHECK(thick.fog[3] == Approx(fog.fog_most));
    CHECK(thick.fog[0] > 0.5f);  // as bright as the village's own
    CHECK(thick.fog[0] == Approx(thick.fog[1] * fog.fog_color[0] / fog.fog_color[1]));
    // A night stage's black fog: the look's floor, so it can be seen.
    const sl::Picture deck{0.23f, 0.1f, 1.0f, 0.0f, 20000.0f, {0.0f, 0.0f, 0.0f, 0.7f}};
    CHECK(sl::Apply(deck, fog, 1.0f).fog[1] == Approx(fog.fog_least));
    // Half way: between the two, and only thickening where the map had none.
    const sl::Picture half = sl::Apply(village, night, 0.5f);
    CHECK(half.midGray > village.midGray);
    CHECK(half.midGray < dark.midGray);
    CHECK(half.fog[3] == Approx((village.fog[3] + dark.fog[3]) / 2));
    sl::Picture clear = village;
    clear.fog = {};
    clear.fogStart = clear.fogEnd = 0.0f;
    const sl::Picture coming = sl::Apply(clear, fog, 0.25f);
    CHECK(coming.fogEnd == Approx(fog.fog_end));
    CHECK(coming.fog[3] == Approx(fog.fog_most / 4));
    // What cannot be read stays the game's.
    sl::Picture broken = village;
    broken.midGray = 0.0f;
    CHECK(sl::Apply(broken, night, 1.0f) == broken);
    broken.midGray = std::numeric_limits<float>::quiet_NaN();
    CHECK(std::isnan(sl::Apply(broken, night, 1.0f).midGray));
    // The Checkpoint darker after the exposure, the Village a little (Discord "Night Mode Is Weird", MrPatriot 2026-12-24:
    // "the floor is too bright for it to be night"; the Village "kinda too bright"): its last colour step, which the
    // exposure that brightens a darker light back never reaches.
    CHECK(night.DimOn(100) <= 0.6);
    CHECK(night.DimOn(2) < 1.0);
    CHECK(night.DimOn(2) > night.DimOn(100));
    CHECK(night.DimOn(0) == 1.0);  // Public Assembly as it was
    CHECK(fog.dim.empty());
    for (const auto& [map, times] : night.dim) {
        INFO("dim's map " << map);
        CHECK(std::find(night.maps.begin(), night.maps.end(), map) != night.maps.end());  // a map night falls on
    }
    const auto checkpoint = sl::OnMap(night, 100);
    for (std::size_t i = 0; i < 3; ++i) CHECK(checkpoint.tint[i] == Approx(night.tint[i] * night.DimOn(100)));
    CHECK(sl::StepsOf(checkpoint, 1.0f)[1].factor[2] == Approx(night.tint[2] * night.DimOn(100)));
    CHECK(sl::OnMap(night, 0).tint == night.tint);
    CHECK(sl::Apply(village, checkpoint, 1.0f) == dark);  // the light, least light and fog as on any map
    // Its two colour steps: the grey first, then the tint.
    const sl::Steps steps = sl::StepsOf(night, 1.0f);
    CHECK(steps[0].type == sl::kStepSaturation);
    CHECK(steps[0].factor[0] == Approx(night.saturation / 2));  // 0.5 is the game's own
    CHECK(steps[1].type == sl::kStepMultiply);
    for (std::size_t i = 0; i < 3; ++i) CHECK(steps[1].factor[i] == Approx(night.tint[i]));
    // The map's menu picture is never taken in one.
    rmre5::map_picture::Moment m;
    m.stage = 705;
    m.quietFor = 10.0;
    CHECK(rmre5::map_picture::ShouldTake(m));
    m.changed = true;
    CHECK_FALSE(rmre5::map_picture::ShouldTake(m));
}

TEST_CASE("the host's heartbeat names the look and the guest finds the same one", "[online][map_looks]") {
    namespace np = rmre5::netprobe;
    namespace aw = rmre5::netprobe::arena_wire;
    const auto content = ShippedWith();
    const auto& looks = content->economy().map_looks;
    aw::Message m;
    m.slot = 0;
    m.senderIsHost = true;
    m.resourcesReady = true;
    m.senderChallenge = 11;
    m.recipientChallenge = 22;
    m.snapshot = {7, 1, 30, 30, np::ArenaPhase::Preparing, 0};
    aw::Packet packet{};
    aw::Message back;
    for (const auto& look : looks.looks) {
        m.snapshot.look = sl::CodeOf(looks, &look);
        REQUIRE(m.snapshot.look != 0);
        REQUIRE(aw::Encode(m, packet));
        REQUIRE(aw::Decode(packet.data(), packet.size(), back));
        REQUIRE(sl::FromCode(looks, back.snapshot.look) != nullptr);
        CHECK(sl::FromCode(looks, back.snapshot.look)->id == look.id);
    }
    CHECK(sl::CodeOf(looks, nullptr) == 0);
    CHECK(sl::FromCode(looks, 0) == nullptr);
    CHECK(sl::FromCode(looks, 200) == nullptr);
    packet[95] = 9;  // more looks than there can be
    CHECK_FALSE(aw::Decode(packet.data(), packet.size(), back));
    // Known only once the arena runs: the frames before and after it are one arena's.
    aw::ReplayWindow window;
    m.snapshot.look = 0;
    REQUIRE(window.Accept(m));
    m.snapshot.phase = np::ArenaPhase::Active;
    m.snapshot.look = 2;
    ++m.snapshot.sequence;
    REQUIRE(window.Accept(m));
    CHECK(window.lastSnapshot.look == 2);
    m.snapshot.phase = np::ArenaPhase::Aborted;
    m.snapshot.look = 0;
    ++m.snapshot.sequence;
    CHECK(window.Accept(m));
    // What a heartbeat says of a match's look: named while the arena is prepared or with its fight, then it stays; neither the
    // arena's end nor the last match's last heartbeat, still there when a new match begins, says anything.
    const auto says = [](np::ArenaPhase phase, std::uint8_t look, std::uint64_t epoch, std::uint64_t known) {
        np::ArenaSnapshot s{epoch, 1, 30, 30, phase, 0};
        s.look = look;
        return aw::SaysLook(s, known);
    };
    CHECK_FALSE(says(np::ArenaPhase::Preparing, 0, 7, 0));  // the run not made yet
    CHECK(says(np::ArenaPhase::Preparing, 1, 7, 0));
    CHECK(says(np::ArenaPhase::Active, 1, 7, 0));
    CHECK(says(np::ArenaPhase::Active, 0, 8, 7));        // the next arena on the same map, its look gone
    CHECK_FALSE(says(np::ArenaPhase::Active, 0, 7, 7));
    CHECK_FALSE(says(np::ArenaPhase::Aborted, 0, 7, 7));
    CHECK_FALSE(says(np::ArenaPhase::Cleared, 1, 7, 0));  // the last match's
    CHECK_FALSE(says(np::ArenaPhase::Active, 1, 0, 0));
    // A player waiting has no arena, so no look.
    aw::Message ready;
    ready.slot = 1;
    ready.senderChallenge = 22;
    ready.recipientChallenge = 11;
    ready.snapshot.sequence = 1;
    ready.snapshot.phase = np::ArenaPhase::Ready;
    REQUIRE(aw::Encode(ready, packet));
    ready.snapshot.look = 1;
    CHECK_FALSE(aw::Encode(ready, packet));
}

TEST_CASE("an online run keeps the fought arena's look while the next is voted on, and both maps tag the choices", "[online][map_looks]") {
    namespace oi = rmre5::online_intermission;
    using rmre5::online_run::CommandKind;
    const auto content = ShippedWith([](json& e) {
        e["map_looks"]["chance"] = 1.0;
        e["map_looks"]["looks"][0]["maps"] = {2};                  // Village: night
        e["map_looks"]["looks"][1]["maps"] = {0, 1, 3, 4, 5, 6, 7};  // every other one: fog
        e["run_map"]["width"] = 3;
    });
    const auto& looks = content->economy().map_looks;
    rmre5::online_run::HostSession host(content, {}, Capabilities::All());
    host.SetArenaPool({0, 1, 2, 3, 4, 5, 6, 7});
    REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, 4, 2, 1.0).ok());
    const std::uint8_t night = sl::CodeOf(looks, looks.Find("night")), fog = sl::CodeOf(looks, looks.Find("fog"));
    CHECK(host.ArenaLook() == night);
    const std::vector<PlayerSpot> players{{0, {0, 0, 0}}, {1, {0, 0, 0}}};
    for (int t = 2; t < 400 && host.remaining(); ++t) {
        for (const auto& spawn : host.Tick(t, players)) {
            REQUIRE(host.Spawned(spawn.ticket));
            KillEvent kill;
            kill.now = t + 0.1;
            kill.enemy_class = spawn.unit_class;
            kill.by_player = true;
            REQUIRE(host.Killed(spawn.ticket, 0, kill).counted);
        }
    }
    REQUIRE(host.FinishArena(401).ok());
    for (const int seat : {0, 1}) {
        REQUIRE(host.ApplyCommand({seat, 1, CommandKind::ResultsReady, 0}).status.ok());
        REQUIRE(host.ApplyCommand({seat, 2, CommandKind::ChooseReward, 0}).status.ok());
        if (auto grants = host.PendingGrantsForSeat(seat)) REQUIRE(host.AcknowledgeGrants(seat, grants->revision));
        REQUIRE(host.ApplyCommand({seat, 3, CommandKind::LeaveShop, 0}).status.ok());
    }
    auto view = oi::RunView(host, 1, 402);
    REQUIRE(view);
    REQUIRE(view->phase == oi::Phase::Route);
    // The guest's view, over the wire.
    view->epoch = 9;
    view->revision = 1;
    auto body = std::make_unique<oi::wire::Body>();
    auto back = std::make_unique<oi::View>();
    REQUIRE(oi::wire::ValidView(*view));
    REQUIRE(oi::wire::EncodeBody(*view, *body));
    REQUIRE(oi::wire::DecodeBody(*body, view->epoch, view->revision, *back));
    rmre5::nativemenu::Screen screen = rmre5::intermission::ArenaVote(true, "P2 - Sheva");
    for (std::size_t i = 0; i < back->count; ++i) {
        if (back->rows[i].kind == oi::Kind::ReturnToShop) continue;  // B's way back to the shop (2026-12-22): no route
        screen.items.push_back(rmre5::intermission::ArenaOption(back->rows[i].title, back->rows[i].detail, static_cast<int>(i)));
    }
    rmre5::online_stage_ui::Model model;
    model.SetArenaContext(content, "P2 - Sheva", 1, "Village", 2, "Night");
    rmre5::online_stage_ui::Model::AddRoadMap(screen, *back, model.Road());
    REQUIRE(screen.map.layers.size() == 2);
    CHECK(screen.map.layers[0][0].look == "NIGHT");  // the one fought keeps its tag
    const auto& state = host.controller()->state();
    const auto& choices = host.controller()->RouteChoices();
    REQUIRE(back->count == choices.size() + 1);  // the routes, then the way back to the shop
    CHECK(back->rows[back->count - 1].kind == oi::Kind::ReturnToShop);
    int tagged = 0;
    std::size_t pick = 0;
    for (std::size_t i = 0; i < choices.size(); ++i) {
        const RunMapNode& node = state.run_map.layers[1][static_cast<std::size_t>(choices[i].node)];
        const auto* look = LookOf(*content, node);
        const std::string tag = look == nullptr ? "" : look->id == "night" ? "NIGHT" : "FOG";
        CHECK(screen.map.layers[1][i].look == tag);
        CHECK(screen.map.layers[1][i].stop == node.stop);
        if (tag.empty()) continue;
        ++tagged;
        pick = i;
        CHECK(screen.items[i].detail.find(tag) != std::string::npos);
    }
    REQUIRE(tagged > 0);
    // Both voted: the plan is the next arena's, the heartbeat's look still the one fought.
    for (const int seat : {0, 1}) REQUIRE(host.ApplyCommand({seat, 4, CommandKind::VoteRoute, pick}).status.ok());
    REQUIRE(host.controller()->PlannedLook() != nullptr);
    REQUIRE(host.controller()->PlannedLook()->id == "fog");
    CHECK(host.ArenaLook() == night);
    // The run saved here and gone on with another day (CONTINUE ONLINE RUN): its first arena in the look it was planned in.
    const auto saved = host.SaveResume();
    REQUIRE(saved);
    rmre5::online_run::HostSession again(content, {}, Capabilities::All());
    again.SetArenaPool({0, 1, 2, 3, 4, 5, 6, 7});
    REQUIRE(again.Resume(*saved, 500.0).ok());
    CHECK(again.ArenaLook() == fog);
    REQUIRE(host.BeginNextArena(host.controller()->PlannedMapKey(), 410).ok());
    CHECK(host.ArenaLook() == fog);
    // Nothing else may ride in a route row's catalog id.
    oi::View bad = *view;
    bad.rows[0].catalogId = "look:";
    CHECK_FALSE(oi::wire::ValidView(bad));
    bad.rows[0].catalogId = "look:ALOOKTHATISTOOLONG";
    CHECK_FALSE(oi::wire::ValidView(bad));
}
