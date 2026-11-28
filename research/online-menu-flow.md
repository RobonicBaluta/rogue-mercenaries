# Online co-op menu flow

## Cross-region matchmaking and invites

The Maluc reference archive uses Steam's worldwide distance setting in its
older executable. The current Steam build sets its own distance immediately
before requesting the lobby list. Rogue replaces that argument for managed
public searches and continues to filter by mod version and gameplay hash.

The guest opens **Join Friend's Invite** before accepting in Steam. Once RE5
has prepared the matching lobby data, Rogue sends that invite through the
native join coroutine and retains the normal ready checks. The public list
is skipped during this flow. The invite selects the Steam lobby and reserves
the private slot during the transport join. Afterward, the browser sends its
Mercenaries seat request (argument 0 at `0x00A1A10E`). The stock title invite's
argument 1 triggers a separate game-mode capability check on the host. On the
0.3.2k Deck test that check returned -2 after Steam had admitted the guest.

## Testing 0.3.2d

Both players use matching builds and gameplay files on separate Steam accounts. From **Rogue
Mercenaries → Online Co-op**, the host selects **Host Arena** to choose Public Assembly or The
Mines, then **Host Public** or **Private Party → Host Private Party**. For public games, the guest
chooses the host in **Browse Hosts** or leaves **Quick Join** searching until a compatible host
appears. Private parties use Steam invitations. Rogue drives RE5's Duo, stage, slot setup and
ready screens. The host waits for the guest's native ready receipt before confirming launch.

Play the short run as BSAA Chris and Sheva. After each clear, choose a reward on each device, buy
ordinary items using shared supplies, organize each player's inventory, leave the shop and vote.
All three regular arenas run on the selected starting map. The fourth arena's boss route marks
the test boundary. Standard installs use the default loadout. A personal tester can enable an
optional loadout locally.

On 26 November 2026, a PC hosting 0.3.2c and a Steam Deck guest played Public Assembly through
two shops and two route votes. Both transitions started combat in the same Steam session. A
player died in arena 3 with 18 enemies remaining. The Mines still needs the same live check.

## Earlier design and engine research

The source also retains the developer F7 ping diagnostics. Signature-checked observers cover native
create, join, search-start, result-conversion, and QoS routines. The result observer temporarily
wraps the callback only while `moveInquireSession` runs, copies up to 32 decoded `BinaryData`
payloads, forwards each event to RE5's original callback, and restores the original callback before
returning. Ghidra confirms event 9 is sent per result and event 10 on completion during that
invocation; the game decodes lobby Base64 before event 9. F7 still shows request state, completion,
and raw payload sizes.

## Entry and session setup

## Rogue-managed session front end

The user explicitly wants this flow to stay inside Rogue Mercenaries through lobby entry. Do not
send players through the normal Mercenaries mode, stage, or Host/Join menus. Use RE5's own
`NetworkSessionManagerSteam` and Steam matchmaking integration as the session backend, then hand
off to the game's ready lobby. Static Ghidra tracing has already found the relevant backend pieces:

- `moveCreateSession` (`0x0040E580`) takes public/private slot counts and writes the game's
  `SlotPublicMax`, `SlotPublicOpen`, `SlotPrivateMax`, and `SlotPrivateOpen` lobby metadata.
- `moveJoinSessionCommon` (`0x0040EDE0`) joins the selected session.
- `moveSearchSession` (`0x0040EB80`) applies the native search filters and calls Steam's
  `RequestLobbyList`; `moveInquireSession` (`0x0040FB50`) reports up to 32 candidates through
  per-result and completion callbacks; `movePingSession` (`0x0040FD40`) sends Steam QoS requests.
- RE5's own menus queue host (`0x00797050`, total slots and private slots), search
  (`0x00797130`) and selected-result join (`0x00797200`). Rogue drives the native menus
  behind its lobby and overrides the slot count for private parties.
- The game network facade is at `0x01249C1C`; its derived vtable is `0x00F5F8B8` (constructor
  `0x00797E20`). `0x010A5CC0` belongs to a lower-level Steam manager.
- `OnLobbyEnter` (`0x00414240`) receives the Steam `JoinLobby` result. The native manager also has
  invite and lobby-member callbacks.

No separate web service is needed for the initial browser: RE5 already uses Steam matchmaking.
The current browser reads names and occupancy from RE5's sorted lobby rows. Paired testing covers
Steam entry and exit timing and how the Rogue screens appear on each device.

Target screens:

1. **ONLINE CO-OP:** **QUICK JOIN**, **BROWSE HOSTS**, **HOST GAME**, **PRIVATE PARTY**, **BACK**.
2. **Quick Join:** search compatible public lobbies, rank by the game's QoS result, and join the
   best available session; show a useful no-session/retry state.
3. **Browse Hosts:** show the returned lobby list in Rogue's menu; refresh, inspect compatibility,
   and join the selected host.
4. **Host Game:** choose public or invite-only/private, then create the Steam lobby.
5. **Private Party:** create/join an invite-only lobby and use RE5/Steam's invite path. Do not
   promise a shareable code until the game supports a reliable lobby identifier path.
6. **Ready lobby:** once RE5 reports the lobby entered, hand off to its existing ready screen. The
   first networking test can launch normal Mercenaries from there; Rogue run sync is not implied.

The existing auto-select hook for `uIdStartUp25` is diagnostic plumbing, not the product flow. The
next slice must connect a Rogue session intent to the title-flow steps and the screens at
`uIdStartUp26..28`, then close the Rogue menu only when RE5 confirms lobby entry. Keep the session
list, privacy mode, and join result on Rogue screens; do not expose the vanilla setup menus as a
fallback in the normal player flow.

Before a run starts, both sides exchange the mod version, adapter/protocol version, gameplay config
SHA-256, and each player's selected character and costume. The local fingerprint is now computed at
startup from the sorted paths and bytes of `characters.json`, `economy.json`, `loadouts.json`,
`maps.json`, `perks.json`, `routes.json`, and `weapons.json`. Local adapter settings, developer
presets, UI art, and localization are excluded. The F7 developer Online test panel shows the full
identity and can copy it for a tester; exported diagnostics include the same values. This is
identity plumbing only: no peer exchange or refusal screen exists yet. A future mismatch or missing
second player stays on a clear status screen with **Back**; it must not start a partial run. The
native lobby remains responsible for showing the players and their ready state.

## During an arena

The arena stays live. Neither player can open a screen that asks the other machine to pause its
world. Normal gameplay runs without a mod menu. The host owns director state and sends run events;
both sides can keep using the game's native online match for player, enemy, and damage replication
until O0 confirms which of those actually replicate.

## Between arenas

After the host confirms the arena is clear, both clients enter their own copy of the menu flow while
the world keeps running. Menus open only after the clear event, so players cannot use them to pause
an active fight. The current screens can be reused on each machine:

1. **Results:** show the same arena summary; continue enters rewards.
2. **Rewards:** each player chooses locally. The guest sends its choice; the host acknowledges and
   applies it. A player who is done sees **Waiting for the other player**.
3. **Shop:** each player manages their own inventory. The host authorizes purchases against the
   shared supplies balance and sends the accepted result before the guest's screen updates.
4. **Next stage:** each player votes. Matching votes pass directly; differing votes are resolved
   once by the host and the result is sent to both.
5. **Transition:** both screens close only after the host publishes the selected stage and the
   game's online match can move both players together. Stage restart/loading is still an O4 risk.

Run completion is also host-authored and delivered to both clients. If the connection drops during
a choice, the local screen reports the disconnect and offers return to title; it must not apply an
unconfirmed purchase, reward, route, or stage.

## Code boundary

`match_ui::Presentation::PauseWorld` is the existing local/single-player behavior. The new
`match_ui::Presentation::LiveWorld` reuses the same menu renderer without setting or reasserting the
game's world-pause request. The adapter selects it for intermission phases in Mercenaries online
mode; all other callers keep paused behavior. This is only menu presentation: host/guest readiness
and choice acknowledgements still need an online session owner before this can be a real run.

`MatchWait` already supplies the local split-screen waiting screen. Online clients use that visual
state for a different peer, but the transition into and out of it must be driven by acknowledged
network events rather than a local second seat. Do not enable online start/menu entries in the
player release until O1 has a working version/content handshake and a host/join session.
