// Which rounds the build's-own-weapons pass takes away (mod.cpp DriveOnlyBuildWeapons). A build that plays only its own guns
// (HUNK's Fourth Survivor: an MP5 and 90 rounds) starts in a costume that holds another gun (S.T.A.R.S. Chris's SIG 556);
// that gun goes, and its rounds went with it. The SIG 556 takes the MP5's rounds (0x0202, the machine gun and SMG ammo), so
// HUNK lost his at every arena (a tester's report, 2026-12-01: "la munición de la metralleta desaparece al iniciar la
// siguiente arena"; the Deck's 2026-11-30 19:59 run: his 90 went 0.15 s after they came, the 35 he picked up at arena 2's
// start): rounds a kept gun takes, and the build's own starting items, now stay. The costume's own stack of them goes at
// the start instead (StripToPistol), so the build starts with its own count.
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace rmre5 {

// `id`: a record's item; `isAmmo`: it is a kind of rounds; `tester`: the tester's gun is kept alone (every other kind of
// rounds goes); `costumeAmmo`: the rounds of the costume's gun, the one that goes (0: none); `kept`: the rounds of the guns
// that stay and the build's own starting items. Weapons are not decided here.
inline bool BuildPassRemovesAmmo(std::uint32_t id, bool isAmmo, bool tester, std::uint32_t costumeAmmo,
                                 const std::vector<std::uint32_t>& kept) {
    if (std::find(kept.begin(), kept.end(), id) != kept.end()) return false;
    return tester ? isAmmo : costumeAmmo != 0 && id == costumeAmmo;
}

}  // namespace rmre5
