# One Short run each way

Use the same two players, builds, difficulty, characters and opening map. Public Assembly is the automated test's opener. Keep your own character when you swap hosts. Use separate wallets, start at arena 1 and take ordinary routes so both players get a shop. Leave a bag slot free for your reward.

| Run | Host (P1) | Guest (P2) | Who gives 1,000 |
|---|---|---|---|
| A | First player | Second player | First player |
| B | Second player | First player | First player, now the guest |

1. **Clear arena 1.** Choose different reward slots. Check your own card against what reaches your bag or wallet. Give 1,000 once. Before buying anything, compare both screens. The giver loses 1,000, the other player gains 1,000 and sees one notice. Write down each balance before travelling.
2. **Save in arena 2.** Spend a few rounds. Stay standing for about 20 seconds, then both agree to SAVE AND LEAVE when the card shows arena 2. Use CONTINUE ONLINE RUN with the same host. The fight starts over on both PCs. Check your saved health, remaining ammo and wallet. The untouched bonus is gone. Nothing from arena 1 should pay twice.
3. **Clear arena 2.** Have the same giver pick first and send 1,000 while the recipient is still picking. The recipient should see one fresh notice when the shop opens. Allow for the reward itself when comparing balances. Skip GIVE in arena 3 and check that the notice stays gone.
4. **Reach arena 4.** Both PCs should show the same moving boss. Compare its health after a hit. Finish the run and compare the result. Then swap hosts for run B. Each run can roll different cards and a different boss.

If anything differs, send both logs with the run letter, arena and the first unexpected number or missing item. The local log is at `%LOCALAPPDATA%\RogueMercenaries\logs\adapter.log`.

## Reading the pair of logs

| Check | Host | Guest |
|---|---|---|
| Reward | `online pair:` with `host P1 reward=` and `host P2 reward=` | Compare `guest P2 reward=` with the host's P2 for that epoch and arena. These are card titles. Check the actual inventory separately. |
| Wallets | `host view=P2` with epoch, revision, P1, P2 and gifts | Find `guest view=P2` for the same epoch and revision. Both balances and the recipient's count should match. A guest may skip earlier revisions. |
| GIVE | `online shop: seat=` records the transfer | Whichever PC receives it logs `the partner gave 1000 Naira here` once. The count restarts on a new connection. |
| Restart | `fight: online:` with `arena 2 kept as it goes` | Check the same marker for the guest's own health and bag, then the agreed save on both. |
| Boss | `online boss: host spawned` | `online boss: guest sees the boss moving` followed by the same run outcome. |

## Evidence before this build

The 30 December Short logs BXB5 and ZKYC show the same offer accepted at 14:06:10 and 12:06:10 on their respective clocks. At 14:06:22 the host recorded the guest giving 1,000. Popokarimu spawned at 14:12:19 and the guest saw it moving at 12:12:20. Both finished 4/4 with 52,642 points and 379 Credits. The old startup line had incorrectly ruled out boss arenas. The SAVE AND LEAVE at 09:54:03 and 14:54:03 in 3F4U and TYXN was a Marathon. The two Short runs above still need a live pair.

The [next online workshop](next-online.json) put this comparison first. The additional co-op features wait for the results.
