// NIGHTMARE online (desk nightmare-online, 2026-12-23; the "Online: the same run as solo" workshop's o-nightmare, the user's
// pick: "Second bosses, crews and mutators on both PCs"): the traits as one byte, what each PC loads with a boss's stage,
// START AT's Nightmare on the host's session, the run map's traits and the travel's byte on the wire, and a Nightmare beaten
// online banked as solo's keeps one.
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <set>

#include "../adapters/re5/src/online_arena_pool.h"
#include "../adapters/re5/src/online_bosses.h"
#include "../adapters/re5/src/online_intermission_codec.h"
#include "../adapters/re5/src/online_nightmare.h"
#include "../adapters/re5/src/online_run_screens.h"
#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_start_at.h"
#include "rm/content.h"
#include "rm/nightmare.h"
#include "test_support.h"

using namespace rm;
using namespace rmre5::online_run;
namespace ob = rmre5::online_bosses;
namespace on = rmre5::online_nightmare;
namespace os = rmre5::online_screens;
namespace sa = rmre5::online_start_at;
namespace im = rmre5::online_intermission;

namespace {

using Classes = std::vector<std::string>;

std::vector<std::string> MoreEnemies(const Content& content) {
    std::vector<std::string> classes{"uEm10"};
    for (const int stage : rmre5::online_maps::ArenaPool(content)) {
        for (const auto& e : content.FindMapByStage(stage)->roster) {
            if (e.weight > 0 && std::find(classes.begin(), classes.end(), e.unit_class) == classes.end()) classes.push_back(e.unit_class);
        }
    }
    return classes;
}

// A host's session set up as the adapter's startup sets it (online_stage_startup.h ConfigureSession), START AT before Start.
std::unique_ptr<HostSession> Session(const std::shared_ptr<const Content>& content) {
    auto host = std::make_unique<HostSession>(content, Profile{}, Capabilities::All());
    REQUIRE(host->SetArenaPool(rmre5::online_maps::ArenaPool(*content)).ok());
    REQUIRE(host->AllowOnlyClasses(MoreEnemies(*content)).ok());
    REQUIRE(host->SetChampions(true).ok());
    REQUIRE(host->SetBosses(ob::SupportedStages()).ok());
    return host;
}

}  // namespace

TEST_CASE("A Nightmare's traits cross as one byte, each trait its bit", "[online][nightmare]") {
    CHECK(on::TraitMask({}) == 0);
    CHECK(on::TraitsOf(0).empty());
    CHECK(on::kAllTraits == 0x7F);  // its own difficulty and the six mutators
    // Each one alone, and all of them, in the order rm::nightmare::kMutators names them (its own difficulty first).
    Classes every{std::string(rm::nightmare::kOwn)};
    CHECK(on::TraitMask(every) == on::kOwnBit);
    for (std::size_t i = 0; i < std::size(rm::nightmare::kMutators); ++i) {
        const std::string one(rm::nightmare::kMutators[i]);
        INFO(one);
        CHECK(on::TraitMask({one}) == (2u << i));
        CHECK(on::TraitsOf(static_cast<std::uint8_t>(2u << i)) == Classes{one});
        every.push_back(one);
    }
    CHECK(on::TraitMask(every) == on::kAllTraits);
    CHECK(on::TraitsOf(on::kAllTraits) == every);
    // Any mask round trips; the top bit names nothing and is refused.
    for (unsigned mask = 0; mask <= on::kAllTraits; ++mask) {
        INFO(mask);
        CHECK(on::ValidMask(static_cast<std::uint8_t>(mask)));
        CHECK(on::TraitMask(on::TraitsOf(static_cast<std::uint8_t>(mask))) == mask);
    }
    CHECK_FALSE(on::ValidMask(0x80));
    CHECK_FALSE(on::ValidMask(0xFF));
    CHECK(on::TraitMask({"not_a_trait"}) == 0);
}

TEST_CASE("What a boss's stage loads for its Nightmare: what its traits bring, or all it could bring when not known",
          "[online][nightmare]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& cfg = loaded.content->economy().nightmare;
    REQUIRE(cfg.enabled);
    // Not known (START AT, a saved run going on): its own difficulty's second boss and crew, the escort and the hunter unless
    // never drawn for it.
    CHECK(on::Loads(cfg, "uEm84", std::nullopt) == Classes{"uEm83", "uEm10", "uEm20"});  // Jill: her clone
    CHECK(on::Loads(cfg, "uEm44", std::nullopt) == Classes{"uEm44", "uEm10", "uEm20"});  // Popokarimu: a second one
    CHECK(on::Loads(cfg, "uEm43", std::nullopt) == Classes{"uEm32", "uEm10", "uEm20"});  // U-8: Lickers
    CHECK(on::Loads(cfg, "uEm42", std::nullopt) == Classes{"uEm14", "uEm10", "uEm20"});  // Aheri: armed Majini
    CHECK(on::Loads(cfg, "uEm40", std::nullopt) == Classes{"uEm10", "uEm20"});           // Uroboros: no own difficulty
    CHECK(on::Loads(cfg, "uEm82", std::nullopt).empty());  // Uroboros Wesker: his own is tuning, escort and hunter never his
    // Known: what its traits bring alone.
    CHECK(on::Loads(cfg, "uEm84", on::TraitMask({"own"})) == Classes{"uEm83"});
    CHECK(on::Loads(cfg, "uEm84", on::TraitMask({"own", "hunter"})) == Classes{"uEm83", "uEm20"});
    CHECK(on::Loads(cfg, "uEm40", on::TraitMask({"escort"})) == Classes{"uEm10"});
    CHECK(on::Loads(cfg, "uEm40", on::TraitMask({"swift"})).empty());
    CHECK(on::Loads(cfg, "uEm84", std::uint8_t{0}).empty());  // the boss as it is
    // Each boss's known traits (those it can draw) load no more than the unknown ones would.
    for (const auto& boss : ob::kBosses) {
        INFO(boss.unit_class);
        const auto all = on::Loads(cfg, boss.unit_class, std::nullopt);
        for (unsigned mask = 1; mask <= on::kAllTraits; ++mask) {
            const auto traits = on::TraitsOf(static_cast<std::uint8_t>(mask));
            if (std::any_of(traits.begin(), traits.end(), [&](const std::string& t) {
                    const auto* m = cfg.Find(t);
                    return m != nullptr && m->never.count(boss.unit_class) != 0;
                }))
                continue;
            for (const auto& c : on::Loads(cfg, boss.unit_class, static_cast<std::uint8_t>(mask)))
                CHECK(std::find(all.begin(), all.end(), c) != all.end());
        }
    }
    // The Nightmares off, or no boss: nothing.
    auto off = cfg;
    off.enabled = false;
    CHECK(on::Loads(off, "uEm84", std::nullopt).empty());
    CHECK(on::Loads(cfg, "", std::nullopt).empty());
}

TEST_CASE("START AT's budget, the route row's pays line and the heartbeat's states", "[online][nightmare]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& cfg = loaded.content->economy().nightmare;
    // A boss with a second boss: two to fall as its Nightmare; every other boss alone.
    CHECK(on::StartBudget(cfg, "uEm84", true) == 2);
    CHECK(on::StartBudget(cfg, "uEm44", true) == 2);
    CHECK(on::StartBudget(cfg, "uEm84", false) == 1);
    for (const char* cls : {"uEm40", "uEm41", "uEm42", "uEm43", "uEm82"}) CHECK(on::StartBudget(cfg, cls, true) == 1);
    auto off = cfg;
    off.enabled = false;
    CHECK(on::StartBudget(off, "uEm84", true) == 1);
    // The pays line fits the route row's detail.
    CHECK(on::ShortPays("Naira x1.80, a reward Epic or better, a key, and one of 3 run perks") == "Naira x1.80, Epic or better, a key, 3 run perks");
    CHECK(on::ShortPays(std::string(80, 'x')).size() == 56);
    // Who goes faster alone, who keeps its last point.
    CHECK(on::Alone(on::kBossFell, true));
    CHECK_FALSE(on::Alone(on::kBossFell, false));
    CHECK(on::Alone(on::kSecondFell, false));
    CHECK_FALSE(on::Alone(on::kSecondFell | on::kBossFell, false));
    CHECK_FALSE(on::Alone(on::kSecondFell | on::kBossFell, true));
    CHECK_FALSE(on::Alone(0, true));
    CHECK(on::KeepsLastPoint("uEm84", true));        // Jill's own death ends the fight: kept while her clone stands
    CHECK_FALSE(on::KeepsLastPoint("uEm84", false));
    CHECK_FALSE(on::KeepsLastPoint("uEm44", true));  // Popokarimu falls as the game has it
    CHECK(on::kAllStates == (on::kBossFell | on::kSecondFell | on::kSecondGone | on::kScene | on::kEnraged | on::kCrewSoon));
}

TEST_CASE("START AT a Nightmare: the host's session opens at the boss's Nightmare, its second boss with it",
          "[online][nightmare][online_start_at]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& eco = loaded.content->economy();
    int nightmares = 0;
    for (const auto& c : sa::Choices(eco, ob::SupportedStages())) {
        if (!c.nightmare) continue;
        ++nightmares;
        INFO("arena " << c.arena << " stage " << c.stage);
        const MapDef* map = loaded.content->FindMapByStage(c.stage);
        REQUIRE(map != nullptr);
        REQUIRE(map->boss);
        const std::string& cls = map->boss->unit_class;
        auto host = Session(loaded.content);
        REQUIRE(host->SetStartAt(c.arena, c.stage, true).ok());
        CHECK(host->StartsAtNightmare());
        REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, c.stage, c.stage, 1.0, "short").ok());
        CHECK(host->controller()->state().arena_index == c.arena);
        const auto* nightmare = host->Nightmare();
        REQUIRE(nightmare != nullptr);
        CHECK_FALSE(nightmare->traits.empty());
        // Both PCs expect the same budget (online_stage_startup's Begin, the guest's from its own content).
        const auto budget = on::StartBudget(eco.nightmare, cls, true);
        CHECK(host->OpeningBudget() == budget);
        CHECK(host->remaining() == static_cast<int>(budget));
        // What it brings, each PC loads (the superset: the session's first arena has no travel to say its traits).
        const auto loads = on::Loads(eco.nightmare, cls, std::nullopt);
        for (const auto& c2 : rm::nightmare::Classes(eco.nightmare, cls, nightmare->traits))
            CHECK(std::find(loads.begin(), loads.end(), c2) != loads.end());
        CHECK(on::Loads(eco.nightmare, cls, on::TraitMask(nightmare->traits)) == rm::nightmare::Classes(eco.nightmare, cls, nightmare->traits));
        // The boss, and its second boss when it has one: a boss itself, named, with its health.
        // Both players where the boss appears (Mkono's comes once a player is near: MapBoss::trigger, trigger_box).
        std::array<double, 3> at{0, 0, 0};
        if (map->boss->trigger_box) {
            const auto& b = *map->boss->trigger_box;
            at = {(b[0] + b[3]) / 2, (b[1] + b[4]) / 2, (b[2] + b[5]) / 2};
        } else if (map->boss->spawn) {
            at = *map->boss->spawn;
        }
        const std::vector<PlayerSpot> players{{0, at}, {1, at}};
        std::optional<SpawnRequest> boss, second;
        double now = 2.0;
        for (const double until = now + 90.0; now < until && !(boss && (budget == 1 || second)); now += 1.0) {
            for (const auto& r : host->Tick(now, players)) {
                REQUIRE(host->Spawned(r.ticket));
                if (r.boss) boss = r;
                if (r.second_boss) second = r;
                // Nothing the director asks for is outside what the stage loads: the boss's, the allowlist's or its Nightmare's.
                if (!r.boss && !r.second_boss && r.add && r.unit_class != "uEm10")
                    CHECK(std::find(loads.begin(), loads.end(), r.unit_class) != loads.end());
            }
        }
        REQUIRE(boss);
        CHECK(boss->unit_class == cls);
        if (budget == 2) {
            REQUIRE(second);
            CHECK(second->add);
            CHECK_FALSE(second->boss);
            CHECK(second->hp > 0);
            CHECK(second->unit_class == nightmare->own->second_class);
            CHECK(second->break_in_name == nightmare->own->second_name);
            CHECK(std::find(loads.begin(), loads.end(), second->unit_class) != loads.end());
        } else {
            CHECK_FALSE(second);
        }
    }
    CHECK(nightmares == 7);  // Uroboros, U-8, Popokarimu, Mkono, Aheri, Jill, Uroboros Wesker
    // The boss as it is: no Nightmare, its boss alone.
    auto plain = Session(loaded.content);
    REQUIRE(plain->SetStartAt(8, 309).ok());
    CHECK_FALSE(plain->StartsAtNightmare());
    REQUIRE(plain->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 309, 309, 1.0, "short").ok());
    CHECK(plain->Nightmare() == nullptr);
    CHECK(plain->OpeningBudget() == 1);
    // START AT arena 1 drops the Nightmare it was asked for.
    auto first = Session(loaded.content);
    REQUIRE(first->SetStartAt(1, -1, true).ok());
    CHECK_FALSE(first->StartsAtNightmare());
}

TEST_CASE("The run map's Nightmare traits and the travel's byte cross the intermission's wire, and only where they belong",
          "[online][nightmare][online_screens]") {
    // A node's traits round trip with its other bytes.
    os::RunMap map;
    os::MapLayer first, boss;
    first.nodes.push_back(os::MapNode{1234, 1, 0, 0, 0b1, 0});
    os::MapNode nightmare{309, 3, os::kNodeNightmare, 0, 0, 1};
    nightmare.traits = on::TraitMask({"own", "hunter"});
    boss.nodes = {os::MapNode{309, 3, 0, 0, 0, 0}, nightmare};
    first.nodes[0].next = 0b11;
    map.layers = {first, boss};
    map.here = 0;
    map.hereNode = 0;
    REQUIRE(os::ValidMap(map, 2));
    std::vector<std::uint8_t> bytes(os::MapBytes(map));
    CHECK(bytes.size() == 4 + 2 * 4 + 3 * os::kNodeBytes);
    std::uint8_t* t = bytes.data();
    REQUIRE(os::PutMap(t, bytes.data() + bytes.size(), map));
    CHECK(t == bytes.data() + bytes.size());
    const std::uint8_t* r = bytes.data();
    os::RunMap got;
    REQUIRE(os::GetMap(r, bytes.data() + bytes.size(), got));
    CHECK(got == map);
    CHECK(got.layers[1].nodes[1].traits == nightmare.traits);
    // Traits on a node that is no Nightmare, or bits that name nothing: refused.
    auto bad = map;
    bad.layers[1].nodes[0].traits = on::kOwnBit;
    CHECK_FALSE(os::ValidMap(bad, 2));
    bad = map;
    bad.layers[1].nodes[1].traits = 0x80;
    CHECK_FALSE(os::ValidMap(bad, 2));
    // A Nightmare node without its traits (an older host's): still a map.
    auto older = map;
    older.layers[1].nodes[1].traits = 0;
    CHECK(os::ValidMap(older, 2));

    // The travel's byte: the destination's traits, with a destination alone.
    im::View v;
    v.epoch = 30;
    v.revision = 7;
    v.phase = im::Phase::Chosen;
    v.destination = 309;
    v.destinationTraits = on::TraitMask({"own", "vampiric"});
    im::wire::Body body{};
    REQUIRE(im::wire::EncodeBody(v, body));
    CHECK(body[3] == 20);  // 20: a stop's loan (2026-12-28); 19: the Nightmare traits
    CHECK(body[im::wire::kNightmareOffset] == v.destinationTraits);
    im::View copy;
    REQUIRE(im::wire::DecodeBody(body, v.epoch, v.revision, copy));
    CHECK(copy == v);
    // Without a destination, or bits that name nothing: refused both ways.
    auto none = v;
    none.phase = im::Phase::Waiting;
    none.destination = -1;
    CHECK_FALSE(im::wire::ValidView(none));
    auto wrong = v;
    wrong.destinationTraits = 0x80;
    CHECK_FALSE(im::wire::ValidView(wrong));
    auto forged = body;
    forged[im::wire::kNightmareOffset] = 0x80;
    CHECK_FALSE(im::wire::DecodeBody(forged, v.epoch, v.revision, copy));
    // Beside the next arena's new enemies (their extras, the bytes after it): both cross, neither touches the other.
    auto both = v;
    both.extras = rmre5::online_new_enemies::Extras{0x0004'0001u, 0x05, 3};
    REQUIRE(im::wire::EncodeBody(both, body));
    CHECK(body[im::wire::kNightmareOffset] == both.destinationTraits);
    CHECK(body[im::wire::kExtrasOffset] == 1);
    REQUIRE(im::wire::DecodeBody(body, v.epoch, v.revision, copy));
    CHECK(copy == both);
    // A boss as it is: the byte stays zero.
    v.destinationTraits = 0;
    REQUIRE(im::wire::EncodeBody(v, body));
    CHECK(body[im::wire::kNightmareOffset] == 0);
}

TEST_CASE("A Nightmare beaten online is banked as solo's: the length's hard win and its own key", "[online][nightmare][persistence]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& economy = loaded.content->economy().credits;
    const auto credits = std::llround((economy.per_kill * 10.0 + economy.per_arena_clear * economy.rating_mult[3]) *
                                      loaded.content->routes().front().credit_mult);
    test::TempDir dir("online-nightmare");
    ProfileStore store(dir.path() / "profile.json");
    constexpr std::uint64_t epoch = 4343;
    {
        test::Harness h(loaded.content, {}, Capabilities::All(), &store);
        OnlineArenaEarnings forged{10, 10, credits, Rating::C, false};
        forged.nightmare = true;  // a Nightmare is a boss beaten
        CHECK_FALSE(h.rc.RecordOnlineEarnings(epoch, "chris", 1, forged).ok());
        for (int arena = 1; arena <= 4; ++arena) {
            OnlineArenaEarnings a{10, 10, credits, Rating::C, false};
            if (arena == 4) {
                a.boss = 103;
                a.nightmare = true;
            }
            REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", arena, a).ok());
        }
    }
    // Saved with its Nightmare and read back.
    const auto reloaded = store.Load();
    REQUIRE(reloaded.profile.online_run);
    REQUIRE(reloaded.profile.online_run->arenas.size() == 4);
    CHECK(reloaded.profile.online_run->arenas.back().nightmare);
    CHECK(reloaded.profile.online_run->arenas.back().boss == 103);
    CHECK_FALSE(reloaded.profile.online_run->arenas.front().nightmare);
    CHECK(reloaded.profile.online_run->nightmares);  // a run of this build plans them
    test::Harness h(loaded.content, reloaded.profile, Capabilities::All(), &store);
    REQUIRE(h.rc.BankOnlineEarnings(epoch, true).ok());
    const auto& beaten = h.rc.profile().stats.bosses_beaten;
    CHECK(beaten.count("boss:uEm40") == 1);
    CHECK(beaten.count("short:hard") == 1);  // Uroboros is the Short's easy boss; as a Nightmare its hard win
    CHECK(beaten.count("short:easy") == 0);
    CHECK(beaten.count(rm::nightmare::BeatenKey("uEm40")) == 1);
    CHECK(store.Load().profile.stats.bosses_beaten.count("nightmare:uEm40") == 1);

    // A hard boss beaten as it is: the length's easy win in a run that plans Nightmares, its hard win in one from before.
    for (const bool planned : {true, false}) {
        INFO("planned " << planned);
        test::TempDir other(planned ? "online-nightmare-plain" : "online-nightmare-before");
        ProfileStore plainStore(other.path() / "profile.json");
        {
            test::Harness r(loaded.content, {}, Capabilities::All(), &plainStore);
            for (int arena = 1; arena <= 4; ++arena) {
                OnlineArenaEarnings a{10, 10, credits, Rating::C, false};
                if (arena == 4) a.boss = 304;  // U-8, a Short's hard boss
                REQUIRE(r.rc.RecordOnlineEarnings(epoch + 1, "chris", arena, a).ok());
            }
        }
        Profile saved = plainStore.Load().profile;
        REQUIRE(saved.online_run);
        REQUIRE(saved.online_run->nightmares);
        saved.online_run->nightmares = planned;  // false: as a run begun on an older build reads back
        test::Harness b(loaded.content, saved, Capabilities::All(), &plainStore);
        REQUIRE(b.rc.BankOnlineEarnings(epoch + 1, true).ok());
        const auto& keys = b.rc.profile().stats.bosses_beaten;
        CHECK(keys.count("boss:uEm43") == 1);
        CHECK(keys.count("short:easy") == (planned ? 1u : 0u));
        CHECK(keys.count("short:hard") == (planned ? 0u : 1u));
        CHECK(keys.count("nightmare:uEm43") == 0);
    }
}
