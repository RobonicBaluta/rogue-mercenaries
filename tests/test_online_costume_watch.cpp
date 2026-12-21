// Each player's costume in RE5's ready lobby stays the one READY wore (adapters/re5/src/online_costume_watch.h; desk online-3,
// the user's DAILY FOR TWO of 2026-12-20 that loaded Chris for the day's Jill and put both back in ONLINE CO-OP).
#include <catch_amalgamated.hpp>

#include <array>
#include <vector>

#include "../adapters/re5/src/online_costume_watch.h"

namespace oc = rmre5::online_costume;

namespace {
// Both machines' game work, as RE5 has them: each with the two seats' costumes. A costume change writes this machine's copy
// and, with a partner there, the partner's.
struct Lobby {
    std::array<std::array<int, 2>, 2> seats{{{2, 2}, {2, 2}}};  // [machine][seat]
    std::array<int, 2> status{0, 0};                           // each machine's reading of the other seat (+0x670)
    std::array<oc::Watch, 2> watch;
    std::array<int, 2> worn{-1, -1};
    std::array<bool, 2> ready{false, false};

    void Wear(int machine, int costume) {
        worn[machine] = costume;
        seats[machine][machine] = costume;
        if (status[machine] > 0) seats[1 - machine][machine] = costume;
    }
    oc::Send Frame(int machine, std::uint32_t tick) {
        const oc::Send send = watch[machine].Step(tick, oc::PartnerHere(status[machine]), ready[machine], worn[machine], seats[machine][machine]);
        if (send != oc::Send::No) Wear(machine, worn[machine]);
        return send;
    }
};
}  // namespace

TEST_CASE("RE5's empty seat is nobody, not a partner", "[online][costume]") {
    CHECK_FALSE(oc::PartnerHere(0));
    CHECK(oc::PartnerState(0) == -1);
    CHECK(oc::PartnerState(-1) == -1);
    CHECK(oc::PartnerState(1) == 1);
    CHECK(oc::PartnerState(2) == 2);
}

TEST_CASE("the daily of 20 Dec: the host's Jill is back on both PCs before the start", "[online][costume]") {
    Lobby l;
    std::uint32_t t = 1000;
    l.Wear(0, 6);  // READY as Jill, alone in the lobby
    l.ready[0] = true;
    for (int i = 0; i < 20 * 60; ++i, t += 16) CHECK(l.Frame(0, t) == oc::Send::No);  // nobody there: nothing to send
    CHECK(l.watch[0].sends() == 0);

    // The partner takes the seat: RE5 puts the host back to Chris (slot 2) on both machines.
    l.status = {1, 1};
    l.seats = {{{2, 2}, {2, 2}}};
    l.Wear(1, 4);
    CHECK(oc::StartHold(l.worn[0], l.seats[0][0], l.worn[1], l.seats[0][1], true, 0.0) == oc::Hold::Own);
    CHECK(l.Frame(0, t) == oc::Send::PutBack);
    CHECK(l.seats[0][0] == 6);
    CHECK(l.seats[1][0] == 6);

    // A message that went nowhere (the guest's PC still has the old one) goes again from the partner's coming on.
    l.seats[1][0] = 2;
    int again = 0;
    for (int i = 0; i < 10 * 60; ++i, t += 16) again += l.Frame(0, t) == oc::Send::Again;
    CHECK(again == oc::Watch::kSends);
    CHECK(l.seats[1][0] == 6);
    CHECK(oc::StartHold(l.worn[0], l.seats[0][0], l.worn[1], l.seats[0][1], true, 0.0) == oc::Hold::None);

    // Later still, every five seconds for as long as both wait.
    l.seats[1][0] = 2;
    int repeats = 0;
    for (int i = 0; i < 11 * 60; ++i, t += 16) repeats += l.Frame(0, t) == oc::Send::Repeat;
    CHECK(repeats >= 2);
    CHECK(l.seats[1][0] == 6);
}

TEST_CASE("a new pick, READY and a partner's coming each send again", "[online][costume]") {
    oc::Watch w;
    std::uint32_t t = 0;
    const auto run = [&](std::uint32_t ms, bool partner, bool ready, int worn) {
        int again = 0;
        for (const std::uint32_t end = t + ms; t < end; t += 16) again += w.Step(t, partner, ready, worn, worn) == oc::Send::Again;
        return again;
    };
    CHECK(run(9000, true, false, 5) == 4);
    CHECK(run(9000, true, true, 5) == 4);   // READY
    CHECK(run(9000, true, true, 7) == 4);   // another pick
    CHECK(run(3000, false, true, 7) == 0);  // the partner left
    CHECK(run(9000, true, true, 7) == 4);   // and another came
    CHECK(run(3000, true, true, -1) == 0);  // a new lobby: no pick yet
}

TEST_CASE("a seat RE5 keeps taking back is put back four times a second, not every frame", "[online][costume]") {
    oc::Watch w;
    int puts = 0;
    for (std::uint32_t t = 0; t < 2000; t += 16) puts += w.Step(t, true, true, 6, 2) == oc::Send::PutBack;
    CHECK(puts >= 7);
    CHECK(puts <= 9);
    CHECK(w.putBacks() == puts);
}

TEST_CASE("the host's start waits for both seats, and not for ever outside the daily", "[online][costume]") {
    using oc::Hold;
    using oc::StartHold;
    CHECK(StartHold(6, 6, 4, 4, false, 0.0) == Hold::None);
    CHECK(StartHold(6, 2, 4, 4, false, 0.0) == Hold::Own);
    CHECK(StartHold(6, 6, 4, 2, false, 0.0) == Hold::Partner);
    CHECK(StartHold(6, 6, 4, -1, false, 0.0) == Hold::Partner);  // the partner's seat not read yet
    CHECK(StartHold(-1, 2, -1, 2, true, 0.0) == Hold::None);     // nothing known of either pick
    CHECK(StartHold(6, 2, 4, 2, false, oc::kSeatWaitSeconds) == Hold::None);
    CHECK(StartHold(6, 2, 4, 4, true, 60.0) == Hold::Own);  // the daily is refused with another character: it waits
    CHECK(StartHold(6, 6, 4, 2, true, 60.0) == Hold::Partner);
}

TEST_CASE("the match's setup takes what each player readied", "[online][costume]") {
    CHECK(oc::SetupCostume(6, 2) == 6);
    CHECK(oc::SetupCostume(6, 6) == -1);
    CHECK(oc::SetupCostume(-1, 2) == -1);
    CHECK(oc::SetupCostume(40, 2) == -1);
}

TEST_CASE("the match's setup finds this PC's seat from its own slot, not the host's", "[online][costume]") {
    // Game work +0x574 is this PC's slot, +0x578 the host's. The guest (slot 1) writes its own costume on seat 1, the host's
    // pick on seat 0: the Deck's try of 2026-12-21 had them crossed and its startup took the host's body for its own.
    const auto guest = oc::SeatsAtSetup(1, 0, false);
    CHECK(guest.ok);
    CHECK(guest.local == 1);
    CHECK(guest.partner == 0);
    const auto host = oc::SeatsAtSetup(0, 0, true);
    CHECK(host.ok);
    CHECK(host.local == 0);
    CHECK(host.partner == 1);
    CHECK_FALSE(oc::SeatsAtSetup(0, 0, false).ok);  // a guest whose slot is the host's
    CHECK_FALSE(oc::SeatsAtSetup(1, 0, true).ok);   // a host whose slot is not
    CHECK_FALSE(oc::SeatsAtSetup(2, 0, false).ok);  // a slot past the Duo's two
    CHECK_FALSE(oc::SeatsAtSetup(-1, 0, false).ok);
    // From game work's own fields, as host.cpp reads them: the guest's PC holds its slot (1) at +0x574, the host's (0) at
    // +0x578.
    const auto guestWork = [](std::size_t offset) { return offset == 0x574 ? 1 : offset == 0x578 ? 0 : -1; };
    const auto fromWork = oc::SeatsAtSetupIn(guestWork, false);
    CHECK(fromWork.ok);
    CHECK(fromWork.local == 1);
    CHECK(fromWork.partner == 0);
    const auto hostWork = [](std::size_t offset) { return offset == 0x574 || offset == 0x578 ? 0 : -1; };
    CHECK(oc::SeatsAtSetupIn(hostWork, true).local == 0);
}
