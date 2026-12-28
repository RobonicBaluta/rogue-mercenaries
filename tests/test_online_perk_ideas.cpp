// MrPatriot's Lazy Killer and The Merchant online (2026-12-28, Online: the next batch, R; out of online pools until then): each
// player's own chain window on the host's combat (their kills' chain, and the heartbeat's chainLeftMs both PCs' HUD bar reads) and
// each player's own share of a sale's price in their online shop and ORGANIZE (the host's Sell, the view's salePercent).
#include <catch_amalgamated.hpp>

#include <array>
#include <cmath>
#include <memory>
#include <vector>

#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/online_combat_stats.h"
#include "../adapters/re5/src/online_intermission_codec.h"
#include "../adapters/re5/src/online_intermission_run.h"
#include "../adapters/re5/src/online_run_session.h"
#include "rm/stops.h"
#include "test_support.h"

using namespace rm;
using namespace rmre5;
using rmre5::online_run::CommandKind;
using rmre5::online_run::HostSession;
namespace im = rmre5::online_intermission;
namespace aw = rmre5::netprobe::arena_wire;

namespace {

std::shared_ptr<const Content> Shipped() {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    return loaded.content;
}

// Two players in their first arena, `seat` holding the run-only find `perk`.
std::unique_ptr<HostSession> WithPerk(const std::shared_ptr<const Content>& content, int seat, const char* perk) {
    auto host = std::make_unique<HostSession>(content, Profile{}, Capabilities::All());
    REQUIRE(host->AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host->SetOwnWallets(true).ok());
    REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 1234, 0, 1.0).ok());
    REQUIRE(host->WithSeatRun(seat, [&](RunController& r) { REQUIRE(r.DevGrantPerk(perk, true).ok()); }));
    return host;
}

// The first arena won, both players' rewards taken: both in the shop.
void ToShop(HostSession& host) {
    const std::vector<PlayerSpot> players{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    double now = 2.0;
    for (int n = 0; n < 600 && host.remaining(); ++n, now += 1.0) {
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
    REQUIRE(host.FinishArena(now).ok());
    for (int s = 0; s < 2; ++s) REQUIRE(host.ApplyCommand({s, 1, CommandKind::ResultsReady, 0}).status.ok());
    for (int s = 0; s < 2; ++s) {
        REQUIRE(host.ApplyCommand({s, 2, CommandKind::ChooseReward, 0}).status.ok());
        if (const auto rewards = host.PendingGrantsForSeat(s)) REQUIRE(host.AcknowledgeGrants(s, rewards->revision));
    }
    REQUIRE(host.phase() == Phase::Shop);
}

}  // namespace

TEST_CASE("Lazy Killer online: the guest's kills keep their chain 6 s, the host's 3.5, in the heartbeat both PCs read",
          "[online][perk_ideas][lazy_killer]") {
    const auto content = Shipped();
    REQUIRE(PerkWorksOnline(*content->FindPerk("stop_lazy_killer")));
    auto host = WithPerk(content, 1, "stop_lazy_killer");
    CHECK(host->SeatChainSeconds(0) == Catch::Approx(3.5));
    CHECK(host->SeatChainSeconds(1) == Catch::Approx(6.0));
    CHECK(host->SeatChainSeconds(2) == 0.0);
    // The host's combat counts each player's chain with their own window (OnlineStageCombat: PersonalCombatStats::Kill).
    std::array<online_combat::PersonalCombatStats, 2> personal;
    for (std::size_t seat = 0; seat < 2; ++seat) {
        personal[seat].Kill(10.0, host->SeatChainSeconds(static_cast<int>(seat)));
        personal[seat].Kill(15.0, host->SeatChainSeconds(static_cast<int>(seat)));  // 5 s after
    }
    CHECK(personal[0].Snapshot(15.0).chain == 1);  // past 3.5 s: a new chain
    CHECK(personal[1].Snapshot(15.0).chain == 2);  // within 6 s: on
    const auto lazy = personal[1].Snapshot(15.5);
    CHECK(lazy.chain == 2);
    CHECK(lazy.chainLeftMs == 5500);
    CHECK(personal[1].Snapshot(20.9).chain == 2);
    CHECK(personal[1].Snapshot(21.1).chain == 0);  // 6 s after the last kill
    CHECK(personal[0].Snapshot(15.5).chainLeftMs == 3000);
    // A window past the most a perk gives is held to it; none is solo's.
    online_combat::PersonalCombatStats odd;
    odd.Kill(1.0, 90.0);
    CHECK(odd.Snapshot(1.0).chainLeftMs == rmre5::netprobe::kMostChainMs);
    odd.Kill(100.0, 0.0);
    CHECK(odd.Snapshot(100.0).chainLeftMs == 3500);

    // ... across the heartbeat: what is left of 6 s passes (it was refused past solo's 3.5 s).
    aw::Message m;
    m.slot = 0;
    m.senderIsHost = true;
    m.resourcesReady = true;
    m.senderChallenge = 21;
    m.recipientChallenge = 42;
    m.snapshot.phase = rmre5::netprobe::ArenaPhase::Active;
    m.snapshot.sequence = 1;
    m.snapshot.epoch = 99;
    m.snapshot.target = 30;
    m.snapshot.remaining = 28;
    auto& hud = m.snapshot.hud.emplace();
    hud.seats[1].creditedKills = 2;
    hud.seats[1].offense = lazy;
    aw::Packet packet{};
    REQUIRE(aw::Encode(m, packet));
    aw::Message copy;
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.hud);
    CHECK(copy.snapshot.hud->seats[1].offense == lazy);
    hud.seats[1].offense.chainLeftMs = rmre5::netprobe::kMostChainMs + 1;
    CHECK_FALSE(aw::Encode(m, packet));

    // Each PC's HUD bar: full at the kill, half at half the player's own window, empty as it ends.
    online_combat::ChainBar bar;
    auto seen = lazy;
    seen.chainLeftMs = 5800;
    CHECK(bar.Share(seen) == Catch::Approx(1.0f));
    seen.chainLeftMs = 2900;
    CHECK(bar.Share(seen) == Catch::Approx(0.5f));
    seen.chain = 3;  // the next kill fills it again
    seen.chainLeftMs = 5900;
    CHECK(bar.Share(seen) == Catch::Approx(1.0f));
    seen.chain = 0;
    seen.chainLeftMs = 0;
    CHECK(bar.Share(seen) == 0.0f);
    // A late heartbeat after this PC's own countdown ran out (its count back, a little left): the same chain at its end.
    seen.chain = 3;
    seen.chainLeftMs = 100;
    CHECK(bar.Share(seen) == Catch::Approx(100.0f / 5900.0f));
    // A new chain: full again.
    seen.chain = 1;
    seen.chainLeftMs = 3400;
    CHECK(bar.Share(seen) == Catch::Approx(1.0f));
}

TEST_CASE("The Merchant online: the guest's sales pay three quarters, the host's half, in their own shops",
          "[online][perk_ideas][merchant]") {
    const auto content = Shipped();
    REQUIRE(PerkWorksOnline(*content->FindPerk("stop_merchant")));
    auto host = WithPerk(content, 1, "stop_merchant");
    CHECK(host->SeatSaleShare(0) == Catch::Approx(0.5));
    CHECK(host->SeatSaleShare(1) == Catch::Approx(0.75));
    ToShop(*host);
    // Each player's ORGANIZE prices its sales at their own share (the view's salePercent).
    for (int seat = 0; seat < 2; ++seat) {
        const auto view = im::RunView(*host, seat, 400.0);
        REQUIRE(view);
        CHECK(view->phase == im::Phase::Shop);
        CHECK(view->salePercent == (seat == 1 ? 75 : 50));
    }
    // The host's Sell pays each its own: a First Aid Spray, 3/4 of its price to the guest, 1/2 to the host.
    const std::int64_t guestBefore = host->SeatSupplies(1), hostBefore = host->SeatSupplies(0);
    const auto guestSale = host->Sell(1, 772, 1);
    const auto hostSale = host->Sell(0, 772, 1);
    REQUIRE(guestSale);
    REQUIRE(hostSale);
    CHECK(*guestSale > *hostSale);
    CHECK(std::abs(static_cast<double>(*guestSale) - static_cast<double>(*hostSale) * 1.5) <= 1.0);
    CHECK(host->SeatSupplies(1) == guestBefore + *guestSale);
    CHECK(host->SeatSupplies(0) == hostBefore + *hostSale);
}
