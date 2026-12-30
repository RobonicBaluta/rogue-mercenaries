// "?" stops online (2026-12-09, the Online: What's Next workshop, q-stops "next": online stops come next; N3 "vote": "Every
// choice at a stop is one vote for both, and a split vote is drawn."): the online pool, the vote, what is the team's and what
// each player's, the host's session at a stop, and the stop on the intermission's wire.
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <set>
#include <vector>

#include "../adapters/re5/src/online_intermission_codec.h"
#include "../adapters/re5/src/online_intermission_run.h"
#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_stop_vote.h"
#include "rm/stops.h"
#include "test_support.h"

using namespace rm;
using namespace rmre5::online_run;
namespace im = rmre5::online_intermission;
namespace os = rmre5::online_stops;

namespace {

std::shared_ptr<const Content> LoadContent() {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    return loaded.content;
}

void ClearArena(HostSession& host) {
    const std::vector<PlayerSpot> players{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    for (double now = 2.0; now < 300.0 && host.remaining(); ++now) {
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
    REQUIRE(host.FinishArena(301.0).ok());
}

std::string content_stop(const Content& c, std::uint8_t index) {
    return index && index <= c.stops().stops.size() ? c.stops().stops[index - 1u].id : std::string();
}

bool HasStop(const std::vector<RunMapNode>& layer) {
    return std::any_of(layer.begin(), layer.end(), [](const RunMapNode& n) { return n.stop; });
}

// A two-player online run whose second layer has a "?" stop, played to the route vote after its first arena (both seats'
// command revisions at 3 used).
struct StopRun {
    std::shared_ptr<const Content> content = LoadContent();
    std::unique_ptr<HostSession> host;
    std::uint64_t seed = 0;
    std::size_t stopRoute = 0;
    std::array<std::uint32_t, 2> revision{3, 3};

    explicit StopRun(std::uint64_t first = 1) {
        bool found = false;
        for (seed = first; seed < first + 600 && !found; ++seed) {
            host = std::make_unique<HostSession>(content, Profile{}, Capabilities::All());
            REQUIRE(host->AllowOnlyClasses({"uEm10"}).ok());
            if (!host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, seed, 0, 1).ok()) continue;
            const auto& layers = host->controller()->state().run_map.layers;
            found = layers.size() > 2 && HasStop(layers[1]);
        }
        --seed;
        REQUIRE(found);
        ClearArena(*host);
        REQUIRE(host->ApplyCommand({0, 1, CommandKind::ResultsReady, 0}).status.ok());
        REQUIRE(host->ApplyCommand({1, 1, CommandKind::ResultsReady, 0}).status.ok());
        REQUIRE(host->ApplyCommand({0, 2, CommandKind::ChooseReward, 0}).status.ok());
        REQUIRE(host->ApplyCommand({1, 2, CommandKind::ChooseReward, 0}).status.ok());
        for (int s = 0; s < 2; ++s) {
            if (const auto rewards = host->PendingGrantsForSeat(s)) REQUIRE(host->AcknowledgeGrants(s, rewards->revision));
        }
        REQUIRE(host->ApplyCommand({0, 3, CommandKind::LeaveShop, 0}).status.ok());
        REQUIRE(host->ApplyCommand({1, 3, CommandKind::LeaveShop, 0}).status.ok());
        REQUIRE(host->phase() == Phase::RouteSelection);
        const auto& layer = host->controller()->state().run_map.layers[1];
        const auto& choices = host->controller()->RouteChoices();
        bool routed = false;
        for (std::size_t i = 0; i < choices.size() && !routed; ++i) {
            if (choices[i].node >= 0 && layer[static_cast<std::size_t>(choices[i].node)].stop) {
                stopRoute = i;
                routed = true;
            }
        }
        REQUIRE(routed);
    }
    CommandOutcome Do(int seat, CommandKind kind, std::size_t choice = 0, bool holds = false) {
        return host->ApplyCommand({seat, ++revision[static_cast<std::size_t>(seat)], kind, choice, holds});
    }
    void ToStop() {
        REQUIRE(Do(0, CommandKind::VoteRoute, stopRoute).status.ok());
        REQUIRE(Do(1, CommandKind::VoteRoute, stopRoute).status.ok());
        REQUIRE(host->phase() == Phase::Stop);
    }
    // Every item the stop gives, delivered (as the owners' machines confirm them).
    void Deliver() {
        for (int s = 0; s < 2; ++s) {
            for (int n = 0; n < 32 && host->StopGrantsPending(s); ++n) {
                const auto batch = host->NextStopGrant(s);
                REQUIRE(batch);
                REQUIRE(batch->items.size() == 1);
                REQUIRE(host->AcknowledgeGrants(s, batch->revision));
            }
            REQUIRE_FALSE(host->StopGrantsPending(s));
        }
    }
};

im::View StopView() {
    im::View v;
    v.epoch = 10;
    v.revision = 3;
    v.phase = im::Phase::Stop;
    v.stop.index = 1;
    v.count = 2;
    v.rows[0] = {im::Kind::VoteStop, 0, true, "AMMO FOR EVERY GUN", "", "cache"};
    v.rows[1] = {im::Kind::VoteStop, 1, true, "TWO SPRAYS", "", "cache"};
    return v;
}

}  // namespace

TEST_CASE("Online stops: the pool is the stops whose every choice works between two machines", "[online-stops]") {
    const auto content = LoadContent();
    std::vector<std::pair<std::string, std::string>> out;
    const StopsConfig online = OnlineStops(*content, content->stops(), &out);
    std::set<std::string> in, left;
    for (const auto& s : online.stops) in.insert(s.id);
    for (const auto& [id, why] : out) {
        left.insert(id);
        CHECK_FALSE(why.empty());
    }
    // The other 8 stops online (2026-12-20, the Online: Next Moves workshop's o-stops): Uroboros Sample, Elite Ambush, The
    // Champion, Shade in the Ruins, The Bounty Board, Josh on the Radio, Hunted and Chela's Dream join the first 8.
    // The Executioner's Promise (2026-12-22, card E): his men between you, him alone, or one of his kind breaking in. The
    // Quartermaster's Bet (2026-12-22, card E): each PC its own drops and its own player's rounds, the host's run pays both.
    // Wesker's Test (2026-12-22, card E): the guns stay in the bags, each PC's hands keep off what the rule does not allow.
    // The Signal Flare (2026-12-22, card E): the ring's clock on the host's run, the crate's statue on each PC, the host's
    // blinding.
    // Irving's Loan (2026-12-28, Online: the next batch, R): each player's own, his men breaking in for both.
    CHECK(in == std::set<std::string>{"cache", "merchant", "stranger", "soldier", "dice", "bench", "case", "nest", "sample",
                                      "ambush", "champion", "ruins", "bounty", "radio", "hunted", "chela", "executioner",
                                      "quartermaster", "wesker", "flare", "irving"});
    CHECK(left.empty());
    CHECK(in.size() + left.size() == content->stops().stops.size());
    // Perks the solo adapter's run alone applies are left out online (a hit's own Naira, break-ins, a melee kill online); a max
    // health change works since the o-stops (each PC sets its own player's from the heartbeat), and Frailty since its rework
    // (2026-12-20: the host counts each seat's shots, test_curse_toll.cpp).
    CHECK(PerkWorksOnline(*content->FindPerk("stop_uroboros_strain")));
    CHECK_FALSE(PerkWorksOnline(*content->FindPerk("stop_brawler")));
    CHECK(PerkWorksOnline(*content->FindPerk("curse_frailty")));
    CHECK(PerkWorksOnline(*content->FindPerk("curse_empty_pockets")));  // card E, 2026-12-22: each player's own Naira
    CHECK(PerkWorksOnline(*content->FindPerk("curse_marked")));  // 2026-12-28: either player's brings a big one in
    CHECK(PerkWorksOnline(*content->FindPerk("stop_last_breath")));
    CHECK(PerkWorksOnline(*content->FindPerk("curse_dull_rifle")));
    CHECK(std::count(online.curses.begin(), online.curses.end(), "curse_marked") == 1);
    CHECK(online.curses.size() == content->stops().curses.size());  // every curse online
    CHECK(std::find(online.curses.begin(), online.curses.end(), "curse_frailty") != online.curses.end());
    CHECK(std::find(online.curses.begin(), online.curses.end(), "curse_empty_pockets") != online.curses.end());
    CHECK_FALSE(online.curses.empty());
    CHECK(online.gifts.size() == content->stops().gifts.size());  // a remembered gift at a boss arena: online too (card E)
}

TEST_CASE("Online stops: an online run marks them from its own pool, never on its first or last layer", "[online-stops]") {
    const auto content = LoadContent();
    // Its pool keeps to what the run may field (rm::OnlineLimits, 2026-12-20): with Majini alone, no Reapers' dream.
    const OnlineLimits majini{{"uEm10"}, {}};
    std::vector<std::pair<std::string, std::string>> out;
    const StopsConfig online = OnlineStops(*content, content->stops(), &out, &majini);
    CHECK(std::any_of(out.begin(), out.end(), [](const auto& o) { return o.first == "chela"; }));
    CHECK(OnlineStops(*content, content->stops()).stops.size() == online.stops.size() + 1);
    // A session without a map pool plays its first stage alone: the Signal Flare's hold (Missile Area) stays out there too.
    const OnlineLimits lone{{"uEm10"}, {0}};
    std::vector<std::pair<std::string, std::string>> loneOut;
    const StopsConfig hosted = OnlineStops(*content, content->stops(), &loneOut, &lone);
    CHECK(hosted.stops.size() + 1 == online.stops.size());
    CHECK(std::any_of(loneOut.begin(), loneOut.end(), [](const auto& o) { return o.first == "flare" && o.second.find("stage 5") != std::string::npos; }));
    int withStops = 0;
    for (std::uint64_t seed = 1; seed <= 60; ++seed) {
        HostSession host(content, Profile{}, Capabilities::All());
        REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
        if (!host.Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, seed, 0, 1).ok()) continue;
        const auto& layers = host.controller()->state().run_map.layers;
        REQUIRE(layers.size() > 1);
        CHECK_FALSE(HasStop(layers.front()));
        CHECK_FALSE(HasStop(layers.back()));
        for (std::size_t d = 1; d < layers.size(); ++d) CHECK_FALSE((HasStop(layers[d]) && HasStop(layers[d - 1])));
        withStops += std::any_of(layers.begin(), layers.end(), HasStop) ? 1 : 0;
        CHECK(host.controller()->Stops().stops.size() == hosted.stops.size());
        CHECK(host.controller()->StopsLeftOut().size() == content->stops().stops.size() - hosted.stops.size());
    }
    CHECK(withStops > 0);
}

TEST_CASE("Online stops: the vote takes one pick from each seat, the same pick goes, a split one is drawn", "[online-stops]") {
    os::StopVote vote;
    vote.Open(1);
    SECTION("both the same") {
        REQUIRE(vote.Record(0, 1, 2, 3, true) == os::Refusal::None);
        CHECK_FALSE(vote.Resolved());
        REQUIRE(vote.Record(1, 1, 2, 3, true) == os::Refusal::None);
        REQUIRE(vote.Resolved());
        CHECK(*vote.Resolved() == 2);
        CHECK_FALSE(vote.Drawn());
    }
    SECTION("a split vote is drawn between the two picks") {
        std::set<int> seen;
        for (int round = 0; round < 64; ++round) {
            os::StopVote v;
            v.Open(7);
            REQUIRE(v.Record(1, 7, 0, 3, true) == os::Refusal::None);
            REQUIRE(v.Record(0, 7, 2, 3, true) == os::Refusal::None);
            REQUIRE(v.Resolved());
            CHECK((*v.Resolved() == 0 || *v.Resolved() == 2));
            CHECK(v.Drawn());
            seen.insert(*v.Resolved());
        }
        CHECK(seen.size() == 2);  // both sides come up (64 draws)
    }
    SECTION("a repeated vote, a late one and one after it settled are refused") {
        REQUIRE(vote.Record(0, 1, 0, 3, true) == os::Refusal::None);
        CHECK(vote.Record(0, 1, 1, 3, true) == os::Refusal::AlreadyVoted);
        CHECK(*vote.Vote(0) == 0);
        CHECK(vote.Record(1, 0, 1, 3, true) == os::Refusal::NotOpen);  // the stop before this one
        CHECK(vote.Record(1, 1, 5, 3, true) == os::Refusal::NoSuchChoice);
        CHECK(vote.Record(1, 1, 1, 3, false) == os::Refusal::ChoiceClosed);
        REQUIRE(vote.Record(1, 1, 0, 3, true) == os::Refusal::None);
        CHECK(vote.Record(1, 1, 0, 3, true) == os::Refusal::Settled);
    }
    SECTION("a player leaving mid-vote: the votes go, the same stop is voted again") {
        REQUIRE(vote.Record(0, 1, 1, 3, true) == os::Refusal::None);
        vote.Reset();
        CHECK_FALSE(vote.Vote(0));
        vote.Open(1);  // the same stop again keeps what it has (nothing now)
        REQUIRE(vote.Record(0, 1, 2, 3, true) == os::Refusal::None);
        REQUIRE(vote.Record(1, 1, 2, 3, true) == os::Refusal::None);
        CHECK(*vote.Resolved() == 2);
    }
    SECTION("the item is handed over by a voter of that choice who holds it, the host's first") {
        CHECK(os::Giver({1, 1}, 1, {true, true}) == 0);
        CHECK(os::Giver({1, 1}, 1, {false, true}) == 1);
        CHECK(os::Giver({0, 1}, 1, {true, true}) == 1);
        CHECK(os::Giver({0, 1}, 1, {true, false}) == -1);
    }
}

TEST_CASE("Online stops: what is the team's (once) and what each player's (their own copy)", "[online-stops]") {
    const auto content = LoadContent();
    const auto& stops = content->stops();
    const auto choice = [&](const char* id, std::size_t i) -> const StopChoice& { return stops.Find(id)->choices.at(i); };
    const auto ammo = os::Split(choice("cache", 0), choice("cache", 0).win);
    CHECK((ammo.ammo && ammo.items && !ammo.AnyShared()));
    const auto sprays = os::Split(choice("cache", 1), choice("cache", 1).win);
    CHECK((sprays.naira == 3000 && sprays.items));
    const auto merchant = os::Split(choice("merchant", 0), choice("merchant", 0).win);
    CHECK((merchant.cost == 6000 && merchant.pick && merchant.naira == 0));
    const auto stranger = os::Split(choice("stranger", 0), choice("stranger", 0).win);
    CHECK((stranger.perk && stranger.curse && !stranger.AnyShared()));
    const auto dice = os::Split(choice("dice", 1), choice("dice", 1).lose);
    CHECK((dice.cost == 10000 && dice.curse && dice.naira == 0));
    const auto nest = os::Split(choice("nest", 0), choice("nest", 0).win);
    CHECK((nest.nextArena && !nest.AnyPersonal()));
    const auto soldier = os::Split(choice("soldier", 0), choice("soldier", 0).win);
    CHECK((soldier.handOver && soldier.pick && soldier.remember));
    const auto bench = os::Split(choice("bench", 1), choice("bench", 1).win);
    CHECK((bench.element && !bench.AnyShared()));
    CHECK(os::Describe(sprays) == "team: 3000 Naira; each player: items");
}

TEST_CASE("Online stops: the host's session at a stop: both screens, one vote each, settled once", "[online-stops]") {
    StopRun run;
    run.ToStop();
    auto& host = *run.host;
    // No travel: the route's votes are gone and the stop's vote is open.
    CHECK_FALSE(host.ResolvedRouteVote());
    CHECK_FALSE(host.RouteVoteForSeat(0));
    CHECK(Phase::Stop == host.phase());
    CHECK(run.Do(0, CommandKind::VoteRoute, 0).status.code == ErrorCode::WrongPhase);
    const StopDef* stop = host.controller()->CurrentStop();
    REQUIRE(stop);
    auto view = std::make_unique<std::optional<im::View>>();  // one view at a time, off the stack
    for (int seat = 0; seat < 2; ++seat) {
        *view = im::RunView(host, seat, 400.0);
        const auto& v = *view;
        REQUIRE(v);
        CHECK(v->phase == im::Phase::Stop);
        CHECK(v->count == stop->choices.size());
        CHECK(v->rows[0].kind == im::Kind::VoteStop);
        CHECK(v->stop.index > 0);
        CHECK(content_stop(*run.content, v->stop.index) == stop->id);
    }
    // The first open choice for both (no item handed over, its Naira there).
    std::size_t open = 0;
    while (open < stop->choices.size() && !host.controller()->StopChoiceOpen(open, false)) ++open;
    REQUIRE(open < stop->choices.size());
    const std::int64_t before = host.controller()->state().supplies.balance();
    REQUIRE(run.Do(1, CommandKind::VoteStop, open).status.ok());
    CHECK(run.Do(1, CommandKind::VoteStop, open).status.code == ErrorCode::AlreadyChosen);  // a repeated vote
    {
        *view = im::RunView(host, 1, 400.0);
        const auto& guest = *view;
        REQUIRE(guest);
        CHECK(guest->stop.votes[1] == open + 1);
        CHECK(std::none_of(guest->rows.begin(), guest->rows.begin() + guest->count, [](const im::Row& r) { return r.enabled; }));
        *view = im::RunView(host, 0, 400.0);
        const auto& mine = *view;
        REQUIRE(mine);
        CHECK(mine->stop.votes[1] == open + 1);  // the partner's vote shows on this screen
    }
    REQUIRE(run.Do(0, CommandKind::VoteStop, open).status.ok());
    REQUIRE(host.LastStop());
    const auto& settled = *host.LastStop();
    CHECK(settled.id == stop->id);
    CHECK(settled.choice == static_cast<int>(open));
    CHECK_FALSE(settled.drawn);
    CHECK(settled.votes == std::array<int, 4>{static_cast<int>(open), static_cast<int>(open), -1, -1});
    CHECK(host.phase() != Phase::Stop);
    // Its cost once from the shared Naira, whatever both voted.
    const auto& c = host.controller()->content().stops().Find(settled.id)->choices[open];
    const auto& o = settled.won ? c.win : c.lose;
    CHECK(host.controller()->state().supplies.balance() == before - c.cost_naira + o.naira);
    // A late vote is refused.
    CHECK_FALSE(run.Do(1, CommandKind::VoteStop, open).status.ok());
    // Each seat its own pick, once.
    if (host.controller()->state().stop_pick) {
        for (int seat = 0; seat < 2; ++seat) {
            run.Deliver();
            *view = im::RunView(host, seat, 400.0);
            const auto& pick = *view;
            REQUIRE(pick);
            REQUIRE(pick->phase == im::Phase::Pick);
            REQUIRE(pick->rows[0].kind == im::Kind::PickStop);
            REQUIRE(run.Do(seat, CommandKind::PickStop, 0).status.ok());
            CHECK_FALSE(run.Do(seat, CommandKind::PickStop, 0).status.ok());
        }
    } else {
        CHECK(run.Do(0, CommandKind::PickStop, 0).status.code == ErrorCode::WrongPhase);
    }
    run.Deliver();
    // Then the route ahead, voted again, and the next arena (the stop counts as its layer's).
    REQUIRE(host.phase() == Phase::RouteSelection);
    for (int seat = 0; seat < 2; ++seat) {
        if (const auto element = host.PendingElementChoice(seat)) REQUIRE(run.Do(seat, CommandKind::ChooseElement, rmre5::online_run::kRandomElementChoice).status.ok());
    }
    *view = im::RunView(host, 0, 400.0);
    const auto& route = *view;
    REQUIRE(route);
    CHECK(route->phase == im::Phase::Route);
    CHECK(route->stop.chosen == open + 1);  // the stop stays on the screens after it (its reveal)
    REQUIRE(run.Do(0, CommandKind::VoteRoute, 0).status.ok());
    REQUIRE(run.Do(1, CommandKind::VoteRoute, 0).status.ok());
    REQUIRE(host.ResolvedRouteVote());
    REQUIRE(host.BeginNextArena(host.controller()->PlannedMapKey(), 500.0).ok());
    CHECK(host.controller()->state().arena_index == 3);  // arena 1, the stop (2), and now the third layer's arena
    CHECK_FALSE(host.LastStop());
}

// 2026-12-09, lobby 243750444682252: arena 1 cleared, the route vote went to a "?" stop and both chose "Leave". The core gave
// the stop the next arena number and a result of its own; the host's next clear heartbeat read the run's last result (the
// stop's) in place of the arena's, the wire refused the changed result and the host stopped the run ("The arena result could
// not be sent."). The heartbeat reads FinishedArenaResult: the arena's, through the stop, until the next arena begins.
TEST_CASE("Online stops: a settled stop leaves the clear's heartbeat the cleared arena's result", "[online-stops]") {
    namespace aw = rmre5::netprobe::arena_wire;
    const auto clearOf = [](const ArenaResult& r) {  // as the combat's Publish fills a Cleared frame
        return rmre5::netprobe::ArenaClear{r.rating, static_cast<std::uint32_t>(r.time_seconds), static_cast<std::uint32_t>(r.kills),
                                            static_cast<std::uint32_t>(std::ceil(r.damage_taken)), r.supplies_awarded, r.credits_accrued};
    };
    StopRun run;
    auto& host = *run.host;
    REQUIRE(host.FinishedArenaResult());
    const ArenaResult arena = *host.FinishedArenaResult();
    CHECK(arena.arena == 1);
    CHECK(arena.stop_id.empty());
    CHECK(arena.arena == host.controller()->state().arena_index);  // no stop yet: the run's last result is the arena's

    // The host's frames to the guest: Preparing, Active, the kill's Cleared (FinishArena not yet), then the clear's result.
    aw::Message frame;
    frame.slot = 0;
    frame.senderIsHost = true;
    frame.resourcesReady = true;
    frame.senderChallenge = 21;
    frame.recipientChallenge = 42;
    frame.snapshot.epoch = 99;
    frame.snapshot.sequence = 1;
    frame.snapshot.target = static_cast<std::uint32_t>(std::max(1, arena.kills));
    frame.snapshot.remaining = frame.snapshot.target;
    frame.snapshot.phase = rmre5::netprobe::ArenaPhase::Preparing;
    aw::ReplayWindow sent;
    REQUIRE(sent.Accept(frame));
    ++frame.snapshot.sequence;
    frame.snapshot.phase = rmre5::netprobe::ArenaPhase::Active;
    REQUIRE(sent.Accept(frame));
    ++frame.snapshot.sequence;
    frame.snapshot.phase = rmre5::netprobe::ArenaPhase::Cleared;
    frame.snapshot.remaining = 0;
    REQUIRE(sent.Accept(frame));
    ++frame.snapshot.sequence;
    frame.snapshot.result = clearOf(arena);
    REQUIRE(sent.Accept(frame));

    // To the stop, and both vote its first open choice: settled.
    run.ToStop();
    const StopDef* stop = host.controller()->CurrentStop();
    REQUIRE(stop);
    std::size_t open = 0;
    while (open < stop->choices.size() && !host.controller()->StopChoiceOpen(open, false)) ++open;
    REQUIRE(open < stop->choices.size());
    REQUIRE(run.Do(1, CommandKind::VoteStop, open).status.ok());
    REQUIRE(run.Do(0, CommandKind::VoteStop, open).status.ok());
    REQUIRE(host.LastStop());

    // The run's last result is now the stop's, under the next arena number: what the heartbeat read before, refused.
    const auto& state = host.controller()->state();
    REQUIRE(state.results.size() == 2);
    CHECK(state.results.back().arena == state.arena_index);
    CHECK(state.results.back().arena == 2);
    CHECK(state.results.back().stop_id == stop->id);
    {
        auto before = frame;
        ++before.snapshot.sequence;
        before.snapshot.result = clearOf(state.results.back());
        auto window = sent;
        CHECK_FALSE(window.Accept(before));
    }
    // What it reads now: the arena's own, unchanged, and the window takes it.
    REQUIRE(host.FinishedArenaResult());
    CHECK(host.FinishedArenaResult()->arena == 1);
    CHECK(host.FinishedArenaResult()->stop_id.empty());
    ++frame.snapshot.sequence;
    frame.snapshot.result = clearOf(*host.FinishedArenaResult());
    CHECK(frame.snapshot.result == clearOf(arena));
    CHECK(sent.Accept(frame));

    // Through the stop's pick and the route vote after it, the same; the next arena's start forgets it (its own clear's comes).
    if (host.controller()->state().stop_pick) {
        for (int seat = 0; seat < 2; ++seat) {
            run.Deliver();
            REQUIRE(run.Do(seat, CommandKind::PickStop, 0).status.ok());
        }
    }
    run.Deliver();
    REQUIRE(host.phase() == Phase::RouteSelection);
    for (int seat = 0; seat < 2; ++seat) {
        if (host.PendingElementChoice(seat)) REQUIRE(run.Do(seat, CommandKind::ChooseElement, rmre5::online_run::kRandomElementChoice).status.ok());
    }
    REQUIRE(host.FinishedArenaResult());
    CHECK(clearOf(*host.FinishedArenaResult()) == clearOf(arena));
    REQUIRE(run.Do(0, CommandKind::VoteRoute, 0).status.ok());
    REQUIRE(run.Do(1, CommandKind::VoteRoute, 0).status.ok());
    REQUIRE(host.BeginNextArena(host.controller()->PlannedMapKey(), 500.0).ok());
    CHECK_FALSE(host.FinishedArenaResult());
}

TEST_CASE("Online stops: a split vote is drawn, and every choice's personal part goes to each seat", "[online-stops]") {
    // A run whose stop has two choices open to both (its Naira there, no item handed over).
    std::unique_ptr<StopRun> found;
    std::vector<std::size_t> open;
    for (std::uint64_t from = 1; from < 400 && open.size() < 2;) {
        found = std::make_unique<StopRun>(from);
        found->ToStop();
        const StopDef* at = found->host->controller()->CurrentStop();
        REQUIRE(at);
        open.clear();
        for (std::size_t i = 0; i < at->choices.size(); ++i)
            if (found->host->controller()->StopChoiceOpen(i, false)) open.push_back(i);
        from = found->seed + 1;
    }
    REQUIRE(open.size() >= 2);
    auto& run = *found;
    auto& host = *run.host;
    REQUIRE(run.Do(0, CommandKind::VoteStop, open[0]).status.ok());
    // The guest leaves mid-vote and comes back: the votes go, the same stop is voted again.
    host.StopVoteAbandoned();
    CHECK_FALSE(host.StopVoteState().Vote(0));
    REQUIRE(run.Do(0, CommandKind::VoteStop, open[0]).status.ok());
    REQUIRE(run.Do(1, CommandKind::VoteStop, open[1]).status.ok());
    REQUIRE(host.LastStop());
    const auto& s = *host.LastStop();
    CHECK(s.drawn);
    CHECK((s.choice == static_cast<int>(open[0]) || s.choice == static_cast<int>(open[1])));
    // Both seats' views carry the same settled stop, each with its own share.
    const auto views = std::make_unique<std::array<std::optional<im::View>, 2>>();
    (*views)[0] = im::RunView(host, 0, 400.0);
    (*views)[1] = im::RunView(host, 1, 400.0);
    const auto& a = (*views)[0];
    const auto& b = (*views)[1];
    REQUIRE(a);
    REQUIRE(b);
    CHECK(a->stop.chosen == b->stop.chosen);
    CHECK(a->stop.serial == b->stop.serial);
    CHECK((a->stop.flags & im::kStopDrawn) != 0);
    // A pick, if the choice gives one, is each seat's own offer.
    if (host.controller()->state().stop_pick) {
        for (int seat = 0; seat < 2; ++seat) {
            const auto snap = host.SnapshotForSeat(seat, 400.0);
            REQUIRE(snap);
            CHECK_FALSE(snap->reward_offers.empty());
        }
    }
}

TEST_CASE("Online stops: the same seed meets the same stop with the same roll (a continued run's stop comes back)", "[online-stops]") {
    StopRun first;
    StopRun second(first.seed);
    REQUIRE(second.seed == first.seed);
    first.ToStop();
    second.ToStop();
    const StopDef* a = first.host->controller()->CurrentStop();
    const StopDef* b = second.host->controller()->CurrentStop();
    REQUIRE(a);
    REQUIRE(b);
    CHECK(a->id == b->id);
    std::size_t open = 0;
    while (open < a->choices.size() && !first.host->controller()->StopChoiceOpen(open, false)) ++open;
    REQUIRE(open < a->choices.size());
    for (auto* run : {&first, &second}) {
        REQUIRE(run->Do(0, CommandKind::VoteStop, open).status.ok());
        REQUIRE(run->Do(1, CommandKind::VoteStop, open).status.ok());
    }
    CHECK(first.host->LastStop()->won == second.host->LastStop()->won);
    CHECK(first.host->LastStop()->result == second.host->LastStop()->result);
}

TEST_CASE("Online stops: the stop on the intermission's wire", "[online-stops]") {
    using namespace im::wire;
    struct Views {
        im::View v, back, bad, after;
        Body body{};
    };
    const auto all = std::make_unique<Views>();
    auto& [v, back, bad, after, body] = *all;
    v = StopView();
    v.stop.votes = {1, 0};
    REQUIRE(ValidView(v));
    REQUIRE(EncodeBody(v, body));
    REQUIRE(DecodeBody(body, v.epoch, v.revision, back));
    CHECK(back == v);
    // A stop's screen names its stop and is not settled; a settled stop's choice is one of the two votes.
    bad = v;
    bad.stop.index = 0;
    bad.stop.votes = {};
    CHECK_FALSE(ValidView(bad));
    bad = v;
    bad.stop.chosen = 1;
    bad.stop.votes = {1, 1};
    bad.stop.serial = 4;
    CHECK_FALSE(ValidView(bad));  // settled on the vote's own screen
    after = v;
    after.phase = im::Phase::Route;
    after.count = 1;
    after.rows = {};
    after.rows[0] = {im::Kind::VoteRoute, 0, true, "PUBLIC ASSEMBLY", "", im::kStopRouteId};
    after.stop = {1, {1, 2}, 2, im::kStopDrawn | im::kStopWon, 4, 0, 25, im::kStopAmmoAll, 0x0304};
    REQUIRE(ValidView(after));
    REQUIRE(EncodeBody(after, body));
    REQUIRE(DecodeBody(body, after.epoch, after.revision, back));
    CHECK(back == after);
    bad = after;
    bad.players = 3;
    bad.stop.votes = {1, 2, 2};
    CHECK_FALSE(ValidView(bad));  // no draw at two votes to one
    bad.stop.flags = im::kStopWon;
    REQUIRE(EncodeBody(bad, body));
    REQUIRE(DecodeBody(body, bad.epoch, bad.revision, back));
    CHECK(back == bad);
    CHECK(im::StopVoteLine(back.stop, back.players) == "P1 1, P2 2, P3 2: majority");
    CHECK(im::StopVoteToast(back.stop, back.players, "Leave") == "Group chose: Leave");
    auto agreed = back.stop;
    agreed.votes = {2, 2};
    CHECK(im::StopVoteToast(agreed, 2, "Leave") == "Both players chose: Leave");
    CHECK(im::VoteLine({0, 1, 1, -1}, 3) == im::StopVoteLine(back.stop, back.players));
    CHECK(im::VoteLine({0, 1, -1, 1}, 4) == "P1 1, P2 2, P3 -, P4 2: pending");
    CHECK(im::VoteLine({1, 1, 1, 1}, 4) == "P1 2, P2 2, P3 2, P4 2: agreed");
    CHECK(im::VoteLine({2, 0, 1, 2}, 4) == "P1 3, P2 1, P3 2, P4 3: plurality");
    CHECK(im::VoteLine({0, 1, -1, -1}, 2) == "P1 1, P2 2: split, drawn at random");
    bad.stop.chosen = 1;
    CHECK_FALSE(ValidView(bad));  // a vote alone cannot beat two
    bad.players = 4;
    CHECK_FALSE(ValidView(bad));  // still waiting on P4
    bad.stop.chosen = 2;
    bad.stop.votes[3] = 2;
    REQUIRE(EncodeBody(bad, body));
    REQUIRE(DecodeBody(body, bad.epoch, bad.revision, back));
    REQUIRE(back == bad);
    CHECK(im::StopVoteLine(back.stop, back.players) == "P1 1, P2 2, P3 2, P4 2: majority");
    CHECK(im::StopVoteToast(back.stop, back.players, "Leave") == "Group chose: Leave");
    bad.stop.chosen = 1;
    bad.stop.votes[3] = 1;
    bad.stop.flags |= im::kStopDrawn;
    REQUIRE(EncodeBody(bad, body));
    REQUIRE(DecodeBody(body, bad.epoch, bad.revision, back));
    CHECK(back == bad);
    CHECK(im::StopVoteLine(back.stop, back.players) == "P1 1, P2 2, P3 2, P4 1: split, drawn at random");
    CHECK(im::StopVoteToast(back.stop, back.players, "Leave") == "Drawn at random: Leave");
    bad = after;
    bad.stop.chosen = 3;  // nobody voted for it
    CHECK_FALSE(ValidView(bad));
    bad = after;
    bad.stop.flags = im::kStopWon;  // split votes but not drawn
    CHECK_FALSE(ValidView(bad));
    bad = after;
    bad.rows[0].catalogId = "other";
    CHECK_FALSE(ValidView(bad));
    // A vote outside a stop's screen, a pick outside a pick's.
    bad = v;
    bad.phase = im::Phase::Pick;
    CHECK_FALSE(ValidView(bad));
    // The vote and the pick carry the voter's grid.
    im::Action action{10, 3, 7, im::Kind::VoteStop, 1, 7, {}};
    action.buyerGrid[0] = {0x0304, 1, 0, 0, false};
    CHECK(ValidAction(action));
    action.inventoryRevision = 0;
    CHECK_FALSE(ValidAction(action));
    CHECK(CommandFor(im::Kind::VoteStop) == CommandKind::VoteStop);
    CHECK(CommandFor(im::Kind::PickStop) == CommandKind::PickStop);
}

TEST_CASE("Empty Pockets online: each player's guns cost their own Naira, the partner's untouched", "[online][online-stops][curse_toll]") {
    // Card E (2026-12-22, "Online: the rest of the run": "the Empty Pockets and Marked curses" left out online): the host's run
    // of the seat takes its own Naira for each hit (each player's own wallet); Marked online since 2026-12-28 (below).
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& content = *loaded.content;
    const PerkDef* pockets = content.FindPerk("curse_empty_pockets");
    const PerkDef* marked = content.FindPerk("curse_marked");
    REQUIRE(pockets);
    REQUIRE(marked);
    CHECK(PerkWorksOnline(*pockets));
    CHECK(PerkWorksOnline(*marked));
    const auto online = OnlineStops(content, content.stops());
    CHECK(std::count(online.curses.begin(), online.curses.end(), "curse_empty_pockets") == 1);
    CHECK(std::count(online.curses.begin(), online.curses.end(), "curse_marked") == 1);
    HostSession host(loaded.content, Profile{}, Capabilities::All());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.SetOwnWallets(true).ok());
    REQUIRE(host.Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1.0).ok());
    REQUIRE(host.controller()->phase() == Phase::ArenaActive);
    REQUIRE(host.WithSeatRun(0, [&](RunController& r) { REQUIRE(r.DevGrantSupplies(500).ok()); }));
    REQUIRE(host.WithSeatRun(1, [&](RunController& r) {
        REQUIRE(r.DevGrantSupplies(700).ok());
        REQUIRE(r.DevGrantPerk("curse_empty_pockets", true).ok());
    }));
    const std::int64_t host0 = host.SeatSupplies(0), guest0 = host.SeatSupplies(1);
    REQUIRE(guest0 != host0);  // two wallets
    RunController::GunToll guestToll, hostToll;
    REQUIRE(host.WithSeatRun(1, [&](RunController& r) { guestToll = r.GunDamageToll(100); }));
    REQUIRE(host.WithSeatRun(0, [&](RunController& r) { hostToll = r.GunDamageToll(100); }));
    CHECK(guestToll.naira == 10);  // solo's 10 a 100 taken (test_curse_toll)
    CHECK(guestToll.health == 0.0);
    CHECK(hostToll.naira == 0);
    CHECK(host.SeatSupplies(1) == guest0 - 10);
    CHECK(host.SeatSupplies(0) == host0);
    // The heartbeat carries the guest's balance: its PC sees it go down and blinks its curse tag.
    const auto hud = host.CombatHud(2.0);
    REQUIRE(hud);
    REQUIRE(hud->guestSupplies);
    CHECK(*hud->guestSupplies == guest0 - 10);
    CHECK(hud->supplies == host0);
}

// The Tricell Lab Bench online (2026-12-28, the "Online: the next batch" workshop, desk next-things-for-online): its element pick
// offers three elements and a random one for each player's own gun, as solo's (online offered two until then), on the host's
// view and through the wire to the guest; the third element and the random one are each a choice of its own.
TEST_CASE("Online stops: the Tricell Lab Bench offers each player three elements and a random one, as solo", "[online-stops][chest_guns]") {
    std::unique_ptr<StopRun> run;
    for (std::uint64_t first = 1; first < 400; first = run->seed + 1) {
        run = std::make_unique<StopRun>(first);
        run->ToStop();
        if (run->host->controller()->CurrentStop()->id == "bench") break;
    }
    auto& host = *run->host;
    REQUIRE(host.controller()->CurrentStop()->id == "bench");
    // Both take "Change the element of a gun, your pick".
    REQUIRE(host.controller()->StopChoiceOpen(1, false));
    REQUIRE(run->Do(0, CommandKind::VoteStop, 1).status.ok());
    REQUIRE(run->Do(1, CommandKind::VoteStop, 1).status.ok());
    run->Deliver();
    std::array<std::optional<ElementChoice>, 2> waiting;
    for (int seat = 0; seat < 2; ++seat) {
        waiting[static_cast<std::size_t>(seat)] = host.PendingElementChoice(seat);
        const auto& w = waiting[static_cast<std::size_t>(seat)];
        REQUIRE(w);
        REQUIRE(w->offer.size() == 3);
        // The gun's traits as the online messages carry them (its offer of three): heard the same.
        const auto gun = host.SeatWeapon(seat, w->instance_id);
        REQUIRE(gun);
        const auto traits = rmre5::online_traits::FromWeapon(*gun);
        REQUIRE(traits.offer.size() == 3);
        std::vector<std::uint8_t> bytes(rmre5::online_traits::Size(traits));
        std::uint8_t* put = bytes.data();
        REQUIRE(rmre5::online_traits::Put(put, bytes.data() + bytes.size(), traits));
        const std::uint8_t* got = bytes.data();
        rmre5::online_traits::Gun heardGun;
        REQUIRE(rmre5::online_traits::Get(got, bytes.data() + bytes.size(), heardGun));
        CHECK(heardGun == traits);
        const auto view = im::RunView(host, seat, 400.0);
        REQUIRE(view);
        REQUIRE(view->count == 4);
        for (std::size_t i = 0; i < 3; ++i) {
            CHECK(view->rows[i].kind == im::Kind::ChooseElement);
            CHECK(view->rows[i].choice == i);
            CHECK(im::ElementOf(view->rows[i].quantity) == static_cast<int>(w->offer[i]));
        }
        CHECK(view->rows[3].kind == im::Kind::ChooseElement);
        CHECK(view->rows[3].choice == im::kRandomElement);
        CHECK(view->rows[3].quantity == 0);
        // Through the wire to its owner's PC: the same four rows.
        auto sent = *view;
        sent.epoch = 10;
        sent.revision = 1;
        REQUIRE(im::wire::ValidView(sent));
        const rmre5::online_inventory::Binding h{0, 1, 0x1111, 0x2222, 10}, g{1, 0, 0x2222, 0x1111, 10};
        auto packets = std::make_unique<im::wire::ViewPackets>();
        REQUIRE(im::wire::EncodeView(h, sent, *packets));
        auto inbox = std::make_unique<im::wire::ViewInbox>();
        for (const auto& packet : *packets) REQUIRE(inbox->Accept(g, packet));
        REQUIRE(inbox->Latest());
        const auto& heard = *inbox->Latest();
        REQUIRE(heard.count == 4);
        for (std::size_t i = 0; i < 4; ++i) {
            CHECK(heard.rows[i].choice == sent.rows[i].choice);
            CHECK(heard.rows[i].quantity == sent.rows[i].quantity);
        }
    }
    // The guest takes the third element offered, the host a random one.
    REQUIRE(run->Do(1, CommandKind::ChooseElement, 2).status.ok());
    const auto guestGun = host.SeatWeapon(1, waiting[1]->instance_id);
    REQUIRE(guestGun);
    REQUIRE(guestGun->elements.size() == 1);
    CHECK(guestGun->elements[0] == waiting[1]->offer[2]);
    // Past the random one: refused (its revision not taken).
    CHECK_FALSE(host.ApplyCommand({0, run->revision[0] + 1, CommandKind::ChooseElement, kRandomElementChoice + 1, false}).status.ok());
    REQUIRE(run->Do(0, CommandKind::ChooseElement, kRandomElementChoice).status.ok());
    const auto hostGun = host.SeatWeapon(0, waiting[0]->instance_id);
    REQUIRE(hostGun);
    CHECK(hostGun->elements.size() == 1);
    CHECK_FALSE(host.PendingElementChoice(0));
    CHECK_FALSE(host.PendingElementChoice(1));
}

// Marked online (2026-12-28, Online: the next batch, R): either player's curse brings a big one into the next arena, the one both
// fight in, as solo's does its own player's (RunController::ChooseRoute); without it the second arena has none (break_ins'
// from_arena is past it). The guest's PC loads it with the stage as any break-in (the view's extras: online_new_enemies::Planned).
TEST_CASE("Marked online: the guest's curse brings a big one into the next arena, for both", "[online][online-stops][marked]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    REQUIRE(loaded.content->economy().break_ins.from_arena > 2);
    const std::vector<PlayerSpot> players{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    // The second arena's big one breaking in, the guest Marked or not; none when the seed's map has no plain arena next. The route
    // is settled by the last vote, in that player's turn on the host: the host's last makes it the partner's curse that counts.
    const auto second = [&](bool marked, std::uint64_t seed, bool hostLast = true) -> std::optional<std::string> {
        HostSession host(loaded.content, Profile{}, Capabilities::All());
        REQUIRE(host.SetOwnWallets(true).ok());
        REQUIRE(host.Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, seed, 0, 1.0).ok());
        if (marked) REQUIRE(host.WithSeatRun(1, [](RunController& r) { REQUIRE(r.DevGrantPerk("curse_marked", true).ok()); }));
        double now = 2.0;
        for (int n = 0; n < 600 && host.remaining(); ++n, now += 1.0) {
            for (const auto& request : host.Tick(now, players)) {
                REQUIRE(host.Spawned(request.ticket));
                KillEvent kill;
                kill.now = now + 0.1;
                kill.by_player = true;
                kill.enemy_class = request.unit_class;
                REQUIRE(host.Killed(request.ticket, 0, kill).counted);
            }
        }
        REQUIRE(host.remaining() == 0);
        REQUIRE(host.FinishArena(now).ok());
        std::array<std::uint32_t, 2> rev{};
        const auto Do = [&](int seat, CommandKind kind, std::size_t choice = 0) {
            return host.ApplyCommand({seat, ++rev[static_cast<std::size_t>(seat)], kind, choice});
        };
        for (int s = 0; s < 2; ++s) REQUIRE(Do(s, CommandKind::ResultsReady).status.ok());
        for (int s = 0; s < 2; ++s) {
            REQUIRE(Do(s, CommandKind::ChooseReward).status.ok());
            if (const auto rewards = host.PendingGrantsForSeat(s)) REQUIRE(host.AcknowledgeGrants(s, rewards->revision));
        }
        for (int s = 0; s < 2; ++s) REQUIRE(Do(s, CommandKind::LeaveShop).status.ok());
        REQUIRE(host.phase() == Phase::RouteSelection);
        const auto& st = host.controller()->state();
        const auto& next = st.run_map.layers.at(static_cast<std::size_t>(st.map_layer + 1));
        const auto& choices = host.controller()->RouteChoices();
        for (std::size_t i = 0; i < choices.size(); ++i) {
            if (choices[i].node < 0) continue;
            const RunMapNode& node = next[static_cast<std::size_t>(choices[i].node)];
            const MapDef* map = loaded.content->FindMapByStage(node.map_key);
            if (node.stop || node.champion || !map || map->boss) continue;
            REQUIRE(Do(hostLast ? 1 : 0, CommandKind::VoteRoute, i).status.ok());
            REQUIRE(Do(hostLast ? 0 : 1, CommandKind::VoteRoute, i).status.ok());
            REQUIRE(host.ResolvedRouteVote());
            const auto planned = host.controller()->PlannedBreakIn();
            return planned ? planned->unit_class : std::string();
        }
        return std::nullopt;
    };
    int checked = 0;
    for (std::uint64_t seed = 1; seed < 40 && checked < 3; ++seed) {
        INFO("seed " << seed);
        const auto plain = second(false, seed);
        if (!plain) continue;
        CHECK(plain->empty());  // the second arena: no big one of its own
        const auto withMarked = second(true, seed);
        REQUIRE(withMarked);
        REQUIRE_FALSE(withMarked->empty());
        const auto& classes = loaded.content->economy().break_ins.classes;
        CHECK(std::find(classes.begin(), classes.end(), *withMarked) != classes.end());
        const auto guestLast = second(true, seed, false);  // the guest's own vote last: the same
        REQUIRE(guestLast);
        CHECK_FALSE(guestLast->empty());
        ++checked;
    }
    CHECK(checked == 3);
}
