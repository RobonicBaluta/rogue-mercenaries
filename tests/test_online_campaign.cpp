// Campaign arenas online (2026-12-06, the roadmap's "Campaign arenas online", the user's Next Plan pick p1.online_campaign):
// an online run's routes go to the campaign areas whose enemies the online director spawns, each carried by a Duo match
// whose setup loads the area on both machines; the area's key fits the packets' byte.
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <set>

#include "../adapters/re5/src/host_early_gate.h"
#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/online_arena_pool.h"
#include "../adapters/re5/src/online_intermission_codec.h"
#include "../adapters/re5/src/online_maps.h"
#include "../adapters/re5/src/online_run_session.h"
#include "rm/content.h"
#include "test_support.h"

using namespace rm;
namespace om = rmre5::online_maps;

TEST_CASE("Online map keys: Duo rows and campaign areas, their native rows and stages, one byte each", "[online][online_campaign]") {
    // The Duo stages as before.
    for (const auto& s : om::kStages) {
        CHECK(om::IsDuo(s.key));
        CHECK_FALSE(om::IsCampaign(s.key));
        CHECK(om::NativeRow(s.key) == s.key);
        CHECK(om::NativeStage(s.key) == 400 + s.key);
        CHECK(om::FromNativeStage(400 + s.key) == s.key);
        CHECK(om::WireCode(s.key) == s.key);
        CHECK(om::FromWire(s.key) == s.key);
    }
    // A campaign area rides the carrier row and loads its own stage number.
    for (const int key : {100, 104, 113, 204, 313, 505, 704, 729}) {
        INFO(key);
        CHECK(om::IsCampaign(key));
        CHECK(om::Supported(key));
        CHECK(om::NativeRow(key) == om::kCampaignCarrierRow);
        CHECK(om::NativeStage(key) == key);
        CHECK(om::FromNativeStage(key) == key);
        CHECK(om::FromWire(om::WireCode(key)) == key);
    }
    // Village, Ancient Ruins and Experimental Facility are Duo rows since 2026-12-22 (card E), by their names too.
    for (const auto& [key, name] : {std::pair<int, const char*>{2, "Village"}, {3, "Ancient Ruins"}, {4, "Experimental Facility"}}) {
        INFO(key);
        CHECK(om::IsDuo(key));
        CHECK(std::string(om::Name(key)) == name);
        CHECK(om::FromName(name) == key);
        CHECK(om::FromNativeStage(400 + key) == key);
    }
    CHECK(om::kStages.size() == 8);
    // The Mercenaries' own s4xx, rows past the eight, numbers past the byte: none.
    for (const int key : {-1, 8, 9, 99, 400, 407, 430, 130, 800, 1000}) {
        INFO(key);
        CHECK_FALSE(om::Supported(key));
        CHECK(om::NativeRow(key) == -1);
        CHECK(om::NativeStage(key) == -1);
        CHECK(om::WireCode(key) == 0xFF);
    }
    CHECK(om::FromNativeStage(408) == -1);
    CHECK(om::FromNativeStage(130) == -1);
    // Every byte names at most one key, and every key one byte under 0xFF (the intermission view adds one to it).
    std::set<int> keys;
    for (int code = 0; code <= 0xFF; ++code) {
        const int key = om::FromWire(code);
        if (key < 0) continue;
        CHECK(om::WireCode(key) == code);
        CHECK(code < 0xFF);
        CHECK(keys.insert(key).second);
    }
}

TEST_CASE("Every campaign area of the content fits the wire and keeps its name online", "[online][online_campaign]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    om::RegisterCampaignAreas(*loaded.content);
    for (const auto& map : loaded.content->maps()) {
        if (map.stage < 100) continue;
        INFO(map.stage << " " << map.name);
        REQUIRE(om::IsCampaign(map.stage));
        CHECK(om::FromWire(om::WireCode(map.stage)) == map.stage);
        CHECK(std::string(om::Name(map.stage)) == map.name);
        CHECK(om::FromName(map.name) == map.stage);
        CHECK(om::FromName(map.name + " / Some Route") == map.stage);
    }
    CHECK(std::string(om::Name(0)) == "Public Assembly");
    CHECK(om::FromName("Prison") == 7);
    CHECK(om::FromName("Nowhere") == -1);
}

TEST_CASE("The online route pool: the Duo stages, then the campaign areas whose enemies spawn online", "[online][online_campaign]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& content = *loaded.content;
    const auto duo = om::ArenaPool(content);
    CHECK(duo == std::vector<int>{0, 1, 5, 6, 7});
    // With more enemy types the three Duo stages without the Town Majini join (2026-12-22, card E): their own classes.
    const auto all = om::ArenaPool(content, true);
    CHECK(all == std::vector<int>{0, 1, 2, 3, 4, 5, 6, 7});
    // campaign_arenas false: the Duo stages alone.
    CHECK(om::RoutePool(content, false, false) == duo);
    CHECK(om::RoutePool(content, false, true) == all);

    const auto pool = om::RoutePool(content, true, false);
    REQUIRE(pool.size() > duo.size());
    CHECK(std::equal(duo.begin(), duo.end(), pool.begin()));  // a run starts on a Duo stage: those come first
    const std::set<int> in(pool.begin(), pool.end());
    CHECK(in.size() == pool.size());
    // The campaign areas with the Town Majini, in the rotation.
    for (const int key : {100, 104, 105, 204, 314, 500, 505, 704, 313}) {
        INFO(key);
        CHECK(in.count(key) == 1);
    }
    // The Port brings its own computer partner; boss arenas wait for bosses online; out of the rotation stays out; the
    // areas without the Town Majini wait for the wider classes.
    for (const int key : {113, 308, 309, 511, 103, 506, 114, 503, 700, 109, 119, 702, 202, 300, 302, 310}) {
        INFO(key);
        CHECK(in.count(key) == 0);
    }
    for (const int key : pool) {
        INFO(key);
        const auto* map = content.FindMapByStage(key);
        REQUIRE(map != nullptr);
        CHECK(om::Supported(key));
        CHECK_FALSE(map->boss);
        CHECK(map->rotation);
    }
    // With adapter.json online_more_enemies the areas of other classes join (their own roster loads with them).
    const auto wider = om::RoutePool(content, true, true);
    CHECK(std::equal(all.begin(), all.end(), wider.begin()));  // the eight Duo stages first
    const std::set<int> more(wider.begin(), wider.end());
    for (const int key : {202, 300, 302, 310}) CHECK(more.count(key) == 1);
    CHECK(more.count(113) == 0);
    for (const int key : pool) CHECK(more.count(key) == 1);
}

TEST_CASE("The early online gate follows a campaign area's own stage number", "[online][online_campaign][host_early_gate]") {
    using rmre5::host::earlygate::State;
    State gate;
    gate.Arm(100, 505);
    REQUIRE(gate.Setup(101, 505, true));
    CHECK(gate.Active(102));
    CHECK(gate.StageKey(505) == 505);
    CHECK(gate.StageKey(400) == -1);  // the carrier's own stage is not the run's
    // The carrier's stage when the area was asked for: not this run's match.
    gate.Arm(200, 505);
    CHECK_FALSE(gate.Setup(201, 400, true));
    // A guest's managed setup on a campaign area.
    State guest;
    CHECK_FALSE(guest.Setup(300, 104, false, true));
    CHECK(guest.StageKey(104) == 104);
}

TEST_CASE("A campaign area's key crosses the heartbeat and the intermission view", "[online][online_campaign]") {
    namespace aw = rmre5::netprobe::arena_wire;
    namespace np = rmre5::netprobe;
    aw::Message m;
    m.slot = 0;
    m.senderIsHost = true;
    m.resourcesReady = true;
    m.senderChallenge = 21;
    m.recipientChallenge = 42;
    m.snapshot.phase = np::ArenaPhase::Preparing;
    m.snapshot.sequence = 1;
    m.snapshot.epoch = 99;
    m.snapshot.target = 30;
    m.snapshot.remaining = 30;
    for (const int stage : {0, 2, 4, 7, 100, 505, 704}) {
        INFO(stage);
        m.snapshot.stage = stage;
        aw::Packet packet{};
        REQUIRE(aw::Encode(m, packet));
        CHECK(packet[46] == om::WireCode(stage));
        aw::Message copy;
        REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
        CHECK(copy.snapshot.stage == stage);
    }
    for (const int stage : {8, 113 + 300, 400, 900}) {
        m.snapshot.stage = stage;
        aw::Packet packet{};
        CHECK_FALSE(aw::Encode(m, packet));
    }

    namespace im = rmre5::online_intermission;
    namespace w = im::wire;
    im::View v;
    v.epoch = 30; v.revision = 7; v.phase = im::Phase::Chosen; v.destination = 704;
    v.voteStages = {505, 0};
    w::Body body{};
    REQUIRE(w::EncodeBody(v, body));
    CHECK(body.back() == om::WireCode(704) + 1);
    im::View copy;
    REQUIRE(w::DecodeBody(body, v.epoch, v.revision, copy));
    CHECK(copy == v);
    // A byte that names no map is refused, not read as "none".
    auto bad = body;
    bad.back() = 0xFF;  // code 0xFE: 7 * 32 + 30, past the areas
    CHECK_FALSE(w::DecodeBody(bad, v.epoch, v.revision, copy));
    bad = body;
    bad.back() = 31 + 1;  // code 31: no Duo row, past the mod's own maps (El Gigante's arena takes 8)
    CHECK_FALSE(w::DecodeBody(bad, v.epoch, v.revision, copy));
    // The guest's ready for that map: its wire code.
    im::Action ready{30, 7, 8, im::Kind::ReadyForMap, om::WireCode(704)};
    CHECK(w::ValidAction(ready));
    ready.choice = 0xFE;
    CHECK_FALSE(w::ValidAction(ready));
}

namespace {
void Command(rmre5::online_run::HostSession& host, int seat, rmre5::online_run::CommandKind kind, std::size_t choice = 0) {
    const auto revision = host.NextCommandRevision(seat);
    REQUIRE(revision);
    REQUIRE(host.ApplyCommand({seat, *revision, kind, choice}).status.ok());
}

// The arena's enemies spawned and killed, both players through results, rewards and the shop; the director's classes.
std::set<std::string> ClearArena(rmre5::online_run::HostSession& host, double& now) {
    using rmre5::online_run::CommandKind;
    std::set<std::string> classes;
    const std::vector<PlayerSpot> players{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    for (const double until = now + 300.0; now < until && host.remaining(); now += 1.0) {
        for (const auto& request : host.Tick(now, players)) {
            classes.insert(request.unit_class);
            REQUIRE(host.Spawned(request.ticket));
            KillEvent kill;
            kill.now = now + 0.1;
            kill.by_player = true;
            kill.enemy_class = request.unit_class;
            REQUIRE(host.Killed(request.ticket, static_cast<int>(request.ticket % 2), kill).counted);
        }
    }
    REQUIRE(host.remaining() == 0);
    REQUIRE(host.FinishArena(now).ok());
    for (int seat = 0; seat < 2; ++seat) Command(host, seat, CommandKind::ResultsReady);
    for (int seat = 0; seat < 2; ++seat) Command(host, seat, CommandKind::ChooseReward);
    for (int seat = 0; seat < 2; ++seat) {
        if (const auto grants = host.PendingGrantsForSeat(seat)) REQUIRE(host.AcknowledgeGrants(seat, grants->revision));
    }
    for (int seat = 0; seat < 2; ++seat) Command(host, seat, CommandKind::LeaveShop);
    return classes;
}
}  // namespace

TEST_CASE("An online run travels from a Duo stage to a campaign area and fights the Town Majini there",
          "[online][online_campaign]") {
    using rmre5::online_run::CommandKind;
    using rmre5::online_run::HostSession;
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto content = loaded.content;
    const auto pool = om::RoutePool(*content, true, false);
    bool travelled = false;
    for (std::uint64_t seed = 101; seed < 141 && !travelled; ++seed) {
        HostSession host(content, Profile{}, Capabilities::All());
        REQUIRE(host.SetArenaPool(pool).ok());
        REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
        REQUIRE(host.Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, seed, 0, 1.0, "short").ok());
        double now = 2.0;
        ClearArena(host, now);
        // Every route goes to a map of the pool; vote for a campaign area when one is offered.
        const auto& choices = host.controller()->RouteChoices();
        REQUIRE_FALSE(choices.empty());
        std::size_t pick = 0;
        bool campaign = false;
        for (std::size_t i = 0; i < choices.size(); ++i) {
            INFO(choices[i].map_key);
            CHECK(std::find(pool.begin(), pool.end(), choices[i].map_key) != pool.end());
            if (!campaign && om::IsCampaign(choices[i].map_key)) {
                pick = i;
                campaign = true;
            }
        }
        for (int seat = 0; seat < 2; ++seat) Command(host, seat, CommandKind::VoteRoute, pick);
        REQUIRE(host.ResolvedRouteVote());
        if (!campaign) continue;
        const int area = host.controller()->PlannedMapKey();
        REQUIRE(om::IsCampaign(area));
        now += 10.0;
        REQUIRE(host.BeginNextArena(area, now).ok());
        CHECK(host.controller()->director()->map().stage == area);
        const auto classes = ClearArena(host, now);
        CHECK(classes == std::set<std::string>{"uEm10"});
        travelled = true;
    }
    CHECK(travelled);
}

TEST_CASE("Any first arena online: HOST ARENA lists every map of the routes, and a run starts on any of them",
          "[online][online_campaign]") {
    // Card E (2026-12-22, "Online: the rest of the run"): the first arena is any map a solo run's routes may go to, not one
    // of five; a campaign area rides its carrier row's match as a saved run going on at one does (host.cpp).
    using rmre5::online_run::HostSession;
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto content = loaded.content;
    const auto routes = om::RoutePool(*content, true, true);
    CHECK(om::HostArenas(*content, true, true) == routes);
    CHECK(om::HostArenas(*content, false, true) == om::ArenaPool(*content, true));
    CHECK(om::HostArenas(*content, false, false) == om::ArenaPool(*content));
    // The classes an online run may spawn with more enemy types (mod.cpp OnlineEnemyClasses).
    std::vector<std::string> classes{"uEm10"};
    for (const int key : routes) {
        for (const auto& e : content->FindMapByStage(key)->roster)
            if (e.weight > 0 && !e.offline && std::find(classes.begin(), classes.end(), e.unit_class) == classes.end())
                classes.push_back(e.unit_class);
    }
    // A run starts on each new Duo stage and on campaign areas, and fights that map's own enemies there.
    for (const int stage : {2, 3, 4, 202, 310, 704}) {
        INFO(stage);
        REQUIRE(std::find(routes.begin(), routes.end(), stage) != routes.end());
        std::set<std::string> roster;
        for (const auto& e : content->FindMapByStage(stage)->roster)
            if (e.weight > 0 && !e.offline) roster.insert(e.unit_class);
        HostSession host(content, Profile{}, Capabilities::All());
        REQUIRE(host.SetArenaPool(routes).ok());
        REQUIRE(host.AllowOnlyClasses(classes).ok());
        REQUIRE(host.Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, stage, 1.0, "short").ok());
        CHECK(host.controller()->director()->map().stage == stage);
        double now = 2.0;
        const auto spawned = ClearArena(host, now);
        CHECK_FALSE(spawned.empty());
        for (const auto& cls : spawned) {
            INFO(cls);
            CHECK(roster.count(cls) == 1);
        }
    }
    // A map off the routes is refused: the Port (its own computer partner), a boss arena.
    for (const int stage : {113, 308}) {
        INFO(stage);
        HostSession host(content, Profile{}, Capabilities::All());
        REQUIRE(host.SetArenaPool(routes).ok());
        CHECK_FALSE(host.Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, stage, 1.0, "short").ok());
    }
}
