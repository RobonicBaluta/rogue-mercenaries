// Fan maps online (2026-12-28, desk next-things-for-online, the "Online: the next batch" workshop's M; the user's pick "The ones
// both PCs have": the lobby swaps a list of each PC's fan maps, name and size, and the host's routes take the ones both have,
// quietly). Each PC's word in the lobby and the list both take from the two, a shared map's key on the wire as the partner's own
// (its place in the session), the host's routes taking them and only them (Los Iluminados' RE4 homes too), Nemesis' Raccoon City
// Cemetery among the online bosses when both have it, and CONTINUE ONLINE RUN at one going on at Public Assembly.
#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "../adapters/re5/src/host_early_gate.h"
#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/online_arena_pool.h"
#include "../adapters/re5/src/online_bosses.h"
#include "../adapters/re5/src/online_fan_continue.h"
#include "../adapters/re5/src/online_fan_maps.h"
#include "../adapters/re5/src/online_intermission_codec.h"
#include "../adapters/re5/src/online_maps.h"
#include "../adapters/re5/src/online_run_screens.h"
#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_stuck.h"
#include "rm/fan_maps.h"
#include "rm/profile.h"
#include "rm/project_bingo.h"
#include "rm/receipt.h"
#include "rm/run_controller.h"
#include "rm/run_resume.h"
#include "test_support.h"

using namespace rm;
namespace of = rmre5::online_fans;
namespace om = rmre5::online_maps;
namespace ob = rmre5::online_bosses;
namespace os = rmre5::online_screens;
namespace aw = rmre5::netprobe::arena_wire;
namespace im = rmre5::online_intermission;
namespace stuck = rmre5::online_stuck;
using rmre5::online_run::CommandKind;
using rmre5::online_run::HostSession;

namespace {

// The session's list is the process's own (online_maps.h): each test leaves none behind.
struct FanSession {
    FanSession() { om::SetFanSession({}); }
    ~FanSession() { om::SetFanSession({}); }
};

std::shared_ptr<const Content> Shipped() {
    static const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : r.errors) UNSCOPED_INFO(e);
    REQUIRE(r.ok());
    return r.content;
}

// The host's PC's keys for its fan maps (fan_maps.json there).
constexpr int kAlleyway = fanmaps::kFirstKey, kCastle = fanmaps::kFirstKey + 1, kVillage = fanmaps::kFirstKey + 2,
              kCemetery = fanmaps::kFirstKey + 5;

// The shipped content with four fan maps among its maps, as AddFanMaps' second load has it: one beside the Mines, two RE4 ones
// (Los Iluminados' homes) beside the Experimental Facility and the Ship Deck, and the Raccoon City Cemetery beside the Village.
std::shared_ptr<const Content> WithFans() {
    static const std::shared_ptr<const Content> content = [] {
        ContentSources src = ReadContentSources(test::ConfigDir());
        std::vector<fanmaps::Entry> entries;
        const auto add = [&](const char* id, const char* name, int stage, int key, bool cult) {
            fanmaps::Entry e;
            e.id = id;
            e.name = name;
            e.maker = "Someone";
            e.key = key;
            e.stage = stage;
            e.cult = cult;
            for (const auto& p : Shipped()->FindMapByStage(stage)->points) e.arena.points.push_back(p);
            entries.push_back(std::move(e));
        };
        add("fan_the_alleyway", "The Alleyway", 1, kAlleyway, false);
        add("fan_re4_castle", "RE4 Castle", 4, kCastle, true);
        add("fan_village_by_day", "RE4 Village by Day", 6, kVillage, true);
        add("fan_raccoon_cemetery", "Raccoon City Cemetery", 2, kCemetery, false);
        src.maps = fanmaps::AddMaps(src.maps, entries);
        return test::Load(src);
    }();
    return content;
}

bool FanKey(int key) { return key >= fanmaps::kFirstKey && key <= fanmaps::kLastKey; }

std::vector<int> Pool(const Content& c, const std::vector<int>& fans) {
    std::vector<int> out;
    for (const MapDef& m : c.maps()) {
        if ((m.rotation || m.boss) && !m.fan) out.push_back(m.stage);
    }
    out.insert(out.end(), fans.begin(), fans.end());
    return out;
}

// A profile that has fought everywhere (the fan maps too: none comes first for being new), every length open.
Profile Seasoned(const Content& c) {
    Profile p;
    for (const MapDef& m : c.maps()) p.stats.maps_fought.insert(m.id);
    for (const auto& l : c.economy().ladder.lengths) {
        p.stats.bosses_beaten.insert(l.id + ":easy");
        p.stats.bosses_beaten.insert(l.id + ":hard");
    }
    return p;
}

std::string Longest(const Content& c) {
    const auto& lengths = c.economy().ladder.lengths;
    return std::max_element(lengths.begin(), lengths.end(), [](const auto& a, const auto& b) { return a.arenas < b.arenas; })->id;
}

RunControllerOptions Online() {
    RunControllerOptions o;
    o.capabilities = Capabilities::All();
    o.online = true;
    return o;
}

std::vector<int> Keys(const RunMap& map, std::size_t from = 0) {
    std::vector<int> out;
    for (std::size_t d = from; d < map.layers.size(); ++d)
        for (const RunMapNode& n : map.layers[d]) out.push_back(n.map_key);
    return out;
}

void Order(HostSession& host, int seat, CommandKind kind, std::size_t choice = 0) {
    const auto revision = host.NextCommandRevision(seat);
    REQUIRE(revision);
    REQUIRE(host.ApplyCommand({seat, *revision, kind, choice}).status.ok());
}

void FightToTheEnd(HostSession& host, double& now) {
    const std::vector<PlayerSpot> players{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    for (const double until = now + 300.0; now < until && host.remaining(); now += 1.0) {
        for (const auto& request : host.Tick(now, players)) {
            REQUIRE(host.Spawned(request.ticket));
            KillEvent kill;
            kill.now = now + 0.1;
            kill.by_player = true;
            kill.enemy_class = request.unit_class;
            REQUIRE(host.Killed(request.ticket, static_cast<int>(request.ticket % 2), kill).counted);
        }
    }
    REQUIRE(host.remaining() == 0);
}

std::unique_ptr<HostSession> NewSession(const std::shared_ptr<const Content>& content, const std::vector<int>& fans) {
    auto host = std::make_unique<HostSession>(content, Seasoned(*content), Capabilities::All());
    std::vector<int> pool = om::ArenaPool(*content, true);
    pool.insert(pool.end(), fans.begin(), fans.end());
    REQUIRE(host->SetArenaPool(pool).ok());
    return host;
}

}  // namespace

TEST_CASE("Fan maps online: each PC's fan maps cross the lobby as one word", "[online][online_fan_maps]") {
    CHECK(of::Identity("fan_the_alleyway", 1, 123456789) == "fan_the_alleyway:1:123456789");
    CHECK(of::Identity("fan_re4_castle", 4, 600000000, 4096) == "fan_re4_castle:4:600000000+4096");
    for (const auto& bad : {of::Identity("Fan Map", 1, 5), of::Identity("fan_x", 8, 5), of::Identity("fan_x", 1, 0), of::Identity("", 1, 5),
                            of::Identity("fan,x", 1, 5), of::Identity(std::string(81, 'a'), 1, 5)})
        CHECK(bad.empty());
    // Sorted, each once, whatever order the folder gave them in.
    const std::vector<std::string> maps{of::Identity("fan_village_by_day", 6, 300), of::Identity("fan_the_alleyway", 1, 100),
                                        of::Identity("fan_re4_castle", 4, 200, 50), of::Identity("fan_the_alleyway", 1, 100)};
    const std::string word = of::Encode(maps);
    CHECK(word == "fan_re4_castle:4:200+50,fan_the_alleyway:1:100,fan_village_by_day:6:300");
    CHECK(of::Encode({maps.rbegin(), maps.rend()}) == word);
    const auto back = of::Decode(word);
    REQUIRE(back);
    CHECK(back->size() == 3);
    CHECK(of::Encode(*back) == word);
    REQUIRE(of::Decode(""));
    CHECK(of::Decode("")->empty());  // no fan map, or an older build's lobby
    for (const char* bad : {"fan:1", "fan:9:5", "fan:1:05", "FAN:1:5", "b:1:5,a:1:5", "a:1:5,a:1:5", ",", "a:1:5,", "a:1:5+0", "a:1:0",
                            "a:1:5+", "a:1:5 ", "a:1:1234567890123"})
        CHECK_FALSE(of::Decode(bad));
    // At most 52 maps and 4,000 characters: the same ones left out every time.
    std::vector<std::string> many;
    for (int i = 0; i < 60; ++i) many.push_back(of::Identity("fan_map_" + std::to_string(100 + i), i % 8, 1000 + i));
    const auto most = of::Decode(of::Encode(many));
    REQUIRE(most);
    CHECK(most->size() == of::kMaxMaps);
    CHECK(most->front() == many.front());
    std::vector<std::string> long_ones;
    for (int i = 0; i < 52; ++i) long_ones.push_back(of::Identity(std::string(70, 'a') + std::to_string(10 + i), 1, 999999999999ULL));
    const std::string big = of::Encode(long_ones);
    CHECK(big.size() <= of::kWordLimit);
    const auto fits = of::Decode(big);
    REQUIRE(fits);
    CHECK(fits->size() < 52);
    CHECK(fits->size() > 40);
}

TEST_CASE("Fan maps online: both PCs take the same list, never a map one of them lacks", "[online][online_fan_maps]") {
    // The host has three; the guest the same Alleyway, another version of the castle and a map of its own.
    const std::string host = of::Encode({of::Identity("fan_the_alleyway", 1, 100), of::Identity("fan_re4_castle", 4, 200),
                                         of::Identity("fan_raccoon_cemetery", 2, 400, 40)});
    const std::string guest = of::Encode({of::Identity("fan_the_alleyway", 1, 100), of::Identity("fan_re4_castle", 4, 201),
                                          of::Identity("fan_village_by_day", 6, 300), of::Identity("fan_raccoon_cemetery", 2, 400)});
    const auto h = of::Decode(host), g = of::Decode(guest);
    REQUIRE(h);
    REQUIRE(g);
    const auto onHost = of::Shared(*h, *g), onGuest = of::Shared(*g, *h);
    CHECK(onHost == std::vector<std::string>{of::Identity("fan_the_alleyway", 1, 100)});  // the castle's size, the cemetery's Sub
    CHECK(onGuest == onHost);
    const std::string digest = of::Digest(onHost);
    CHECK(of::ValidDigest(digest));
    CHECK(of::Digest(onGuest) == digest);
    CHECK(of::Agreed(digest, digest));
    // Not agreed: the partner not read yet, an older build (no word: nothing shared), a word read before the other changed.
    CHECK_FALSE(of::Agreed(digest, std::nullopt));
    CHECK(of::Digest(of::Shared(*h, *of::Decode(""))).empty());
    CHECK_FALSE(of::Agreed("", std::string()));
    const auto stale = of::Shared(*h, *of::Decode(of::Encode({of::Identity("fan_the_alleyway", 1, 100), of::Identity("fan_re4_castle", 4, 200)})));
    CHECK_FALSE(of::Agreed(of::Digest(stale), digest));
    CHECK_FALSE(of::ValidDigest("0123456789ABCDEF"));
    CHECK_FALSE(of::ValidDigest("0123"));
}

TEST_CASE("Fan maps online: a shared map's key goes on the wire as its place in the session, read as the partner's own key",
          "[online][online_fan_maps]") {
    const FanSession clean;
    CHECK(om::kFanLocalFirst == fanmaps::kFirstKey);
    CHECK(om::kFanLocalLast == fanmaps::kLastKey);
    // No session: no fan map is an online map.
    CHECK_FALSE(om::Supported(kAlleyway));
    CHECK(om::WireCode(kAlleyway) == 0xFF);
    CHECK(om::FromWire(om::kFanWireFirst) == -1);
    CHECK(om::PartnerKey(kAlleyway) == -1);
    CHECK(om::NativeRow(kAlleyway) == -1);
    // The host's PC: the Alleyway its 40 on the Mines' row, the cemetery's fan map its 45 and Nemesis' arena over it (93), both on
    // the Village's row. The guest's PC has them under its own keys, in the same order.
    const int hidden = Shipped()->economy().nemesis.fan_key;
    const std::vector<om::FanSlot> host{{kAlleyway, 1, "The Alleyway"}, {kCemetery, 2, "Raccoon City Cemetery"}, {hidden, 2, "Raccoon City Cemetery"}};
    const std::vector<om::FanSlot> guest{{57, 1, "The Alleyway"}, {41, 2, "Raccoon City Cemetery"}, {hidden, 2, "Raccoon City Cemetery"}};
    REQUIRE(om::SetFanSession(host));
    CHECK(om::FanSession() == host);
    CHECK(om::Supported(kAlleyway));
    CHECK(om::IsFan(hidden));
    CHECK_FALSE(om::IsFan(kCastle));  // this PC's, not shared
    CHECK_FALSE(om::IsCarried(kAlleyway));
    CHECK(om::NativeRow(kAlleyway) == 1);
    CHECK(om::NativeStage(kAlleyway) == 401);
    CHECK(om::NativeStage(hidden) == 402);
    CHECK(std::string(om::Name(kAlleyway)) == "The Alleyway");
    CHECK(om::FromName("The Alleyway") == kAlleyway);
    std::vector<std::uint8_t> codes;
    for (std::size_t i = 0; i < host.size(); ++i) {
        codes.push_back(om::WireCode(host[i].key));
        CHECK(codes.back() == om::kFanWireFirst + static_cast<int>(i));
        CHECK(om::FromWire(codes.back()) == host[i].key);
    }
    CHECK(om::WireCode(kCastle) == 0xFF);
    CHECK(om::PartnerKey(kAlleyway) == om::kFanPartnerFirst);
    CHECK(om::PartnerKey(kCastle) == -1);
    CHECK(om::PartnerKey(3) == 3);
    CHECK(om::PartnerKey(114) == 114);
    CHECK(om::PartnerKey(-1) == -1);
    std::set<int> keys;  // every byte still names at most one key
    for (int b = 0; b < 0xFF; ++b) {
        const int key = om::FromWire(b);
        if (key < 0) continue;
        CHECK(om::WireCode(key) == b);
        CHECK(keys.insert(key).second);
    }
    // The host's setup loads the Mines' row with the Alleyway's key: its gate and the loaded key are the Alleyway's.
    rmre5::host::earlygate::State gate;
    gate.Arm(1000, kAlleyway);
    CHECK(gate.Setup(1100, 401, true, false, kAlleyway));
    CHECK(gate.StageKey(401) == kAlleyway);
    CHECK(gate.StageKey(400) == -1);

    // The guest's PC reads the same bytes as its own keys.
    REQUIRE(om::SetFanSession(guest));
    CHECK(om::FromWire(codes[0]) == 57);
    CHECK(om::FromWire(codes[1]) == 41);
    CHECK(om::FromWire(codes[2]) == hidden);
    CHECK(om::FromWire(om::kFanWireFirst + 3) == -1);
    CHECK(om::FromPartnerKey(om::kFanPartnerFirst) == 57);
    CHECK(om::FromPartnerKey(om::kFanPartnerFirst + 5) == -1);
    CHECK(om::FromPartnerKey(kAlleyway) == -1);  // a raw fan key is the other PC's number: never read as one here
    CHECK(om::FromPartnerKey(114) == 114);
    CHECK_FALSE(om::Supported(kAlleyway));  // the host's 40 is no map of the guest's session
    rmre5::host::earlygate::State guestGate;
    guestGate.Setup(1100, 401, false, true, 57);
    CHECK(guestGate.StageKey(401) == 57);

    // What a session cannot hold: refused, and none kept.
    for (const std::vector<om::FanSlot>& bad : std::vector<std::vector<om::FanSlot>>{{{3, 1, "a Duo row"}},
                                                                                     {{40, 1, "a"}, {40, 2, "twice"}},
                                                                                     {{40, 9, "no row"}},
                                                                                     {{150, 1, "a campaign key"}},
                                                                                     {{7, 1, "a Duo key"}}}) {
        CHECK_FALSE(om::SetFanSession(bad));
        CHECK(om::FanSession().empty());
    }
    std::vector<om::FanSlot> tooMany;
    for (int k = 0; k < 33; ++k) tooMany.push_back({40 + k, k % 8, "map"});
    CHECK_FALSE(om::SetFanSession(tooMany));
    tooMany.pop_back();
    CHECK(om::SetFanSession(tooMany));
    CHECK(om::WireCode(40 + 31) == om::kFanWireFirst + 31);
    // El Gigante's arena is the mod's own map on a campaign stage, never a fan map's place.
    om::RegisterCampaignAreas(*Shipped());
    const int giant = Shipped()->economy().project_bingo.giant.key;
    REQUIRE(om::IsSpecial(giant));
    CHECK_FALSE(om::SetFanSession({{giant, 1, "El Gigante"}}));
}

TEST_CASE("Fan maps online: the vote's map, the run's end, the heartbeat, the trip and the stuck note name the partner's own key",
          "[online][online_fan_maps]") {
    const FanSession clean;
    const std::vector<om::FanSlot> host{{kAlleyway, 1, "The Alleyway"}, {kVillage, 6, "RE4 Village by Day"}};
    const std::vector<om::FanSlot> guest{{60, 1, "The Alleyway"}, {44, 6, "RE4 Village by Day"}};

    // The run map and the run's end (online_run_screens.h): the host's keys go as places, the guest reads its own; a fan map
    // only the host has goes as none.
    REQUIRE(om::SetFanSession(host));
    os::RunMap map;
    os::MapLayer layer;
    layer.nodes = {os::MapNode{kAlleyway}, os::MapNode{3}, os::MapNode{kCastle}, os::MapNode{105}};
    map.layers.push_back(layer);
    std::vector<std::uint8_t> bytes(os::MapBytes(map));
    std::uint8_t* to = bytes.data();
    REQUIRE(os::PutMap(to, bytes.data() + bytes.size(), map));
    os::RunEnd end;
    end.known = true;
    end.arenas = {os::EndArena{kVillage, 0, 1}, os::EndArena{kCastle, 0, 2}, os::EndArena{2, 0, 3}};
    std::vector<std::uint8_t> endBytes(os::EndBytes(end));
    to = endBytes.data();
    REQUIRE(os::PutEnd(to, endBytes.data() + endBytes.size(), end));
    // The heartbeat's map byte and the trip's destination and vote (one byte each).
    aw::Message m;
    m.slot = 0;
    m.senderIsHost = true;
    m.resourcesReady = true;
    m.senderChallenge = 21;
    m.recipientChallenge = 42;
    m.snapshot.phase = rmre5::netprobe::ArenaPhase::Preparing;
    m.snapshot.sequence = 1;
    m.snapshot.epoch = 99;
    m.snapshot.target = 30;
    m.snapshot.remaining = 30;
    m.snapshot.stage = kVillage;
    aw::Packet packet{};
    REQUIRE(aw::Encode(m, packet));
    CHECK(packet[46] == om::kFanWireFirst + 1);
    m.snapshot.stage = kCastle;
    aw::Packet refused{};
    CHECK_FALSE(aw::Encode(m, refused));  // not shared: never on the wire
    im::View v;
    v.epoch = 30;
    v.revision = 7;
    v.phase = im::Phase::Chosen;
    v.destination = kAlleyway;
    v.voteStages = {kAlleyway, kVillage};
    im::wire::Body body{};
    REQUIRE(im::wire::EncodeBody(v, body));
    // The stuck arena's note (RMQ1): a fan map that would not start, loaded again.
    const stuck::Binding hostBinding{4, 9, 345, 678, stuck::kBindingEpoch}, guestBinding{9, 4, 678, 345, stuck::kBindingEpoch};
    stuck::Message said;
    said.sequence = 7;
    said.fromHost = true;
    said.note = {1, stuck::Act::Reload, kVillage, kVillage, 0};
    stuck::Packet note{};
    REQUIRE(stuck::Encode(hostBinding, said, note));
    stuck::Message notShared = said;
    notShared.note.stuck = notShared.note.stage = kCastle;
    stuck::Packet unsent{};
    CHECK_FALSE(stuck::Encode(hostBinding, notShared, unsent));

    REQUIRE(om::SetFanSession(guest));
    const std::uint8_t* from = bytes.data();
    os::RunMap got;
    REQUIRE(os::GetMap(from, bytes.data() + bytes.size(), got));
    REQUIRE(got.layers.size() == 1);
    REQUIRE(got.layers[0].nodes.size() == 4);
    CHECK(got.layers[0].nodes[0].stage == 60);
    CHECK(got.layers[0].nodes[1].stage == 3);
    CHECK(got.layers[0].nodes[2].stage == -1);
    CHECK(got.layers[0].nodes[3].stage == 105);
    CHECK(os::ValidMap(got, 0));
    from = endBytes.data();
    os::RunEnd gotEnd;
    REQUIRE(os::GetEnd(from, endBytes.data() + endBytes.size(), gotEnd));
    REQUIRE(gotEnd.arenas.size() == 3);
    CHECK(gotEnd.arenas[0].stage == 44);
    CHECK(gotEnd.arenas[1].stage == -1);
    CHECK(gotEnd.arenas[2].stage == 2);
    aw::Message heard;
    REQUIRE(aw::Decode(packet.data(), packet.size(), heard));
    CHECK(heard.snapshot.stage == 44);
    im::View trip;
    REQUIRE(im::wire::DecodeBody(body, v.epoch, v.revision, trip));
    CHECK(trip.destination == 60);
    CHECK(trip.voteStages == std::array<int, 2>{60, 44});
    stuck::Message heardNote;
    REQUIRE(stuck::Decode(guestBinding, note, heardNote));
    CHECK(heardNote.note.stuck == 44);
    CHECK(heardNote.note.stage == 44);

    // A guest without the session (an older build's, or none agreed) refuses the place rather than reading another map.
    om::SetFanSession({});
    aw::Message stray;
    CHECK_FALSE(aw::Decode(packet.data(), packet.size(), stray));
    CHECK_FALSE(im::wire::DecodeBody(body, v.epoch, v.revision, trip));
    CHECK_FALSE(stuck::Decode(guestBinding, note, heardNote));
}

TEST_CASE("Fan maps online: the host's routes take the fan maps in its pool, and without them every run is what it was",
          "[online][online_fan_maps]") {
    const auto content = WithFans();
    int fans = 0;
    for (std::uint64_t seed = 1; seed <= 40; ++seed) {
        INFO("seed " << seed);
        // The ones both PCs have: the castle and the village, not the Alleyway (the guest lacks it).
        RunController shared(content, Seasoned(*content), Online());
        shared.SetArenaPool(Pool(*content, {kCastle, kVillage}), 0);
        REQUIRE(shared.StartRun("chris", seed, "", Longest(*content)).ok());
        for (const int key : Keys(shared.state().run_map)) {
            if (!FanKey(key)) continue;
            ++fans;
            CHECK((key == kCastle || key == kVillage));
        }
        // None both have: the same map as a PC with no fan map at all.
        std::vector<std::vector<int>> none;
        for (const auto& c : {content, Shipped()}) {
            RunController rc(c, Seasoned(*c), Online());
            rc.SetArenaPool(Pool(*c, {}), 0);
            REQUIRE(rc.StartRun("chris", seed, "", Longest(*c)).ok());
            none.push_back(Keys(rc.state().run_map));
        }
        CHECK(none[0] == none[1]);
        CHECK(std::none_of(none[0].begin(), none[0].end(), FanKey));
    }
    CHECK(fans > 20);
    // A daily run and a style run never, online or not.
    RunController daily(content, Seasoned(*content), Online());
    daily.SetArenaPool(Pool(*content, {kCastle, kVillage}), 0);
    REQUIRE(daily.StartDailyRun("2026-12-28").ok());
    const auto dailyKeys = Keys(daily.state().run_map);
    CHECK(std::none_of(dailyKeys.begin(), dailyKeys.end(), FanKey));
}

TEST_CASE("Fan maps online: Los Iluminados go to an RE4 map only when both PCs have it", "[online][online_fan_maps]") {
    const auto content = WithFans();
    std::map<bool, int> home, cults;
    for (const bool both : {true, false}) {
        for (std::uint64_t seed = 1; seed <= 120; ++seed) {
            RunController rc(content, Seasoned(*content), Online());
            rc.SetArenaPool(Pool(*content, both ? std::vector<int>{kCastle, kVillage} : std::vector<int>{kAlleyway}), 0);
            rc.SetProjectBingo({std::string(bingo::kCult)});
            REQUIRE(rc.StartRun("chris", seed, "", Longest(*content)).ok());
            for (const auto& layer : rc.state().run_map.layers) {
                for (const RunMapNode& n : layer) {
                    if (n.bingo != bingo::kCult) continue;
                    ++cults[both];
                    const MapDef* m = content->FindMapByStage(n.map_key);
                    REQUIRE(m != nullptr);
                    if (m->fan && m->fan->cult) ++home[both];
                    if (!both) CHECK_FALSE((m->fan && m->fan->cult));  // the Alleyway is theirs only as any map is
                }
            }
        }
    }
    CHECK(cults[true] > 30);
    CHECK(cults[false] > 30);
    INFO(home[true] << " of " << cults[true] << " at an RE4 home");
    CHECK(home[true] * 10 > cults[true] * 2);
    CHECK(home[false] == 0);
}

TEST_CASE("Fan maps online: Nemesis fights in the cemetery only when both PCs have it", "[online][online_fan_maps][nemesis]") {
    const auto content = WithFans();
    const auto& nem = content->economy().nemesis;
    REQUIRE(nem.enabled);
    REQUIRE(content->FindMapByStage(nem.fan_key) != nullptr);
    for (const bool both : {false, true}) {
        INFO("both have it: " << both);
        RunControllerOptions o = Online();
        o.boss_stages = ob::SupportedStages();
        if (both) o.boss_stages.push_back(nem.fan_key);
        Profile p;
        p.stats.bosses_beaten.insert("short:easy");
        RunController rc(content, p, o);
        rc.SetArenaPool(Pool(*content, {}), 0);
        rc.SetInstalledEnemyMods({"nemesis"});
        rc.SetNemesisTest(true);
        const int arena = both ? nem.fan_key : nem.key;
        CHECK(rc.NemesisArena() == arena);
        REQUIRE(rc.StartRun("chris", 3, "", "short").ok());
        REQUIRE(rc.state().run_map.layers.size() >= 4);
        CHECK(rc.state().run_map.layers[3][0].map_key == arena);

        // Saved at him and gone on with (CONTINUE ONLINE RUN): the lobby loaded his Public Assembly at night (its stage is chosen
        // before the PCs know which fan maps both have), and he stays there, wherever the session would put him now.
        RunState& s = const_cast<RunState&>(rc.state());
        s.map_layer = 3;
        s.map_node = 0;
        s.arena_index = 3;
        s.phase = Phase::RouteSelection;
        s.route_id = s.run_map.layers[3][0].route_id;
        s.route_chosen = true;
        REQUIRE(rc.SaveResumePoint("").ok());
        Profile saved = rc.profile();
        REQUIRE(saved.active_run);
        nlohmann::json run = nlohmann::json::parse(saved.active_run->resume);
        CHECK(of::ContinueStage(*content, run["run_map"][3][0]["map_key"].get<int>()) == nem.key);
        run["run_map"][3][0]["map_key"] = nem.key;
        saved.active_run->resume = run.dump();
        RunControllerOptions again = Online();
        again.boss_stages = ob::SupportedStages();
        again.boss_stages.push_back(nem.fan_key);  // both have it this time
        RunController on(content, saved, again);
        on.SetArenaPool(Pool(*content, {}), -1);
        on.SetInstalledEnemyMods({"nemesis"});
        on.SetNemesisTest(true);
        REQUIRE(on.ResumeRun().ok());
        CHECK(on.PlannedMapKey() == nem.key);
    }
}

TEST_CASE("Fan maps online: a saved run gone on with keeps the fan maps both PCs have and loses the others", "[online][online_fan_maps]") {
    const auto content = WithFans();
    int replaced = 0, kept = 0;
    for (std::uint64_t seed = 1; seed <= 30; ++seed) {
        INFO("seed " << seed);
        auto host = NewSession(content, {kAlleyway, kCastle, kVillage});
        REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, seed, 0, 1.0, Longest(*content)).ok());
        double now = 2.0;
        FightToTheEnd(*host, now);
        REQUIRE(host->FinishArena(now).ok());
        for (int seat = 0; seat < 2; ++seat) Order(*host, seat, CommandKind::ResultsReady);
        for (int seat = 0; seat < 2; ++seat) Order(*host, seat, CommandKind::ChooseReward);
        for (int seat = 0; seat < 2; ++seat)
            if (const auto grants = host->PendingGrantsForSeat(seat)) REQUIRE(host->AcknowledgeGrants(seat, grants->revision));
        for (int seat = 0; seat < 2; ++seat) Order(*host, seat, CommandKind::LeaveShop);
        for (int seat = 0; seat < 2; ++seat) Order(*host, seat, CommandKind::VoteRoute, 0);
        if (host->controller()->phase() == Phase::Stop) continue;  // a "?" stop first: its own vote, not this test's
        REQUIRE(host->ResolvedRouteVote());
        const RunMap planned = host->controller()->state().run_map;
        const int layer = host->controller()->state().map_layer;
        const int next = host->controller()->PlannedMapKey();
        const auto saved = host->SaveResume();
        REQUIRE(saved);
        // The partner this time has the castle alone: the lobby loaded the next arena's own stage when it was a fan map.
        auto again = NewSession(content, {kCastle});
        const int loaded = of::ContinueStage(*content, next);
        const auto resume = loaded == next ? std::optional<std::string>(*saved) : of::ResumeOnArena(*saved, next, loaded);
        REQUIRE(resume);
        const Status resumed = again->Resume(*resume, 500.0, loaded);
        INFO(resumed.message);
        REQUIRE(resumed.ok());
        CHECK(again->controller()->PlannedMapKey() == loaded);
        const RunMap& now_map = again->controller()->state().run_map;
        REQUIRE(now_map.layers.size() == planned.layers.size());
        for (std::size_t d = static_cast<std::size_t>(layer) + 1; d < now_map.layers.size(); ++d) {
            for (std::size_t n = 0; n < now_map.layers[d].size(); ++n) {
                const int was = planned.layers[d][n].map_key, is = now_map.layers[d][n].map_key;
                CHECK(is != kAlleyway);
                CHECK(is != kVillage);
                if (was == kCastle) {
                    CHECK(is == kCastle);
                    ++kept;
                } else if (was == kAlleyway || was == kVillage) {
                    CHECK((!FanKey(is) || is == kCastle));  // another map of the pool: the castle both have may be one
                    ++replaced;
                } else {
                    CHECK(is == was);
                }
            }
        }
        // Not moved off a fan map, the save does not go on where the lobby loaded Public Assembly.
        if (loaded != next) CHECK_FALSE(NewSession(content, {kCastle})->Resume(*saved, 500.0, loaded).ok());
    }
    CHECK(replaced > 10);
    CHECK(kept > 3);
}

// A second read (2026-12-28): the online record took each arena's map name as it is, where solo's (EndRun) swaps a fan map the
// mod does not name for "Fan map".
TEST_CASE("Fan maps online: the boards get the names the mod gives, never a player's own folder's", "[online][online_fan_maps][leaderboard]") {
    const auto content = WithFans();
    test::Harness h(content);
    h.rc.SetReceiptContext(ReceiptContext{"0.4.0d-test", false});
    const std::string game = content->FindMapByStage(0)->name;
    RunSummary s;
    s.run_id = "online_77";
    s.character_id = "chris";
    s.skin_id = "chris_bsaa";
    s.length_id = "short";
    for (const char* name : {"RE4 Castle", "Our House", ""}) {
        ArenaResult a;
        a.arena = static_cast<int>(s.arenas.size()) + 1;
        a.arena_name = *name ? std::string(name) : game;
        s.arenas.push_back(std::move(a));
    }
    s.unfinished = true;
    s.final_arena = "Night Terror Town";  // a fan map the mod names (fan_maps.known), unfinished
    h.rc.QueueOnlineReceipt(s, true, "", false);
    REQUIRE(s.receipt.arenas.size() == 4);
    CHECK(s.receipt.arenas[0].map == "RE4 Castle");
    CHECK(s.receipt.arenas[1].map == "Fan map");
    CHECK(s.receipt.arenas[2].map == game);
    CHECK(s.receipt.arenas[3].map == "Night Terror Town");
    CHECK(s.arenas[1].arena_name == "Our House");  // the player's own results keep it
}

TEST_CASE("Fan maps online: CONTINUE at a fan map goes on at Public Assembly on both PCs, its parts and save moved there",
          "[online][online_fan_maps]") {
    const auto content = WithFans();
    const auto& nem = content->economy().nemesis;
    // Public Assembly whatever the map is made over or whether this PC still has it: both PCs the same stage.
    for (const int fan : {kAlleyway, kCastle, kVillage, kCemetery}) CHECK(of::ContinueStage(*content, fan) == om::kCampaignCarrierRow);
    CHECK(of::ContinueStage(*Shipped(), kCastle) == om::kCampaignCarrierRow);  // a PC without the castle any more
    CHECK(of::ContinueStage(*content, nem.fan_key) == nem.key);
    CHECK(of::ContinueStage(*content, fanmaps::kFirstKey + 20) == om::kCampaignCarrierRow);  // a map not in the folder any more
    for (const int other : {0, 3, 105, 505, nem.key, -1}) CHECK(of::ContinueStage(*content, other) == other);
    // Each player's part, a won arena's too.
    const std::string part = nlohmann::json{{"character", "chris"}, {"stage", kCastle}, {"arena", 3}, {"won", true}}.dump();
    CHECK(of::PartStage(part) == kCastle);
    const auto moved = of::PartOnStage(part, 4);
    REQUIRE(moved);
    CHECK(of::PartStage(*moved) == 4);
    CHECK(nlohmann::json::parse(*moved)["won"] == true);
    CHECK_FALSE(of::PartOnStage("{}", 4));
    CHECK(of::PartStage("not json") == -1);
    // The host's save: the node it goes on at, only when it is that fan map.
    RunController rc(content, Seasoned(*content), Online());
    rc.SetArenaPool(Pool(*content, {kCastle}), kCastle);
    REQUIRE(rc.StartRun("chris", 7, "", "short").ok());
    REQUIRE(rc.PlannedMapKey() == kCastle);
    const std::string save = nlohmann::json{{"run", SerializeRunResume(rc.state())}, {"cleared", 1}}.dump();
    const auto onStage = of::ResumeOnArena(save, kCastle, 4);
    REQUIRE(onStage);
    RunState back;
    REQUIRE(ParseRunResume(nlohmann::json::parse(*onStage)["run"].get<std::string>(), back).ok());
    CHECK(back.run_map.layers[0][0].map_key == 4);
    CHECK(nlohmann::json::parse(*onStage)["cleared"] == 1);  // a won arena's save is moved too
    CHECK_FALSE(of::ResumeOnArena(save, kVillage, 6));
    CHECK_FALSE(of::ResumeOnArena("{}", kCastle, 4));
}
