// The build's-own-weapons pass and its rounds (build_ammo.h; a tester's report, 2026-12-01: HUNK's SMG rounds were gone at
// every new arena).
#include <catch_amalgamated.hpp>

#include <cstdint>
#include <vector>

#include "../adapters/re5/src/build_ammo.h"

using namespace rmre5;

namespace {
constexpr std::uint32_t kHandgunRounds = 0x0201;
constexpr std::uint32_t kSmgRounds = 0x0202;  // the machine guns' and the SMGs'
constexpr std::uint32_t kShells = 0x0203;
constexpr std::uint32_t kGrenade = 0x0106;    // the hand grenade: not rounds
}  // namespace

TEST_CASE("the build's own weapons pass keeps the rounds its guns take and its starting items", "[builds]") {
    // HUNK's Fourth Survivor in S.T.A.R.S. Chris's costume: the SIG 556 goes, the MP5 stays, both take 0x0202.
    const std::vector<std::uint32_t> hunk{kSmgRounds /* the MP5's */, kSmgRounds /* the build's 90 rounds */};
    CHECK_FALSE(BuildPassRemovesAmmo(kSmgRounds, true, false, kSmgRounds, hunk));
    // A costume's gun whose rounds no kept gun takes: they go, and nothing else.
    const std::vector<std::uint32_t> shotgunBuild{kShells};
    CHECK(BuildPassRemovesAmmo(kSmgRounds, true, false, kSmgRounds, shotgunBuild));
    CHECK_FALSE(BuildPassRemovesAmmo(kHandgunRounds, true, false, kSmgRounds, shotgunBuild));
    CHECK_FALSE(BuildPassRemovesAmmo(kGrenade, false, false, kSmgRounds, shotgunBuild));
    // No costume gun's rounds known: nothing goes.
    CHECK_FALSE(BuildPassRemovesAmmo(kSmgRounds, true, false, 0, shotgunBuild));
}

TEST_CASE("the tester's gun keeps only its own rounds", "[builds]") {
    const std::vector<std::uint32_t> shotgun{kShells};
    CHECK_FALSE(BuildPassRemovesAmmo(kShells, true, true, kSmgRounds, shotgun));
    CHECK(BuildPassRemovesAmmo(kSmgRounds, true, true, kSmgRounds, shotgun));
    CHECK(BuildPassRemovesAmmo(kHandgunRounds, true, true, kSmgRounds, shotgun));
    CHECK_FALSE(BuildPassRemovesAmmo(kGrenade, false, true, kSmgRounds, shotgun));
}
