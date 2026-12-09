// The build's own weapons (mod.cpp DriveOnlyBuildWeapons, SkinBuild::only_build_weapons): when the pass runs, which guns it
// keeps and which rounds it takes away.
//
// When: a skin's own guns are its start (the user, 2026-11-30, on Business Sheva: "she should only start with the SMG"), so
// the pass runs at the run's first match only; later arenas carry what the run holds, guns bought or won included (until
// 2026-12-01 the pass took those away at every arena, though the shop sold them). The tester's kit stays alone at every match.
//
// Which guns: the build's own, a gun of the run's that restocks (HUNK's rocket launcher) and the run's other guns (a supply
// perk's VZ61 on Tribal Sheva), but not the loadout's gun: the costume's gun in the hands, or the rolled pistol, goes unless
// it is one of the build's own (Fairy Tale Sheva's costume holds her very M3).
//
// Which rounds: HUNK's Fourth Survivor (an MP5 and 90 rounds) starts in S.T.A.R.S. Chris's costume, whose SIG 556 goes, and
// its rounds went with it. The SIG 556 takes the MP5's rounds (0x0202, the machine gun and SMG ammo), so HUNK lost his at
// every arena (a tester's report, 2026-12-01: "la munición de la metralleta desaparece al iniciar la siguiente arena"; the
// Deck's 2026-11-30 19:59 run: his 90 went 0.15 s after they came, the 35 he picked up at arena 2's start): rounds a kept
// gun takes, and the build's own starting items, now stay. The costume's own stack of them goes at the start instead
// (StripToPistol), so the build starts with its own count.
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace rmre5 {

// `tester`: the run's character is the tester (its kit alone, always); `generation`: this match's; `startGeneration`: the
// run's first match's (-1: none seen, as after a resume).
inline bool BuildPassRuns(bool tester, int generation, int startGeneration) {
    return tester || (startGeneration >= 0 && generation == startGeneration);
}

// A gun of the run's (`base`) kept beside the build's own: all but the loadout's (`loadoutGun`), unless it is the build's.
inline bool BuildPassKeepsRunGun(std::string_view base, std::string_view loadoutGun, const std::vector<std::string>& buildGuns) {
    if (std::find(buildGuns.begin(), buildGuns.end(), base) != buildGuns.end()) return true;
    return base != loadoutGun;
}

// The start's hands (StripToPistol): whether the run's own gun (its pistol, or the build's handgun that is the pistol) takes
// them from the gun the costume holds, which then goes with the rest of the costume's loadout. A skin that asks for a pistol
// in hand (pistol_in_hand) has it whenever the costume holds a long gun. A skin with a gun of its own (MrPatriot's report
// "Character Loadout Problems Found", 2026-12-09) starts with the run's pistol and that gun, never with the borrowed
// costume's: Sherry's Asia had BSAA Jill's MP5 in place of her Px4, Western Gunslinger Chris Safari Chris's M3 beside his
// M29, Defence Force Sheva BSAA Sheva's VZ61 beside her AK-74 (until then the gun in the hands stayed and became the run's
// starting gun). The hands keep a handgun (S.T.A.R.S. Wesker's Samurai Edge for RE4 Wesker, whose build cannot hold his P8),
// the run's own gun and one of the build's (RE6 Chris's SIG 556 is his costume's); a skin without a gun of its own keeps
// its costume's (Sheva's VZ61). The build's own weapons only (only_build_weapons): DriveOnlyBuildWeapons changes them.
// `held`: the gun in the hands (0: none, or the knife); `runGun`: the run's starting gun's item.
inline bool RunGunTakesTheHands(std::uint32_t held, std::uint32_t runGun, bool heldIsHandgun, bool heldIsBuildGun, bool pistolInHand,
                                bool buildHasGun, bool onlyBuildWeapons) {
    if (held == 0 || heldIsHandgun) return false;
    if (pistolInHand) return true;
    return buildHasGun && !onlyBuildWeapons && held != runGun && !heldIsBuildGun;
}

// The costume's own stack of the starting gun's rounds stays at the start (StripToPistol), unless the build starts with its
// own count of them (Darkside Chronicles Leon's "A level 2 M92F, 50 rounds" had BSAA Chris's 50 besides: 100; MrPatriot,
// 2026-12-09) or with its own weapons only. `rounds`: the starting gun's; `buildItems`: the build's starting items' ids.
inline bool StartKeepsCostumeRounds(std::uint32_t rounds, bool onlyBuildWeapons, const std::vector<std::uint32_t>& buildItems) {
    if (rounds == 0 || onlyBuildWeapons) return false;
    return std::find(buildItems.begin(), buildItems.end(), rounds) == buildItems.end();
}

// `id`: a record's item; `isAmmo`: it is a kind of rounds; `tester`: the tester's gun is kept alone (every other kind of
// rounds goes); `costumeAmmo`: the rounds of the costume's gun, the one that goes (0: none); `kept`: the rounds of the guns
// that stay and the build's own starting items. Weapons are not decided here.
inline bool BuildPassRemovesAmmo(std::uint32_t id, bool isAmmo, bool tester, std::uint32_t costumeAmmo,
                                 const std::vector<std::uint32_t>& kept) {
    if (std::find(kept.begin(), kept.end(), id) != kept.end()) return false;
    return tester ? isAmmo : costumeAmmo != 0 && id == costumeAmmo;
}

}  // namespace rmre5
