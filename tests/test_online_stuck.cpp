// An online arena that does not start (desk online-3, the Online: what broke workshop, A1, 2026-12-20): the host's clock and
// card, the arena that takes a stuck one's place, the saved run moved to it, the message between the two PCs.
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <limits>

#include <nlohmann/json.hpp>

#include "../adapters/re5/src/online_arena_pool.h"
#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_stuck.h"
#include "rm/content.h"
#include "test_support.h"

using namespace rm;
using namespace rmre5::online_run;
namespace stuck = rmre5::online_stuck;
using stuck::Choice;
using Step = stuck::Watch::Step;

namespace {
const stuck::Binding kHost{4, 9, 345, 678, stuck::kBindingEpoch}, kGuest{9, 4, 678, 345, stuck::kBindingEpoch};

std::unique_ptr<HostSession> NewSession(const std::shared_ptr<const Content>& content) {
    auto host = std::make_unique<HostSession>(content, Profile{}, Capabilities::All());
    REQUIRE(host->SetArenaPool(rmre5::online_maps::ArenaPool(*content)).ok());
    REQUIRE(host->AllowOnlyClasses({"uEm10"}).ok());
    return host;
}

void Order(HostSession& host, int seat, CommandKind kind, std::size_t choice = 0) {
    const auto revision = host.NextCommandRevision(seat);
    REQUIRE(revision);
    REQUIRE(host.ApplyCommand({seat, *revision, kind, choice}).status.ok());
}

// Arena 1 played, its results behind both players, the vote resolved: between arenas, as a map travel saves the run.
std::string SavedBeforeArenaTwo(HostSession& host) {
    const std::vector<PlayerSpot> players{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    double now = 2.0;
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
    REQUIRE(host.FinishArena(now).ok());
    for (int seat = 0; seat < 2; ++seat) Order(host, seat, CommandKind::ResultsReady);
    for (int seat = 0; seat < 2; ++seat) Order(host, seat, CommandKind::ChooseReward);
    for (int seat = 0; seat < 2; ++seat) {
        if (const auto grants = host.PendingGrantsForSeat(seat)) REQUIRE(host.AcknowledgeGrants(seat, grants->revision));
    }
    for (int seat = 0; seat < 2; ++seat) Order(host, seat, CommandKind::LeaveShop);
    for (int seat = 0; seat < 2; ++seat) Order(host, seat, CommandKind::VoteRoute, 0);
    REQUIRE(host.ResolvedRouteVote());
    const auto saved = host.SaveResume();
    REQUIRE(saved);
    return *saved;
}

int PlannedStage(const std::string& saved) {
    const auto run = nlohmann::json::parse(nlohmann::json::parse(saved)["run"].get<std::string>());
    return run.at("run_map").at(run.at("map_layer").get<std::size_t>()).at(run.at("map_node").get<std::size_t>()).at("map_key").get<int>();
}

// The clock run until it says something (0.1 s ticks).
Step RunFor(stuck::Watch& watch, int stage, double& now, double seconds) {
    for (const double until = now + seconds; now < until; now += 0.1) {
        if (const Step step = watch.Tick(stage, now); step != Step::Wait) return step;
    }
    return Step::Wait;
}
}  // namespace

TEST_CASE("online stuck: an arena loads again by itself after 20 s, once, then the host is asked", "[online-stuck]") {
    stuck::Watch watch;
    CHECK(watch.Fresh());
    double now = 100.0;
    CHECK(RunFor(watch, 103, now, 19.5) == Step::Wait);
    CHECK(watch.Waited(now) > 19.0);
    CHECK(RunFor(watch, 103, now, 1.0) == Step::Reload);
    CHECK(now < 120.3);
    watch.Pause();  // its load
    now += 45.0;
    CHECK(RunFor(watch, 103, now, 19.5) == Step::Wait);  // the load's time is not the clock's
    CHECK(RunFor(watch, 103, now, 1.0) == Step::Ask);
    CHECK(watch.asking());
    CHECK(watch.Left(now) == Catch::Approx(20.0));
    CHECK(watch.Tick(103, now + 5.0) == Step::Wait);  // asked once
    CHECK(watch.Take(Choice::None, true, now + 19.9) == Choice::None);
    CHECK(watch.Take(Choice::None, true, now + 20.0) == Choice::Another);  // no choice: another arena
    CHECK_FALSE(watch.asking());
    CHECK(watch.Take(Choice::Another, true, now + 20.1) == Choice::None);  // and once
    CHECK(watch.stuck() == std::vector<int>{103});
}

TEST_CASE("online stuck: an arena that starts in time never loads again, and a later one has its own retry", "[online-stuck]") {
    stuck::Watch watch;
    double now = 0.0;
    CHECK(RunFor(watch, 103, now, 12.0) == Step::Wait);
    watch.Started();
    CHECK(watch.Fresh());
    now = 400.0;  // the next arena, on the same map
    CHECK(RunFor(watch, 103, now, 19.5) == Step::Wait);
    CHECK(RunFor(watch, 103, now, 1.0) == Step::Reload);
    watch.Started();
    now += 600.0;
    CHECK(RunFor(watch, 103, now, 20.5) == Step::Reload);
    CHECK(watch.stuck() == std::vector<int>{103});
}

// 2026-11-29 17:42: RE5's intro and the bags took 13.3 s of a good start; a gun that will not change hands is waited for up to
// 14 s more. Only a start that gets no further in 20 s is stuck.
TEST_CASE("online stuck: a slow start that keeps getting further is not stuck", "[online-stuck]") {
    CHECK(stuck::StartStep(false, true, true, 4) == 0);
    CHECK(stuck::StartStep(true, false, false, 0) == 1);
    CHECK(stuck::StartStep(true, true, false, 0) == 2);
    CHECK(stuck::StartStep(true, true, true, 1) < stuck::StartStep(true, true, true, 2));
    stuck::Watch watch;
    double now = 0.0;
    const auto run = [&](int step, double seconds) {
        for (const double until = now + seconds; now < until; now += 0.1)
            if (const Step said = watch.Tick(103, now, step); said != Step::Wait) return said;
        return Step::Wait;
    };
    CHECK(run(0, 13.0) == Step::Wait);  // the intro
    CHECK(run(1, 2.0) == Step::Wait);
    CHECK(run(4, 14.0) == Step::Wait);  // one player's gun
    CHECK(run(5, 14.0) == Step::Wait);  // the other's
    CHECK(run(2, 5.0) == Step::Wait);   // a step back is no step further
    CHECK(run(5, 1.5) == Step::Reload);
    CHECK(now < 49.5);
    watch.Pause();
    CHECK(run(1, 19.5) == Step::Wait);  // its second load has its own steps
    CHECK(run(1, 1.0) == Step::Ask);
}

TEST_CASE("online stuck: TRY AGAIN asks again at once when it sticks, another arena has a retry of its own", "[online-stuck]") {
    stuck::Watch watch;
    double now = 0.0;
    REQUIRE(RunFor(watch, 103, now, 21.0) == Step::Reload);
    REQUIRE(RunFor(watch, 103, now, 21.0) == Step::Ask);
    CHECK(watch.Take(Choice::Again, true, now + 3.0) == Choice::Again);
    CHECK(RunFor(watch, 103, now, 21.0) == Step::Ask);
    CHECK(watch.Take(Choice::Another, true, now + 1.0) == Choice::Another);
    CHECK(RunFor(watch, 2, now, 21.0) == Step::Reload);
    CHECK(RunFor(watch, 2, now, 21.0) == Step::Ask);
    CHECK(watch.stuck() == std::vector<int>{103, 2});
    CHECK(watch.Take(Choice::Stop, true, now + 1.0) == Choice::Stop);
}

TEST_CASE("online stuck: with no other arena the clock keeps the run, and after two arenas nobody chose as well", "[online-stuck]") {
    stuck::Watch watch;
    double now = 0.0;
    REQUIRE(RunFor(watch, 103, now, 21.0) == Step::Reload);
    REQUIRE(RunFor(watch, 103, now, 21.0) == Step::Ask);
    CHECK(watch.Unchosen(false) == Choice::Stop);
    CHECK(watch.Take(Choice::Another, false, now + 1.0) == Choice::None);  // not on the card
    CHECK(watch.Take(Choice::None, false, now + 20.0) == Choice::Stop);

    watch.Started();
    for (int arena = 0; arena < 3; ++arena) {
        REQUIRE(RunFor(watch, arena, now, 21.0) == Step::Reload);
        REQUIRE(RunFor(watch, arena, now, 21.0) == Step::Ask);
        const Choice expected = arena < stuck::kMaxUnattended ? Choice::Another : Choice::Stop;
        CHECK(watch.Unchosen(true) == expected);
        CHECK(watch.Take(Choice::None, true, now + 20.0) == expected);
    }
    // A choice of the host's shows somebody is there.
    stuck::Watch chosen;
    for (int arena = 0; arena < 2; ++arena) {
        REQUIRE(RunFor(chosen, arena, now, 21.0) == Step::Reload);
        REQUIRE(RunFor(chosen, arena, now, 21.0) == Step::Ask);
        CHECK(chosen.Take(Choice::None, true, now + 20.0) == Choice::Another);
    }
    REQUIRE(RunFor(chosen, 5, now, 21.0) == Step::Reload);
    REQUIRE(RunFor(chosen, 5, now, 21.0) == Step::Ask);
    CHECK(chosen.Take(Choice::Again, true, now + 1.0) == Choice::Again);
    REQUIRE(RunFor(chosen, 5, now, 21.0) == Step::Ask);
    CHECK(chosen.Unchosen(true) == Choice::Another);
}

TEST_CASE("online stuck: a new run's first arena gives way to another of its level, never a boss's or a stuck one", "[online-stuck]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& content = *loaded.content;
    const auto pool = rmre5::online_maps::ArenaPool(content);
    const auto others = stuck::OtherFirstArenas(content, pool, 103, {103});
    REQUIRE_FALSE(others.empty());
    for (const int key : others) {
        CAPTURE(key);
        CHECK(key != 103);
        CHECK(std::find(pool.begin(), pool.end(), key) != pool.end());
        CHECK_FALSE(SharesStage(content, key, 103));
        REQUIRE(content.FindMapByStage(key));
        CHECK_FALSE(content.FindMapByStage(key)->boss);
        // Each one is a first arena the host's session takes.
        auto host = NewSession(loaded.content);
        CHECK(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, key, 0, 1.0, "short").ok());
    }
    const auto fewer = stuck::OtherFirstArenas(content, pool, others.front(), {103, others.front()});
    CHECK(std::find(fewer.begin(), fewer.end(), 103) == fewer.end());
    CHECK(std::find(fewer.begin(), fewer.end(), others.front()) == fewer.end());
    CHECK(stuck::OtherFirstArenas(content, {103}, 103, {103}).empty());
}

TEST_CASE("online stuck: a saved run moved to another arena goes on there and nothing else of it changes", "[online-stuck]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto pool = rmre5::online_maps::ArenaPool(*loaded.content);
    auto host = NewSession(loaded.content);
    REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1.0, "short").ok());
    const std::string saved = SavedBeforeArenaTwo(*host);
    const int from = PlannedStage(saved);
    const auto others = stuck::OtherArenas(*loaded.content, saved, pool, {}, {from});
    REQUIRE_FALSE(others.empty());
    for (const int to : others) {
        CAPTURE(from, to);
        CHECK(to != from);
        CHECK(to != 108);  // not the one just before it either
        const auto moved = stuck::WithArena(saved, from, to);
        REQUIRE(moved);
        CHECK(PlannedStage(*moved) == to);
        const auto opens = ResumedArenaBudget(loaded.content, Profile{}, Capabilities::All(), pool, {"uEm10"}, false, *moved, to, 500.0);
        CHECK(opens);
        CHECK_FALSE(ResumedArenaBudget(loaded.content, Profile{}, Capabilities::All(), pool, {"uEm10"}, false, *moved, from, 500.0));
        auto again = NewSession(loaded.content);
        REQUIRE(again->Resume(*moved, 500.0, to).ok());
        auto same = NewSession(loaded.content);
        REQUIRE(same->Resume(saved, 500.0, from).ok());
        CHECK(again->controller()->state().arena_index == same->controller()->state().arena_index);
        CHECK(again->controller()->state().supplies.balance() == same->controller()->state().supplies.balance());
        CHECK(again->controller()->state().weapons.size() == same->controller()->state().weapons.size());
    }
    // A save that does not go on at the arena named, or is none, is left alone.
    CHECK_FALSE(stuck::WithArena(saved, others.front(), from));
    CHECK_FALSE(stuck::WithArena("{}", from, others.front()));
    CHECK_FALSE(stuck::WithArena("not a save", from, others.front()));
    CHECK(stuck::OtherArenas(*loaded.content, "not a save", pool, {}, {}).empty());
    // One saved at an arena's reward has nothing to load in another's place.
    auto won = nlohmann::json::parse(saved);
    won["cleared"] = 33;
    CHECK_FALSE(stuck::WithArena(won.dump(), from, others.front()));
    CHECK(stuck::OtherArenas(*loaded.content, won.dump(), pool, {}, {from}).empty());
}

TEST_CASE("online stuck: a player's own part moves with the run, the rest of it as it was", "[online-stuck]") {
    const std::string own = R"({"stage":103,"arena":2,"character":"jill","skin":"jill_bsaa","hp":800,"cells":[[513,10,0,0,true]]})";
    const auto moved = stuck::PartWithArena(own, 2);
    REQUIRE(moved);
    auto expected = nlohmann::json::parse(own);
    expected["stage"] = 2;
    CHECK(nlohmann::json::parse(*moved) == expected);
    CHECK_FALSE(stuck::PartWithArena(own, -1));
    CHECK_FALSE(stuck::PartWithArena("{}", 2));
    CHECK_FALSE(stuck::PartWithArena(R"({"stage":103,"arena":1,"won":true})", 2));
}

TEST_CASE("online stuck: the host's card says what each row does and when the clock takes one", "[online-stuck]") {
    const auto card = stuck::HostCard("Furnace", "Ship Deck", true, Choice::Another, 13.2);
    CHECK(card.title == "FURNACE WON'T START");
    REQUIRE(card.rows.size() == 3);
    CHECK(card.rows[0].choice == Choice::Another);
    CHECK(card.rows[0].detail == "IN 14");
    CHECK(card.rows[0].help.find("Ship Deck") != std::string::npos);
    CHECK(card.rows[1].label == "TRY FURNACE AGAIN");
    CHECK(card.rows[1].detail.empty());
    CHECK(card.rows[2].label == "STOP AND KEEP THE RUN");
    const auto fresh = stuck::HostCard("Furnace", "", false, Choice::Stop, 20.0);
    REQUIRE(fresh.rows.size() == 2);
    CHECK(fresh.rows[0].choice == Choice::Again);
    CHECK(fresh.rows[1].label == "STOP");
    CHECK(fresh.rows[1].detail == "IN 20");
    CHECK(stuck::GuestLine(7.4).find("8 s") != std::string::npos);
}

TEST_CASE("online stuck: the host's word and the guest's answer go across as they were sent", "[online-stuck]") {
    stuck::Packet packet{};
    stuck::Message heard;
    for (const stuck::Note& note : {stuck::Note{1, stuck::Act::Reload, 103, 103, 0}, stuck::Note{2, stuck::Act::Reload, 103, 1, 0},
                                    stuck::Note{3, stuck::Act::Choosing, 103, -1, 200}, stuck::Note{UINT16_MAX, stuck::Act::Stop, 0, -1, 0}}) {
        stuck::Message said;
        said.sequence = 7;
        said.fromHost = true;
        said.note = note;
        REQUIRE(stuck::Encode(kHost, said, packet));
        CHECK(stuck::Decode(kGuest, packet, heard));
        CHECK(heard == said);
        CHECK_FALSE(stuck::Decode(kHost, packet, heard));  // the sender's own
        stuck::Binding other = kGuest;
        other.peerChallenge = 999;  // another match's handshake
        CHECK_FALSE(stuck::Decode(other, packet, heard));
        for (std::size_t i = 0; i < packet.size(); ++i) {
            auto broken = packet;
            broken[i] ^= 0x40;
            stuck::Message out;
            if (stuck::Decode(kGuest, broken, out)) {
                CAPTURE(i);
                CHECK(out != said);  // a value that still fits is another message, never this one
                CHECK(i >= 32);
            }
        }
    }
    for (const bool ready : {true, false}) {
        stuck::Message said;
        said.sequence = 9;
        said.answer = {3, ready};
        REQUIRE(stuck::Encode(kGuest, said, packet));
        CHECK(stuck::Decode(kHost, packet, heard));
        CHECK(heard == said);
    }
    // Half words are not sent.
    stuck::Message said;
    said.sequence = 1;
    said.fromHost = true;
    said.note = {0, stuck::Act::Reload, 103, 103, 0};
    CHECK_FALSE(stuck::Encode(kHost, said, packet));
    said.note = {1, stuck::Act::Reload, 103, -1, 0};
    CHECK_FALSE(stuck::Encode(kHost, said, packet));
    said.note = {1, stuck::Act::Choosing, 103, -1, 201};
    CHECK_FALSE(stuck::Encode(kHost, said, packet));
    said.note = {1, stuck::Act::Stop, 103, -1, 0};
    stuck::Binding arena = kHost;
    arena.epoch = 12;  // an arena's binding is not the handshake's
    CHECK_FALSE(stuck::Encode(arena, said, packet));
}

TEST_CASE("online stuck: only the partner's newest word counts", "[online-stuck]") {
    stuck::Inbox inbox;
    stuck::Message said;
    said.sequence = 5;
    said.fromHost = true;
    said.note = {2, stuck::Act::Choosing, 103, -1, 150};
    CHECK(inbox.Accept(said));
    CHECK_FALSE(inbox.Accept(said));  // the same one again
    said.sequence = 4;
    said.note = {1, stuck::Act::Reload, 103, 103, 0};
    CHECK_FALSE(inbox.Accept(said));  // an older one overtaken
    CHECK(inbox.latest.note.serial == 2);
    said.sequence = 6;
    said.note = {3, stuck::Act::Stop, 103, -1, 0};
    CHECK(inbox.Accept(said));
    CHECK(inbox.latest.note.act == stuck::Act::Stop);
}

TEST_CASE("a stuck arena reload reaches every guest and waits for each reply to this decision", "[online-stuck][coop]") {
    using stuck::Replies;
    for (const int players : {2, 3, 4}) {
        for (const int destination : {103, 1}) {  // first automatic retry, then another arena
            CAPTURE(players, destination);
            stuck::Message note;
            note.sequence = 11;
            note.fromHost = true;
            note.note = {8, stuck::Act::Reload, 103, destination, 0};
            std::array<stuck::Inbox, 3> guests{}, host{};
            const auto binding = [](int p) {
                return stuck::Binding{4, static_cast<std::uint8_t>(9 + p), 345, static_cast<std::uint64_t>(678 + p), stuck::kBindingEpoch};
            };
            const auto reverse = [](const stuck::Binding& b) {
                return stuck::Binding{b.peerSlot, b.localSlot, b.peerChallenge, b.localChallenge, b.epoch};
            };
            const auto send = [&](int p, const stuck::Message& said) {
                const auto b = binding(p);
                stuck::Packet wire{};
                stuck::Message received;
                REQUIRE(stuck::Encode(b, said, wire));
                REQUIRE(stuck::Decode(reverse(b), wire, received));
                REQUIRE(guests[p].Accept(received));
                CHECK(received == said);
            };
            const auto answer = [&](int p, std::uint16_t serial, bool ready) {
                const auto b = binding(p);
                stuck::Message said, received;
                said.sequence = host[p].latest.sequence + 1;
                said.answer = {serial, ready};
                stuck::Packet wire{};
                REQUIRE(stuck::Encode(reverse(b), said, wire));
                REQUIRE(stuck::Decode(b, wire, received));
                if (p) CHECK_FALSE(stuck::Decode(binding(0), wire, received));
                REQUIRE(host[p].Accept(received));
            };
            const auto latest = [&](int p) -> std::optional<stuck::Message> {
                if (!host[p].latest.sequence) return std::nullopt;
                return host[p].latest;
            };
            stuck::TellGuests(players, note, send);
            for (int p = 0; p < 3; ++p) CHECK(guests[p].latest.sequence == (p < players - 1 ? 11u : 0u));
            answer(0, 8, true);
            CHECK(stuck::CanEnd(players, 8, guests[0].latest) == (players == 2));
            if (players > 2) {
                CHECK(stuck::CheckReplies(players, 8, 3.1, latest) == Replies::Waiting);
                CHECK(stuck::CheckReplies(players, 8, 8.1, latest) == Replies::TimedOut);
                answer(1, 7, true);  // P3's previous decision
                CHECK(stuck::CheckReplies(players, 8, 4.0, latest) == Replies::Waiting);
                answer(1, 8, true);
                if (players == 4) {
                    CHECK(stuck::CheckReplies(players, 8, 4.5, latest) == Replies::Waiting);
                    answer(2, 8, true);
                }
            }
            CHECK(stuck::CheckReplies(players, 8, 5.0, latest) == Replies::Ready);
            if (players > 2) {
                ++note.sequence;
                note.note.committed = true;
                stuck::TellGuests(players, note, send);
                for (int p = 0; p < players - 1; ++p) {
                    CHECK(stuck::CanEnd(players, 8, guests[p].latest));
                    CHECK_FALSE(stuck::CanEnd(players, 9, guests[p].latest));
                }
            }
            answer(players - 2, 9, false);  // refusal even when other replies are absent
            CHECK(stuck::CheckReplies(players, 9, 0.1, latest) == Replies::Refused);
        }
    }
}

TEST_CASE("only a squad follows the host highlight and timeout when a second load fails", "[online-stuck][coop]") {
    stuck::Message m;
    m.sequence = 4;
    m.fromHost = true;
    m.note = {3, stuck::Act::Choosing, 103, -1, 200, false, Choice::Again, Choice::Another};
    stuck::Packet packet;
    REQUIRE(stuck::Encode(kHost, m, packet));
    stuck::Message guest;
    REQUIRE(stuck::Decode(kGuest, packet, guest));
    CHECK(stuck::GuestLine(7.4, 3, guest.note) == "P1 is choosing. 8 s left.");
    CHECK(stuck::GuestLine(7.4, 4, guest.note) == "P1 highlights retry. In 8 s - another arena.");
    CHECK(stuck::HostCard("Furnace", "", false, Choice::Stop, 7.4, 4).rows.size() == 2);
    m.note.timeout = Choice::Again;
    CHECK_FALSE(stuck::Encode(kHost, m, packet));
    m.note.timeout = Choice::Stop;
    m.note.act = stuck::Act::Stop;
    m.note.leftTenths = 0;
    CHECK_FALSE(stuck::Encode(kHost, m, packet));
}
