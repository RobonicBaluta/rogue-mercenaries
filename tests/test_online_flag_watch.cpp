// RE5's online flag watched with a hardware write breakpoint (adapters/re5/src/online_flag_watch.h; 2026-12-21, the Deck's
// session closed in arena 1's intermission with nothing in either log saying why).
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_flag_watch.h"

namespace fw = rmre5::flag_watch;

TEST_CASE("the online flag's watch sets debug register 7's slot 0 alone", "[online][flag_watch]") {
    CHECK(fw::Dr7Watching(0) == 0x00010001u);              // L0, R/W0 = 01 (writes), LEN0 = 00 (one byte)
    CHECK(fw::Dr7Watching(0xFFFFFFFFu) == 0xFFF1FFFDu);    // the other slots' bits kept, G0 and slot 0's other bits off
    CHECK(fw::Dr7Free(0x00010001u) == 0);
    CHECK(fw::Dr7Free(0x00F1000Du) == 0x00F0000Cu);         // slot 1's bits stay
    CHECK_FALSE(fw::Slot0Taken(0, 0x1234, 0x1000));          // slot 0 off: ours to take
    CHECK_FALSE(fw::Slot0Taken(0x1, 0x1000, 0x1000));        // already ours
    CHECK(fw::Slot0Taken(0x1, 0x2000, 0x1000));              // another tool's watch
    CHECK(fw::Slot0Taken(0x2, 0x2000, 0x1000));
}

TEST_CASE("the online flag's watch says where the write came from", "[online][flag_watch]") {
    fw::Hit h;
    h.at = 0x0078FD25;
    h.thread = 4242;
    h.value = 0;
    h.callers = {0x0078A111, 0x00720975};
    h.depth = 2;
    CHECK(fw::Describe(h, false) ==
          "RE5's online flag (game work +0x56C) now 0, written just before 0078FD25 on thread 4242; code on its stack: 0078A111 00720975");
    fw::Hit none;
    none.value = 1;
    CHECK(fw::Describe(none, true) ==
          "RE5's online flag (game work +0x56C) now 1, written just before 00000000 on the game's main thread 0; code on its stack: none read");
}

TEST_CASE("the online flag's trap is claimed when it is the watch's, and only then", "[online][flag_watch]") {
    CHECK(fw::OurTrap(0x1, 0x00010001u));                    // B0: ours
    CHECK(fw::OurTrap(0x0, 0x00010001u));                    // debug register 6 empty (Wine), no other slot on: ours
    CHECK_FALSE(fw::OurTrap(0x1, 0x0));                      // slot 0 off: not ours
    CHECK_FALSE(fw::OurTrap(0x0, 0x00010001u | 0x4u));       // empty, but slot 1 is on too: can't tell, left
    CHECK_FALSE(fw::OurTrap(0x4000, 0x00010001u));           // a single step
    CHECK(fw::OurTrap(0x3, 0x00010005u));                    // B0 with B1: ours, and...
    CHECK(fw::OthersHit(0x2, 0x00010005u));                  // ...slot 1's hit passed on too
    CHECK_FALSE(fw::OthersHit(0x2, 0x00010001u));            // B1 of a slot that is off: nothing to pass on
    CHECK(fw::OthersHit(0x4000, 0x00010001u));               // a single step: passed on
    CHECK_FALSE(fw::OthersHit(0x0, 0xFFu));
    CHECK(fw::OthersHit(0x8, 0x80u));                        // slot 3 (G3) on and hit
}

TEST_CASE("the online flag's trap reads the writer's stack no further than its top", "[online][flag_watch]") {
    CHECK(fw::StackWords(0x1000, 0x2000, 256) == 256);
    CHECK(fw::StackWords(0x1F00, 0x2000, 256) == 64);        // 256 bytes left: 64 words
    CHECK(fw::StackWords(0x1FFE, 0x2000, 256) == 0);         // less than a word left
    CHECK(fw::StackWords(0x2000, 0x2000, 256) == 0);
    CHECK(fw::StackWords(0x3000, 0x2000, 256) == 0);         // not on this stack
    CHECK(fw::kCodeBegin == 0x00401000u);
    CHECK(fw::kCodeEnd == 0x00F4A000u);                      // the code only: .rdata's vtables start here
}
