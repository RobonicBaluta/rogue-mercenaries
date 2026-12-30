// The RUN card and the STUCK? card online (the Online: What's Next workshop, 2026-12-09: q-wayout "next", N2 "agree"): the
// agree state machine (ask, agree, refuse, 20 s, a second ask while one waits, the partner leaving), the "RMK1" wire both
// machines send, the two desks over it, the cards' texts and holds, END THIS ARENA's cut on the host's session, its earnings
// and their save, and the arena frame's cut flag for the guest's earnings.
#include <cmath>
#include <cstdio>
#include <limits>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/online_run_card.h"
#include "../adapters/re5/src/online_run_session.h"
#include "rm/content.h"
#include "rm/profile.h"
#include "rm/rng.h"
#include "test_support.h"

using namespace rm;
namespace card = rmre5::online_runcard;
namespace aw = rmre5::netprobe::arena_wire;
namespace online_run = rmre5::online_run;
using rmre5::online_inventory::Binding;

namespace {

// The guest (slot 1) and the host (slot 0) of one arena (epoch 77): each encodes with its own, decodes with its own.
const Binding kGuest{1, 0, 0x2222, 0x1111, 77};
const Binding kHost{0, 1, 0x1111, 0x2222, 77};

card::Message HostMessage() {
    card::Message m;
    m.epoch = 77;
    m.sequence = 5;
    m.fromHost = true;
    m.kept = 3;
    m.move.serial = 2;
    m.move.at = {100.5f, -20.0f, 3000.25f};
    m.host.serial = 4;
    m.host.kind = card::Kind::EndArena;
    m.host.asker = 1;
    m.host.status = card::Status::Waiting;
    m.host.leftTenths = 175;
    m.host.endWait = 0;
    m.host.stuck = 1;
    m.host.stuckSerial = 2;
    m.host.guestAsk = 3;
    m.host.taken = card::Taken::Opened;
    return m;
}

card::Message GuestMessage() {
    card::Message m;
    m.epoch = 77;
    m.sequence = 9;
    m.fromHost = false;
    m.kept = 3;
    m.guest.ask = 3;
    m.guest.askKind = card::Kind::EndArena;
    m.guest.viaStuck = true;
    m.guest.answer = 2;
    m.guest.agree = true;
    m.guest.seen = 2;
    return m;
}

// A hand-edited save with its checksum made again, as test_persistence does.
std::string Resealed(nlohmann::json j) {
    j.erase("checksum");
    const std::string body = j.dump();
    char hex[17];
    std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(Fnv1a64(body)));
    j["checksum"] = std::string("fnv1a64:") + hex;
    return j.dump();
}

// One message from `from` to `to`'s machine, through the wire.
std::optional<card::Message> Carry(const Binding& from, const Binding& to, const card::Message& m) {
    card::Packet p{};
    if (!card::Encode(from, m, p)) return std::nullopt;
    card::Message out;
    if (!card::Decode(to, p, out)) return std::nullopt;
    return out;
}

}  // namespace

TEST_CASE("The agree state machine: ask, agree, refuse, 20 s, a second ask, the partner leaving", "[online-run-card]") {
    card::Agreement a;
    REQUIRE(a.Ask(0, card::Kind::EndArena, 10.0, true) == card::Taken::Opened);
    REQUIRE(a.ask().status == card::Status::Waiting);
    CHECK(a.ask().serial == 1);
    CHECK(a.ask().asker == 0);
    CHECK(a.Left(15.0) == Catch::Approx(15.0));
    CHECK(a.TakeAgreed() == card::Kind::None);

    SECTION("the partner holds A") {
        CHECK_FALSE(a.Answer(0, 1, true, 11.0));  // the asker cannot answer their own
        CHECK_FALSE(a.Answer(1, 2, true, 11.0));  // nor anyone another question
        REQUIRE(a.Answer(1, 1, true, 12.0));
        CHECK(a.ask().status == card::Status::Agreed);
        CHECK(a.TakeAgreed() == card::Kind::EndArena);
        CHECK(a.TakeAgreed() == card::Kind::None);  // carried out once
        CHECK_FALSE(a.Tick(40.0));
        CHECK(a.Left(13.0) == 0.0);
    }
    SECTION("the partner presses B") {
        REQUIRE(a.Answer(1, 1, false, 12.0));
        CHECK(a.ask().status == card::Status::Refused);
        CHECK(a.TakeAgreed() == card::Kind::None);
        CHECK_FALSE(a.Answer(1, 1, true, 13.0));  // settled
    }
    SECTION("no answer in 20 s: nothing happens") {
        CHECK_FALSE(a.Tick(29.9));
        REQUIRE(a.Tick(30.0));
        CHECK(a.ask().status == card::Status::TimedOut);
        CHECK_FALSE(a.Tick(31.0));
        CHECK_FALSE(a.Answer(1, 1, true, 31.0));
        CHECK(a.TakeAgreed() == card::Kind::None);
    }
    SECTION("an answer as the 20 s end is too late") {
        CHECK_FALSE(a.Answer(1, 1, true, 30.0));
        CHECK(a.ask().status == card::Status::Waiting);
    }
    SECTION("a second ask: the partner asking the same is their agreement") {
        CHECK(a.Ask(1, card::Kind::EndArena, 12.0, false) == card::Taken::Joined);
        CHECK(a.ask().status == card::Status::Agreed);
        CHECK(a.TakeAgreed() == card::Kind::EndArena);
    }
    SECTION("a second ask: another question waits its turn") {
        CHECK(a.Ask(1, card::Kind::SaveAndLeave, 12.0, true) == card::Taken::Busy);
        CHECK(a.ask().kind == card::Kind::EndArena);
        CHECK(a.ask().status == card::Status::Waiting);
        CHECK(a.ask().serial == 1);
    }
    SECTION("a second ask: the asker's own again changes nothing") {
        CHECK(a.Ask(0, card::Kind::EndArena, 12.0, true) == card::Taken::Already);
        CHECK(a.Ask(0, card::Kind::SaveAndLeave, 12.0, true) == card::Taken::Busy);
        CHECK(a.ask().serial == 1);
        CHECK(a.Left(12.0) == Catch::Approx(18.0));  // its 20 s did not start over
    }
    SECTION("the partner leaving takes the question away") {
        REQUIRE(a.End(card::Status::PartnerLeft));
        CHECK(a.ask().status == card::Status::PartnerLeft);
        CHECK_FALSE(a.End(card::Status::PartnerLeft));
        CHECK_FALSE(a.Answer(1, 1, true, 12.0));
        CHECK(a.TakeAgreed() == card::Kind::None);
    }
    SECTION("the arena ending first takes it away too") {
        REQUIRE(a.End(card::Status::ArenaOver));
        CHECK(a.ask().status == card::Status::ArenaOver);
        CHECK_FALSE(a.End(card::Status::Agreed));
    }
    SECTION("a settled question makes room for the next") {
        REQUIRE(a.Answer(1, 1, false, 12.0));
        CHECK(a.Ask(1, card::Kind::SaveAndLeave, 13.0, true) == card::Taken::Opened);
        CHECK(a.ask().serial == 2);
        CHECK(a.ask().asker == 1);
    }
}

TEST_CASE("A question that may not be asked now is locked, and nonsense is not taken", "[online-run-card]") {
    card::Agreement a;
    CHECK(a.Ask(0, card::Kind::EndArena, 10.0, false) == card::Taken::Locked);
    CHECK(a.ask().serial == 0);
    CHECK(a.ask().status == card::Status::None);
    CHECK(a.Ask(2, card::Kind::EndArena, 10.0, true) == card::Taken::None);
    CHECK(a.Ask(0, card::Kind::None, 10.0, true) == card::Taken::None);
    CHECK_FALSE(a.Tick(100.0));
    CHECK_FALSE(a.End(card::Status::PartnerLeft));
}

TEST_CASE("The run card's message round-trips both ways and is bound to its arena", "[online-run-card]") {
    card::Packet p{};
    const auto host = HostMessage();
    REQUIRE(card::Encode(kHost, host, p));
    CHECK(p[0] == 15);
    CHECK(p[1] == 0);
    CHECK(p[2] == 20);
    CHECK(p[3] == 0);
    CHECK(std::string(reinterpret_cast<const char*>(p.data() + 4), 4) == "RMK1");
    card::Message out;
    REQUIRE(card::Decode(kGuest, p, out));
    CHECK(out == host);
    CHECK_FALSE(card::Decode(kHost, p, out));  // its own binding is not the receiver's

    const auto guest = GuestMessage();
    REQUIRE(card::Encode(kGuest, guest, p));
    CHECK(p[1] == 1);
    REQUIRE(card::Decode(kHost, p, out));
    CHECK(out == guest);

    // Another arena's binding (its epoch) or another session's challenges do not decode it.
    Binding otherArena = kHost;
    otherArena.epoch = 78;
    CHECK_FALSE(card::Decode(otherArena, p, out));
    Binding otherSession = kHost;
    otherSession.peerChallenge ^= 1;
    CHECK_FALSE(card::Decode(otherSession, p, out));
    card::Message wrongEpoch = guest;
    wrongEpoch.epoch = 78;
    CHECK_FALSE(card::Encode(kGuest, wrongEpoch, p));
}

TEST_CASE("The run card's message refuses unused bytes", "[online-run-card]") {
    card::Message out;
    card::Packet p{};
    REQUIRE(card::Encode(kHost, HostMessage(), p));
    for (const std::size_t i : {std::size_t{3}, std::size_t{62}, std::size_t{63}, std::size_t{69}, std::size_t{70}, std::size_t{71}, std::size_t{79}}) {
        CAPTURE(i);
        card::Packet bad = p;
        bad[i] = 1;
        CHECK_FALSE(card::Decode(kGuest, bad, out));
    }
    REQUIRE(card::Encode(kGuest, GuestMessage(), p));
    for (const std::size_t i : {std::size_t{3}, std::size_t{61}, std::size_t{64}, std::size_t{68}, std::size_t{79}}) {
        CAPTURE(i);
        card::Packet bad = p;
        bad[i] = 1;
        CHECK_FALSE(card::Decode(kHost, bad, out));
    }
    card::Packet bad = p;
    bad[36] = 3;  // no third direction
    CHECK_FALSE(card::Decode(kHost, bad, out));
    bad = p;
    bad[60] = 3;  // an answer is yes (1) or no (2)
    CHECK_FALSE(card::Decode(kHost, bad, out));
    REQUIRE(card::Decode(kHost, p, out));
}

TEST_CASE("The host's view refuses impossible values", "[online-run-card]") {
    card::Packet p{};
    auto host = HostMessage();
    REQUIRE(card::Encode(kHost, host, p));
    SECTION("an unknown kind") { host.host.kind = static_cast<card::Kind>(3); }
    SECTION("an unknown status") { host.host.status = static_cast<card::Status>(7); }
    SECTION("more than 20 s to answer") { host.host.leftTenths = 201; }
    SECTION("seconds left on a settled question") { host.host.status = card::Status::Refused; }
    SECTION("END THIS ARENA's lock over a minute") { host.host.endWait = 61; }
    SECTION("a third STUCK? reason") { host.host.stuck = 3; }
    SECTION("a question without a serial") { host.host.serial = 0; }
    SECTION("a taken ask the guest never made") { host.host.guestAsk = 0; }
    SECTION("the guest's fields on the host's message") {
        host.guest.ask = 1;
        host.guest.askKind = card::Kind::EndArena;
    }
    SECTION("a spot that is no number") { host.move.at[1] = std::numeric_limits<float>::quiet_NaN(); }
    SECTION("a spot without its move") { host.move.serial = 0; }
    SECTION("no sequence") { host.sequence = 0; }
    CHECK_FALSE(card::Encode(kHost, host, p));
}

TEST_CASE("The guest's request refuses impossible values", "[online-run-card]") {
    card::Packet p{};
    auto guest = GuestMessage();
    REQUIRE(card::Encode(kGuest, guest, p));
    SECTION("the STUCK? card's X is END THIS ARENA's") { guest.guest.askKind = card::Kind::SaveAndLeave; }
    SECTION("an agreement to no question") { guest.guest.answer = 0; }
    SECTION("an ask without a kind") { guest.guest.askKind = card::Kind::None; }
    SECTION("the host's view on the guest's message") { guest.host.serial = 1; }
    CHECK_FALSE(card::Encode(kGuest, guest, p));
}

TEST_CASE("The receiving side keeps the partner's newest message of the arena", "[online-run-card]") {
    card::Inbox in;
    auto m = GuestMessage();
    REQUIRE(in.Accept(m));
    auto older = m;
    older.sequence = 8;
    CHECK_FALSE(in.Accept(older));
    CHECK(in.Accept(m));  // the same again: no change
    auto altered = m;
    altered.guest.seen = 3;
    CHECK_FALSE(in.Accept(altered));  // a sequence reused for something else
    CHECK(in.latest == m);
    altered.sequence = 10;
    REQUIRE(in.Accept(altered));
    CHECK(in.latest.guest.seen == 3);
    auto next = m;
    next.epoch = 78;
    next.sequence = 1;
    REQUIRE(in.Accept(next));  // a new arena starts over
    CHECK(in.epoch == 78);
}

TEST_CASE("Both desks over the wire: the guest asks, the host's player answers, the guest sees it", "[online-run-card]") {
    card::HostDesk host;
    card::GuestDesk guest;
    std::uint32_t sequence = 0;
    double now = 100.0;
    // The guest's request to the host (`endOpen`: the minute with no kill is over; `stuck`: the STUCK? card shows).
    const auto toHost = [&](bool endOpen, bool stuck, bool saveOpen) {
        card::Message m;
        m.epoch = 77;
        m.sequence = ++sequence;
        m.guest = guest.Request();
        const auto got = Carry(kGuest, kHost, m);
        REQUIRE(got);
        host.Take(got->guest, now, endOpen, stuck, saveOpen);
    };
    const auto toGuest = [&](int endWait) {
        card::Message m;
        m.epoch = 77;
        m.sequence = ++sequence;
        m.fromHost = true;
        m.host = host.View(now, endWait, 0, 0);
        const auto got = Carry(kHost, kGuest, m);
        REQUIRE(got);
        guest.Observe(got->host);
    };

    SECTION("END THIS ARENA before its minute is locked; the STUCK? card's X asks without it") {
        guest.Ask(card::Kind::EndArena, false);
        CHECK(guest.AskPending());
        toHost(false, false, false);
        toGuest(42);
        CHECK_FALSE(guest.AskPending());
        CHECK(guest.AskTaken() == card::Taken::Locked);
        CHECK(guest.View().serial == 0);
        CHECK(guest.View().endWait == 42);

        guest.Ask(card::Kind::EndArena, true);
        toHost(false, true, false);
        toHost(false, true, false);  // sent again until named: taken once
        CHECK(host.ask().serial == 1);
        CHECK(host.ask().asker == 1);
        toGuest(42);
        CHECK(guest.AskTaken() == card::Taken::Opened);
        CHECK(guest.View().status == card::Status::Waiting);
        CHECK(guest.View().leftTenths == 200);

        now += 5.0;
        REQUIRE(host.AnswerLocal(1, true, now));
        CHECK(host.TakeAgreed() == card::Kind::EndArena);
        CHECK_FALSE(host.GuestSaw(1));
        toGuest(0);
        CHECK(guest.View().status == card::Status::Agreed);
        CHECK(guest.Request().seen == 1);
        toHost(true, false, false);
        CHECK(host.GuestSaw(1));
    }
    SECTION("SAVE AND LEAVE asked by the host, refused on the guest's card") {
        CHECK(host.AskLocal(card::Kind::SaveAndLeave, now, false) == card::Taken::Locked);  // the two saves differ
        REQUIRE(host.AskLocal(card::Kind::SaveAndLeave, now, true) == card::Taken::Opened);
        toGuest(10);
        CHECK(guest.View().asker == 0);
        CHECK(guest.View().kind == card::Kind::SaveAndLeave);
        guest.Answer(guest.View().serial, false);
        toHost(false, false, true);
        CHECK(host.ask().status == card::Status::Refused);
        CHECK(host.TakeAgreed() == card::Kind::None);
    }
    SECTION("SAVE AND LEAVE agreed on the guest's card") {
        REQUIRE(host.AskLocal(card::Kind::SaveAndLeave, now, true) == card::Taken::Opened);
        toGuest(10);
        guest.Answer(guest.View().serial, true);
        toHost(false, false, true);
        CHECK(host.ask().status == card::Status::Agreed);
        CHECK(host.TakeAgreed() == card::Kind::SaveAndLeave);
        toGuest(10);
        CHECK(guest.Request().seen == 1);
    }
    SECTION("the guest's SAVE AND LEAVE while the host's END THIS ARENA waits") {
        REQUIRE(host.AskLocal(card::Kind::EndArena, now, true) == card::Taken::Opened);
        guest.Ask(card::Kind::SaveAndLeave, false);
        toHost(true, false, true);
        toGuest(0);
        CHECK(guest.AskTaken() == card::Taken::Busy);
        CHECK(host.ask().kind == card::Kind::EndArena);
        CHECK(host.ask().status == card::Status::Waiting);
    }
    SECTION("the guest asking what the host asked is its agreement") {
        REQUIRE(host.AskLocal(card::Kind::EndArena, now, true) == card::Taken::Opened);
        guest.Ask(card::Kind::EndArena, false);
        toHost(false, false, false);  // its minute is not even needed
        CHECK(host.ask().status == card::Status::Agreed);
        toGuest(0);
        CHECK(guest.AskTaken() == card::Taken::Joined);
    }
}

TEST_CASE("A question opening and settling, as each machine sees it", "[online-run-card]") {
    const card::AskView none;
    const card::AskView waiting{1, card::Kind::EndArena, 0, card::Status::Waiting};
    const card::AskView agreed{1, card::Kind::EndArena, 0, card::Status::Agreed};
    const card::AskView nextRefused{2, card::Kind::SaveAndLeave, 1, card::Status::Refused};
    CHECK(card::Opened(none, waiting));
    CHECK_FALSE(card::Opened(waiting, waiting));
    CHECK_FALSE(card::Settled(none, waiting));
    CHECK(card::Settled(waiting, agreed));
    CHECK_FALSE(card::Settled(agreed, agreed));
    CHECK(card::Settled(agreed, nextRefused));  // opened and settled between two looks
}

TEST_CASE("The cards' words", "[online-run-card]") {
    CHECK(card::ShortName("Sheva Alomar") == "SHEVA");
    CHECK(card::ShortName("  chris redfield") == "CHRIS");
    CHECK(card::ShortName("") == "YOUR PARTNER");
    CHECK(card::Wants(card::Kind::EndArena, "SHEVA") == "SHEVA WANTS TO END THE ARENA");
    CHECK(card::Wants(card::Kind::SaveAndLeave, "CHRIS") == "CHRIS WANTS TO SAVE AND LEAVE");
    CHECK(card::AnswerLine(card::Kind::EndArena, 16.2, 0) == "The kills pay, no clear bonus, a C. 17 s to answer.");
    CHECK(card::AnswerLine(card::Kind::SaveAndLeave, 20.0, 3) == "Both leave; CONTINUE ONLINE RUN starts arena 3 again. 20 s to answer.");
    CHECK(card::WaitingFor("SHEVA") == "ASKED \xC2\xB7 WAITING FOR SHEVA");
    CHECK(card::Outcome(card::Kind::EndArena, card::Status::Agreed, true, "SHEVA") == "SHEVA AGREED   THE ARENA ENDS");
    CHECK(card::Outcome(card::Kind::SaveAndLeave, card::Status::Agreed, false, "SHEVA") == "YOU AGREED   SAVING AND LEAVING");
    CHECK(card::Outcome(card::Kind::EndArena, card::Status::Refused, true, "SHEVA") == "SHEVA SAID NO");
    CHECK(card::Outcome(card::Kind::EndArena, card::Status::TimedOut, true, "SHEVA") == "SHEVA DID NOT ANSWER");
    CHECK(card::Outcome(card::Kind::EndArena, card::Status::Waiting, true, "SHEVA").empty());
    CHECK(card::TakenNotice(card::Taken::Busy, "CHRIS") == "CHRIS ASKED FIRST: ANSWER THEIR CARD");
}

TEST_CASE("The card's holds: a button down as it came counts once let go; a hold fires once", "[online-run-card]") {
    card::ButtonHold hold;
    hold.Arm();
    CHECK_FALSE(hold.Update(true, 0.0, 1.0));  // down as the card came
    CHECK_FALSE(hold.Update(true, 3.0, 1.0));
    CHECK_FALSE(hold.Update(false, 3.1, 1.0));
    CHECK_FALSE(hold.Update(true, 3.2, 1.0));
    CHECK(hold.Progress(3.7, 1.0) == Catch::Approx(0.5f));
    CHECK_FALSE(hold.Update(true, 4.1, 1.0));
    CHECK(hold.Update(true, 4.3, 1.0));
    CHECK_FALSE(hold.Update(true, 9.0, 1.0));  // once
    CHECK(hold.Progress(9.0, 1.0) == 0.0f);
    CHECK_FALSE(hold.Update(false, 9.1, 1.0));
    CHECK_FALSE(hold.Update(true, 9.2, 1.0));
    CHECK(hold.Update(true, 10.3, 1.0));

    card::ButtonPress press;
    press.Arm();
    CHECK_FALSE(press.Update(true));  // down as the card came
    CHECK_FALSE(press.Update(false));
    CHECK(press.Update(true));
    CHECK_FALSE(press.Update(true));

    card::StuckSeen seen;
    CHECK(seen.Show(1, 3));
    seen.Acted(3);
    CHECK_FALSE(seen.Show(1, 3));
    CHECK(seen.Show(2, 4));  // the next card
    CHECK_FALSE(seen.Show(0, 4));
}

TEST_CASE("END THIS ARENA online ends the host's arena the cut way, its enemies left standing", "[online-run-card]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    online_run::HostSession host(loaded.content, {}, Capabilities::All());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, 1234, 0, 1).ok());
    const int budget = host.remaining();
    const std::vector<PlayerSpot> players{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    int kills = 0;
    std::vector<std::uint64_t> standing;
    for (int t = 2; t < 120 && standing.size() < 2; ++t) {
        for (const auto& spawn : host.Tick(t, players)) {
            REQUIRE(host.Spawned(spawn.ticket));
            if (kills == 3) {
                standing.push_back(spawn.ticket);
                continue;
            }
            KillEvent kill;
            kill.now = t + 0.1;
            kill.enemy_class = spawn.unit_class;
            kill.by_player = true;
            REQUIRE(host.Killed(spawn.ticket, kills % 2, kill).counted);
            ++kills;
        }
    }
    REQUIRE(kills == 3);
    REQUIRE_FALSE(standing.empty());
    REQUIRE(host.remaining() > 0);
    CHECK_FALSE(host.FinishArena(130).ok());  // not cleared, not cut
    CHECK_FALSE(host.cutting());
    REQUIRE(host.CutArena());
    const auto result = host.FinishArena(130);
    REQUIRE(result.ok());
    CHECK(result->cut);
    CHECK(result->rating == Rating::C);
    CHECK_FALSE(result->plus);
    CHECK(result->kills == 3);
    CHECK_FALSE(host.cutting());
    CHECK_FALSE(host.CutArena());  // no arena runs now
    // The kills pay, without the clear's part: the earnings the checkpoint records say so, and only so.
    OnlineArenaEarnings award{budget, result->kills, result->credits_accrued, result->rating, result->no_damage, true};
    {
        test::Harness owner(loaded.content);
        CHECK(owner.rc.RecordOnlineEarnings(77, "chris", 1, award).ok());
    }
    {
        test::Harness owner(loaded.content);
        auto asClear = award;
        asClear.cut = false;  // the same pay as a clear would be short of its clear part
        CHECK_FALSE(owner.rc.RecordOnlineEarnings(77, "chris", 1, asClear).ok());
    }
    // The next arena on this map goes on as after a clear (none of the standing enemies holds it).
    for (int seat : {0, 1}) {
        REQUIRE(host.ApplyCommand({seat, 1, online_run::CommandKind::ResultsReady, 0}).status.ok());
        REQUIRE(host.ApplyCommand({seat, 2, online_run::CommandKind::ChooseReward, 0}).status.ok());
        if (auto grants = host.PendingGrantsForSeat(seat)) REQUIRE(host.AcknowledgeGrants(seat, grants->revision));
        REQUIRE(host.ApplyCommand({seat, 3, online_run::CommandKind::LeaveShop, 0}).status.ok());
        REQUIRE(host.ApplyCommand({seat, 4, online_run::CommandKind::VoteRoute, 0}).status.ok());
    }
    REQUIRE(host.BeginNextArena(0, 135).ok());
    CHECK(host.active());
    CHECK(host.controller()->state().arena_index == 2);
}

TEST_CASE("A cut arena's earnings are a C with the kills' pay alone, and are saved as cut", "[online-run-card]") {
    const auto content = test::LoadFixture();
    const auto& economy = content->economy().credits;
    const double mult = content->routes().front().credit_mult;
    const OnlineArenaEarnings cut{10, 3, std::llround(3 * economy.per_kill * mult), Rating::C, false, true};
    {
        test::Harness h(content);
        CHECK(h.rc.RecordOnlineEarnings(90, "alpha", 1, cut).ok());
    }
    {
        test::Harness h(content);
        auto graded = cut;
        graded.rating = Rating::B;  // a cut is always a C
        CHECK_FALSE(h.rc.RecordOnlineEarnings(90, "alpha", 1, graded).ok());
        auto paidAsClear = cut;
        paidAsClear.credits = std::llround((3.0 * economy.per_kill + economy.per_arena_clear * economy.rating_mult[3]) * mult);
        CHECK_FALSE(h.rc.RecordOnlineEarnings(90, "alpha", 1, paidAsClear).ok());
    }
    Profile p;
    p.online_run = OnlineRunCheckpoint{90, "alpha", {cut}};
    const std::string text = SerializeProfile(p);
    auto j = nlohmann::json::parse(text);
    CHECK(j["online_run"]["arenas"][0]["cut"] == true);
    auto parsed = ParseProfile(text);
    REQUIRE(parsed.ok());
    REQUIRE(parsed->profile.online_run);
    CHECK(parsed->profile.online_run->arenas == std::vector<OnlineArenaEarnings>{cut});
    // An older save has no "cut": not cut. A cut that is not a C is refused.
    j["online_run"]["arenas"][0].erase("cut");
    parsed = ParseProfile(Resealed(j));
    INFO(parsed.status().message);
    REQUIRE(parsed.ok());
    CHECK_FALSE(parsed->profile.online_run->arenas[0].cut);
    j["online_run"]["arenas"][0]["cut"] = true;
    j["online_run"]["arenas"][0]["rating"] = "B";
    parsed = ParseProfile(Resealed(j));
    REQUIRE_FALSE(parsed.ok());
    CHECK(parsed.status().message.find("invalid online arena cut") != std::string::npos);
    j["online_run"]["arenas"][0]["rating"] = "C";
    j["online_run"]["arenas"][0]["cut"] = "yes";  // a flag, not a word
    CHECK_FALSE(ParseProfile(Resealed(j)).ok());
}

TEST_CASE("The arena frame carries END THIS ARENA's cut to the guest's earnings", "[online-run-card]") {
    aw::Message m;
    m.slot = 0;
    m.senderIsHost = true;
    m.resourcesReady = true;
    m.senderChallenge = 21;
    m.recipientChallenge = 42;
    m.snapshot.phase = rmre5::netprobe::ArenaPhase::Cleared;
    m.snapshot.epoch = 99;
    m.snapshot.sequence = 4;
    m.snapshot.target = 30;
    m.snapshot.remaining = 0;
    m.snapshot.result = rmre5::netprobe::ArenaClear{Rating::C, 93, 4, 0, 12, 8};
    m.snapshot.result->cut = true;
    aw::Packet packet{};
    REQUIRE(aw::Encode(m, packet));
    CHECK(packet[76] == 1);
    aw::Message decoded;
    REQUIRE(aw::Decode(packet.data(), packet.size(), decoded));
    REQUIRE(decoded.snapshot.result);
    CHECK(decoded.snapshot.result->cut);
    CHECK(decoded.snapshot.result == m.snapshot.result);
    packet[76] = 2;
    CHECK_FALSE(aw::Decode(packet.data(), packet.size(), decoded));
    m.snapshot.result->cut = false;
    REQUIRE(aw::Encode(m, packet));
    CHECK(packet[76] == 0);
    m.snapshot.result->cut = true;
    m.snapshot.result->rating = Rating::B;
    CHECK_FALSE(aw::Encode(m, packet));
}

TEST_CASE("A group waits for every answer and echoes each guest's own request", "[online-run-card]") {
    card::HostDesk host;
    host.SetPlayers(4);
    card::GuestDesk p2, p3, p4;
    p3.Ask(card::Kind::EndArena, false);
    host.Take(p3.Request(), 1, true, false, false, 2);
    REQUIRE(host.ask().asker == 2);
    CHECK(host.View(1, 0, 0, 0, 2).asker == 1);
    CHECK(host.View(1, 0, 0, 0, 1).asker == 0);
    CHECK(host.View(1, 0, 0, 0, 3).guestAsk == 0);
    CHECK(card::ViewOf(host.View(1, 0, 0, 0, 1)).Answers(4) == "P1 ...  P2 ...  P3 ASKED  P4 ...");
    CHECK_FALSE(host.AnswerLocal(1, true, 2));
    p2.Ask(card::Kind::EndArena, false);
    host.Take(p2.Request(), 3, true, false, false, 1);
    host.Take(p2.Request(), 4, true, false, false, 1);
    CHECK(host.ask().status == card::Status::Waiting);
    CHECK(host.TakeAgreed() == card::Kind::None);
    CHECK(card::ViewOf(host.ask()).Answers(4) == "P1 YES  P2 YES  P3 ASKED  P4 ...");
    SECTION("late refusal") {
        p4.Answer(1, false);
        host.Take(p4.Request(), 5, true, false, false, 3);
        CHECK(host.ask().status == card::Status::Refused);
        const auto veto = host.View(5, 0, 0, 0, 1);
        CHECK(card::ViewOf(veto).Answers(4) == "P1 YES  P2 YES  P3 ASKED  P4 NO");
        CHECK(card::Valid(veto));
        auto invalid = veto;
        invalid.yes |= 8;
        CHECK_FALSE(card::Valid(invalid));
        CHECK(host.TakeAgreed() == card::Kind::None);
    }
    SECTION("last seat agrees") {
        p4.Answer(1, true);
        host.Take(p4.Request(), 5, true, false, false, 3);
        CHECK(host.TakeAgreed() == card::Kind::EndArena);
        CHECK(host.TakeAgreed() == card::Kind::None);
        for (int seat = 1; seat <= 3; ++seat) {
            CHECK_FALSE(host.GuestSaw(1));
            card::GuestDesk observer;
            REQUIRE(observer.Observe(host.View(6, 0, 0, 0, seat)));
            host.Take(observer.Request(), 7, true, false, false, seat);
        }
        CHECK(host.GuestSaw(1));
    }
}

TEST_CASE("the host sends each group voter their own pending decision and names the actual veto", "[online][online-run-card]") {
    using card::Kind;
    using card::Taken;
    using card::Status;
    const auto kind = GENERATE(Kind::SaveAndLeave, Kind::EndArena);
    const int players = GENERATE(3, 4);
    card::HostDesk host;
    host.SetPlayers(players);
    std::array<card::GuestDesk, 4> desks;
    std::uint32_t sequence = 0;
    double now = 2;
    const auto carry = [&](std::uint8_t seat, bool fromHost) {
        const auto challenge = static_cast<std::uint64_t>(0x1111 + seat);
        const Binding local{0, seat, 0x1111, challenge, 77}, peer{seat, 0, challenge, 0x1111, 77};
        card::Message m;
        m.epoch = 77;
        m.sequence = ++sequence;
        m.fromHost = fromHost;
        if (fromHost) m.host = host.View(now, 0, 0, 0, seat);
        else m.guest = desks[seat].Request();
        const auto got = fromHost ? Carry(local, peer, m) : Carry(peer, local, m);
        REQUIRE(got);
        if (fromHost) desks[seat].Observe(got->host);
        else host.Take(got->guest, now, true, false, true, seat);
    };
    const auto verifyVeto = [&](int by) {
        const auto notice = [&](const card::AskView& q) {
            REQUIRE(q.status == Status::Refused);
            CHECK(card::Outcome(q.kind, q.status, false, "Your team", q.refusedBy) == "P" + std::to_string(by) + " SAID NO");
        };
        notice(card::ViewOf(host.ask()));
        CHECK(host.TakeAgreed() == Kind::None);
        for (std::uint8_t seat = 1; seat < players; ++seat) {
            carry(seat, true);
            notice(card::ViewOf(desks[seat].View()));
            CHECK_FALSE(desks[seat].CanAnswer());
        }
    };
    auto& p2 = desks[1];
    auto& p3 = desks[2];
    SECTION("simultaneous requests count once, including while the receipt is in flight") {
        REQUIRE(host.AskLocal(kind, 1, true) == Taken::Opened);
        p2.Ask(kind, false);
        carry(1, true);  // P1's open question arrives before the request reaches the host
        CHECK(p2.AskPending());
        CHECK(p2.WaitingForTeam());
        CHECK_FALSE(p2.CanAnswer());
        carry(1, false);
        carry(1, false);
        carry(1, true);
        REQUIRE(p2.AskTaken() == Taken::Joined);
        CHECK(p2.WaitingForTeam());
        CHECK_FALSE(p2.CanAnswer());
        p2.Answer(1, false);  // even a stray input cannot put a veto on the wire
        CHECK(p2.Request().answer == 0);
        CHECK(host.WaitingForTeam());
        carry(2, true);
        REQUIRE(p3.CanAnswer());
        SECTION("only the remaining voters can complete the decision") {
            if (players == 4) {
                carry(3, true);
                REQUIRE(desks[3].CanAnswer());
                desks[3].Answer(1, true);
                carry(3, false);
            }
            CHECK(host.TakeAgreed() == Kind::None);
            p3.Answer(1, true);
            carry(2, false);
            CHECK(host.TakeAgreed() == kind);
            CHECK(host.TakeAgreed() == Kind::None);
        }
        SECTION("an old Joined receipt never answers a new question") {
            p3.Answer(1, false);
            carry(2, false);
            verifyVeto(3);
            now = 3;
            REQUIRE(host.AskLocal(kind, now, true) == Taken::Opened);
            carry(1, true);
            CHECK(p2.AskTaken() == Taken::Joined);
            CHECK(p2.View().serial == 2);
            CHECK(p2.View().refusedBy == 0);
            CHECK(p2.CanAnswer());
        }
    }
    SECTION("P2 agreed but P3 vetoed") {
        REQUIRE(host.AskLocal(kind, 1, true) == Taken::Opened);
        carry(1, true);
        REQUIRE(p2.CanAnswer());
        p2.Answer(1, true);
        CHECK_FALSE(p2.CanAnswer());
        carry(1, false);
        carry(1, true);
        CHECK(p2.WaitingForTeam());
        carry(2, true);
        p3.Answer(1, false);
        carry(2, false);
        verifyVeto(3);
    }
    SECTION("a guest asks and the host vetoes") {
        p3.Ask(kind, false);
        carry(2, false);
        CHECK_FALSE(host.WaitingForTeam());
        now = 3;
        REQUIRE(host.AnswerLocal(1, false, now));
        verifyVeto(1);
    }
    SECTION("the host can also join a guest's request") {
        p3.Ask(kind, false);
        carry(2, false);
        now = 3;
        REQUIRE(host.AskLocal(kind, now, true) == Taken::Joined);
        CHECK(host.WaitingForTeam());
        carry(1, true);
        CHECK(p2.CanAnswer());
        carry(2, true);
        CHECK_FALSE(p3.CanAnswer());
    }
    CHECK(card::AnswerLine(Kind::SaveAndLeave, 20.0, 3, players) == "Everyone leaves. CONTINUE ONLINE RUN starts arena 3 again. 20 s to answer.");
}

TEST_CASE("a delayed P3 save cannot strand P2 ahead of the host", "[online][run_card]") {
    using card::GroupSaveStep;
    using card::SaveStep;
    const int reward = rmre5::savemark::Of(3, true);
    // A guest may rotate from 3 to its reward only once before the host confirms that reward.
    // If P3's bag cannot be read, P2 must keep 3 rather than making a second rotation to 4.
    const int stillAtStart = card::CommonSaveMark({reward, 3, 0}, 2);
    CHECK(GroupSaveStep(reward, stillAtStart, 3, false, 4.1) == SaveStep::Wait);
    CHECK(GroupSaveStep(reward, stillAtStart, 3, false, 18) == SaveStep::Stop);
    CHECK(GroupSaveStep(reward, reward, 3, false, 5) == SaveStep::WriteHost);
    CHECK(GroupSaveStep(reward, reward, 0, true, 6) == SaveStep::Wait);
    CHECK(GroupSaveStep(reward, reward, reward, true, 7) == SaveStep::Ready);
    // P2 has 4 plus the previous reward. P3 still has the reward, so there is no common mark.
    const Binding p3{2, 0, 0x3333, 0x1111, 77}, host3{0, 2, 0x1111, 0x3333, 77};
    auto message = GuestMessage();
    message.kept = 4;
    const auto early = Carry(kGuest, kHost, message);
    REQUIRE(early);
    message.kept = static_cast<std::uint16_t>(reward);
    const auto delayed = Carry(p3, host3, message);
    REQUIRE(delayed);
    const int split = card::CommonSaveMark({early->kept, delayed->kept, 0}, 2);
    CHECK(split == 0);
    CHECK(GroupSaveStep(4, split, reward, false, 4.1) == SaveStep::Wait);
    ++message.sequence;
    message.kept = 4;
    const auto saved = Carry(p3, host3, message);
    REQUIRE(saved);
    const int matched = card::CommonSaveMark({early->kept, saved->kept, 0}, 2);
    CHECK(matched == 4);
    CHECK(card::CommonSaveMark({early->kept, saved->kept, 0}, 3) == 0);
    CHECK(GroupSaveStep(4, reward, reward, false, 5) == SaveStep::Wait);
    CHECK(GroupSaveStep(4, matched, reward, false, 6) == SaveStep::WriteHost);
    CHECK(GroupSaveStep(4, 4, 0, true, 7) == SaveStep::Wait);  // host's profile write pending
    CHECK(GroupSaveStep(4, 4, 4, true, 8) == SaveStep::Ready);
    CHECK(GroupSaveStep(4, 0, reward, false, 18) == SaveStep::Stop);
    CHECK(GroupSaveStep(4, 4, 0, true, 18) == SaveStep::Stop);
}
