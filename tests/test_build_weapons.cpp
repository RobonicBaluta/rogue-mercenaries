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

// MrPatriot's report "Character Loadout Problems Found" (2026-12-09): a skin with a gun of its own started with the borrowed
// costume's gun in the hands, kept as the run's starting gun (log 2026-12-01 20:46:37, Western Gunslinger Chris:
// "weapons loaded for this character: 010D 0111 0116", "stripped to the pistol 0116 (in hand 0116, ...)").
TEST_CASE("the run's own gun takes the hands from the costume's long gun of a skin with a gun of its own", "[builds]") {
    constexpr std::uint32_t kM92f = 0x0102, kVz61 = 0x0103, kMp5 = 0x0113, kM3 = 0x0116, kPx4 = 0x011F, kSig556 = 0x0109;
    constexpr std::uint32_t kSamuraiEdge = 0x0129, kP8 = 0x0110;
    // Sherry's Asia in BSAA Jill's costume (its MP5 in the hands), her Px4 the build's gun and her pistol.
    CHECK(RunGunTakesTheHands(kMp5, kPx4, false, false, false, true, false));
    // Western Gunslinger Chris in Safari Chris's (its M3), his M29 beside the run's M92F.
    CHECK(RunGunTakesTheHands(kM3, kM92f, false, false, false, true, false));
    // Defence Force Sheva and Degeneration Claire in BSAA Sheva's (its VZ61).
    CHECK(RunGunTakesTheHands(kVz61, kM92f, false, false, false, true, false));
    // A skin without a gun of its own keeps the costume's: BSAA Sheva's VZ61, as the README says.
    CHECK_FALSE(RunGunTakesTheHands(kVz61, kM92f, false, false, false, false, false));
    // The hands already hold the run's gun (Josh's SIG 556, Winter Rebecca's VZ61), or the build's (RE6 Chris's SIG 556).
    CHECK_FALSE(RunGunTakesTheHands(kSig556, kSig556, false, true, false, true, false));
    CHECK_FALSE(RunGunTakesTheHands(kVz61, kVz61, false, false, false, true, false));
    CHECK_FALSE(RunGunTakesTheHands(kSig556, kM92f, false, true, false, true, false));
    // A handgun stays: RE4 Wesker's Samurai Edge (his build cannot hold the P8).
    CHECK_FALSE(RunGunTakesTheHands(kSamuraiEdge, kP8, true, false, false, true, false));
    // The build's own weapons only: DriveOnlyBuildWeapons changes the hands, not this.
    CHECK_FALSE(RunGunTakesTheHands(kM3, kM92f, false, false, false, true, true));
    // A pistol in hand, asked for: Hound Wolf Sheva in Fairy Tale's (its M3), only build or not, as since 2026-11-11.
    CHECK(RunGunTakesTheHands(kM3, kM92f, false, false, true, true, false));
    CHECK(RunGunTakesTheHands(kM3, kM92f, false, false, true, true, true));
    CHECK_FALSE(RunGunTakesTheHands(kM92f, kM92f, true, false, true, true, false));
    // Nothing in the hands but the knife.
    CHECK_FALSE(RunGunTakesTheHands(0, kM92f, false, false, true, true, false));
}

TEST_CASE("the costume's rounds of the starting gun go when the build hands over its own count", "[builds]") {
    // Darkside Chronicles Leon: "A level 2 M92F, 50 rounds"; BSAA Chris's own 50 came besides.
    CHECK_FALSE(StartKeepsCostumeRounds(kHandgunRounds, false, {kHandgunRounds}));
    // Western Gunslinger Chris's 12 magnum rounds are not his M92F's: its own stay.
    constexpr std::uint32_t kMagnumRounds = 0x0209;
    CHECK(StartKeepsCostumeRounds(kHandgunRounds, false, {kMagnumRounds}));
    CHECK(StartKeepsCostumeRounds(kHandgunRounds, false, {}));
    // The build's own weapons only: they go (2026-12-01).
    CHECK_FALSE(StartKeepsCostumeRounds(kSmgRounds, true, {}));
    // A gun that takes no rounds.
    CHECK_FALSE(StartKeepsCostumeRounds(0, false, {}));
}
