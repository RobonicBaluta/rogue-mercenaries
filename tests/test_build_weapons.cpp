// The build's own weapons (build_weapons.h): the pass at the run's start only, the run's own guns kept, the rounds (a
// tester's report, 2026-12-01: HUNK's SMG rounds were gone at every new arena).
#include <catch_amalgamated.hpp>

#include <cstdint>
#include <string>
#include <vector>

#include "../adapters/re5/src/build_weapons.h"

using namespace rmre5;

namespace {
constexpr std::uint32_t kHandgunRounds = 0x0201;
constexpr std::uint32_t kSmgRounds = 0x0202;  // the machine guns' and the SMGs'
constexpr std::uint32_t kShells = 0x0203;
constexpr std::uint32_t kGrenade = 0x0106;    // the hand grenade: not rounds
}  // namespace

TEST_CASE("the build's own guns are its start: the pass runs at the run's first match, the tester's at every one", "[builds]") {
    CHECK(BuildPassRuns(false, 7, 7));        // the run's first match
    CHECK_FALSE(BuildPassRuns(false, 8, 7));  // arena 2: what the run carries, a bought gun too
    CHECK_FALSE(BuildPassRuns(false, 3, -1)); // a resumed run: its carried guns as they were
    CHECK(BuildPassRuns(true, 8, 7));         // the tester's kit, alone at every match
    CHECK(BuildPassRuns(true, 3, -1));
}

TEST_CASE("the start keeps the run's own guns but the costume's", "[builds]") {
    // HUNK in S.T.A.R.S. Chris's costume: the SIG 556 in the hands became the loadout's gun and goes; his MP5 and Umbrella
    // Ordnance's rocket launcher stay.
    const std::vector<std::string> hunk{"h_and_k_mp5"};
    CHECK(BuildPassKeepsRunGun("h_and_k_mp5", "sig556", hunk));
    CHECK(BuildPassKeepsRunGun("rocket_launcher", "sig556", hunk));
    CHECK_FALSE(BuildPassKeepsRunGun("sig556", "sig556", hunk));
    // Tribal Sheva with Sheva's SMG perk: the perk's VZ61 stays, the costume's grenade launcher goes.
    const std::vector<std::string> tribal{"longbow"};
    CHECK(BuildPassKeepsRunGun("vz61", "grenade_launcher", tribal));
    CHECK_FALSE(BuildPassKeepsRunGun("grenade_launcher", "grenade_launcher", tribal));
    // Fairy Tale Sheva: her costume holds the very M3 her build plays.
    CHECK(BuildPassKeepsRunGun("m3", "m3", {"m3"}));
}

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
