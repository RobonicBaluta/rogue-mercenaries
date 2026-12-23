// RE5's answer to the host's member list as a Duo match starts (adapters/re5/src/match_check.h; 2026-12-23, lobby
// 109775244189015183: the guest's game got "match other" and left the session 34 ms later as the next arena loaded).
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/match_check.h"

namespace mc = rmre5::match_check;

namespace {
// A Duo lobby: the host member 0 in seat 0, the guest member 1 in seat 1, both seats ready and private (kind 2).
mc::View Duo(std::uint8_t own) {
    mc::View v;
    v.count = 2;
    v.list[0] = 0;
    v.list[1] = 1;
    v.own = own;
    v.mode = 2;
    v.seatState = {2, 2, 0, 0};
    v.seatKind = {2, 2, 0, 0};
    v.seatByte[0] = 0x80;
    v.seatByte[1] = 0x81;
    return v;
}
}  // namespace

TEST_CASE("Match check: both PCs listed and seated is accepted", "[online][match_check]") {
    for (std::uint8_t own : {std::uint8_t{0}, std::uint8_t{1}}) {
        const auto j = mc::Judge(Duo(own));
        CHECK(j.verdict == 1);
        CHECK(j.why == mc::Why::Accepted);
    }
    CHECK(mc::Reason(mc::Judge(Duo(1)), Duo(1)) == "accepted");
}

TEST_CASE("Match check: this PC missing from the host's list is refused", "[online][match_check]") {
    auto v = Duo(1);
    v.list[1] = 2;  // the host lists another member
    const auto j = mc::Judge(v);
    CHECK(j.verdict == -1);
    CHECK(j.why == mc::Why::NotListed);
    CHECK(mc::Reason(j, v) == "refused: this PC's member 1 is not in the list");
    // A verdict left from before still runs the seat check, as RE5's handler does (it never clears +0x12C4 first).
    v.before = 1;
    v.seatState[1] = 0;  // seat 1 not ready: only seat 0's member (0, listed) is checked
    const auto stale = mc::Judge(v);
    CHECK(stale.verdict == 1);
    CHECK(mc::Reason(stale, v) == "accepted on a verdict left from before (this PC not in the list)");
    // A refusal left from before stands, its seats fine or not.
    v.before = -1;
    const auto old = mc::Judge(v);
    CHECK(old.verdict == -1);
    CHECK(old.why == mc::Why::NotListed);
    CHECK(mc::Reason(old, v) == "refused: this PC's member 1 is not in the list (a refusal left from before stands)");
}

TEST_CASE("Match check: a ready seat whose member is not listed is refused", "[online][match_check]") {
    auto v = Duo(1);
    v.seatByte[1] = 0x01;  // the guest's record lost its seat: no member holds seat 1
    auto j = mc::Judge(v);
    CHECK(j.verdict == -1);
    CHECK(j.why == mc::Why::SeatMissing);
    CHECK(j.seat == 1);
    CHECK(j.member == 0xFF);
    CHECK(mc::Reason(j, v) == "refused: seat 1 is ready but no member record holds it");
    v = Duo(1);
    v.seatByte[3] = 0x81;  // member 3 holds seat 1 too: the first is member 1, listed
    CHECK(mc::Judge(v).verdict == 1);
    v.seatByte[1] = 0;  // now member 3 is seat 1's, and it is not listed
    j = mc::Judge(v);
    CHECK(j.why == mc::Why::SeatMissing);
    CHECK(j.member == 3);
    CHECK(mc::Reason(j, v) == "refused: seat 1's member 3 is not in the list");
    // A seat that is not ready, or not a player's kind, is not checked; nor any seat in modes 0, 3 and 4.
    v.seatState[1] = 1;
    CHECK(mc::Judge(v).verdict == 1);
    v.seatState[1] = 2;
    v.seatKind[1] = 3;
    CHECK(mc::Judge(v).verdict == 1);
    v.seatKind[1] = 1;
    for (int mode : {0, 3, 4}) {
        v.mode = mode;
        CHECK(mc::Judge(v).verdict == 1);
    }
}

TEST_CASE("Match check: a failed event or a list of one is refused", "[online][match_check]") {
    auto v = Duo(0);
    v.result = static_cast<std::int32_t>(0x8005003Au);
    auto j = mc::Judge(v);
    CHECK(j.verdict == static_cast<std::int32_t>(0x8005003Au));
    CHECK(j.why == mc::Why::Failed);
    v = Duo(0);
    v.count = 1;
    j = mc::Judge(v);
    CHECK(j.verdict == -1);
    CHECK(j.why == mc::Why::Alone);
    // RE5 caps the count at 16 (a count of 20 reads 16 members).
    v = Duo(0);
    v.count = 20;
    CHECK(mc::Count(v) == 16);
    CHECK(mc::Judge(v).verdict == 1);
}

TEST_CASE("Match check: the facts line names the list, the seats and the members' seats", "[online][match_check]") {
    CHECK(mc::Facts(Duo(1)) == "list [0 1], this PC 1, seats (state/kind) 2/2 2/2 0/0 0/0, members' seats 0:0 1:1, mode 2, before 0");
    mc::View empty;
    CHECK(mc::Facts(empty) == "list [], this PC 255, seats (state/kind) 0/0 0/0 0/0 0/0, members' seats none, mode -1, before 0");
}
