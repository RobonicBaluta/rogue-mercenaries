// Each player's own Naira online (2026-12-21, the "Online: the same run as solo" workshop's M1 "give": "Everything the team earns
// is split in half the moment it's earned, and each of you spends your own half. A stop's Naira, paid or won, is halved too. In
// the shop, Y gives your partner 1,000 at a time."): the core's wallets, the host's session, the messages, the shop's screen, the
// stage's and the run's end.
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/online_intermission_codec.h"
#include "../adapters/re5/src/online_intermission_run.h"
#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_stage_ui.h"
#include "test_support.h"

#include <nlohmann/json.hpp>

using namespace rm;
using namespace rmre5;
using rmre5::online_run::CommandKind;
using rmre5::online_run::HostSession;
using rmre5::online_run::kGiveNaira;
namespace im = rmre5::online_intermission;
namespace os = rmre5::online_screens;
namespace aw = rmre5::netprobe::arena_wire;

namespace {
RunControllerOptions Own(bool own = true) {
    RunControllerOptions o;
    o.capabilities = Capabilities::All();
    o.own_wallets = own;
    return o;
}
// Two players on the fixture's content, before their first arena.
struct Two {
    std::shared_ptr<const Content> content = test::LoadFixture();
    RunController rc;
    explicit Two(bool own, std::uint64_t seed = 7) : rc(content, Profile{}, Own(own)) {
        REQUIRE(rc.StartRun("alpha", seed).ok());
        REQUIRE(rc.AddSeat("beta", "").ok());
    }
};
std::int64_t Has(const RunController& rc, int seat) { return PurseOf(rc.state(), seat).balance; }
std::int64_t Has(const HostSession& s, int seat) { return s.SeatSupplies(seat); }

// The host's run with that player's seat active, in any phase (WithSeatRun is the fight's only).
template <typename F>
void WithRun(HostSession& host, int seat, F&& f) {
    auto& rc = const_cast<RunController&>(*host.controller());
    SeatScope scope(rc, seat);
    REQUIRE(scope.ok());
    f(rc);
}

void ClearFirst(HostSession& host) {
    const std::vector<rm::PlayerSpot> players{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    for (double now = 2.0; now < 300.0 && host.remaining(); ++now) {
        for (const auto& spawn : host.Tick(now, players)) {
            REQUIRE(host.Spawned(spawn.ticket));
            KillEvent kill;
            kill.now = now + 0.1;
            kill.by_player = true;
            kill.enemy_class = spawn.unit_class;
            REQUIRE(host.Killed(spawn.ticket, static_cast<int>(spawn.ticket % 2), kill).counted);
        }
    }
    REQUIRE(host.remaining() == 0);
    REQUIRE(host.FinishArena(301.0).ok());
}

// The shipped content, two players, their first arena won and both in the shop. `revision`: each seat's last command.
struct Shop {
    std::shared_ptr<const Content> content;
    std::unique_ptr<HostSession> host;
    std::array<std::uint32_t, 2> revision{};

    explicit Shop(bool own = true, std::uint64_t seed = 1234) {
        const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
        REQUIRE(loaded.ok());
        content = loaded.content;
        host = std::make_unique<HostSession>(content, Profile{}, Capabilities::All());
        REQUIRE(host->AllowOnlyClasses({"uEm10"}).ok());
        REQUIRE(host->SetOwnWallets(own).ok());
        REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, seed, 0, 1).ok());
        ClearFirst(*host);
        for (int s = 0; s < 2; ++s) REQUIRE(Do(s, CommandKind::ResultsReady).status.ok());
        for (int s = 0; s < 2; ++s) REQUIRE(Do(s, CommandKind::ChooseReward).status.ok());
        for (int s = 0; s < 2; ++s)
            if (const auto rewards = host->PendingGrantsForSeat(s)) REQUIRE(host->AcknowledgeGrants(s, rewards->revision));
        REQUIRE(host->phase() == Phase::Shop);
    }
    online_run::CommandOutcome Do(int seat, CommandKind kind, std::size_t choice = 0) {
        return host->ApplyCommand({seat, ++revision[static_cast<std::size_t>(seat)], kind, choice});
    }
    im::View View(int seat) {
        auto v = im::RunView(*host, seat, 302.0);
        REQUIRE(v);
        v->epoch = 10;
        v->revision = 1;
        return *v;
    }
};

im::View Wired(const im::View& v) {
    const online_inventory::Binding host{0, 1, 0x1111, 0x2222, v.epoch}, guest{1, 0, 0x2222, 0x1111, v.epoch};
    im::wire::ViewPackets packets{};
    REQUIRE(im::wire::ValidView(v));
    REQUIRE(im::wire::EncodeView(host, v, packets));
    im::wire::Body body{};
    for (std::size_t i = 0; i < packets.size(); ++i)
        std::copy_n(packets[i].data() + im::wire::kHeader, im::wire::kChunk, body.data() + i * im::wire::kChunk);
    im::View out;
    REQUIRE(im::wire::DecodeBody(body, v.epoch, v.revision, out));
    (void)guest;
    return out;
}

aw::Message Beat() {
    aw::Message m;
    m.slot = 0;
    m.senderIsHost = true;
    m.resourcesReady = true;
    m.senderChallenge = 21;
    m.recipientChallenge = 42;
    m.snapshot.sequence = 1;
    m.snapshot.epoch = 99;
    m.snapshot.target = 30;
    return m;
}
}  // namespace

TEST_CASE("own wallets: the start, a kill and a clear are split as they are earned", "[run][own_wallets]") {
    Two h(true), one(false);
    CHECK(h.rc.state().own_wallets);
    CHECK_FALSE(one.rc.state().own_wallets);
    // Together they start with what one purse starts with; the run's own part of it halved.
    CHECK(Has(h.rc, 0) + Has(h.rc, 1) == Has(one.rc, 0));
    CHECK(h.rc.TeamSupplies() == one.rc.TeamSupplies());
    CHECK(Has(one.rc, 0) == Has(one.rc, 1));  // one purse: the same for both

    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(one.rc.BeginArena(0.0).ok());
    const std::int64_t zero = Has(h.rc, 0), first = Has(h.rc, 1), team = one.rc.TeamSupplies();
    {
        SeatScope a(h.rc, 1), b(one.rc, 1);  // player 2's kill
        test::KillN(h.rc, 1, 1.0);
        test::KillN(one.rc, 1, 1.0);
    }
    const std::int64_t paid = one.rc.TeamSupplies() - team;
    REQUIRE(paid > 0);
    CHECK(Has(h.rc, 0) == zero + paid / 2);
    CHECK(Has(h.rc, 1) == first + paid / 2 + paid % 2);  // the odd one is the killer's
    // Read from the other seat's turn too: a wallet is its player's, whoever is active.
    {
        SeatScope s(h.rc, 1);
        CHECK(Has(h.rc, 0) == zero + paid / 2);
        CHECK(h.rc.Snapshot(1.0).supplies == first + paid / 2 + paid % 2);
        CHECK(h.rc.Snapshot(1.0).team_supplies == h.rc.TeamSupplies());
    }
    test::KillN(h.rc, h.rc.RemainingEnemies(), 2.0);
    test::KillN(one.rc, one.rc.RemainingEnemies(), 2.0);
    const auto mine = h.rc.CompleteArena(10.0), theirs = one.rc.CompleteArena(10.0);
    REQUIRE(mine.ok());
    REQUIRE(theirs.ok());
    CHECK(h.rc.TeamSupplies() == one.rc.TeamSupplies());
    CHECK(mine->supplies_awarded == theirs->supplies_awarded);  // the team's, as before
    CHECK(mine->seat_supplies[0] + mine->seat_supplies[1] == mine->supplies_awarded);
    CHECK(mine->seat_supplies[0] == Has(h.rc, 0) - zero);
    CHECK(mine->seat_supplies[1] == Has(h.rc, 1) - first);
    CHECK(theirs->seat_supplies == std::array<std::int64_t, 4>{});  // one purse: nobody's own
    // An amount that does not halve: the odd one goes to whose turn it was.
    for (int turn = 0; turn < 2; ++turn) {
        Two odd(true);
        REQUIRE(odd.rc.BeginArena(0.0).ok());
        SeatScope s(odd.rc, turn);
        test::KillN(odd.rc, odd.rc.RemainingEnemies(), 2.0);
        const auto done = odd.rc.CompleteArena(10.0);
        REQUIRE(done.ok());
        INFO("turn " << turn << ": " << done->seat_supplies[0] << " and " << done->seat_supplies[1]);
        REQUIRE(done->supplies_awarded % 2 == 1);
        CHECK(done->seat_supplies[static_cast<std::size_t>(turn)] > done->seat_supplies[static_cast<std::size_t>(1 - turn)]);
    }
}

TEST_CASE("own wallets: a gift changes hands in the shop, and only there", "[run][own_wallets]") {
    Two h(true);
    REQUIRE(h.rc.DevGrantSupplies(1500).ok());
    CHECK(h.rc.GiveSupplies(1, 1000).code == ErrorCode::WrongPhase);  // before the first arena
    REQUIRE(h.rc.BeginArena(0.0).ok());
    CHECK(h.rc.GiveSupplies(1, 1000).code == ErrorCode::WrongPhase);
    test::KillN(h.rc, h.rc.RemainingEnemies(), 2.0);
    REQUIRE(h.rc.CompleteArena(10.0).ok());
    REQUIRE(h.rc.ContinueToRewards().ok());
    for (int seat = 0; seat < 2; ++seat) {
        SeatScope s(h.rc, seat);
        REQUIRE(h.rc.ChooseReward(0).ok());
    }
    const std::int64_t zero = Has(h.rc, 0), first = Has(h.rc, 1);
    const Purse before = PurseOf(h.rc.state(), 0);
    REQUIRE(zero >= 1000);
    REQUIRE(h.rc.GiveSupplies(1, 1000).ok());
    CHECK(Has(h.rc, 0) == zero - 1000);
    CHECK(Has(h.rc, 1) == first + 1000);
    CHECK(PurseOf(h.rc.state(), 0).spent == before.spent);  // neither spent nor earned
    CHECK(PurseOf(h.rc.state(), 1).earned + PurseOf(h.rc.state(), 0).earned == before.earned + PurseOf(h.rc.state(), 1).earned);
    CHECK(h.rc.GiveSupplies(1, Has(h.rc, 0) + 1).code == ErrorCode::InsufficientFunds);
    CHECK(h.rc.GiveSupplies(0, 100).code == ErrorCode::InvalidIndex);  // to themselves
    CHECK(h.rc.GiveSupplies(2, 100).code == ErrorCode::InvalidIndex);
    CHECK(h.rc.GiveSupplies(1, 0).code == ErrorCode::InvalidAmount);
    {
        SeatScope s(h.rc, 1);
        REQUIRE(h.rc.GiveSupplies(0, 1000).ok());  // and back
        REQUIRE(h.rc.LeaveShop().ok());
        CHECK(h.rc.GiveSupplies(0, 100).code == ErrorCode::WrongPhase);  // they left the shop
    }
    CHECK(Has(h.rc, 0) == zero);
    CHECK(Has(h.rc, 1) == first);
    Two one(false);
    CHECK(one.rc.GiveSupplies(1, 1).code == ErrorCode::NotEligible);  // one purse
}

TEST_CASE("own wallets: a buy, a refund, a sale and a drop's price are the player's own", "[online][own_wallets]") {
    Shop run;
    HostSession& host = *run.host;
    const auto* rc = host.controller();
    REQUIRE(rc->state().own_wallets);
    const auto view = run.View(1);
    std::optional<std::size_t> buy;
    for (std::size_t i = 0; i < view.count && !buy; ++i)
        if (view.rows[i].kind == im::Kind::Purchase && view.rows[i].enabled && view.rows[i].price > 0) buy = i;
    REQUIRE(buy);
    const auto& row = view.rows[*buy];
    const std::int64_t zero = Has(host, 0), first = Has(host, 1);
    CHECK(view.supplies == static_cast<std::uint64_t>(first));
    CHECK(view.partnerSupplies == static_cast<std::uint64_t>(zero));
    REQUIRE(run.Do(1, CommandKind::Purchase, row.choice).status.ok());
    const std::int64_t price = first - Has(host, 1);
    CHECK(price == static_cast<std::int64_t>(row.price));
    CHECK(Has(host, 0) == zero);
    const auto batch = host.PendingGrantsForSeat(1);
    REQUIRE(batch);
    REQUIRE(host.RefundShopGrants(1, batch->revision, price));
    CHECK(Has(host, 1) == first);
    CHECK(Has(host, 0) == zero);
}

TEST_CASE("own wallets: GIVE hands 1,000 over once a press, and the partner's shop counts it", "[online][own_wallets]") {
    Shop run;
    HostSession& host = *run.host;
    {   // enough to give
        const std::int64_t need = kGiveNaira - Has(host, 0);
        if (need > 0) WithRun(host, 0, [&](RunController& rc) { REQUIRE(rc.AdjustSupplies(need + 5, "test").ok()); });
    }
    const std::int64_t zero = Has(host, 0), first = Has(host, 1);
    REQUIRE(run.Do(0, CommandKind::GiveNaira).status.ok());
    CHECK(Has(host, 0) == zero - kGiveNaira);
    CHECK(Has(host, 1) == first + kGiveNaira);
    CHECK(host.Gifts(1) == 1);
    CHECK(host.Gifts(0) == 0);
    const auto again = host.ApplyCommand({0, run.revision[0], CommandKind::GiveNaira, 0});  // the same press sent again
    CHECK(again.duplicate);
    CHECK(Has(host, 1) == first + kGiveNaira);
    CHECK(host.Gifts(1) == 1);
    CHECK(run.View(1).gifts == 1);
    CHECK_FALSE(host.ApplyCommand({0, run.revision[0] + 1, CommandKind::GiveNaira, 1}).status.ok());  // no such choice
    while (Has(host, 0) >= kGiveNaira) REQUIRE(run.Do(0, CommandKind::GiveNaira).status.ok());
    const auto broke = run.View(0);
    const auto give = std::find_if(broke.rows.begin(), broke.rows.end(), [](const im::Row& r) { return r.kind == im::Kind::Give; });
    REQUIRE(give != broke.rows.end());
    CHECK_FALSE(give->enabled);
    const auto gifts = host.Gifts(1);
    CHECK_FALSE(run.Do(0, CommandKind::GiveNaira).status.ok());
    CHECK(host.Gifts(1) == gifts);
}

TEST_CASE("own wallets: a stop's cost is both players', who has less pays what they have", "[online][own_wallets]") {
    Shop run;
    HostSession& host = *run.host;
    for (int s = 0; s < 2; ++s) REQUIRE(run.Do(s, CommandKind::LeaveShop).status.ok());
    const auto debit = [&](std::int64_t zero, std::int64_t first, std::int64_t cost) {
        for (int s = 0; s < 2; ++s)
            WithRun(host, s, [&](RunController& rc) {
                REQUIRE(rc.AdjustSupplies((s == 0 ? zero : first) - rc.state().supplies.balance(), "test").ok());
            });
        TxResult r = TxResult::InvalidAmount;
        static int n = 0;
        WithRun(host, 0, [&](RunController& rc) { r = rc.DebitTeam("test-stop" + std::to_string(++n), cost, "stop"); });
        return std::tuple{r, Has(host, 0), Has(host, 1)};
    };
    CHECK(debit(5000, 5000, 3000) == std::tuple{TxResult::Applied, std::int64_t{3500}, std::int64_t{3500}});
    CHECK(debit(5000, 400, 3000) == std::tuple{TxResult::Applied, std::int64_t{2400}, std::int64_t{0}});
    CHECK(debit(100, 5000, 3000) == std::tuple{TxResult::Applied, std::int64_t{0}, std::int64_t{2100}});
    CHECK(debit(1000, 2000, 3000) == std::tuple{TxResult::Applied, std::int64_t{0}, std::int64_t{0}});
    CHECK(debit(1000, 1999, 3000) == std::tuple{TxResult::InsufficientFunds, std::int64_t{1000}, std::int64_t{1999}});
}

TEST_CASE("own wallets: every stop says what is split, on one line", "[online][own_wallets][online-stops]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    int costs = 0, wins = 0, both = 0, fights = 0;
    for (const auto& def : loaded.content->stops().stops) {
        const StopDef stop = OnlineVersion(def);
        for (const auto& c : stop.choices) {
            CAPTURE(stop.id, c.label);
            const std::string own = im::StopChoiceDetail(c, true), one = im::StopChoiceDetail(c, false);
            CHECK(own.size() <= im::kDetailLimit);  // MenuText would cut it
            CHECK(one.find("split") == std::string::npos);
            CHECK(one.find("halves") == std::string::npos);
            const auto paysIt = [](const StopOutcome& o) { return o.naira > 0 || o.next.contract_naira > 0; };
            const bool pays = paysIt(c.win) || paysIt(c.lose) || paysIt(c.fight_win);
            fights += c.fight_win.naira > 0;
            if (c.cost_naira > 0) CHECK(own.find("costs " + std::to_string(c.cost_naira) + " Naira") != std::string::npos);
            // A loan is each player's whole (Irving's Loan online, 2026-12-28): never split.
            const bool loan = c.win.loan.Any() || c.lose.loan.Any();
            CHECK((own.find("each of you gets it and pays it back") != std::string::npos) == loan);
            CHECK((own.find("between you") != std::string::npos) == (pays != (c.cost_naira > 0) && !loan));
            CHECK((own.find("paid and won in halves") != std::string::npos) == (pays && c.cost_naira > 0));
            costs += c.cost_naira > 0 && !pays;
            wins += pays && c.cost_naira <= 0;
            both += pays && c.cost_naira > 0;
        }
    }
    CHECK(costs > 0);
    CHECK(wins > 0);
    CHECK(both > 0);
    CHECK(fights > 0);
}

TEST_CASE("own wallets: a sale and a gift after the game was started again are paid", "[run][own_wallets][persistence]") {
    const bool own = GENERATE(true, false);  // one purse (solo, split screen) as well
    Two h(own, 12);
    test::ClearArena(h.rc, 0.0);
    REQUIRE(h.rc.ContinueToRewards().ok());
    for (int seat = 0; seat < 2; ++seat) {
        SeatScope s(h.rc, seat);
        REQUIRE(h.rc.ChooseReward(0).ok());
        REQUIRE(h.rc.AdjustSupplies(1500, "sold").ok());
        REQUIRE(h.rc.AdjustSupplies(-20, "sold").ok());
    }
    if (own) REQUIRE(h.rc.GiveSupplies(1, 100).ok());
    for (int seat = 0; seat < 2; ++seat) {
        SeatScope s(h.rc, seat);
        REQUIRE(h.rc.LeaveShop().ok());
    }
    REQUIRE(h.rc.ChooseRoute(0).ok());
    REQUIRE(h.rc.SaveResumePoint("{}").ok());

    RunController again(h.content, h.rc.profile(), Own(own));  // the game started again: nothing of the first one's count
    REQUIRE(again.ResumeRun().ok());
    test::ClearArena(again, 100.0);
    REQUIRE(again.ContinueToRewards().ok());
    for (int seat = 0; seat < 2; ++seat) {
        SeatScope s(again, seat);
        REQUIRE(again.ChooseReward(0).ok());
        const std::int64_t had = Has(again, seat);
        for (int n = 1; n <= 4; ++n) {
            REQUIRE(again.AdjustSupplies(30, "sold").ok());
            CHECK(Has(again, seat) == had + 30 * n);
        }
    }
    if (own) {
        const std::int64_t zero = Has(again, 0), first = Has(again, 1);
        for (int n = 1; n <= 3; ++n) {
            REQUIRE(again.GiveSupplies(1, 100).ok());
            CHECK(Has(again, 0) == zero - 100 * n);
            CHECK(Has(again, 1) == first + 100 * n);
        }
    }
}

TEST_CASE("own wallets: a saved run comes back with each player's Naira, an old save with one purse", "[online][own_wallets][persistence]") {
    Two h(true, 12);
    REQUIRE(h.rc.DevGrantSupplies(777).ok());
    test::ClearArena(h.rc, 0.0);
    REQUIRE(h.rc.ContinueToRewards().ok());
    for (int seat = 0; seat < 2; ++seat) {
        SeatScope s(h.rc, seat);
        REQUIRE(h.rc.ChooseReward(0).ok());
    }
    for (int seat = 0; seat < 2; ++seat) {
        SeatScope s(h.rc, seat);
        REQUIRE(h.rc.LeaveShop().ok());
    }
    REQUIRE(h.rc.ChooseRoute(0).ok());
    const Purse zero = PurseOf(h.rc.state(), 0), first = PurseOf(h.rc.state(), 1);
    REQUIRE(zero.balance != first.balance);
    const int active = GENERATE(0, 1);  // whichever player's turn it was saved in
    {
        SeatScope s(h.rc, active);
        REQUIRE(h.rc.SaveResumePoint("{}").ok());
    }
    REQUIRE(h.rc.profile().active_run);
    const ActiveRunCheckpoint checkpoint = *h.rc.profile().active_run;
    REQUIRE(h.rc.BeginArena(20.0).ok());
    REQUIRE(h.rc.SuspendRun(21.0).ok());
    REQUIRE(h.rc.ResumeRun().ok());
    CHECK(h.rc.state().own_wallets);
    for (int seat = 0; seat < 2; ++seat) {
        const Purse want = seat == 0 ? zero : first, got = PurseOf(h.rc.state(), seat);
        INFO("seat " << seat);
        CHECK(got.balance == want.balance);
        CHECK(got.earned == want.earned);
        CHECK(got.spent == want.spent);
    }
    // A run saved before own wallets: its one purse, even where new runs have two.
    auto j = nlohmann::json::parse(checkpoint.resume);
    REQUIRE(j.contains("wallets"));
    j.erase("wallets");
    Profile old;
    old.active_run = checkpoint;
    old.active_run->resume = j.dump();
    RunController again(h.content, old, Own());
    const auto back = again.ResumeRun();
    INFO(back.status().message);
    REQUIRE(back.ok());
    CHECK_FALSE(again.state().own_wallets);
    CHECK(Has(again, 0) == Has(again, 1));
}

TEST_CASE("own wallets: a fight's numbers are each player's, whoever's turn it is", "[online][own_wallets]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const bool own = GENERATE(true, false);
    HostSession host(loaded.content, Profile{}, Capabilities::All());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.SetOwnWallets(own).ok());
    REQUIRE(host.Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 5, 0, 1).ok());
    WithRun(host, 1, [&](RunController& rc) { REQUIRE(rc.DevGrantSupplies(700).ok()); });
    REQUIRE(Has(host, 1) == Has(host, 0) + (own ? 700 : 0));
    for (int turn = 0; turn < 2; ++turn) {
        WithRun(host, turn, [&](RunController&) {
            const auto hud = host.CombatHud(3.0);
            REQUIRE(hud);
            CHECK(hud->supplies == Has(host, 0));
            CHECK(hud->guestSupplies.has_value() == own);
            CHECK(hud->Naira(true) == Has(host, 0));
            CHECK(hud->Naira(false) == Has(host, 1));
        });
    }
}

TEST_CASE("own wallets: the heartbeat says each player's Naira, a clear each player's part", "[online][own_wallets][online_wire]") {
    auto m = Beat();
    m.snapshot.phase = netprobe::ArenaPhase::Active;
    m.snapshot.remaining = 30;
    m.snapshot.hud = netprobe::ArenaHud{};
    m.snapshot.hud->supplies = 3100;
    m.snapshot.hud->guestSupplies = 900;
    aw::Packet p{};
    aw::Message got;
    REQUIRE(aw::Encode(m, p));
    REQUIRE(aw::Decode(p.data(), p.size(), got));
    REQUIRE(got.snapshot.hud);
    CHECK(*got.snapshot.hud == *m.snapshot.hud);
    CHECK(got.snapshot.hud->Naira(true) == 3100);
    CHECK(got.snapshot.hud->Naira(false) == 900);
    m.snapshot.hud->seats[0].keysNeeded = m.snapshot.hud->seats[1].keysNeeded = true;  // the flags beside it
    REQUIRE(aw::Encode(m, p));
    REQUIRE(aw::Decode(p.data(), p.size(), got));
    CHECK(*got.snapshot.hud == *m.snapshot.hud);
    m.snapshot.hud->guestSupplies.reset();  // one purse: the same for both, and any size
    m.snapshot.hud->supplies = INT64_C(5000000000);
    REQUIRE(aw::Encode(m, p));
    REQUIRE(aw::Decode(p.data(), p.size(), got));
    CHECK(got.snapshot.hud->Naira(false) == INT64_C(5000000000));
    m.snapshot.hud->guestSupplies = 1;
    CHECK_FALSE(aw::Encode(m, p));  // two purses take four bytes each
    m.snapshot.hud->supplies = 1;
    m.snapshot.hud->guestSupplies = -1;
    CHECK_FALSE(aw::Encode(m, p));

    auto c = Beat();
    c.snapshot.phase = netprobe::ArenaPhase::Cleared;
    c.snapshot.remaining = 0;
    c.snapshot.result = netprobe::ArenaClear{Rating::A, 60, 20, 5, 4001, 12};
    c.snapshot.result->own = {{2100, 1901}};
    for (const bool detail : {false, true}) {
        INFO("with details " << detail);
        if (detail) {
            c.snapshot.result->detail = netprobe::ArenaClearDetail{};
            c.snapshot.result->detail->bestChain = 7;
        }
        REQUIRE(aw::Encode(c, p));
        REQUIRE(aw::Decode(p.data(), p.size(), got));
        REQUIRE(got.snapshot.result);
        CHECK(*got.snapshot.result == *c.snapshot.result);
        auto stray = p;
        stray[aw::kClearOwnAt + aw::kClearOwnSize] = 1;
        CHECK_FALSE(aw::Decode(stray.data(), stray.size(), got));
        stray = p;
        stray[aw::kClearOwnAt] = 0;  // the parts without their mark
        CHECK_FALSE(aw::Decode(stray.data(), stray.size(), got));
        stray = p;
        stray[92] |= aw::kOwnWallets;  // the heartbeat's flag on a clear
        CHECK_FALSE(aw::Decode(stray.data(), stray.size(), got));
    }
    // What each player's stage clear says.
    c.snapshot.result->bonus = netprobe::ArenaClearBonus{1, 1, 0, 100, 1000};
    CHECK(netprobe::ClearFor(*c.snapshot.result, true).supplies == 2100);
    CHECK(netprobe::ClearFor(*c.snapshot.result, false).supplies == 1901);
    CHECK(netprobe::ClearFor(*c.snapshot.result, false).bonus->naira == 500);
    c.snapshot.result->own.reset();
    CHECK(netprobe::ClearFor(*c.snapshot.result, false) == *c.snapshot.result);
}

TEST_CASE("own wallets: the shop's screen says whose Naira it is and what the partner gave", "[online][own_wallets][online_stage]") {
    Shop run;
    auto first = Wired(run.View(1));
    CHECK(first == run.View(1));
    online_stage_ui::Model ui;
    REQUIRE(ui.BeginResults(10, 1, 20, "CLEAR"));
    REQUIRE(ui.EnableIntermission(10, 1));
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.ConfirmResultsReady(10, 1, 20));
    REQUIRE(ui.SetOffers(10, 1, 30, {{online_reward::Offer{"supplies", "supplies", "+50 supplies", "", ""}}}, 1));
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchRewards, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.ResolveReward(10, 1, 30, 0, true));
    first.gifts = 4;  // given before this player's shop opened: said with its first view
    REQUIRE(ui.ShowIntermission(10, 1, first));
    CHECK(ui.TakeGifts() == 4);
    CHECK(ui.TakeGifts() == 0);
    const auto screen = ui.Build(nativemenu::ScreenId::MatchResults);
    CHECK(screen.header == "SHOP");
    CHECK(screen.money == static_cast<std::int64_t>(first.supplies));
    const auto give = std::find_if(screen.items.begin(), screen.items.end(), [](const auto& i) { return i.key == "shop:give"; });
    REQUIRE(give != screen.items.end());
    CHECK(give->help.find(NairaText(static_cast<std::int64_t>(first.partnerSupplies))) != std::string::npos);
    CHECK(std::prev(screen.items.end())->key == "shop:leave");
    auto next = first;
    next.revision = 2;
    next.gifts = 6;
    next.supplies += 2000;
    REQUIRE(ui.ShowIntermission(10, 1, next));
    CHECK(ui.TakeGifts() == 2);
    CHECK(ui.TakeGifts() == 0);
    // Pressed: a GIVE for the host, as any other row's.
    for (auto& row : next.rows)
        if (row.kind == im::Kind::Give) row.enabled = next.supplies >= static_cast<std::uint64_t>(kGiveNaira);
    next.revision = 3;
    REQUIRE(next.supplies >= static_cast<std::uint64_t>(kGiveNaira));
    if (GENERATE(false, true)) {  // P2 picks a recipient from the other three players
        next.players = 4;
        next.recipient = 1;
        next.balances = {1200, next.supplies, 3400, 4200};
        ui.SetGroupFaces({5, -1, 21, 12});
        next.partnerSupplies = 0;
        REQUIRE(ui.ShowIntermission(10, 1, next));
        const auto menu = ui.Build(nativemenu::ScreenId::MatchResults);
        const auto row = std::find_if(menu.items.begin(), menu.items.end(), [](const auto& i) { return i.key == "shop:give"; });
        REQUIRE(row != menu.items.end());
        REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, static_cast<int>(row - menu.items.begin())).outcome == nativemenu::Outcome::Refresh);
        CHECK_FALSE(ui.PendingIntermissionAction());
        const auto pick = ui.Build(nativemenu::ScreenId::MatchResults);
        REQUIRE(pick.items.size() == 3);
        CHECK(pick.items[0].key == "give/1");
        CHECK(pick.items[1].key == "give/3");
        CHECK(pick.items[2].key == "give/4");
        CHECK(pick.items[0].portrait == 5);
        CHECK(pick.items[1].portrait == 21);
        CHECK(pick.items[2].portrait == 12);
        CHECK(pick.items[2].detail == NairaText(4200) + "  >  " + NairaText(4200 + kGiveNaira));
        REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, 2).outcome == nativemenu::Outcome::Refresh);
        const auto action = ui.PendingIntermissionAction();
        REQUIRE(action);
        CHECK(action->kind == im::Kind::Give);
        CHECK(action->choice == 4);
        CHECK(im::AllowsAction(next, *action));
        return;
    }
    REQUIRE(ui.ShowIntermission(10, 1, next));
    {
        const auto now = ui.Build(nativemenu::ScreenId::MatchResults);
        const auto row = std::find_if(now.items.begin(), now.items.end(), [](const auto& i) { return i.key == "shop:give"; });
        REQUIRE(row != now.items.end());
        CHECK_FALSE(row->locked);
        const auto at = static_cast<int>(row - now.items.begin());
        REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, at).outcome == nativemenu::Outcome::Refresh);
        const auto action = ui.PendingIntermissionAction();
        REQUIRE(action);
        CHECK(action->kind == im::Kind::Give);
        CHECK(im::wire::ValidAction(*action));
        CHECK(im::CommandFor(action->kind) == CommandKind::GiveNaira);
    }
    // The next arena's shop: what was said is not said again; another session's count starts again.
    const auto open = [&](std::uint64_t epoch, std::uint8_t gifts) {
        ui.Reset();
        REQUIRE(ui.BeginResults(epoch, 1, 20, "CLEAR"));
        REQUIRE(ui.EnableIntermission(epoch, 1));
        REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
        REQUIRE(ui.ConfirmResultsReady(epoch, 1, 20));
        REQUIRE(ui.SetOffers(epoch, 1, 30, {{online_reward::Offer{"supplies", "supplies", "+50 supplies", "", ""}}}, 1));
        REQUIRE(ui.Decide(nativemenu::ScreenId::MatchRewards, 0).outcome == nativemenu::Outcome::Refresh);
        REQUIRE(ui.ResolveReward(epoch, 1, 30, 0, true));
        auto later = first;
        later.epoch = epoch;
        later.gifts = gifts;
        REQUIRE(ui.ShowIntermission(epoch, 1, later));
        return ui.TakeGifts();
    };
    CHECK(open(11, 6) == 0);
    CHECK(open(12, 7) == 1);
    CHECK(open(13, 2) == 2);
    ui.SetArenaContext(run.content, first.owner, 1, "");  // a new run's first arena
    CHECK(open(12, 3) == 3);
    ui.SetArenaContext(run.content, first.owner, 2, "");
    CHECK(open(13, 4) == 1);
    // A settled stop's Naira: its sentence says the whole, so the reveal says it was split; one that pays none says nothing.
    ui.SetArenaContext(run.content, first.owner, 2, "");
    int told = 0;
    const auto& stops = run.content->stops().stops;
    for (std::size_t i = 0; i < stops.size(); ++i) {
        const StopDef stop = OnlineVersion(stops[i]);
        for (std::size_t c = 0; c < stop.choices.size(); ++c) {
            for (const bool won : {true, false}) {
                im::View after;
                after.epoch = 13;
                after.revision = 2 + static_cast<std::uint32_t>(told++);
                after.phase = im::Phase::Waiting;
                after.owner = first.owner;
                after.ownWallets = true;
                after.gifts = 4;
                after.stop.index = static_cast<std::uint8_t>(i + 1);
                after.stop.votes = {static_cast<std::uint8_t>(c + 1), static_cast<std::uint8_t>(c + 1)};
                after.stop.chosen = static_cast<std::uint8_t>(c + 1);
                after.stop.flags = won ? im::kStopWon : std::uint8_t{0};
                after.stop.serial = static_cast<std::uint16_t>(told);
                CAPTURE(stop.id, c, won);
                REQUIRE(im::wire::ValidView(after));
                REQUIRE(ui.ShowIntermission(13, 1, after));
                const auto reveal = ui.Build(nativemenu::ScreenId::MatchResults).stopReveal;
                REQUIRE(reveal.id != 0);
                const auto& outcome = won ? stop.choices[c].win : stop.choices[c].lose;
                // A loan's is each player's whole (Irving's Loan online, 2026-12-28).
                CHECK((reveal.text.find("Split between you.") != std::string::npos) == (outcome.naira > 0 && !outcome.loan.Any()));
            }
        }
    }
    CHECK(told > 20);
    // On rejoin the new host session starts counting GIVE again. The same count is new money,
    // even if the guest only sees the shop after the transfer. Ordinary travel must not replay it.
    ui.SetArenaContext(run.content, first.owner, 2, "", 0, "", 101);
    CHECK(open(101, 1) == 1);
    ui.SetArenaContext(run.content, first.owner, 3, "", 0, "", 202);
    CHECK(open(202, 1) == 1);
    ui.SetArenaContext(run.content, first.owner, 4, "", 0, "", 202);
    CHECK(open(203, 1) == 0);
    // One purse: no gift, and the shop says it is shared.
    Shop shared(false);
    const auto view = shared.View(1);
    CHECK_FALSE(view.ownWallets);
    CHECK(view.partnerSupplies == 0);
    CHECK(std::none_of(view.rows.begin(), view.rows.end(), [](const im::Row& r) { return r.kind == im::Kind::Give; }));
    auto wrong = first;
    wrong.ownWallets = false;
    CHECK_FALSE(im::wire::ValidView(wrong));
    // One purse says no partner's Naira and no gift, whatever its rows.
    REQUIRE(im::wire::ValidView(view));
    auto odd = view;
    odd.partnerSupplies = 5;
    CHECK_FALSE(im::wire::ValidView(odd));
    odd = view;
    odd.gifts = 1;
    CHECK_FALSE(im::wire::ValidView(odd));
}

TEST_CASE("own wallets: the run's end says each player's own Naira", "[online][own_wallets][online_screens]") {
    Shop run;
    WithRun(*run.host, 1, [&](RunController& rc) {
        REQUIRE(rc.AdjustSupplies(400, "test").ok());
        REQUIRE(rc.AdjustSupplies(-100, "test").ok());
    });
    const auto& st = run.host->controller()->state();
    const os::RunEnd end = os::EndOf(*run.content, st, {}, false);
    REQUIRE(end.wallets);
    for (int seat = 0; seat < 2; ++seat) {
        const Purse p = PurseOf(st, seat);
        CHECK(end.PurseOf(seat).earned == static_cast<std::uint64_t>(p.earned));
        CHECK(end.PurseOf(seat).spent == static_cast<std::uint64_t>(p.spent));
        CHECK(end.PurseOf(seat).left == static_cast<std::uint32_t>(p.balance));
        CHECK(os::SummaryOf(end, *run.content, nullptr, seat).supplies_earned == p.earned);
    }
    CHECK(end.PurseOf(1).spent == end.PurseOf(0).spent + 100);
    CHECK(end.nairaLeft == static_cast<std::uint32_t>(run.host->controller()->TeamSupplies()));
    CHECK(end.naira == end.PurseOf(0).earned + end.PurseOf(1).earned);  // the two together
    CHECK(end.spent == end.PurseOf(0).spent + end.PurseOf(1).spent);
    std::vector<std::uint8_t> bytes(os::EndBytes(end) + 3);
    std::uint8_t* t = bytes.data();
    REQUIRE(os::PutEnd(t, bytes.data() + bytes.size(), end));
    CHECK(t == bytes.data() + os::EndBytes(end));
    const std::uint8_t* r = bytes.data();
    os::RunEnd got;
    REQUIRE(os::GetEnd(r, bytes.data() + bytes.size(), got));
    CHECK(got == end);
    CHECK(os::ValidEnd(got));
    r = bytes.data();
    CHECK_FALSE(os::GetEnd(r, bytes.data() + os::EndBytes(end) - 1, got));  // cut short
    auto odd = end;
    odd.wallets.reset();
    CHECK_FALSE(os::ValidEnd(odd));
    CHECK(end.PurseOf(-1).earned == end.naira);  // the team's
}
