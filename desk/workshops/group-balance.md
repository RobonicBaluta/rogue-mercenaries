# Three and four players · Balance notes

**Test the new spawn rotation first.** Keep enemy counts and damage steady while checking whether P3 and P4 get enough action. The baseline is one 0.4.0h trio run. Four-player results are simulations.

## What happened on three PCs

All three logs agreed on S+, 64,968 points and 429 Credits each. The four stages included a non-combat stop in the third slot. Both ordinary arenas sent 50 enemies.

The host saw four cards at 14:05:44.358 and logged `match setup for 3 players` at 14:06:08.897. Each PC logged `RUN COMPLETE, 4 of 4 arenas` at 14:13:45.145, 14:13:53.117 and 14:13:55.039 respectively. Use each PC’s own clock for elapsed times.

The host logged 13 held messages at 14:09:04.986. All three PCs later reached the same results. The separate `25 s without the menus` warnings appeared at 14:14:14.882, 14:14:22.710 and 14:14:24.624 while the run survey was already up. In a new build, leave that survey open for 30 seconds and check for a clean return with no warning.

| Arena | Start to clear | Mean alive / cap | Longest spawn gap | Last spawn to clear |
| --- | ---: | ---: | ---: | ---: |
| Estate Hall | 82 s | 6.92 / 11 | 10.2 s | 16.1 s |
| Caves | 108 s | 7.95 / 14 | 8.6 s | 37.4 s |

Both opened after three seconds. Neither emptied while more enemies were due. Estate Hall spent 10.3 seconds with three or fewer enemies before its last spawn. In Caves, over a third of the fight came after the last spawn. Try highlighting isolated survivors earlier.

| Host log | P1 | P2 | P3 | Unattributed |
| --- | ---: | ---: | ---: | ---: |
| Estate Hall | 11 | 35 | 3 | 1 |
| Caves | 6 | 38 | 4 | 2 |
| Total kills | 17 | 73 | 7 | 3 |

P2 scored 73 of the 100 kills. P3 still delivered both mission finishes. Kill counts alone cannot tell us where enemies appeared or whom they attacked.

## What the spawn change does

The director favours the player with the fewest assigned enemies. Ties could repeatedly favour P1 and P2. The new tie-break rotates through standing players. The table counts where enemies were placed. Players can still move between lanes or shoot each other’s targets.

| Estate Hall | Enemies / cap | Assignments before | With rotation | Mean alive in both tests |
| --- | ---: | --- | --- | ---: |
| Pair | 40 / 9 | 20 / 20 | 20 / 20 | 7.58 |
| Trio | 50 / 11 | 24 / 23 / 3 | 17 / 17 / 16 | 1.32 |
| Four | 60 / 12 | 27 / 27 / 3 / 3 | 15 / 15 / 15 / 15 | 1.03 |

The test scheduled one kill per seat every 4.5 seconds, staggered against the oldest enemy. Positions stayed fixed across seeds 1–12 at 60 updates per second. Regular kills repeatedly restarted the 1.5-second wait for retiring network IDs. The live trio sustained much higher pressure. Removing the wait raised simulated means to 9.90 and 10.90 for three and four. Keep it until network safety is verified.

## Boss health

The Mining Area nightmare lasted 33.2 seconds from spawn, with 25,200 and 15,120 HP. Four players would face 31,200 and 18,720.

Of seven normal boss starts, **one** exceeded the 32,767 primary HP limit for three players and **five** for four. Monarch Room requests 40,950 and 50,700 respectively. Both bars cap at 32,767. The four-player nightmare second bar caps at 32,000 of 38,025.

**Check damage before adding phases.** In 0.4.0h, `OnlineHostOutgoing` in `mod.cpp` sets only the perk flag. Reproducing those flags in a host simulation gave 100% damage before perks in Monarch Room. Setting `target_is_boss` activated the cap adjustment in `core/runs/combat.cpp`, giving 80.0% for three and 64.6% for four. Verify both bars live, especially the second bar’s lower limit.

## Missions and wallets

P3 queued a second hourglass during Ghost. The host logged Ghost at 14:06:28.111 and its success 36.7 seconds later. Mixed Arsenal began at 14:07:07.315 after a 2.5-second gap and took 15.4 seconds.

Each paid **1,600 team Naira** in the first arena. Each later stage adds 400 to the team payout per completed mission. The simulated splits assume the last seat earned the finishing kill and any remainder.

| Pair | Trio | Four |
| --- | --- | --- |
| 800 / 800 | 533 / 533 / 534 | 400 each |

Every success adds 10% of score par. The next reward improves one rarity tier per seat once per arena. A miss adds 15% to the next enemy count once. An unfinished card at clear costs nothing.

With all conditions met, pairs have 20 ordinary cards and larger groups have 17. Tag Team occupies the entire group co-op draw. It appeared first in 8.7% of pair draws and 33.9% of group draws over 20,000 seeds per size. Try a relay involving any two standing players.

In Caves, Tag Team started with 16 kills left. Four assists required a quarter of those kills. Wound an enemy, then let a teammate finish it. The arena cleared after 48.6 of 60 seconds with no award or miss recorded. The logs do not establish how many assists counted.

The team deposits 2,000 for a bounty. Split 8,000 for 18 melee kills or 12,000 for an untouched clear. Each player gets an Epic or Legendary pick respectively. Any player taking a hit loses the second wager.

## Next playtest

Repeat both maps three times per party size, swapping seats with loadouts fixed. Record placements, first damage taken by each seat, refill gaps, time chasing survivors and disconnects. Compare Mining Area and Monarch Room. For each card, count eligible kills, assists and wallet changes. Check whether each player can buy an upgrade before testing a payout floor.

**Sources** · `Director::PickSeat`, `configs/missions.json` and local reports in `build/group-workshop`. Compare `combat/pressure-0.4.0h.csv` and `combat/pressure.csv` at stage 716 with the 1.5-second wait. See also `combat/bosses.csv`, `combat/observed.json` and `missions/README.md`.
