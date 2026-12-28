// The curse card (the Curse HUD Notification workshop, 2026-12-20: "The card, then a small tag all run", "Every curse, wherever
// it came from", the partner's online, the RUN card's text): each player's curses with where they came from and the arena they
// are first fought in (rm::RunController::HeldCurses), kept by the save; what the card makes of them, its moments and the wire
// online (adapters/re5/src/curse_card.h); an online run's Ascension curse is one that works between two machines.
#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "../adapters/re5/src/curse_card.h"
#include "../adapters/re5/src/online_run_session.h"
#include "rm/profile.h"
#include "rm/run_resume.h"
#include "rm/stops.h"
#include "rm/unlock_all.h"
#include "test_support.h"

using namespace rm;
namespace cc = rmre5::cursecard;

namespace {

// One stop whose choice is a curse (stops.json's list: the one curse, so the draw is known).
constexpr const char* kCurseStop = R"({"schema_version": 1, "enabled": true, "layer_chance": 1.0, "min_gap": 2,
  "curses": ["curse_test"],
  "stops": [
    {"id": "hex", "kind": "FIGHT", "title": "Hex", "scene": "A curse.",
     "choices": [
       {"label": "Curse me", "win": {"curse": "random", "text": "Cursed."}},
       {"label": "Leave", "win": {"naira": 1, "text": "Gone."}},
       {"label": "Stay", "win": {"naira": 2, "text": "Here."}}]}
  ]})";

ContentSources CurseSources() {
    ContentSources src = test::EditFixture([](nlohmann::json& perks, nlohmann::json&, nlohmann::json&, nlohmann::json&, nlohmann::json& eco) {
        perks["perks"].push_back({{"id", "curse_test"}, {"name", "Shaky Hands"}, {"description", "Curse. No critical hits."},
                                  {"category", "curse"}, {"rarity", "common"}, {"effects", {{{"kind", "no_crits"}}}}});
        eco["run"]["arena_count"] = 8;
    });
    src.stops = kCurseStop;
    return src;
}

void ToRouteChoice(test::Harness& h, double& t) {
    test::ClearArena(h.rc, t);
    t += 100.0;
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.phase() == Phase::RouteSelection);
}

// The arena begun by hand: its enemies killed, its reward and shop, to the route choice.
void FinishArena(test::Harness& h, double& t) {
    test::KillN(h.rc, h.rc.RemainingEnemies(), t + 1.0);
    REQUIRE(h.rc.IsArenaComplete());
    REQUIRE(h.rc.CompleteArena(t + 30.0).ok());
    t += 100.0;
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.phase() == Phase::RouteSelection);
}

// The route choice to the next layer's "?" node (`stop`), or to one that is not and carries no route curse (-1: none).
int ChoiceTo(const RunController& rc, bool stop) {
    const auto& layers = rc.state().run_map.layers;
    const auto& next = layers[static_cast<std::size_t>(rc.state().map_layer + 1)];
    const auto& choices = rc.RouteChoices();
    for (std::size_t i = 0; i < choices.size(); ++i) {
        const bool isStop = choices[i].node >= 0 && next[static_cast<std::size_t>(choices[i].node)].stop;
        if (isStop == stop && (stop || choices[i].curse_perk_id.empty())) return static_cast<int>(i);
    }
    return -1;
}

cc::Held Curse(std::string id, std::string source, bool fresh) {
    cc::Held c;
    c.id = std::move(id);
    c.source = std::move(source);
    c.fresh = fresh;
    return c;
}

}  // namespace

TEST_CASE("Curse card: a stop's curse is FROM THE STOP and new in the next arena fought, not in the one after", "[curse_card]") {
    test::Harness h(test::Load(CurseSources()));
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    CHECK(h.rc.HeldCurses().empty());
    double t = 0.0;
    ToRouteChoice(h, t);
    const int toStop = ChoiceTo(h.rc, true);
    REQUIRE(toStop >= 0);
    REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(toStop), t).ok());
    REQUIRE(h.rc.ChooseStop(0, false, t).ok());
    // Taken at the stop: held, from the stop, not new until an arena is fought with it.
    auto held = h.rc.HeldCurses();
    REQUIRE(held.size() == 1);
    CHECK(held[0].id == "curse_test");
    CHECK(held[0].name == "Shaky Hands");
    CHECK(held[0].text == "No critical hits.");  // "Curse. " left out
    CHECK(held[0].source == "stop");
    CHECK_FALSE(held[0].fresh);
    CHECK(cc::From(held[0], 0) == "FROM THE STOP");
    // The next arena is its first fight: new there, and only there.
    REQUIRE(h.rc.phase() == Phase::RouteSelection);
    const int on = ChoiceTo(h.rc, false);
    REQUIRE(on >= 0);
    REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(on), t).ok());
    REQUIRE(h.rc.BeginArena(t).ok());
    const int fought = h.rc.state().arena_index;
    held = h.rc.HeldCurses();
    REQUIRE(held.size() == 1);
    CHECK(held[0].fresh);
    CHECK(h.rc.state().curse_notes.at("curse_test").arena == fought);
    CHECK(cc::CardHere(held, {}, false));
    FinishArena(h, t);
    CHECK_FALSE(h.rc.HeldCurses()[0].fresh);  // between arenas
    const int again = ChoiceTo(h.rc, false);
    REQUIRE(again >= 0);
    REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(again), t).ok());
    REQUIRE(h.rc.BeginArena(t).ok());
    held = h.rc.HeldCurses();
    REQUIRE(held.size() == 1);
    CHECK_FALSE(held[0].fresh);  // the tag alone
    CHECK(h.rc.state().curse_notes.at("curse_test").arena == fought);
    CHECK_FALSE(cc::CardHere(held, {}, false));
    CHECK(cc::CardHere(held, {}, true));  // a run continued from a save: its first arena this session shows the card again

    // The save keeps where it came from and its first arena.
    RunState back;
    REQUIRE(ParseRunResume(SerializeRunResume(h.rc.state()), back).ok());
    REQUIRE(back.curse_notes.count("curse_test") == 1);
    CHECK(back.curse_notes.at("curse_test").source == "stop");
    CHECK(back.curse_notes.at("curse_test").arena == fought);
    // A save from before the card has no notes: the curse is still held, with no source and never new.
    RunState old = h.rc.state();
    old.curse_notes.clear();
    RunState oldBack;
    REQUIRE(ParseRunResume(SerializeRunResume(old), oldBack).ok());
    CHECK(oldBack.curse_notes.empty());
}

TEST_CASE("Curse card: a tester's curse is TEST, new from the next arena", "[curse_card]") {
    test::Harness h(test::Load(CurseSources()));
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    REQUIRE(h.rc.DevGrantPerk("curse_test").ok());
    const auto held = h.rc.HeldCurses();
    REQUIRE(held.size() == 1);
    CHECK(held[0].source == "dev");
    CHECK(cc::From(held[0], 3) == "TEST");
    CHECK_FALSE(held[0].fresh);  // granted before an arena: new in the next one begun
    REQUIRE(h.rc.BeginArena(0.0).ok());
    CHECK(h.rc.HeldCurses().at(0).fresh);
}

TEST_CASE("Curse card: an online run's Cursed start gives each player a curse that works online, new in arena 1", "[curse_card][online]") {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    Profile p;
    UnlockEverything(p, *shipped.content);
    p.ascension.pick = 11;  // Cursed start
    std::set<std::string> seen;
    for (std::uint64_t seed = 1; seed <= 24; ++seed) {
        rmre5::online_run::HostSession host(shipped.content, p, Capabilities::All());
        REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
        REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, seed, 0, 1.0).ok());
        REQUIRE(host.controller()->RunAscension() == 11);
        for (int seat = 0; seat < 2; ++seat) {
            std::vector<cc::Held> held;
            REQUIRE(host.WithSeatRun(seat, [&](RunController& run) { held = run.HeldCurses(); }));
            REQUIRE(held.size() == 1);
            CHECK(held[0].source == "ascension");
            CHECK(cc::From(held[0], 11) == "ASCENSION 11");
            seen.insert(held[0].id);
            // Every curse can be drawn online: Empty Pockets since 2026-12-22, Marked since 2026-12-28 (either player's brings a big
            // one into the arena both fight in: test_online_stops).
            CHECK(std::find(shipped.content->stops().curses.begin(), shipped.content->stops().curses.end(), held[0].id) !=
                  shipped.content->stops().curses.end());
            REQUIRE(host.controller()->phase() == Phase::ArenaActive);
            CHECK(held[0].fresh);  // arena 1 is its first fight: the card
            // Each seat's on the wire and back as the guest's PC reads it.
            const auto& list = shipped.content->stops().curses;
            const cc::Wire w = cc::ToWire(held, list);
            CHECK(cc::Valid(w));
            const auto back = cc::FromWire(cc::Unpack(cc::Pack(w)), list, *shipped.content);
            REQUIRE(back.size() == 1);
            CHECK(back[0].id == held[0].id);
            CHECK(back[0].name == held[0].name);
            CHECK(back[0].text == held[0].text);
            CHECK(back[0].source == "ascension");
            CHECK(back[0].fresh == held[0].fresh);
        }
    }
    CHECK(seen.size() >= 4);  // Frailty, Empty Pockets, Dull Blades' and Shaky Hands all come
    CHECK(seen.count("curse_frailty") == 1);
    CHECK(seen.count("curse_marked") == 1);  // online since 2026-12-28
    CHECK(seen.count("curse_empty_pockets") == 1);  // card E: each player's own Naira for their guns
}

TEST_CASE("Curse card: offline, Cursed start draws from all nine, Ascension's first in the card", "[curse_card]") {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    Profile p;
    UnlockEverything(p, *shipped.content);
    std::set<std::string> seen;
    for (std::uint64_t seed = 1; seed <= 40; ++seed) {
        test::Harness h(shipped.content, p);
        REQUIRE(h.rc.SetAscensionPick(11).ok());
        REQUIRE(h.rc.StartRun("chris", seed).ok());
        const auto held = h.rc.HeldCurses();
        REQUIRE(held.size() == 1);
        CHECK(held[0].source == "ascension");
        seen.insert(held[0].id);
    }
    CHECK(seen.count("curse_frailty") + seen.count("curse_empty_pockets") + seen.count("curse_marked") > 0);  // solo keeps them

    // Three curses on the wire: Ascension's first; a stop's FROM THE STOP; one with no known source (a save from before the
    // card, a tester's) plain CURSED on the partner's PC too, as offline (the second read, 2026-12-20).
    std::vector<cc::Held> three = {Curse("curse_shaky_hands", "stop", true), Curse("curse_dull_rifle", "ascension", false),
                                   Curse("curse_dull_magnum", "", false)};
    const auto& list = shipped.content->stops().curses;
    const auto back = cc::FromWire(cc::Unpack(cc::Pack(cc::ToWire(three, list))), list, *shipped.content);
    REQUIRE(back.size() == 3);
    CHECK(back[0].id == "curse_dull_rifle");
    CHECK(back[0].source == "ascension");
    CHECK_FALSE(back[0].fresh);
    const auto shaky = std::find_if(back.begin(), back.end(), [](const cc::Held& c) { return c.id == "curse_shaky_hands"; });
    const auto magnum = std::find_if(back.begin(), back.end(), [](const cc::Held& c) { return c.id == "curse_dull_magnum"; });
    REQUIRE(shaky != back.end());
    REQUIRE(magnum != back.end());
    CHECK(shaky->source == "stop");
    CHECK(shaky->fresh);
    CHECK(magnum->source.empty());
    CHECK(cc::From(*magnum, 11).empty());
    CHECK(cc::FromWire(cc::ToWire({Curse("curse_dull_magnum", "dev", false)}, list), list, *shipped.content).at(0).source.empty());
}

TEST_CASE("Curse card: which arenas open with the card, its moments, the head", "[curse_card]") {
    const std::vector<cc::Held> none;
    const std::vector<cc::Held> old = {Curse("a", "stop", false)};
    const std::vector<cc::Held> fresh = {Curse("a", "ascension", true)};
    CHECK_FALSE(cc::CardHere(none, none, true));  // no curse: nothing
    CHECK_FALSE(cc::CardHere(old, none, false));  // the tag
    CHECK(cc::CardHere(fresh, none, false));
    CHECK(cc::CardHere(none, fresh, false));  // online: the partner's new one opens yours too
    CHECK(cc::CardHere(old, none, true));     // a continued run's first arena this session

    // The card: in over 0.3 s, its bar runs down its seconds, then it shrinks into the tag.
    auto l = cc::At(0.0, true, 10.0);
    CHECK(l.card == 0.0f);
    CHECK(l.timer == Catch::Approx(1.0f));
    CHECK(l.tag == 0.0f);
    l = cc::At(5.0, true, 10.0);
    CHECK(l.card == 1.0f);
    CHECK(l.timer == Catch::Approx(0.5f));
    CHECK(l.tag == 0.0f);
    l = cc::At(10.0 + cc::kShrink * 0.5, true, 10.0);
    CHECK(l.card == Catch::Approx(0.5f));
    CHECK(l.shrink == Catch::Approx(0.5f));
    CHECK(l.tag == Catch::Approx(0.5f));
    l = cc::At(60.0, true, 10.0);
    CHECK(l.card == 0.0f);
    CHECK(l.tag == 1.0f);
    // The tag alone fades in.
    l = cc::At(1.0, false, 10.0);
    CHECK(l.card == 0.0f);
    CHECK(l.tag == 1.0f);
    CHECK(cc::At(-1.0, true).card == 0.0f);

    CHECK(cc::From(Curse("a", "ascension", false), 12) == "ASCENSION 12");
    CHECK(cc::From(Curse("a", "route", false), 0) == "FROM THE ROUTE");
    CHECK(cc::From(Curse("a", "", false), 0).empty());  // a save from before the card
    CHECK(cc::Upper("Dull Blades: Rifles") == "DULL BLADES: RIFLES");
}

TEST_CASE("Curse card: the wire carries the first nine of the list, a fresh one held, Ascension's held", "[curse_card][online]") {
    const std::vector<std::string> list = {"c0", "c1", "c2", "c3", "c4", "c5", "c6", "c7", "c8", "c9"};
    const cc::Wire w = cc::ToWire({Curse("c8", "ascension", true), Curse("c2", "stop", false), Curse("c9", "stop", true),
                                   Curse("nope", "stop", true)},
                                  list);
    CHECK(w.held == ((1u << 8) | (1u << 2)));  // c9 and an unknown one stay off the wire
    CHECK(w.fresh == (1u << 8));
    CHECK(w.ascension == 9);
    CHECK(w.stop == (1u << 2));
    CHECK(cc::Valid(w));
    CHECK(cc::Unpack(cc::Pack(w)) == w);
    CHECK(cc::Pack(w) < (1u << 31));
    CHECK_FALSE(cc::Valid({1, 2, 0}));        // fresh but not held
    CHECK_FALSE(cc::Valid({1, 0, 2}));        // Ascension's not held
    CHECK_FALSE(cc::Valid({1u << 9, 0, 0}));  // a tenth
    CHECK_FALSE(cc::Valid({1, 0, 10}));
    CHECK_FALSE(cc::Valid({1, 0, 0, 2}));  // a stop's not held
    CHECK_FALSE(cc::Valid({1, 0, 1, 1}));  // Ascension's and a stop's at once
    CHECK(cc::Valid({3, 0, 1, 2}));
    CHECK(cc::Valid({}));
}

TEST_CASE("Ascension's Swift online: the host's run and the guest's lobby level make the same enemy speed", "[curse_card][online][ascension]") {
    // Card E (2026-12-22, "Online: the rest of the run": "faster enemies are missing" online): both PCs speed up every regular
    // enemy by the run's level (mod.cpp OnlineSwiftMult), the host from its session's run, the guest from its host's lobby level.
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    const auto& ladder = shipped.content->economy().ascension;
    bool faster = false;
    for (const int level : {0, 5, 12, 13, 15}) {
        INFO(level);
        Profile p;
        UnlockEverything(p, *shipped.content);
        p.ascension.pick = level;
        rmre5::online_run::HostSession host(shipped.content, p, Capabilities::All());
        REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
        REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, 7, 0, 1.0).ok());
        const int run = host.controller()->RunAscension();
        const double hostSpeed = host.controller()->Ascension().enemy_speed;
        const double guestSpeed = ResolveAscension(ladder, run).enemy_speed;
        CHECK(guestSpeed == hostSpeed);
        if (level >= 13) CHECK(hostSpeed > 1.0);
        if (level < 13) CHECK(hostSpeed == 1.0);
        faster = faster || hostSpeed > 1.0;
    }
    CHECK(faster);
}
