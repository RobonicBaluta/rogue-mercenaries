# Three and four players · Playtest sheet

Use the [submitted workshop](three-and-four-player-experience.json) and [original trio observations](group-balance.md) together with this sheet. Test both a host and a guest at each size. The right column records the scope of the build. A workshop choice describes the intended result. It does not certify that the current build has it.

For 0.4.0i, install the full tester build through Rogue Launcher on every PC. The earlier standalone DLL from `9d6c196d` lacks the final group changes. Do not mix builds.

All 94 choices are mapped below. Each one needs an in-game check. Reconnecting requires the original host and a valid checkpoint. There is no live replacement for a disconnected player.

## What to check first

1. Start a trial with three people. Leave P4 available until countdown. Have P4 join and leave before countdown. Check whether P1–P3 can still ready up. Press Back once as P3 to check the remaining seats, then cancel. Confirm a boss start says NO POST.
2. Repeat as four. Hold RB or Shift while selecting Quick Join to prefer an open 3/4 room. Press A after five seconds to widen the search.
3. Put Josh in different seats. Call for Backup twice in one fight. Check for one Sheva and one Jill on each PC. In a trio look for Sheva in the vacant player slot. The host moves Jill separately and controls both fighters in a four-player group. Turn Josh in place and run behind cover. Check that the helpers move on their own and stop firing through cover. Let them fight while everyone holds fire and compare the host’s logged enemy HP drops with the kills and damage credited to the callers. Check that the third call keeps its charge.
4. Trigger two hourglasses close together. Record who gets the active card, the next card, the last assist and the odd coin. Alternate boss hits between two seats with a third firing in between.
5. Claim two chests as the same guest. Expect two public notices and private loot. Close a 2,000 Naira bounty vote with P3 last and all wallets full. Check 668, 666 and 666 for three, or 500 each for four.
6. Give money to P3 or P4. Compare all balances. Submit simultaneous ballots, including 2–2. Test unanimous rematch, then decline from a single guest.

If a load is slow, check whether the host sees the missing player before the retry. If the second load sticks, only P1 acts. Trios see who is deciding and time left. Squads see the highlight and timeout result as well.

Check the same arena, weapons and Ascension at both sizes. Save adapter.log on each PC after the run. The server and Discord bot have not been deployed as part of this local build.

## Automated evidence

The Win32 and x64 suites each passed all 40 CTest entries. The Win32 stack report found no frames above 16,384 bytes. The local service suite passed 143 tests with the original trio logs as a test input. The following tests exercise the game rules independently of the Steam session.

| What to compare in game | Automated checks |
| --- | --- |
| Trio and squad budgets, live caps, fewer enemies assigned to a seat before tie rotation | [Co-op scaling](../../tests/test_coop.cpp) and [spawn rotation](../../tests/test_director.cpp). The [workshop comparison](group-balance.md) has the Estate Hall numbers. |
| No displaced player when both backup fighters are present, including calls from a guest | [Backup slots, movement, firing and receipts](../../tests/test_online_specials.cpp) and [per-seat panels](../../tests/test_own_hud.cpp). Check guest movement, shots and damage in game. |
| No stale P4 blocking the trio, and the same roster before and after a hold | [Lobby seats](../../tests/test_online_lobby_input.cpp), [group startup and shop](../../tests/test_four_players.cpp) and [retry choice](../../tests/test_online_stuck.cpp). |
| Stake and actual debit match, including a late P3 ballot. Only the owner sees delivery. | [Bounty vote](../../tests/test_online_stop_fights.cpp), [chest receipts](../../tests/test_online_chest_guns.cpp) and [crate locations](../../tests/test_online_supply.cpp). Relay tests cover all 16,641 combinations of empty, standing and taking locations for the other two guests. |
| Count only eligible alternating hits and valid assists | [Mission scoring](../../tests/test_pair_cards.cpp) and [online mission state](../../tests/test_online_bonus.cpp). Disabling Duo Burst scoring made the new hit-count assertions fail. |

## Draw comparison

The original workshop probe used seeds 1–20,000 at stage 1 of 4, every relevant weapon condition met and 100 enemies available. The comparison uses the same inputs with the new mission pool. Numbers describe draws and give no evidence of how quickly people finish a card.

| First ordinary card | Pair | Trio | Squad |
| --- | ---: | ---: | ---: |
| Tag Team before | 8.665% | 33.855% | 33.855% |
| Tag Team now | 8.665% | 11.665% | 11.665% |
| Relay | — | 10.955% | 10.955% |
| Shared Takedowns | — | 11.235% | 11.235% |

Duo Burst took 6,771 of 20,000 first boss draws for each group size. The 16-enemy Caves example drew no Tag Team cards. At 11 enemies, every draw lasted at most 40 seconds. Tag Team still requires four assists in 60 seconds. In the new pool it needs at least 20 remaining enemies for a trio or 24 for a squad. These thresholds are tuning choices for this build.

The primary Monarch Room bar has 32,767 HP. The intended gun factors there are 32,767 / 40,950 for a trio and 32,767 / 50,700 for a squad. The secondary Nightmare example uses 32,000 / 38,025 independently. Verify actual hits, phase changes and displayed damage on both sides.

## Scope by view

**Changed** marks code included in 0.4.0i. **Partial** describes the implemented scope and its limits. **Existing** relies on the earlier behavior. **Restricted** means that the group mode excludes the encounter. Check the right column before testing.

### Finding a game

| View | Submitted choice | Build scope |
| --- | --- | --- |
| 1. Online co-op home | **3P** Resume first. Show the saved trio above Quick Join. Starting fresh takes one more step<br>**4P** Resume first. Show the saved squad above Quick Join. Starting fresh takes one more step | **Changed** Saved group size and local seat on Continue. |
| 2. Host setup | **3P** Keep open seats. Keep the four-seat room. Friends can join as P4 until the countdown<br>**4P** Keep open seats. Keep the four-seat room. All four spots stay available as players arrive | Existing. Verify with both groups. |
| 3. Quick Join | **3P** First compatible host. Prefer low ping and a free seat. You might join a smaller room<br>**4P** Match the group size. Look for 3 players first. Offer a wider search after a short wait | **Changed** Free-seat filtering, ping preference and opt-in fourth-seat search. |
| 4. Browse Hosts | Room list. Lead with seats and ping. Inspect a row for individual loadouts | **Changed** Count and capacity on the list. Tab or RS steps through published player kits. |
| 5. Steam invites and Discord | Live seat count. Show available seats, version and join status. Remove the join action during countdown | **Partial** The client sends occupancy. Live Discord counts require both the updated bot and the lobby service. The earlier service only knows pair-sized displays. |
| 6. Compatibility and missing content | **3P** One blocking notice. Name the first problem and how to fix it. Other problems wait in line<br>**4P** Per-seat check. Check each install and mark missing optional content separately. It adds a screen | **Changed** File mismatch, missing outfit and optional Bingo data on existing seat cards. No separate compatibility screen. |
| 7. Daily, Bingo and map packs | **3P** Show availability. Show each mode with its 3P requirement and the reason it is locked. The list is longer<br>**4P** Show availability. Show each mode with its 4P requirement and the reason it is locked. The list is longer | **Changed** Group limitations on Host and Daily. Optional pack play remains restricted. |

### Personal loadout

| View | Submitted choice | Build scope |
| --- | --- | --- |
| 8. Profile, player name and first run | Short local checklist. Show public name, version and privacy setting once, before readiness. Adds a first-run step | **Changed** Check identity, version and Discord visibility at first Ready. |
| 9. Outfit, gun finish and crate inspection | **3P** Compare looks. Show each equipped look beside its owner. Details require selecting a portrait<br>**4P** Single player inspection. Cycle the selected seat and show gear, finish and pose together. Comparing two friends takes another press | **Changed** Cycle the existing cards for individual kits, finishes and poses. Compare the trio on its own row. |
| 10. Communication wheel and pings | Temporary ping. Mark one target for a few seconds. Limit each seat to one active ping. It may fade before a teammate looks | **Changed** Standing players hold Tab or RS and press Up to mark the camera target. The drone signal and expiry apply. |
| 11. Online Check and test guide | **3P** One task on demand. Briefly show the next local check. More detail stays under Pause<br>**4P** Pause checklist. Show role-specific checks together. You must open Pause to read them | **Changed** A trio gets one check while holding Tab or RS. A squad gets a role checklist under Run. |

### Ready room

| View | Submitted choice | Build scope |
| --- | --- | --- |
| 12. Ready room | **3P** Four across. Keep four cards in one row. P4 stays open for invites<br>**4P** Four across. Keep four cards in one row. Long player names may need scrolling | **Changed** Keep the existing row and attach checks to the occupied native slots. |
| 13. Arena, length and difficulty | Shared rule strip. Keep everyone visible beneath the map and rules. Details take an extra press | Existing. Verify with both groups. |
| 14. Character and outfit | **3P** Portrait lineup. Preview all 3 costumes at once. Outfit names are abbreviated<br>**4P** Portrait lineup. Preview all 4 costumes at once. Outfit names are abbreviated | Existing. Verify with both groups. |
| 15. Perks and starting weapons | Cards by player. Put one defining perk under each face. Press again to inspect the full kit | **Changed** One perk on the portrait. Cycle the players for full kits. |
| 16. Countdown and a vacant P2 | Status per seat. Replace ready marks with the reason for a hold. Everyone stays visible | **Changed** Distinguish a missing P2 and incompatible occupants. Ignore stale Steam records. |
| 17. Leave lobby and host controls | Explain the effect. Keep a confirmation that names the affected seat and who stays | **Changed** The leave prompt identifies the departing seat and occupants. Group removal remains unavailable. |
| 18. Map loading and connection check | Portrait strip. Keep the map large and put a short state below each portrait | **Changed** Loading shows cached portraits and their last known readiness. |
| 19. Mode readiness and host test tools | Persistent rule badges. Show mode, start point and ranking consequence beside the ready button. Less room for the map | **Changed** The first lobby chip and rule strip show the start, mode and ranking consequence. A test start cannot advertise a ranked run. |
| 20. Josh’s Call for Backup | Allow Call for Backup in both group sizes. Limit helpers to one Sheva and one Jill, with six seats maximum. | **Changed** A trio uses the fourth player slot for Sheva. The host runs the extra fighters. Test movement, damage, refusal and refund. |

### Inside the arena

| View | Submitted choice | Build scope |
| --- | --- | --- |
| 21. Teammate health | **3P** Stack by seat. Keep 2 teammate faces, names, health and DOWN in a fixed order. The stack grows upward<br>**4P** Stack by seat. Keep 3 teammate faces, names, health and DOWN in a fixed order. The stack grows upward | **Changed** Stack the current partner panel by run seat. Check public names, health and missing copies. |
| 22. Personal HUD and large text | Always show the kit. Keep the weapon and skill line visible with the squad. Long names need an abbreviation | Existing. Verify with both groups. |
| 23. Score, time and chain | Separate counters. Tie the chain timer to the score. The objective stays in a second line | Existing. Verify with both groups. |
| 24. Enemy tags and danger cues | Prioritise danger. Leave boss actions and rescue prompts above the action. Fade allied damage first | Existing. Verify with both groups. |
| 25. Pickups and item prompts | Reserve the centre. Move lower-priority toasts aside for a nearby item. Long item descriptions wait for Inspect | Existing. Verify with both groups. |
| 26. Live inventory and trading | Quick recipient strip. Show recipients beside your item. Combining and dropping move to a second action | **Partial** In inventory hold Tab or RS. Left and Right select a recipient, Up changes ammo and Down offers one round. Close inventory to settle. Guns stay with their owner. Sharing closes for the last five enemies. |
| 27. Keys, chests and loot delivery | **3P** Name the owner. Send one short claim notice to everyone. Only P3 sees the full delivery and retry controls<br>**4P** Name the owner. Send one short claim notice to everyone. Only P4 sees the full delivery and retry controls | **Changed** Everyone sees the claimant. Only the owner receives delivery and retry data. |
| 28. Supply Line and personal crates | Owner at the crate. Show the seat on each nearby crate and a take timer above your own. Distant players see less | **Changed** Seat labels on nearby personal crates within 30 metres, a timer on yours and distinct locations for all four. |
| 29. Skills, specials and heals | Status by teammate. Show cooldowns beside every partner. There is more detail to read | **Changed** The partner rows include skill status. Check move cooldowns in Run. |
| 30. Taunts, voices and callouts | One active callout. Show a seat and a short message. Help takes priority over an emote. Other calls wait | **Changed** Help interrupts queued emotes. Confirm that each call names the correct seat. |
| 31. Fallen players and drone view | Keep the seat. Keep DOWN and Drone View in the same slot. The card stays until revival | **Changed** Keep the same row for a fallen or observing teammate. |
| 32. Spectator camera and bomb | Target and timer. Keep the followed seat and bomb state together. The timer takes a small corner | Existing. Verify with both groups. |
| 33. Signal Flare hold and crate | At the flare. Label the ring and the shared crate where they appear. Offscreen players have to follow the marker | Existing. Verify with both groups. |
| 34. El Gigante climb and support | Name the climber. Mark the climber and give the rest of the team a cover prompt. Hide duplicate climb requests | **Restricted** Project Bingo is unavailable in groups under choice 7. A trio or squad never receives the Giant climb prompt. The pair keeps its original prompt. |
| 35. Nemesis lock and supply case | Name the target. Show the targeted seat to the group throughout the lock. Include the case state | Existing. Verify with both groups. |
| 36. Personal style challenges | My card only. Keep your letter, challenge and time near your own score. See other players’ results at the end | Existing. Verify with both groups. |

### Battle pacing

| View | Submitted choice | Build scope |
| --- | --- | --- |
| 37. Enemies per arena | **3P** Current budget. Keep 50 enemies, 2.5× solo. Fewer kills per person than in a pair<br>**4P** Current budget. Keep 60 enemies, 3× solo. Fewer kills per person than in a pair | Existing. Verify with both groups. |
| 38. Crowd size and refill | **3P** Keep the current ceiling. Keep 11 simultaneous enemies in an opening Estate Hall. Measure the gaps between waves first<br>**4P** Keep the current ceiling. Keep 12 simultaneous enemies in an opening Estate Hall. Measure the gaps between waves first | Existing. Verify with both groups. |
| 39. Boss health and phase limits | Cap each health bar. Keep current engine limits. Easier to read, but larger groups can finish some bosses early | Existing. Verify with both groups. |
| 40. Damage and difficulty | Use Ascension. Let the host choose tougher fights. Compare another group on the same setting | Existing. Verify with both groups. |
| 41. Fallback for a capped boss bar | **3P** Compensate damage. If you keep one capped bar, test about 80% weapon damage against that boss only. Display the adjusted damage. Recheck secondary bosses separately<br>**4P** Compensate damage. If you keep one capped bar, test about 65% weapon damage against that boss only. Display the adjusted damage. Recheck secondary bosses separately | **Changed** Adjust only group weapon damage on the primary and secondary capped boss bars. |
| 42. FPV blast recharge | **3P** Keep the existing delay. Keep 45 seconds per drone. Show the remaining seconds to the pilot<br>**4P** Keep the existing delay. Keep 60 seconds per drone. Show the remaining seconds to the pilot | Existing. Verify with both groups. |
| 43. Who gets the next enemy? | Rotate tied seats. Keep the lightest pressure first. On ties, share the next assignment in seat order. Players may still shoot across lanes | Existing. Verify with both groups. |
| 44. Finding the last enemies | Delayed marker. If no one damages a remaining enemy for 8 seconds, point everyone to it. This can send the whole group after one enemy | **Changed** Track the last two enemies separately. A hit resets only its target’s eight-second timer. |

### Missions and contracts

| View | Submitted choice | Build scope |
| --- | --- | --- |
| 45. Hourglass pickup and queue | Current and next. Keep a small queued label with the picker under the active mission. Two lines stay visible | **Changed** Identify picker and queue on the live card. |
| 46. Co-op mission variety | **3P** Bring back team variety. Prototype a relay and shared takedowns using any two of three standing players. More rules to learn<br>**4P** Bring back team variety. Prototype a relay and shared takedowns using any two of four standing players. More rules to learn | **Changed** Relay and Shared Takedowns use standing seats in groups. |
| 47. Kill and skill objectives | Preserve skill targets. Keep the stage-based counts for headshots, elements, melee, stunts and weapon variety. Fast groups can clear early | Existing. Verify with both groups. |
| 48. Tag Team credit | Show the last assist. Keep 4 in 60 seconds and briefly name the helper and finisher. It adds a small pop-up | **Changed** Helper and finisher in the group notice. |
| 49. Late mission and expiry | Filter late draws. Offer a shorter task when the remaining crowd is too small. Players may see less variety near the end | **Changed** Reject late Tag Team and prefer short cards at low remaining counts. |
| 50. Boss missions | Add a duo burst. Prototype five alternating hits by any two players in 25 seconds. Fast fire needs clear feedback | **Changed** Duo Burst scores the best alternating pair independently of other shooters. |
| 51. Mission reward and wallet | Keep the shared pot. Split the full pot across all seats and show who got the rounding coin. Each seat receives less than a pair | **Changed** Group share and rounding seat on the result. |
| 52. Bounty contract and failure | Shared contract card. Keep current group requirements. Show the total stake and your share before the vote | **Changed** See the team stake and your debit before voting. P1 covers indivisible Naira on a group stop. |
| 53. Personal conditions on a team task | Name the picker. Put a protection label beside the picker and keep their seat on the mission until it ends. This takes an extra line | **Changed** Picker identity on cards with personal conditions. |
| 54. Missed mission and next arena | Show the cause. Show a brief reason at the miss and retain the modifier on the route screen. Another pop-up in combat | **Changed** A missed challenge that makes the next arena harder stays on the route screen. |
| 55. Melee bounty target | Keep 18. Keep the target and payout. More players can help, though ranged finishes still consume the budget | Existing. Verify with both groups. |
| 56. Flawless bounty risk | **3P** No mistakes. Keep a single hit fatal to the contract. Show all 3 health states and retain the high risk<br>**4P** No mistakes. Keep a single hit fatal to the contract. Show all 4 health states and retain the high risk | **Changed** Compare every seat’s health on the no-hit contract card. One hit still breaks the contract. |

### Pause and rescue

| View | Submitted choice | Build scope |
| --- | --- | --- |
| 57. Pause menu and ping | Live squad table. Show health, seat and ping beside the menu. Fewer actions fit at once | **Changed** Health and last known ping estimates in Run under Move Me. No continuous ping sampling. |
| 58. This arena, guns, curses and moves | **3P** Tabs with a team strip. Keep your current tab when switching among 3 players. Small labels take less space<br>**4P** Tabs with a team strip. Keep your current tab when switching among 4 players. Small labels take less space | **Changed** In Run, hold Tab or RS with Left or Right to move through tabs. Tap to change players and retain the active tab. |
| 59. Sound, controls and HUD settings | Local settings first. Show sound, input and HUD scale. Label locked run rules in a separate tab | **Changed** Run shows the local volume, input and partner HUD scale separately from host rules. Use the existing settings controls for edits. |
| 60. Move Me and stuck arena | Two explicit actions. Separate Move Me from End This Arena and name who requested each action. Takes more room | **Changed** Identify the local seat for Move Me and retain separate End This Arena. |
| 61. Save and Leave, end or abandon | Show each answer. Name the initiator and every response. Show the effect on the save before confirmation | **Changed** Show initiating seat, accepted votes and veto on existing group requests. |
| 62. Startup retry and slow connections | Only show blockers. Name the one seat still loading. Keep retries with the host. Fewer diagnostics | **Changed** The host sees the first missing character or missing readiness reply after three seconds. |
| 63. Lost guest and reserved seat | Keep the missing seat. Show a reserved portrait and next rejoin point. That player stays visible while absent | **Partial** Missing native actors keep their row. A terminated connection requires the original party to resume together from the saved checkpoint. |
| 64. Arena won’t start after retry | **3P** Host picks privately. Show the host every legal action. Guests see who is choosing and the time left<br>**4P** Mirror the choice. Guests can follow the highlighted option and see what happens if time runs out. Only the host can act | **Changed** Trio guests see the host and time. Squad guests also see the highlight and timeout action. |

### Clear and rewards

| View | Submitted choice | Build scope |
| --- | --- | --- |
| 65. Clear pose and tally timing | Shared curtain. Wait for the final pose with a short timeout. Everyone sees the score together but a slow client can delay it | **Changed** Wait for group pose replies up to a bounded timeout. |
| 66. Stage clear and failure | All contributions. Show kills, assists and revives by seat. It risks looking like a competition | **Changed** Cycle kills, assists, downs and rescues received on clear or wipe. A recovery is credited to the player saved. |
| 67. Naira split and bonus breakdown | Receipt first. Show your share, modifiers and net change. The team split is one press away | **Changed** Your arena Naira includes the mission share. Tap Tab or RS for the split. Compare everyone’s wallet separately after shopping. |
| 68. Personal reward picks | Full personal draft. Keep three large options with the other seats in a narrow strip. Inspect a player to see what they chose | **Changed** Inspect completed choices and delivery state on the existing results view. Pending choices require an answer from the host. |
| 69. Refine, replace and confirm | Before and after. Show rarity in words and colour, every trait and the effect of replacing the current gun. It fills the screen | Existing. Verify with both groups. |
| 70. Elements and bonus reveals | One reveal at a time. Give your own element its full animation, with the team in the footer. Teammates see the result afterwards | Existing. Verify with both groups. |
| 71. Full bag and pending delivery | Receipt with destination. Keep the owner and pending item on screen. Offer Organize or Retry only where safe | **Changed** The receipt identifies the owner and pending item. Wait for the authoritative delivery or overflow settlement. Retry is unavailable during an unresolved grant. |

### Shop and storage

| View | Submitted choice | Build scope |
| --- | --- | --- |
| 72. Shop and restock | Wide personal shop. Keep the offer list wide. See team readiness in the footer and full wallets under Give | **Changed** Existing offer list with busy status and balances under Give. |
| 73. Upgrades, skills and healing | Show the change. List current and resulting values with disabled rows explained. You see fewer items at a time | Existing. Verify with both groups. |
| 74. Give 1,000 Naira | Recipient cards. Choose by portrait and verify the resulting balance. Wide amounts may need rounding in the preview | **Changed** Recipient portrait and before/after amounts. |
| 75. Organize, combine and sell | Two inventories. Keep source and destination visible. Show the selected item’s stack limit and a separate sell action | Existing. Verify with both groups. |
| 76. Shared box and competing claims | One 24-slot grid. Keep all slots on one page. Show the seat that took an item beside its old slot. Smaller pictures | **Changed** The host records the previous slot only after delivery. Inspect a player to check which box slots they took. |
| 77. Ready to travel | Small waiting strip. Keep the shop interactive and show how many seats are busy. Inspect gives names | **Changed** Busy count and seat list on the shop exit action. |

### Route and stops

| View | Submitted choice | Build scope |
| --- | --- | --- |
| 78. Route map and map history | Map postcards. Show three destination pictures with risk labels. Inspect for curse and reward details | Existing. Verify with both groups. |
| 79. Route vote and tie reveal | Markers on destinations. Mark each seat on its choice. Outline every tied leader until the draw ends | **Changed** Per-seat markers, tied outlines and simultaneous votes on the map. |
| 80. Question mark event and group costs | Choice cards. Show prices, required items and likely results on the event itself. Personal shortfalls appear on selection | **Changed** Show the team cost and individual contribution on affordable choices. Item shortages still need a live check. |
| 81. Stop vote, chance and outcome | Shared reveal first. Show the winning option and one common outcome. Then let each player resolve their reward | Existing. Verify with both groups. |
| 82. Loan and repayment | Personal ledger. Show the same contract to each player with their own balance. The group sees a debt badge | Existing. Verify with both groups. |
| 83. Map change and checkpoint | Map first. Show the next arena above a compact save counter. Exact delays are in Details | Existing. Verify with both groups. |
| 84. A voter drops before travel | Lock accepted votes. Keep any vote the host already accepted. Show an absent player without a ballot as an abstention when the clock expires | **Partial** After a lost connection, the host replays accepted ballots at the same fork, arena, stop count and matching loadouts. Empty ballots appear as abstentions in the interruption summary. A disconnected player must rejoin to travel. |

### Finish and return

| View | Submitted choice | Build scope |
| --- | --- | --- |
| 85. Run complete and wipe | Team score first. Lead with the shared grade. Show your personal Credits and any missing rewards below | Existing. Verify with both groups. |
| 86. Run history and contribution | Route timeline. Keep stops between battles. Open a stage for individual damage, assists, downs and mission credit | **Changed** Step through saved arena contributions and intervening stops with Tab or RS and Up or Down. |
| 87. Achievements, stats and wardrobe | Personal recap. Show your rewards now, with a shortcut to preview an unlock. It can delay the next invitation | Existing. Verify with both groups. |
| 88. Leaderboards and profile names | Team portraits. Use a size filter and one portrait per player. Long handles scroll on focus | **Partial** Online 3P and 4P filters, independently posted teammates and portraits. Live results require the group board migration and submit handler. |
| 89. Again Together and returning to menus | One rematch vote. Launch again only with unanimous agreement. One refusal returns everyone to the online menu | **Changed** The host confirms a unanimous vote before relaunching the group. |
| 90. Continue, rejoin and abandon save | Exact seat checklist. Show each saved player against the current seat. Preserve gear and wallet checks and explain a mismatch | **Changed** Continue lists the checkpoint and saved seat kits. Rejoin in order and compare missing or mismatched cards with the save. |
| 91. Host loss and recovery choice | Explain and retry. State the cause, last safe checkpoint and who must host. Keep Abandon behind a separate confirmation | **Changed** Continue identifies the host, checkpoint and stop reason. Use the existing search retry. Abandon remains a separate confirmation. |
| 92. Your Online Run and Tests | Short per-view questions. Ask individually about the screens that player used. Allow Skip and keep the full Tests list available | **Changed** The local recorded visits choose group prompts for Your Online Run. Use Skip or return to Tests later. |
| 93. Log consent and reporting | Private receipt. Show your own code, group size, seat and copy action. Other players can leave immediately | Existing. Verify with both groups. |
| 94. Team wipe and retry | Team breakdown. Show the point of failure and a separate personal receipt. Label a fresh retry and only show Continue for a valid save | **Changed** A wipe shows the arena, personal receipt and team results. Again starts fresh. Continue requires a saved checkpoint. |
