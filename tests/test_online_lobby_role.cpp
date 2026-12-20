#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_lobby_role.h"

using rmre5::online_lobby::Role;

// Desk online-3: the host of 2026-12-20 16:43:22 published its partner's day as its own once its match loaded.
TEST_CASE("A lobby's host stays the host once its match has ended the entry", "[online][lobby][online_role]") {
    Role r;
    CHECK(r.Seen(-1, 0) == -1);
    CHECK(r.Seen(0, 0) == 0);      // hosting, the lobby not made yet
    CHECK(r.Seen(0, 7001) == 0);
    CHECK(r.Seen(-1, 7001) == 0);  // the match loaded: the entry is over, the lobby the same
    CHECK(r.Seen(-1, 7001) == 0);
    CHECK(r.Seen(0, 7001) == 0);   // the next arena's entry
    CHECK(r.Seen(-1, 0) == -1);    // the lobby left
    CHECK(r.Seen(-1, 7001) == -1);
}

TEST_CASE("A guest is the guest in its host's lobby, and nobody's in an unknown one", "[online][lobby][online_role]") {
    Role r;
    CHECK(r.Seen(1, 7001) == 1);
    CHECK(r.Seen(-1, 7001) == 1);
    CHECK(r.Seen(-1, 8002) == -1);  // another lobby nothing said a role for
    CHECK(r.Seen(0, 8002) == 0);    // then hosting it
    CHECK(r.Seen(-1, 8002) == 0);
}
