# Online co-op research

## 0.3.2g combat and HUD

In the paired PC and Deck logs from 0.3.2c, the Deck recorded a 120 HP hit on
network enemy 5 at 09:52:05.134. The host recorded that enemy's death and credited
Sheva at 09:52:05.173. Using the guest's local damage callback for the HUD gave
the two screens different answers. The 0.3.2g host tracks HP actually removed
from each director spawn and publishes personal damage, kills and chains for
both owners. RE5 continues to handle the native hit and enemy reaction.

The 0.3.2g release adds shared chest sites, keys, per-owner item delivery and
credit banking. The current playtest covers five possible starting maps and
three regular arenas. The scope, hardware checks and remaining gameplay
differences are tracked in the [online co-op roadmap](../ROADMAP.md).

## Real bosses online (2026-12-09)

The user's picks on the Online: What's Next workshop: real bosses first (q-bosses), each loading its own stage on both PCs
(N1 "own"); a boss the guest's PC does not see moving within 15 s turns into that arena's champion fight, both logs saying
so. Gate: adapter.json `online_more_enemies` with `campaign_arenas` (public packages leave it off).

What was checked statically:

- **The announcement.** Event 6 (sender `0x007880A0`, receiver `0x0078FD40`) is class-generic: the guest makes the class
  from its DTI id and sets the look byte back (`0x0084DBF0`). The mod refused every class whose vtable slot `+0x1BC` was not
  uEm10's look initializer `0x0085DAE0`, which refused every boss (and the Executioner and Chainsaw Majini of the champion
  fights): the developer boss probe could never have shown its boss on the guest. All eight boss classes keep uEnemy's
  slot, a bare `ret` at `0x00A75400`; they now go with their look as constructed (re5-engine-map.md "Online announcement").
- **The stages.** Every boss stage (103, 304, 108, 308, 309, 511, 508, 506) is a campaign key `online_maps` carries
  (`IsCampaign`, one wire byte), so B10's campaign replay loads it on both PCs with its maps.json preload (the boss class and
  archives; UpdatePreloads), plus the fallback Big Man (uEm13, a Majini kind: uEm10's look initializer).
- **Per boss** (`adapters/re5/src/online_bosses.h`): online are the Uroboros (103: the host releases its brain as solo's
  WakeUroboros), the U-8 (304: its catch-kill turned into a plain attack, TameBossKills), Popokarimu (108: no script of the
  mod's) and Uroboros Mkono (308: the game's fight from its trigger; holds let go, ReleaseBossHolds). None of the four has
  phases. Not yet: Uroboros Aheri (511, solo's fight is DriveAheri's core and slime script), Jill (309, DriveBossTuning),
  Uroboros Wesker (508, tuning and drill holds) and the finale Wesker (506, phases with six classes); their arenas stay
  champion fights by planning (RunControllerOptions::boss_stages), so a Long run fights Mkono at 8 and a Marathon a
  champion at 12.

Needs a two-PC session: the boss on the guest's PC (its look, its moves following the host's), each boss's own fight
through to its death, the death sequences (solo's falls and dives are not run online: the arena ends when the host counts
it), the 15 s fallback, and the route from arena 3 to the boss stage.

## The Next Level (2026-12-10)

The Online: The Next Level workshop's picks (N4 "repair", N5 "press", T5 "ingame", T6 "desk"; bosses "next") and the 9 Dec
tester logs (lobbies 243748783644814, 243750444682252, 243754637611098; SUPER HOT is the user's PC, Grindin their Deck).

- **Jill online.** The host runs DriveBossTuning/DriveBossFlinch on OnlineBossUnit; the guest's hits are known by
  attackerIsPlayer, her targets come from the arena's actors, and the guest sets SetNoRescue on its copy. After a death both
  PCs run solo's fall and flag clearing (DeadBoss). Aheri, Uroboros Wesker and Wesker stay champion fights (reasons in
  online_bosses.h kBosses), so a Long run's arena 8 is Mkono or Jill and a Marathon's 12 a champion.
- **The lobby the mod reads.** online_sessions::CurrentLobby read the lobby id at +0x131E8 of the game's network facade
  ([0x01249C1C], vtable 0x00F5F8B8), where it is always 0: no Rogue lobby value (RogueMercenariesWear, the names) ever
  crossed, every pick line said `published ""` and every session ended `partner not known`. +0x131E8 belongs to the Steam
  session manager at facade+0x38 (vtable 0x010A5B88): the create coroutine 0x0040E580 reads it there, and net_probe and
  director.cpp already read that object at +0x0C and +0x13190. CurrentLobby now reads it (both vtables checked) and falls
  back to the lobby this PC created or entered. Not yet seen: whether the guest's manager holds the id.
- **The Rogue hello.** Each Rogue lobby sends a custom message of the mod's kind 15 once a second ("RML1", protocol 21, the
  member slot, the version, 32 bytes); the host's start waits for the partner's, and none within 6 s of joining refuses them
  (NO ROGUE MOD). A PC that could not send its own hello (no live session) stands aside. adapter.json
  `"online_lobby_check": false` turns it off. Removing a member from RE5's lobby (0x00411BE0) is not done: needs Ghidra.
- **Rejoin is not invite-only.** RE5's search lists only lobbies with a public seat (0x0040EC72), and no call of the game's
  invites a Steam friend without the overlay (InviteUserToLobby's address and a listener for the lobby-invite message not
  found). The rejoin lobby keeps a public seat and a build value carrying the run's id (online_rejoin::RejoinTag), which only
  the partner's search asks for; vanilla RE5 may still list it, as HOST PUBLIC.
- **Starts.** The host's copy of each bag wins; a refused write is tried once more with the closest bag the game takes
  (online_start_repair::SettleBag), a bag changed after its acknowledgement (Krauser's bow filling to 35) is set back once,
  and the guest's readback carries its set-backs in the inventory codec's bytes 13-15. Gunslinger Chris + Shotgun Licence and
  Leon (Darkside Chronicles, Jacket) + Matilda need the gun in hand swapped online, so they start with their own Mercenaries
  grid.
- **Drops.** Each PC's copy of the other player holds that costume's own loadout, and online arenas set no drop rules, so
  the game dropped ammo for the costume's guns (a HUNK skin in Chris S.T.A.R.S.'s slot got magnum rounds all run).
  DriveOnlineDrops gives every online arena the own-ammo rule (online_drops::OwnAmmo). The partner's copy still holds the
  costume's guns.

## 0.3.2d host map selection

In **Rogue Mercenaries → Online Co-op**, **Host Arena** selects Public Assembly or The Mines
before **Host Public** or **Private Party → Host Private Party**. Both players play the selected
map for up to three regular arenas. The fourth arena's boss route is the current test boundary.
Guests can select a specific compatible host with **Browse Hosts**, leave **Quick Join** searching
for a public lobby, or accept a private Steam invitation. A personal test loadout applies only
to the installation where its owner enables it.

On 26 November 2026, build 0.3.2c ran Public Assembly on a PC host and Steam Deck guest.
The first shop opened at 09:55:19 and the second at 09:59:41. Both players' votes started
arena 2 at 09:56:04 and arena 3 at 10:00:19 without leaving the Steam session. A player
died at 10:03:13 with 18 enemies left in arena 3. This run covers two real shop and inventory
handoffs. The Mines and its host selection in 0.3.2d await a two-device playtest.

## Earlier stage experiments

The 0.3.2a live match cleared at 08:49. The PC received the Deck's reward
choice, then withdrew readiness before sending the reward inventory command.
The log did not identify the check that failed. 0.3.2b plans reward additions
against each owner's grid and converts proven overflow to supplies, using
the item's catalog value. It verifies owner readback before settling the
conversion or opening the shop. It also logs the exact reward failure and
sends a rejected receipt when the guest's choice was pending.

On 2026-11-26 at 08:31, 0.3.1z cleared all 30 enemies on the PC and Deck.
The guest applied and read back reward command 2 while preserving newer
inventory changes. The host received its acknowledgement and confirmed both
rewards. This is a verified first arena and reward handoff over Steam.

0.3.2a keeps the same host run open after rewards. Both players see their own
stock from the Rogue shop with the shared supplies balance. Supported item
purchases go through a fresh inventory snapshot, owner-local apply, and
acknowledgement before the shop confirms delivery. Restock and leave-shop use
the core commands. After both leave, the core records both route votes and
publishes the selected arena. This build ends the test at the route result;
the coordinated native stage transition remains separate work.

The 0.3.1y PC/Deck test at 08:15 on 2026-11-26 completed all 30 Rogue
enemies on Public Assembly and both machines entered the reward exchange.
The host counted a Majini from verified native HP after the usual lethal-hit
callback was absent. The Deck received its cleared snapshot at 0/30, accepted
the host's offer, and sent its choice. It then rejected inventory command 2,
about 11 seconds after reporting its cleared-stage inventory snapshot. The
logs do not distinguish a changed inventory from a native preflight rejection.
The owner now derives positive item additions from the host's command and
applies them to its freshly read inventory. Pickups, equipped changes, and
ammo counts from after the snapshot are preserved. The command is acknowledged
only after the owner reads back the resulting grid. For another stage, the host
will need a new inventory snapshot after this acknowledgement.
An earlier run ended with 10 remaining while the guest was in the native
death sequence. The combat guard now separates a brief pause in the native
countdown from a failed live binding or an observed player death.

In the next PC/Deck test with 0.3.1x, the host reached 20 remaining and stopped
after the live HP scan no longer confirmed one tracked Majini. Both peers stayed
in the native session. The logs did not identify the missing ticket. In
0.3.1y the host checks both the native network registration and the enemy list.
Zero HP on a verified registration counts once even without a hit callback.
Confirmed removal without death evidence returns a spawn to the director's
quota and grants no kill credit. Unreadable data is allowed to settle before
the host reports a verification failure.

On 2026-11-26 both owners applied and verified their native inventories and
entered Public Assembly's 30-enemy Rogue arena. The host counted 11 kills,
including kills by the Deck player. The next spawn reused the address and native
ID of an enemy killed 6.5 seconds earlier. The mod rejected the reused pair and
sent an abort while the Steam match was still live. The Deck received the abort
but reported connection loss after the host cleared readiness.

0.3.1x associates each hit with its director ticket before the native hit runs.
The same address and ID can be used again once the earlier ticket is retired.
Late hit completions can only refer to the ticket they started with. The guest
displays a received host abort even if readiness has already been cleared.

The earlier 0.3.1r match never started the intended Rogue arena: normal enemies
were already present, the preparation gate waited for the list to clear, and it
timed out. Do not interpret that session as a successful stage test.

0.3.1s connects the host's in-memory RunController and director, owner-applied
starting grids, a second guest inventory readback, tracked direct player kills,
and the sandbox results/reward UI. In a live PC/Deck match the early gate
suppressed native waves. The enemy manager reported count zero and a null array,
which the startup test incorrectly treated as unavailable until it timed out.

0.3.1t accepts the verified empty list in startup and in the active director's
first scan. In the next PC/Deck test it passed the empty-list check and exchanged
player selections. The guest inventory had an M92F, but the game had equipped a
different starting weapon, so the host refused the inventory plan.

0.3.1u starts the game's weapon-change action on each owner before taking their
first inventory snapshot with the default BSAA loadout. It waits for the pistol
to be equipped and the action to finish. On the Deck, Sheva drew the pistol,
but the local inventory read never became ready during the six-second window.
The native equip routine stores 1 on the held record and can store 2 on the
previous weapon. The inventory reader only accepted 0 and 1. 0.3.1v reads the
previous weapon as holstered and checks the game's action-complete bit if the
weapon-change action is still current. The regression uses Sheva's recorded
item counts and the post-switch flags. First Rogue spawn still needs a live
confirmation on both machines.

The development build now uses the locally equipped weapon as the Rogue starter,
matching solo/split-screen. The explicit Rogue host intent is carried into the
match setup. Both peers' startup exchange is covered by an in-memory paired
test, including a lost inventory ACK. The host continues the same controller
through the ordinary shop and route vote in the simulator. The live Steam
handoff to another map remains unwired.

Static check of the installed native event 6 sender (`0x007880A0`) and receiver
(`0x0078FD40`): the sender takes the low 16 bits of the enemy arm at `+0x1BE4`;
the receiver restores them with category `0x70000`. The live adapter can keep
the director's arms in that range for `uEm10`. Other placement properties and
classes still require replication checks. Host and guest logs record the
initialized arm for the next live check.

The experimental stage is Public Assembly with BSAA Chris/Sheva and uEm10 only.
Online combat perk modifiers, indirect kill ownership,
additional enemy types, reward weapons/refines/perks, and persistent multi-stage
online progression are not implemented. Supported results are item grants and
temporary sandbox supplies; failure or unsupported offers are shown instead of
silently claiming delivery. After the test, exit through the game's pause menu.

On 2026-11-25 the user reported that the PC and Deck could both move, kill native enemies, and
take damage in a normal online Mercenaries match. PC and Deck logs show online matches entered at
18:53:22 after public hosting and Quick Join respectively. This validates the ordinary gameplay
path, but does not establish replication of enemies created by Rogue's director. The next controlled
check is a single host-side director spawn in an otherwise normal match.
Build 0.3.1i adds a developer Online test button on the host to request one uEm10 through the
director spawn path; both players must still confirm that the guest sees and can kill that unit.
It also adds a framed, opt-in identity message foundation; no caller starts an exchange yet and
session freshness and actual compatibility exchange remain unverified. It must not enable a run.

The user tested 0.3.1i on 2026-11-25. Both machines entered the same online match at 19:07:28;
the PC created seven director uEm10 units between 19:08:05 and 19:09:06, and the user reports
that they were not visible on the Deck. The first was created while the remote player was nearby.
The Deck log does not trace individual enemy creation, so it does not independently establish what
arrived on that machine. Treat native replication of these spawns as unproven and investigate the
game's network registration path before enabling Rogue runs. The PC log also shows a C++ exception
after a later diagnostic export and a runtime termination dialog; the cause is not established.

0.3.1j changes only the opt-in host test spawn to use set group -1, which the native enemy
snapshot writers treat as dynamic. It logs the resulting set group, ID and raw unit field +0xD80.
The native set-spawn wrapper also sends a separate event for stage placements, and the dynamic
snapshot writers require a network ID and a registered record. Their allocation and dispatch are
not yet established, so this is a diagnostic hypothesis, not a claim of online Rogue support.

On 2026-11-25 the user tested 0.3.1j: the host spawned one unit with group -1 and raw +0xD80 =
0x18, but reported that the Deck could not see it and the host was killed. A nonzero network ID
and dynamic group alone therefore do not establish a shared enemy. Export created a valid 23-file
ZIP before the PC terminated; repeated C++ throws followed export. The subsequent folder-opening
call is a suspect, not yet proven as the cause.

0.3.1l removes folder opening from the three diagnostic export paths. It also tries the native
enemy announcement event 6 only for the opt-in host test, after checking signatures, host state,
the enemy's dynamic group and network record, and the active transport. Static trace identifies
0x0078FD40 as the event's dynamic-enemy receiver; no live delivery or enemy lifecycle has been
verified yet. A dispatch return does not prove remote creation. The test enemy can attack locally
even if the announcement fails. Both devices have this build installed.

The 0.3.1l session on 2026-11-25 produced enemy ID 0x18, but the announcement was refused by the
mod's manager-vtable check before any network message was sent. The check erroneously expected the
low-level Steam manager vtable at the higher-level game-network singleton. Static constructor
0x00797E20 assigns the singleton at 0x01249C1C the derived vtable 0x00F5F8B8; the native caller
passes that object directly to event dispatcher 0x00791130. Export completed and the process
continued without another logged exception until its normal exit 14 seconds later.

0.3.1m corrects the facade check, verifies the traced Steam transport vtable 0x010A5B88 and send
slot 0x00417030, and checks for a live transport session. These checks now run before creating the
test enemy and again before dispatch, so a failed initial check does not produce a host-only enemy.
The dispatched event's return is not proof of delivery: the native sender may silently decline.
The corrected path and guest interactions still require a live two-client check.

The user tested 0.3.1m on 2026-11-25 and reported both players could interact with the host's
director-spawned enemies, but the appearance differed between screens and looked like two models
overlapping. The PC log confirms that the Deck player killed three specific test enemies created
by the host (network IDs 24, 7 and 9). This validates this limited spawn and damage path for the
tested Majini, not general synchronization of the Rogue director or other enemy classes. Export
finished and the game continued to a normal process exit without a logged exception.

0.3.1n follows the native host spawn order by calling the signature-checked uEm10 appearance
initializer before event 6. The native sender transmits unit +0x1930 as a byte; the receiver reads
it as unsigned, so an unresolved -1 would arrive as 255. The diagnostic rejects unresolved values
and logs the host's before/after values. A bounded passive receiver hook logs dynamic IDs,
appearance bytes and record pointers before/after processing on each machine. The user confirmed
the overlap is Deck-only. This candidate fix and the cause of the overlap remain unverified live.

The 0.3.1n PC/Deck test confirmed matching appearances. Host ID 24 resolved appearance -1 to 45;
the Deck received ID 24 with appearance 45 and created one record, and its player killed that
exact enemy on the host. A second enemy (ID 26, appearance 46) likewise produced one Deck record.
This verifies the controlled Majini test, not the wider synchronized Rogue run.

0.3.1o starts an automatic diagnostic compatibility exchange when a match is entered through
Rogue's online menu. Both sides use fresh random challenges and echo each other's challenges,
compare versions and the shared gameplay config hash, and stop accepting a previous exchange on
match exit, connection change, or heartbeat timeout. The player-config Deck has the passive hook
as well. The packet codec passes focused malformed-frame and round-trip tests; the exchange and
timeouts still require a live two-device check. A positive result does not enable a Rogue run.

The 0.3.1o PC/Deck check on 2026-11-25 reached matching/acknowledged on both machines at
20:39:33, roughly two seconds after the match began. Both recorded session change as the match
was closing and cleared their exchange on match exit. Reconnects, mismatches and loss still need
live checks before treating it as a full online-run gate.

0.3.1p adds a separately gated, experimental online wave for the PC/Deck test. After matching
handshakes and fresh resource readiness from both clients, the host can start three uEm10 units
through a standalone `rm::Director`, one at a time, in Public Assembly; the guest receives
session-bound, sequenced progress snapshots. Host-observed kills must match the tracked unit and
network ID. The game's normal timer and native waves remain active. This is not a full Rogue run:
inventory, profile, rewards and stage changes are not synchronized. An abort stops refills but a
test enemy may remain. Native enemy creation is not acknowledged by the guest yet, and network-ID
reuse/lifecycle behavior is still uncertain. Both devices have 0.3.1p installed. The focused
online/wave suite passed 260 assertions in 14 cases; the integrated wave needs a live check.

The 0.3.1q PC/Deck test began the wave at 21:08:59. The Deck received both director
enemies (IDs 24 and 19), and its player killed ID 24; the host counted that death.
ID 19 was not recorded dead before the 90-second wave timeout. Native Mercenaries
enemies continued spawning, and the native clock ended the match. The logs do not
confirm or rule out the user's suspected movement desynchronization.

0.3.1r replaces the manual wave test with an automatic experimental Public Assembly
arena: after the host and guest establish compatibility and both have enabled the
native spawn gate and timer hold, the players clear any already-spawned enemies,
then a host director supplies a 20-Majini budget with up to four alive. Guest
progress uses the existing session-bound snapshots. A limited preparation timeout,
unspawnable-wave watchdog, resource checks, and disconnect handling release the
overrides on failure. This is a single arena, not a RunController run: it uses
normal loadouts, both players must remain standing, and there are no Rogue rewards,
saved run progress or next stage. Event-6 replication under the gate and simultaneous
enemy synchronization still require a two-device live test. Once cleared, players
leave through the pause menu.

The 0.3.1r two-device session at 21:22 on 2026-11-25 did not start its arena.
The compatible peers both gated normal spawns, but preparation timed out after
120 seconds and normal Mercenaries resumed. The host created twelve native units
before the gate, including the non-hostile uEm62 chicken; requiring every live
uEnemy to disappear could prevent starting even after the actual enemies were
cleared. The revised source gates the explicitly requested Public Assembly host
match during setup, ignores chickens when checking for leftovers, and logs the
remaining live classes. This revision has not yet been verified in-game.

An in-memory online HostSession now exercises the actual two-seat RunController,
its director, per-seat eligibility, loadouts and configured first-arena budget
(30 on the shipped co-op settings) without writing either player's profile. A
simulation covers both results/reward choices and packet retries, and the source
contains a session-bound selection/inventory/reward transport, local-only inventory
preflight and native results-menu model. An engine-bound startup bridge is compiled
but intentionally inactive; it supports only BSAA Chris/Sheva and conservative
starting inventories, and waits before activating combat. None of this is a
playable online Rogue stage yet: the host's director, guest-visible inventory,
per-seat combat/perks, pickups and reward UI still need end-to-end integration
and live checks. Its test sandbox does not save online run progress.

**Damage authority (2026-11-28, from the 26 Nov PC host logs).** Every hit of the guest's character on a director enemy
reaches the host's own damage hook and is applied there: `online hit trace: enemy id=9 actor=uPl01ShebaNormal local=0
hp=1000->880 raw=120 applied=120`, about 900 such lines across the 0.3.2a..0.3.2l sessions, the host's own hits beside them
with local=1. Enemy health is the host's, so a multiplier applied in the host's hook to a hit counts once; the guest's own
hook runs on its copy only. The adapter now takes each player hit's attacker's run multiplier there (M11b B3). Still to
confirm on the guest's log: that the guest's local hook does not change what the host applies.

The host q log confirms a direct lethal hit from the remote actor reached the host,
but existing logs do not establish where each side computes damage or whether
replicated damage already includes an attacker's modifiers. A bounded passive
`online hit trace` now records native enemy network ID, actor, locality, health
and raw/applied damage on both peers for a future controlled comparison. Never
apply the same build multiplier on both peers until the authority is established;
projectile ownership and player damage/healing need their own verification.

Status: O0 diagnostics were run with a volunteer on 2026-11-25. The reports show bidirectional
custom-message delivery: the PC sent 17 pings and received 2; the tester sent 2 and received 17.
At 13:00:37 UTC both logs saw a two-player match; the PC's local player was Chris (slot 0) and the
tester's was Sheva (slot 1), with the other player reported as control 2 on each client. The PC
logged two enemy kills. The partner's distance changed from 49.9 m to 43.7 m over five seconds in
both logs, so these captures do not show a continuous movement lock. The tester reported that he
could not move, but his adapter log ends at 10:00:50 without a crash stack or a normal detach. The
two access violations in `adapter.prev.log` are from an earlier process at 09:55, not this match.
`RE5EnhancedMovement.dll` was loaded only on the tester's machine, so it remains a variable.

Both clients had separate Rogue runs active before the match: PC `run_0005` began with map 1 and
tester `run_0029` with map 3. Rogue run state and director changes are not synchronized online;
this invalidates gameplay conclusions from that part of the test. No controlled director-spawn
result was recorded. Both game logs report a `gameover_draw` signature mismatch at `0x00A01120`,
which needs investigation before relying on the game-over hook in a gameplay test.

## Binary and address mapping

The Ghidra project is `re5` (Ghidra 12.2), loaded from `build/dump/re5dx9_mem.exe`. The image
base is `0x00400000`. The strings in the memory dump are at RVA offsets, so their Ghidra virtual
addresses are `RVA + 0x00400000`. Function labels below are inferred from nearby debug strings and
their xrefs; Ghidra still calls them `FUN_...`.

## Native Steam transport

| Function | Ghidra address | Static evidence |
|---|---:|---|
| `NetworkSessionManagerSteam::moveCreateSession` | `0x0040E580` | Creates the network-session path; allocates and constructs the `NetworkMultipleUdpSteam` transport. |
| `NetworkSessionManagerSteam::moveJoinSessionCommon` | `0x0040EDE0` | Join-session path, including two xrefs to its debug label. |
| `NetworkSessionManagerSteam::processCustomMessage` | `0x00411450` | Removes the first two message bytes, then dispatches known custom-message kinds. Unknown kinds are logged and ignored. |
| `NetworkSessionManagerSteam::putCustomMessageMatchSession` | `0x00411680` | Builds custom-message kind 1 (`MatchSession`) and sends it through the session object's virtual at `+0x4C`. |
| `NetworkSessionManagerSteam::putCustomMessageTerminateSession` | `0x00411BE0` | Builds custom-message kind 8 (`TerminateSession`). |
| `NetworkMultipleUdpSteam::move` | `0x0041BF30` | Polls Steam packets, skips the six-byte `Steam` initiation packet, maps other packets to one of 16 peer slots, and appends them to that peer's receive queue. |
| `NetworkMultipleUdpSteam::send` | `0x0041C260` | Rejects peer ids `>= 16`, resolves the Steam peer handle, and sends the shared packet buffer. Lengths below `0x400` use flags 0; larger packets use flags 2. |
| `NetworkMultipleUdpSteam::receive` | `0x0041C350` | Returns the next queued payload for a peer. The per-peer buffer is capped by the `0x4B0`-byte receive request. |

The transport also has add/remove methods at `0x0041C160` and `0x0041C1F0`. The game owns the
Steam networking interface; the dump has no standalone `steam_api.dll` import to call from the
mod. The code uses the game's resolved `SteamNetworking()` accessor.

The create and join coroutines take the manager instance as `this` (`ECX`). Both store the
`0x72018`-byte `NetworkSession` at manager offset `+0x0C` and a `0x13188`-byte
`NetworkMultipleUdpSteam` object at `+0xAD04`; `FUN_00417750`/`FUN_00417780` allocate and
initialize the session's 16 peer records. Hooking either coroutine entry would provide an earlier
manager capture point than the current custom-message callback, but that hook is not implemented.
The manager's owning/global pointer is still unresolved.

The `sNetwork` and `sNetworkLibraryWindows` singleton accessors are at `0x00401090` and
`0x00414E40`. The Windows library factory is at `0x004010A0`. Their static storage is mapped, but
the active `NetworkSessionManagerSteam` instance and its peer table have not yet been tied back to
those accessors.

## When RE5 removes a member on Steam's word (2026-12-23)

MrPatriot's report "Seemingly Timed Disconnection Between Players" (0.3.9m, the guest on Proton): twice, 82 and 112 s into
arena 1, the host's RE5 removed the guest by itself (online flag +0x56C 0, the guest's seat status 3) while the guest's game
had spoken 47 ms before and the host's queue held 1285 of 8192 bytes; the host's Steam lobby lost the guest in the same half
second, the guest's own Steam listed both for 10 s more. Static reading of build 11465250:

| What | Address | Static evidence |
|---|---:|---|
| `NetworkSessionManagerSteam::OnLobbyChatUpdate` | `0x00414420` | thiscall (the Steam transport), `ret 4`. State 1 (Entered) -> `0x00413200` (a new slot, connected); 2 (Left) -> `0x004144E0`; 4 (Disconnected) and the rest: nothing. |
| `NetworkSessionManagerSteam::OnP2PSessionConnectFail` | `0x00414650` | thiscall, `ret 4`. `CloseP2PChannelWithUser(remote, 0x389)`, then error 1..3 -> `0x004144E0`; 4 (timeout) sends the 6-byte `Steam` hello again. Steam's current headers say 1 and 3 are never sent. |
| `NetworkSessionManagerSteam::SteamDropConnection` | `0x004144E0` | Manager in EAX. Finds the member by Steam id, raises event 0x11 (`leave other`), removes it; the host's slot -> `0x00410F50`. Also called by `releaseSession` (`0x004134E0`, this PC leaving the lobby: every other member). |
| RE5's network events | `0x00798E70` -> `0x00798100` | cdecl thunk (event, member, result, extra, info, the facade) to thiscall `ret 0x14`. 3 network drop, 0x0C session drop, 0x0D drop other, 0x11 leave other, 0x1F terminate other (online flag 0) end a member through `0x00797430`; 0x23/0x24 p2p drop are only logged; 0x16 kick. |
| Member gone | `0x00797430` -> `0x00795460` | Count `+0x48` minus one; under two the online flag goes to 0; another's seat status `+0x620 + 4*seat` = 3. Callers: this PC's leave (`0x00787E00`), a received leave (`0x00785AF0`), the state-8 tick when `sNetwork` was not ticked for 500 ms with window flags (`0x00797FC0`, removes this PC), the events above. |

The mod (steam_word.cpp, online_steam_word.h) holds a lobby Left or a P2P error 1..3 while a Rogue pair shares the session
and the partner's game spoke in the last 3 s; a word of the partner's 1.5 s later keeps the session, 15 s of silence passes
Steam's word on. Both games send "RMV1" (kind 15, protocol 25, 12 bytes) each second while paired, so the screens between
arenas are not silence. It logs every Steam lobby update and P2P failure, RE5's network events, and `ISteamUser::BLoggedOn`
(slot 1 of `SteamUser()`, the import `0x00F4A470`) once a second in an online session. Which Steam word removed the guest in
the report is not in its logs; the next report's `online steam:` and `online event:` lines will say.

## Custom messages and the current gap

The native parser handles kinds 1, 2, and 4 through 14, with game-specific payload handlers. It
does not expose a mod-owned message type. The O0 diagnostic reserves currently-unhandled kind 15
and consumes only that kind; do not use it with a non-diagnostic build. Inserting bytes into
ordinary gameplay packets could corrupt the game's protocol.

The active `NetworkSessionManagerSteam` owner/global pointer is still unresolved. The diagnostic
captures the manager from the native custom-message callback instead. It reserves kind 15 (`0x0F`)
for one diagnostic ping per menu-driven test, with a member slot, protocol version 1, and a 32-bit nonce. The
hook consumes only that kind and logs sender slot, protocol, and nonce; it does not log other
packet contents. The sender mirrors the game's `MatchSession` path and broadcasts with destination
`-2`. A non-diagnostic game build currently treats kind 15 as unknown and ignores it, so only use
matching diagnostic builds on both sides.

The hook is installed only when `developer_mode` is enabled and the native parser signature matches.
The diagnostic config is `configs/adapter.online-diag.json`; it is packaged as `adapter.json` in
the separate online-test ZIP. From the Rogue Mercenaries menu, **ONLINE CO-OP TEST** offers
**HOST** and **JOIN**. Each opens native Mercenaries Duo and auto-selects the matching choice in
the game's Host/Join picker, then leaves session setup and the lobby to RE5. Once the match starts,
the adapter sends one test ping automatically.
Do not start a Rogue run during O0: each machine's run state is still local. The developer run-start
control now reads the selected Duo/Split mode at `gameWork+0x5CC` rather than the runtime mode at
`+0x58`; the match log includes both. Earlier notes that treated `mode=2` as split-screen were
wrong because that field does not identify the selected mode.
F7 opens the **Online test** panel to check sent/received codes; each side's sent code should appear
as the received code on the other side. When both pings are confirmed, each machine creates and opens
its diagnostic ZIP automatically at `%LOCALAPPDATA%\RogueMercenaries\rogue-mercenaries-diagnostics.zip`;
F7 > **Export test logs** remains a retry/fallback. The first ping
works once the manager has processed any ordinary native custom message; if it is still waiting,
stay in the lobby and let the adapter retry. This remains a diagnostic flow; it does not start a mod
run or verify gameplay sync.

## How big a message may be

Found 2026-12-21, static (build 11465250) and from the logs, after four online runs in a row were closed in arena 1's intermission.
The header `adapters/re5/src/online_wire_limit.h` holds the numbers; `SendToPartner` in net_probe.cpp is the one place that sends.

- **The way out:** NetworkSession's vtable +0x4C (`0x0041B970`) writes 7 bytes of header, the kind (4) and the message, and
  `0x0041B030` puts them in each member's queue 0 (the reliable one). Sixteen members, 0x2170 bytes apart in the session: the
  connection +0x508C4, then per queue (0x18 apart) its buffer +0x50920, size +0x50924 and bytes in use +0x50928. The size is 0x2000.
- **A message that does not fit the queue ends the session:** `0x0041B030` calls `0x0041A140` with 0x80030032 and the member is
  dropped (its connection and queue emptied). In the user's runs the other PC's first sign was the partner leaving the Steam lobby.
- **The datagram:** `0x0041A2D0` builds one of at most 0x300 bytes, up to 0x400 once the link is measured (`0x00420B10`): 0x16
  bytes of its own, then whole messages, 4 bytes more for each. It never cuts a message. So a message of ours may be **742 bytes**
  (998 on a measured link). A longer one stays first in the queue for good, and nothing behind it leaves either.
- **How often:** about each 32 ms on a good link, down to about each 250 ms on a bad one: 3 KB a second there.
- **What it did:** the reward packet was 832 bytes (it passed on a measured link only) and 1016 from 2026-12-20 on (never). Said
  again each second it filled the queue in 3 to 8 s: "Preparing your reward choices." and then the session closed.
- **A message's bytes stay in the queue until the partner has it**, so the queue fills on a long or bad link too.
- **Since 2026-12-21:** the reward goes in parts of 524 bytes ("RMR2"), every packet's size is checked when the mod is built, and a
  queue near its end takes no more of ours (`online_wire::Gate`; log `online send: RE5's queue to the partner holds N of 8192
  bytes`): the last 1 KB is the game's and a run's last word's (the match stopped, this PC no longer ready); the pair's pulses
  (the arena's snapshot and readiness, the handshake) wait for nobody, and the other messages leave them the 1 KB before that;
  the shop's view (8 packets, 4.7 KB) and a reward's parts go in whole or wait, and the other messages leave a waiting one its
  room. An unchanged view goes again every 3 s (`online_wire::Repeat`; each second before). `online connection: lost` says what the queue held at our last
  message.

## O0 session checklist

1. Use matching diagnostic builds and matching game versions on PC and Deck. Keep both profiles
   backed up; do not use one Steam account on both machines at once.
2. Start native Mercenaries **Duo** and use the game's **NETWORK** host/join flow. Confirm a plain
   match with the mod run inactive; do not start a separate Rogue run on either machine.
3. Capture each side's mod log and note which player hosts, which peer id each side reports, and
   whether both players can move, take damage, and see the same enemy deaths.
4. In a disposable run, have the host start one controlled director spawn. Check whether the guest
   sees and can damage/kill the same enemy. Do not progress to between-round screens in O0.
5. On matching diagnostic builds, the host chooses Rogue Mercenaries > ONLINE CO-OP TEST > HOST;
   the partner chooses JOIN. RE5 opens the native host or session-browser flow. The ping is sent
   automatically after match start. Confirm
   each sent nonce appears as the received code on the other side, then collect both automatically
   exported diagnostic ZIPs. F7 > Online test has a manual export fallback.

The existing developer `mercenaries duo` command opens the game's native Duo/network menu. It
does not itself start a mod run or prove gameplay synchronization. The native ping exchange is
verified. The tester's export-time crash is not confirmed by a crash record in the latest log.
The follow-up Win32 build reads/logs `gameWork+0x5CC` for the selected Mercenaries mode and uses it
for the online-run guard and automatic ping retry. It also logs the beginning/end of a diagnostics
export and converts C++ export exceptions into a logged error. It compiled and is installed on
the PC; the updated `0.3.1c-online-test` package is ready for the tester. This build has not been
exercised in a fresh match yet.
