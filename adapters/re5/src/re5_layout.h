#pragma once

// Engine layout for Steam build 11465250 (re5dx9.exe 1.0.0.129, PE timestamp
// 0x63E9CE00, image size 0x1929000, fixed base 0x400000). Derived from the
// unpacked in-memory image; see research/re5-engine-map.md for how each value
// was found. Every function address is guarded by an expected-bytes check in
// kSignatures before anything touches it, so a different build disables the
// matching capability instead of patching unknown code.

#include <cstddef>
#include <cstdint>

namespace re5 {

constexpr std::uint32_t kExpectedTimeDateStamp = 0x63E9CE00;
constexpr std::uint32_t kExpectedSizeOfImage = 0x01929000;
constexpr std::uintptr_t kImageBase = 0x00400000;

namespace addr {
// Steam 11465250, research/four-player-online.md. The lobby mirror's loop,
// the loaded-player count, and the two campaign fall branches.
constexpr std::uintptr_t kPartyMirror = 0x00A46C61;
constexpr std::uintptr_t kPartyLoad = 0x00785E65;
constexpr std::uintptr_t kPartyFall = 0x007E95EE;
constexpr std::uintptr_t kPartyDying = 0x00B79FA2;
// Singletons: MT Framework keeps `static T* mpInstance` directly before the
// class DTI object.
constexpr std::uintptr_t kSPlayerInstance = 0x011B27DC;  // sPlayer*
constexpr std::uintptr_t kSEnemyInstance = 0x011B1FCC;   // sEnemy*
constexpr std::uintptr_t kGameRoot = 0x012340A4;         // app object; +0x1042C -> game work
constexpr std::uintptr_t kFnNetworkProcessCustomMessage = 0x00411450;  // NetworkSessionManagerSteam parser
constexpr std::uintptr_t kFnNetworkSessionUpdate = 0x00417EC0;  // NetworkSession, thiscall with no arguments
constexpr std::uintptr_t kFnNetworkCreateSession = 0x0040E580;  // async Steam lobby creation
constexpr std::uintptr_t kFnNetworkJoinSession = 0x0040EDE0;    // async Steam lobby join
constexpr std::uintptr_t kFnNetworkSearchSessions = 0x0040EB80;  // Steam RequestLobbyList and filters
constexpr std::uintptr_t kFnNetworkInquireSessions = 0x0040FB50;  // Steam lobby search results
constexpr std::uintptr_t kFnNetworkPingSessions = 0x0040FD40;     // Steam lobby QoS checks
constexpr std::uintptr_t kNetworkManagerGlobal = 0x01249C1C;       // active NetworkSessionManagerSteam*
constexpr std::uintptr_t kNetworkManagerVtable = 0x010A5CC0;       // vtable checked before native requests
constexpr std::uintptr_t kFnNetworkRequestHost = 0x00797050;      // total slots, then private slots
constexpr std::uintptr_t kFnNetworkRequestSearch = 0x00797130;    // starts a lobby-list search
constexpr std::uintptr_t kFnNetworkRequestJoin = 0x00797200;      // selected zero-based search result

// DTI (runtime type info) objects.
constexpr std::uintptr_t kDtiUCharacter = 0x011EA088;
constexpr std::uintptr_t kDtiUPlayer = 0x012031D8;
constexpr std::uintptr_t kDtiUEnemy = 0x011F4F4C;
constexpr std::uintptr_t kDtiUWeapon = 0x01203A84;  // every gun (140 classes, each with a mov eax,dti;ret GetDTI)

// Functions (all __thiscall).
constexpr std::uintptr_t kFnEnemyOnHit = 0x009E0840;      // void uEnemy::OnHit(cHit*)
constexpr std::uintptr_t kFnCharacterSubHp = 0x0084F7C0;  // void uCharacter::SubHp(short)
// uEnemy's vtable slot 0x1BC (the look initializer the native spawn runs before event 6): a bare RET, kept by every boss
// class (uEm40-44, uEm81, uEm82, uEm84) and the Executioner and Chainsaw Majini; uEm10 and its kinds have 0x0085DAE0
// (2026-12-09, real bosses online: scratchpad vt1bc over the dump's vtables; director.cpp PrepareDynamicPlainAppearance).
constexpr std::uintptr_t kFnEnemyNoAppearanceInit = 0x00A75400;
constexpr std::uintptr_t kFnPlayerSubHp = 0x00B7C950;     // void uPlayer::SubHp(short)
// void uPlayer::AddHp(short): adds, clamps to the maximum, flags +0x2D8C |= 2 (the vtable slot
// before SubHp; uCharacter's own SetHp/AddHp/SubHp are 0x0084F740/F780/F7C0). Healing items.
constexpr std::uintptr_t kFnPlayerAddHp = 0x00B7C8D0;
// void __fastcall (uPlayer*): the player's hit reaction, its one caller the player's update (0x00B7ED8C, after the check
// 0x00B7CDD0, which wants the hit record +0x129C pending, +0x48, at 0x00B7D1D6). It checks the record again, applies the damage
// first (0x00B65030 -> the virtual +0x108, 0x00B64EB0, on to uPlayer::SubHp kFnPlayerSubHp) and only then picks the reaction by
// the record's flags: ChangeAction (vtable +0xDC) 0x84-0x9C/0xAE, itself or through 0x00B6DA70/0x00B6DC20/0x00B6DD40 (the same
// ChangeAction on the player of its index); an instant kill's SetHp(0) (+0x10C) and the death (0x00B79A90) after it. Clearing
// +0x48 from SubHp is too late for that call (2026-12-29: every hit Wesker's dodge took still played
// cPlAction_pl_act_damage_common).
constexpr std::uintptr_t kFnPlayerHitReaction = 0x00B7B730;
// int X::PickUpItem(uPlayer* player, int itemHandle), thiscall, ret 8: looks the ground item up
// with kFnItemFromHandle (this = [kItemManager]) and gives its id (word +0x76) and count
// (dword +0x78) to the player (category 1 Create, 2 AddAmmo, others AddToStacks).
constexpr std::uintptr_t kFnPickUpItem = 0x007E9DF0;
constexpr std::uintptr_t kFnItemFromHandle = 0x007BEA20;
// Collision: int __stdcall SegmentHit(const float seg[8] {start xyz, pad, end xyz, pad},
// float hit[3], float out2[4], void* out3 (zeroed), 1, mask, 1). The query reads the collision
// singleton [0x01249C64] itself. The player's dodge picker (0x00B6CEF0) casts its dodge lines with
// it (through the yaw wrapper 0x0076E6A0) and treats `result & 4` as blocked; the ground snap
// (0x00B590F0) casts down from 1 m above a unit and takes hit[1] as the floor when the result is
// non-zero. Both load ECX = [kCollision] first: the inner query (0x004B95A0) keeps ECX as its
// world, so the mod calls it as a thiscall on that object (a call without it faulted in game,
// 2026-11-03).
// The argument after out3 is the mesh: 1 what characters walk on (`sNNNh_scr`), 2 the finer one that is seen and shot
// (`sNNNh_eff`); out3's first dword is the kind of surface (off::kSurfaceWater) (2026-12-16).
constexpr std::uintptr_t kFnSegmentHit = 0x0076E520;
constexpr std::uintptr_t kCollision = 0x01249C64;  // the collision singleton the query runs on (ECX)
// Character actions (uCharacter, players and enemies alike): bool ChangeAction(int id, int,
// void* requester, int priority, int) is vtable slot 0xDC; the base 0x00B59030 refuses an id past
// the list or while a stronger action holds (+0x10E8 > priority), then requests it (+0x10E0).
// uPlayer (0x00B5C900) and uEnemy (0x009D9DC0) wrap the base. The game starts its dodges with
// (id, 0, 0, -1, 0) and the co-op sync replays any action by id the same way.
constexpr std::uintptr_t kFnChangeAction = 0x00B59030;
constexpr std::uintptr_t kFnPlayerChangeAction = 0x00B5C900;
// The player's hold, cPlAction_pl_act_test (off::kPlActHold): its vtable and the functions in its
// slots 6 (start, a thunk to 0x00C8B1E0), 7 (update, empty) and 10 (the default that sets the done
// bit). See off::kPlActHold.
constexpr std::uintptr_t kVtablePlActTest = 0x01045CF8;
// Area cameras (research/re5-engine-map.md, "Area cameras"): a campaign area's camera zones, the
// rAHCamera resource (DTI 0x011E894C, "stage\sNNN\soft\sNNN") the player camera (uCameraCtrl)
// holds in kAreaCameraResource. Every frame its update (0x00841CE0) asks kFnAreaCameraCheck
// (thiscall, the controller) which zone the player stands in: none, it sets the zone camera -1
// through kFnAreaCameraSet(index, 1) and returns 2. kFnAreaCameraForce(index) (thiscall, RET 4,
// AL) is a script's or an object's "this zone's camera now" (0x0076C880, 0x00AF1470).
constexpr std::uintptr_t kAreaCameraResource = 0x011E9F44;
// A stage's light and fog (research/re5-engine-map.md, "A stage's light and fog"): sLightLinker (DTI 0x011B267C) holds
// the stage's light areas (uLinker). Each frame its mix 0x007CFCB0 blends the two areas nearest each of the two views into
// a filter block (off::kView*) at +0x100 + view * 0x4A0 (0x007C52B0) and hands it to that view's picture with
// kFnLightApply (cdecl (view, block), its one caller 0x007CFF9E): tone map, bloom, colour steps, fog. The colour filter
// (uColorCorrectFilter) folds its sixteen steps into one matrix in 0x00482810 (kFnColourFilterMove).
constexpr std::uintptr_t kLightLinker = 0x011B2384;
constexpr std::uintptr_t kFnLightApply = 0x007C9C70;
constexpr std::uintptr_t kVtableColourFilter = 0x010AFF08;
constexpr std::uintptr_t kFnColourFilterMove = 0x00482810;
constexpr std::uintptr_t kFnAreaCameraCheck = 0x00841840;
// A camera's view (uCameraBase vtable +0x34, thiscall (out matrix), ret 4): the look-at of its +0x30 (eye), +0x50
// (target) and +0x40 (up) through 0x006D1030 (research/re5-engine-map.md "The camera"). The scene camera's hook.
constexpr std::uintptr_t kFnCameraView = 0x00835C20;
// uCameraCtrl vtable +0x38, returns the projection into the caller's matrix.
constexpr std::uintptr_t kFnCameraProjection = 0x00835C50;
// Better crosshair. The two sight passes, local input, the camera's pitch and the gun's ray.
// Native laser colour sources, player visibility and the standard impact sprite.
constexpr std::uintptr_t kFnLaserUpdate = 0x00A7D590;
constexpr std::uintptr_t kLaserFade = 0x00A7DFA1;
constexpr std::uintptr_t kLaserBaseRgb = 0x00A7D652;
constexpr std::uintptr_t kLaserOwnerRgb = 0x00A7E8D1;
constexpr std::uintptr_t kLaserOtherRgb = 0x00A7E989;
constexpr std::uintptr_t kLaserLiveRgb = 0x00A7E918;
constexpr std::uintptr_t kLaserInnerRgb = 0x00A7EE85;
constexpr std::uintptr_t kLaserOuterRgb = 0x00A7F196;
constexpr std::uintptr_t kLaserDotDraw = 0x00A7F48E;
constexpr std::uintptr_t kLaserWeaponReady = 0x00B76D93;
constexpr std::uintptr_t kLaserDisabled = 0x00B76E38;
constexpr std::uintptr_t kLaserInputMode = 0x00B771A6;
constexpr std::uintptr_t kLaserMouseHit = 0x00B69942;
constexpr std::uintptr_t kDotCount = 0x004DE37A;
constexpr std::uintptr_t kDotParts = 0x004DE38D;
constexpr std::uintptr_t kDotStride = 0x004DE57D;
constexpr std::uintptr_t kDotChannels = 0x0051CE7A;
constexpr std::uintptr_t kDotType = 0x004DE3A8;
constexpr std::uintptr_t kDotNext = 0x0051CD0E;
constexpr std::uintptr_t kFnLaserDraw = 0x00A7E7E0;
constexpr std::uintptr_t kFnReticleUpdate = 0x009F2280;
constexpr std::uintptr_t kFnAimControls = 0x00B86CD0;
constexpr std::uintptr_t kFnAimAngles = 0x008454E0;
constexpr std::uintptr_t kFnAimRay = 0x00B66DE0;
constexpr std::uintptr_t kLaserFields = 0x0085D570;
constexpr std::uintptr_t kAimCursorRead = 0x00B6794C;
constexpr std::uintptr_t kAimPoseCopy = 0x00B60753;
constexpr std::uintptr_t kAimMouseReverse = 0x00B680FB;
constexpr std::uintptr_t kAimSplit = 0x00B87C87;
// Normal weapon actions, update slot +0x1C. As in the game's walk update 00C7A220, move during the action
// before the game resolves the step. The action holds its uPlayer at +0x18. All four updates are thiscall, no args.
constexpr std::uintptr_t kFnReadyBegin = 0x00C7BD50;
constexpr std::uintptr_t kFnReadyLoop = 0x00C899F0;
constexpr std::uintptr_t kFnFireUpdate = 0x00C89F30;
constexpr std::uintptr_t kFnReloadUpdate = 0x00C8AC30;
constexpr std::uintptr_t kFnMovementKey = 0x0079A4D0;  // stdcall (binding 0..3, player number) -> AL, as in 00B8A3E0
constexpr std::uintptr_t kFnLocalInput = 0x00B8A3E0;  // thiscall on the input, (player), ret 4
constexpr std::uintptr_t kFnStickDeadZone = 0x00B82CB0;  // called twice in a completed local input update, (vector), ret 4
constexpr std::uintptr_t kStepClock = 0x011B209C;     // 00C7A518, walk uses [+28] seconds times uPlayer+FD4
constexpr std::uintptr_t kFnLegSolve = 0x005D2BC0;   // CL = first bone, then (unit, root matrix, constraint), ret 12
constexpr std::uintptr_t kFnCanSyncPlayer = 0x00C64900;   // thiscall on player network part, returns AL
constexpr std::uintptr_t kFnSyncPlayer = 0x00792E70;      // thiscall on network manager (player, kind, value)
constexpr std::uintptr_t kFnAreaCameraForce = 0x008417C0;
constexpr std::uintptr_t kFnAreaCameraSet = 0x0083D530;
// The enemy hit check (research/re5-engine-map.md "Enemy hit collection"): thiscall (enemy, part
// or 0), 1 when a pending hit goes on to OnHit. Developer probe only (dev "hitprobe").
constexpr std::uintptr_t kFnEnemyHitCheck = 0x009E0700;
// The game's own death mark (research/re5-engine-map.md "An enemy's death mark"): thiscall on the enemy's brain
// (off::kEnemyBrain), no arguments. Sets bit 0x80 of the unit's off::kEnemyHitFlags, puts the brain and the unit in their
// dying state (+0x14 = 2) and, for a networked unit this PC owns, tells the partner's PC (notice 4; its handler 0x0078CB38
// calls this on its own copy). A killing hit calls it, then starts the death action (0x009636C0).
constexpr std::uintptr_t kFnEnemyMarkDead = 0x00963660;
// Uroboros Wesker's (uEm82, vtable 0x00F8D878) "may this hit hurt" (vtable +0x204, thiscall
// (region, amount), ret 8, AL), asked by uEnemy::ApplyDamage (0x009DEA50) before any damage: a
// region of 0x3C and up hurts while his core part (+0x1F50) is open (its type 2, its +0x1E24
// clear); any other drains his gauges (+0x1F9C, +0x1FA0) and does not (research/re5-engine-map.md).
constexpr std::uintptr_t kFnEm82MayHurt = 0x009217E0;
// The Ndesu's "may this hit hurt" (uEm45, vtable +0x204: thiscall (region, damage), ret 8): always no; it lowers what is left
// until it kneels (+0x1F50, a float) by the damage and staggers its parasites. Project Bingo's Giant keeps it (bingo_units.cpp).
constexpr std::uintptr_t kFnEm45MayHurt = 0x008E19E0;
// Uroboros Aheri's "may this hit hurt" (uEm42, vtable 0x00F7E5B0 +0x204; off::kAheriCores and aheri_push.h): a core's region
// takes its health while it is open and marks it broken at 0 (+0x1E2C bit core). Not hooked: the push calls the slot only when
// it holds this address (verified-static 2026-12-27; its first bytes 56 8B F1 8B 4C 24 08 66 83 F9 3C 72 22).
constexpr std::uintptr_t kFnAheriMayHurt = 0x008C0CD0;
// A model part's shader values (vtable +0x64 of the Ndesu's table 0x00F83828 and of uEm4x models' 0x00F6C718; thiscall
// (draw, arg), ret 8): the base's 0x0059BCB0 builds the skinning palette from the joints (+0x318, count +0x314) into the
// draw's own scratch, then the model's tint. The renderer asks it for each part, on several threads at once. Project Bingo's
// Giant wraps it (bingo_units.cpp GiantDrawDetour); only compared there, never called or patched (research/re5-engine-map.md).
constexpr std::uintptr_t kFnModelPartShader = 0x00830B70;
// An enemy brain's update (uEmIntel's, thiscall on the brain, no arguments; research/re5-engine-map.md "An enemy's brain"):
// it skips while the unit's frozen check (its vtable +0x60, 0x009D99D0) says so, the unit's state (+4 & 7) is not 1 or 2,
// or its skip byte (+0x270) counts down; else its mode (+0x14, 0..3) picks a step (the brain's vtable +0x68..+0x74). The
// Ndesu's brain (uEmIntel45, vtable kVtEmIntel45) is a unit of its own whose move (vtable +0x18) is a jump to it
// (kFnEm45BrainMove). uEnemy's move (kFnEnemyMove) is the Ndesu's own move (vtable +0x18), Project Bingo's Giant's too.
constexpr std::uintptr_t kFnEnemyBrainUpdate = 0x00963290;
constexpr std::uintptr_t kFnEm45BrainMove = 0x009AACD0;
constexpr std::uintptr_t kVtEmIntel45 = 0x00F96C80;
constexpr std::uintptr_t kFnEnemyMove = 0x009E09D0;
// Uroboros Wesker's second form (2026-11-22, the boss audit): thiscall (pose, apply), ret 8. It sets
// his pose byte (off::kEm82Pose); with apply 1 it switches his model variant (0x0084DBF0) and his hit
// shapes. The story's StageChange calls it; his brain's picker (0x009C8850) then draws his moves from
// the second form's table (0x01120648: the drill grab under 2 m, the ground slam, javelins), and
// Tornado (his body gauge +0x1F9C empty) sets his rage (off::kEm82RageBit, its timer
// off::kEm82RageTimer): the rage table (drill, slam, javelin) until the timer runs out and his core
// shows (CoreRev).
constexpr std::uintptr_t kFnEm82SetPose = 0x00921220;
// The boss Jill's (uEm84) tables, read only by her brain (2026-11-22, the boss audit): her chance to
// attack by distance band, far to near (6 floats: 0, 0, 0.3, 0.3, 0.9, 1; read at 0x009D041F), and
// her two fire cooldowns by the game's per-player level 0..10 (11 floats each, 2.5 s down to 0.3 s;
// read at 0x009CE3D1 and 0x009D04F7).
constexpr std::uintptr_t kJillAttackChance = 0x01120A64;
// The boss Jill's blow-away death (cEm84ActDieBlow, vtable 0x00F90560 - 0x10; its update 0x00947000)
// asks the application for the game over when its motion ends (`push 0x8000000; call 0x00726120` at
// 0x00947038): the story's "partner died" (2026-11-22, a rocket killed her in a run and the match
// ended). Her other death (DieNormal, update 0x00946D60) asks for nothing. The call's return address:
constexpr std::uintptr_t kJillDieBlowGameOverReturn = 0x00947042;
constexpr std::uintptr_t kJillFireCooldownA = 0x011209B8;
constexpr std::uintptr_t kJillFireCooldownB = 0x01120AA8;
// Uroboros Mkono's (uEm41, vtable 0x00F7D160 slot +0x18) update: `byte [esi+0x2118] = 0`, the
// Uroboros' update 0x008AE2B0, then its health set to its maximum (+0x1366) through vtable +0x10C
// (hooks_combat.cpp: a run's boss skips that).
constexpr std::uintptr_t kFnEm41Update = 0x008B6040;
// uEm40 vtable +0x258: may it dive under the floor to reach the players (their rooms, its timers).
constexpr std::uintptr_t kFnEm40CanDive = 0x008AA740;
constexpr std::uintptr_t kFnEm40Update = 0x008AE2B0;
// The Bui Kichwa's (uEm0b) death while it leaps or holds (cEm0bActDieCatchBomb, DTI 0x011EA358, vtable 0x00F6E1D4, start
// slot +0x18; action 0x12 of its table 0x00F6DD80): its motion 0x31, then the player it is after (its +0x1BA4, read at
// kFnEm0bDieCatchBombRelease) is put in action 0x83, the hold's let-go stagger, held or not (2026-12-14: "The spider enemy
// staggers the player on kill"), with a camera call for that player. A target of 0 skips both (0x007E6370 answers 0).
constexpr std::uintptr_t kFnEm0bDieCatchBombStart = 0x00856570;
constexpr std::uintptr_t kFnEm0bDieCatchBombRelease = 0x008565B3;
// The flamethrower's unit, uWp21 (research/re5-engine-map.md, "The flamethrower").
constexpr std::uintptr_t kVtableWp21 = 0x0102D0C8;
// Stage s308's setup (aS308, vtable slot of 0x00F557B0; DTI 0x011B0DF4): the player's flamethrower
// looked up in the model list [0x011B2200] (0x007F2FD0, thiscall (kind, id), ret 8: a uBioModel
// whose +0xD50/+0xD54 match), and its fuel at +0x1AF8 read whether found or not; the scenes' base
// setup 0x0072D240 (thiscall) is what it calls first (stage_fixes.cpp).
constexpr std::uintptr_t kFnS308Setup = 0x0074CFB0;
constexpr std::uintptr_t kFnSceneBaseSetup = 0x0072D240;
constexpr std::uintptr_t kFnFindModel = 0x007F2FD0;
constexpr std::uintptr_t kModelList = 0x011B2200;
// The Sewers' scene (aS705, vtable 0x00F579B0, constructor 0x00760FA0): its update (slot +0x1C, fastcall (scene)), the
// only code of the class that reads its presses (off::kS705Presses; stage_fixes.cpp, sewers_scene.h).
constexpr std::uintptr_t kFnS705Update = 0x00761550;
// Switching a part of the stage's collision (2026-12-17, verified-static): `void __stdcall (int mesh, int part, int on)`, ret
// 0xC. It takes the current stage scene ([[kLinkUnitRoot] + off::kLinkUnitManager], the aSNNN) and its mesh's handle there
// (off::kSceneCollisionMeshes + mesh * 4; -1: none, then it returns), and hands sCollision ([0x01249C64]) 0x004B5C80, which
// finds the mesh by the handle's low 16 bits and (0x004B0BB0) sets the on byte of each of its objects whose id (+0x10 of the
// 0x60-byte info, after the face and vertex starts) is `part`. The stages' scenes call it ~90 times (0x00730180 to
// 0x00760765); aS705 itself `(0, 13, 0)` at 0x00761BBB; its presses (uOmS705ceil, 0x00B323A0, 0x00B32430, 0x00B324C0) for
// their parts (kS705PressParts).
constexpr std::uintptr_t kFnStageCollisionPart = 0x00728F90;
// aS705's table of its presses' collision parts (int32, 4 x {scr A, scr B, scr C, eff A, eff B}, the presses' set ids 11 to
// 14 in order): its update copies a press's row into the press (+0x19D4..+0x19E4) once it finds it (0x007617D8). The
// game-free copy is sewers_scene.h kSewersPressParts; the signature checks the game's.
constexpr std::uintptr_t kS705PressParts = 0x00F57AF0;
// The walk mesh's switch over a box (2026-12-17, verified-static), as uOmS705ceil uses it for its cell (0x00B32100 its top,
// 0x00B32250 the floor under it): the path finder is `void* __thiscall (owner = [kPathFinderOwner], int 0)`, ret 4 (it hands
// the owner on to the lookup of cAIPathFinding, 0x00767DD0); with its +0x14 set (the stage's walk mesh loaded),
// `void __thiscall (finder, const box*, int open, const float* frame)`, ret 0xC, opens or shuts the links of every triangle in
// the box (0x00BD9290 under the finder's lock). The box is the press's matrix (16 floats, its translation the press's base,
// +0x1990 = its set position, plus 110 up for the top) and its half extents (3 floats; 310 100 310 the top, 290 40 290 the
// floor: 0x00F676A8, 0x01031B38, 0x00F676AC, 0x010BCB4C), 16-byte aligned; the frame is kIdentity. Land (0x00B33560) opens the
// top and shuts the floor; Rise (0x00B33750) shuts both; Fall opens the floor once the press is up.
constexpr std::uintptr_t kFnPathFinder = 0x00727FA0;
constexpr std::uintptr_t kPathFinderOwner = 0x011B1894;
constexpr std::uintptr_t kFnWalkMeshBox = 0x00BDB170;
constexpr std::uintptr_t kIdentity = 0x011AF860;  // a 4x4 identity matrix the game passes as the frame
// The Refinery's scene (aS207, vtable 0x00F54DB8): its setup (slot +0x18, fastcall (scene)), after the scenes' base setup,
// lights the fires on its pipes (six effects, scene +0x650..+0x664) and shuts the walk mesh at them until the story's three
// valves are turned (flags 0x40..0x42). Nothing of it is needed for the stage to run (stage_fixes.cpp).
constexpr std::uintptr_t kFnS207Setup = 0x00744610;
// The four places a stage's own code adds a story ally (kFnPlayerAdd): s203 and s204 Josh, s207 Irving, s209 Josh; each is
// the address the call returns to (stage_guests.h).
constexpr std::uintptr_t kStoryGuestCalls[] = {0x0074170E, 0x00741F43, 0x0074455F, 0x007452B4};
constexpr std::uintptr_t kFnPlActTestStart = 0x00C91600;
constexpr std::uintptr_t kFnPlActTestUpdate = 0x00C76EA0;
constexpr std::uintptr_t kFnActionDefaultDone = 0x00C71510;
constexpr std::uintptr_t kFnEnemyChangeAction = 0x009D9DC0;
// Action tables ({DTI, 0} per id; vtable slots 0xE8 table, 0xEC count): uPlayer 0x0113AF80 (177),
// uEm10 0x01115950 (157).
constexpr std::uintptr_t kFnPlayerActionTable = 0x00B7F090;
// The player's dodge picker (0x00B6CEF0) before a dodge: the threat point at player+0x2E10, then
// this prep (thiscall on [player+0x2D64]+0x220, the player as its argument; it resets a motion
// state unless the player is reacting to damage), then ChangeAction(avoid_*, 0, 0, -1, 0).
constexpr std::uintptr_t kFnPlayerDodgePrep = 0x00B82F10;
// uCharacter's turn to the yaw at +0x1904 (thiscall: the character, frames; ret 4), virtual
// +0x154 in every character vtable: under 2 frames it sets the unit's Euler Y (FUN_0048A7F0 get,
// FUN_00489CE0 set; Y = theta faces (sin theta, cos theta)) to that yaw at once, else it stores a
// per-frame step (+0x1908, +0x190C frames left, flag +0x18DD bit 2) that the virtual at 0x00B55DF0
// applies. The co-op sync feeds it; the local player's own turning does not use +0x1904 (it reads
// 0 there). Static analysis 2026-11-03.
constexpr std::uintptr_t kFnCharTurnTo = 0x00B55D40;
// Motions (static analysis 2026-11-03, research/re5-engine-map.md "Motions"). A model's 16 motion
// list slots are at +0xA88; a motion id is slot << 8 | index into that list, played per layer
// (layer n at +0x380 + n * 0xE0; layer 0 the body). The resource manager [kResourceManager]'s get
// (thiscall: type DTI, path, flags; ret 0xC) returns a cached resource with a reference added;
// flags bit 7 makes it a lookup that never loads (a missing file is the game's fatal error).
// Its release takes the manager in EAX and the resource in EDI. The slot setter (thiscall: list,
// slot; ret 8) is reference counted and refreshes the layers; the character's motion call
// (thiscall: layer, id, blend frames, start frame, speed, flags; ret 0x18; flag 4: play once) is
// the one enemies use at vtable +0x16C and the player's own calls for its upper layers.
constexpr std::uintptr_t kResourceManager = 0x01234580;
// Its table of the resources in memory (static analysis 2026-11-11: the get 0x00448B70 hashes the
// path, 0x00449400, and looks it up, 0x00448D30): 0x800 buckets of 4 resource pointers at +0x1038;
// a resource holds its path at +4 (inline, lower case), the path's hash at +0x58 and its type's
// (its DTI's +0x20) at +0x5C.
constexpr std::size_t kResourceTable = 0x1038;
constexpr int kResourceTableSlots = 0x800 * 4;
constexpr std::size_t kResourcePath = 0x4;
constexpr std::size_t kResourceTypeHash = 0x5C;
constexpr std::size_t kDtiTypeHash = 0x20;
constexpr std::uintptr_t kFnResourceGet = 0x00448B70;
constexpr std::uintptr_t kFnResourceRelease = 0x00447020;
constexpr std::uintptr_t kFnMotionListSet = 0x005CCDD0;
constexpr std::uintptr_t kFnCharSetMotion = 0x0084CFF0;
constexpr std::uintptr_t kDtiMotionList = 0x0124B574;  // rMotionList
constexpr std::uintptr_t kDtiEffectList = 0x0124ABE0;  // rEffectList (build/dti_all.txt)
constexpr std::uintptr_t kDtiTexture = 0x0124A7E4;     // rTexture (build/dti_all.txt)
// A material's colour map and normal map setters (cMaterialStandard; thiscall (texture), ret 4): each holds the new
// texture and lets the old one go; the current ones at +0x24 and +0xD0. The game's ice look (uEnemy 0x009DAE90) sets
// effect\tex\0033\tx0033_BM / _NM on every material of a unit (+0xAC8) this way; its end (0x009DAF60) the model's
// own back from its table ([[unit+0xA80]+0x78], 0xA0 an entry: +0x18 colour, +0x1C normal).
constexpr std::uintptr_t kFnMaterialSetColourMap = 0x005F4870;
constexpr std::uintptr_t kFnMaterialSetNormalMap = 0x005DC010;
constexpr std::size_t kMaterialColourMap = 0x24;
constexpr std::size_t kMaterialNormalMap = 0xD0;
constexpr std::size_t kUnitModel = 0xA80;
constexpr std::size_t kModelMaterialTable = 0x78;
constexpr std::size_t kModelMaterialSize = 0xA0;
constexpr std::size_t kModelMaterialColourMap = 0x18;
constexpr std::size_t kModelMaterialNormalMap = 0x1C;
constexpr std::uint32_t kTextureTypeHash = 0x241F5DEB;  // its +0x20, the archives' type of a .tex
// Models (static 2026-11-24, for Uroboros Wesker on the player). A unit's model set is its vtable +0x4C, the base
// 0x00585F60 (thiscall (rModel), every uModel class's, the player's too): it lets the old model go (+0xA80), frees and
// rebuilds the joints (+0x318, 0x90 each, count +0x314 from the model's +0x64), the bone map (+0x31C = model + 0x120),
// each motion layer's buffer (count +0x374), then (0x005867E0) the materials (+0xAC8 from the model's table +0x78) and
// its shadow parts; it holds its own reference to the new model. Its +0x48 (0x008301B0) is the same set keeping the
// unit's +0x120, the way the game's player copy (uOmPlCopy, 0x00AEE250) puts a player's model on itself at run time.
// What else reads joints looks them up by bone id every frame and skips a missing one (uChain 0x0060FDC0, uCloth
// 0x0061DF90 rebuilds itself on a new model, joint-ex 0x00C4EC80, attached units by joint number 0x00489860).
// A motion on any model's layer: 0x0059E880 (thiscall (layer, slot << 8 | index, blend, start, speed, flags), ret
// 0x18; flags 4 as the enemies' attacks, 0 as their waits); kFnCharSetMotion is uCharacter's wrapper of it. The layer
// count: 0x005CCE40 (thiscall (count)), before the model is set. A bare model unit: uOmPlCopy_Wep (the player copy's
// guns), made by its DTI's new (0x00AEE110, cdecl, allocates 0x1A20 and constructs), registered in group 0xD
// (kFnUnitRegister), its +0x88 (flag 0x800 of +4, the boss sets 1 on its arm) and attached with vtable +0x34.
constexpr std::uintptr_t kDtiModel = 0x0124B598;          // rModel
// rArchive (build/dti_all.txt: size 0x70, type hash 0x73850D05, checked before use): what the loader's requests load
// ("Image\Archive\uWp02", no extension), each of its entries a resource of its own in the manager's table.
constexpr std::uintptr_t kDtiArchive = 0x0124B604;
constexpr std::uint32_t kArchiveTypeHash = 0x73850D05;
constexpr std::uintptr_t kFnModelSet = 0x00585F60;        // vtable +0x4C
constexpr std::uintptr_t kFnModelSetKeep = 0x008301B0;    // vtable +0x48
constexpr std::uintptr_t kFnModelSetMotion = 0x0059E880;
constexpr std::uintptr_t kFnModelSetLayers = 0x005CCE40;
constexpr std::uintptr_t kFnPropNew = 0x00AEE110;         // uOmPlCopy_Wep's DTI new
constexpr std::uintptr_t kVtableProp = 0x00FFA4F0;        // uOmPlCopy_Wep
constexpr int kPropUnitGroup = 0xD;
// A joint's link to another model's joint (ConstraintJointToJoint, its vtable; DTI name at 0x0120C018): uEm8c's start
// (0x0094FED0) puts one on each of the arm's joints 1, 2, 5, 6, 10, 11, 12 (its table 0x0111C3A0), to his 1, 2, 5, 237,
// 10, 11, 12, which is what keeps the arm on Uroboros Wesker's shoulder: the arm's motions animate only its own bones.
constexpr std::uintptr_t kVtableJointLink = 0x00F71918;
// The Mercenaries end message's send (static 2026-11-28, the finale's black screen): thiscall on the session manager
// [kNetworkManagerGlobal] (kind, countdown as float), ret 8. The countdown's update (0x00717850) sends kind 0 once, as
// its state goes 0 -> 1; in solo the send calls the end handler (0x00792830) at once, which drops it for good when the
// player is not a live unit or is "in death" (0x00B6B330: health exactly 1 among its tests), leaving the match in state
// 1 behind the stage change's black fade. Sent again with kind 0 it is the same time-up.
constexpr std::uintptr_t kFnMercEndSend = 0x00792A70;
constexpr std::uintptr_t kFnJointLinkApply = 0x00CEAD30;  // its +0x14: thiscall (joint, unit); +4 its parent model
// Starting an effect list on a unit, the game's way (static analysis 2026-11-11): the starters
// (0x007723E0 and its kin, called by every enemy and weapon) build the list's path, get it with a
// get that loads a missing file (the game's fatal error), then call the creator on the effect
// manager [kEffectManager]: thiscall (list, unit, joint -1, offset, 4, settings, group; ret 0x1C).
// It makes the effect (the manager's vtable +0x40), binds it to the unit (it follows it), copies
// the settings' scale and registers it with the unit manager under `group` (0x12 core lists, 0x14
// stage ones, 0x13 the others: 0x00770650). The enemies' own call (0x00853DEF) passes the offset
// kEffectOffsetZero and the settings kEffectSettingsDefault. The mod gets the list lookup-only
// instead, so a list no archive in memory holds is skipped, never loaded.
constexpr std::uintptr_t kFnEffectCreate = 0x00771E60;
// Its sibling at a world position (static 2026-11-30): thiscall on the effect manager (list, position (3 floats), offset, 2,
// settings, group; ret 0x18), as the hand grenade's own explosion starts its look (its flight update 0x00B9FF90 builds the
// list from the descriptor {0, 0, 0, 0x14} through 0x00772200, which gets the list loading a missing file, then calls this
// with the grenade's +0x30): the effect made by the manager's vtable +0x40, set up at the position (0x004E3DF0), its scale
// from the settings +0x10..+0x18 and registered under `group`; returns its id (+0x1E8).
constexpr std::uintptr_t kFnEffectCreateAt = 0x00771BF0;
// A unit's draw switch (vtable +0x88 of uBioModel's kin: the grenades', uOmPlCopy_Wep's): thiscall (bool), sets or clears bit
// 0x800 of the unit's +4 flags; the grenade's flight update calls it with 0 as it explodes (the model is no longer drawn).
constexpr std::uintptr_t kFnUnitSetDraw = 0x00B540A0;
constexpr std::size_t kUnitVtableSetDraw = 0x88;
constexpr std::uintptr_t kEffectManager = 0x01249C5C;
constexpr std::uintptr_t kEffectOffsetZero = 0x01249CF0;
constexpr std::uintptr_t kEffectSettingsDefault = 0x010E3BB0;
// The effect manager's stop of an effect by the id its start returned (the creator returns it):
// thiscall on [kEffectManager] (id), ret 4.
constexpr std::uintptr_t kFnEffectStop = 0x007712C0;
// uWp21 (the flamethrower)'s fire, its vtable +0x1C8 (static analysis 2026-11-11): thiscall
// (attack data), ret 4. It sets the firing flag (0x00B95810: +0x1C10 = 1), stops the stream effect
// it holds (+0x1C8C, kFnEffectStop), starts the stream wp2100 at joint 0 into +0x1C8C and wp2104
// (not kept) through the descriptor starter 0x007723E0 (thiscall on the manager: descriptor, unit,
// joint, offset, 4, settings; ret 0x18), and keeps the attack data at +0x1C80. Its update (vtable
// +0x1C, 0x00BBC8C0) turns up to 16 points of +0x1C8C's particles into hits (0x004E4120 reads them)
// and plays the flame's sounds while +0x1C8C is set: the flame's look and its hits are that effect.
constexpr std::uintptr_t kFnWp21Fire = 0x00BA4E00;
// uWp21's charge mode (fastcall: the flamethrower; static 2026-11-23): the unit is moved to a fixed
// spot (0x01032578..0x01032584: the story's pump), plays its motion 0x2B, is let go of the player
// (vtable +0x5C, +0x3C, +0x40) and +0x1C88 (mbChargeMode) = 1. Called by the player's put action
// (0x00C80630) for the flamethrower when the put is a charge (the action's +0x20 = 1) and a uWp21
// exists (0x006187F0 with its DTI 0x01204314), by the co-op message 0x0078AC30 and by 0x00BBCED0.
constexpr std::uintptr_t kFnWp21Charge = 0x00BA5470;
// Giving an item to the partner (static 2026-12-12, research "Giving an item to the partner"): the give action (player action
// 0x5B, vtable 0x01045174, its update 0x00C746B0) hands over the record in the hands. Offline and split screen it calls
// 0x00B5A8E0 -> 0x007E9BD0 (the player manager's lock) -> this, stdcall (giver, receiver, the record's grid cell), ret 0xC:
// it makes the record in the receiver's grid with its upgrade bytes (+0x20..+0x28), takes back the receiver's record held out
// in exchange (state 3, 0x00C4BA20) and clears the giver's. It returns 2 for a give it refuses (the same player, no record,
// a gun the receiver already holds), and its caller goes on without looking: nothing changes hands.
constexpr std::uintptr_t kFnGiveItem = 0x007E7780;
// Online (game work +0x56C set) the give action calls this instead, thiscall on the giver's network part (uPlayer+0x2F30,
// its +4 the player), no arguments, plain ret: it returns at once for a copy of the other PC's player (+0x2DA8 == 2), counts
// the room in this PC's copy of the receiver's grid (cells 0..8; a record there in state 3 takes the whole stack), takes the
// in-hands record out of the giver's grid and sends co-op message 8 (count << 16 | item). The receiving PC's 0x00786880 ->
// 0x00C65A10 makes the record from the item and count alone (no upgrade bytes in Mercenaries). A return before the message
// is the game's own "nothing given".
constexpr std::uintptr_t kFnNetGiveItem = 0x00C65750;
// The receiving PC's side (the co-op handler 0x00786880 for message 8): thiscall on a network part, (receiver, item, count),
// ret 0xC. It sends back the receiver's record held out in exchange (state 3) in cells 0..8 and makes the item in its cell;
// else it tops up the item's stacks, makes it in a free cell, or sends it back to the giver (message 8) when none is free.
constexpr std::uintptr_t kFnNetReceiveItem = 0x00C65A10;
// Co-op message 0x11, one cell of a player's grid to the other PC (static 2026-12-20, o-looks; research "The partner's copy's
// grid"): thiscall on the player's network part (the pointer at uPlayer + off::kPlayerNetPart, whose +4 is the player), (cell),
// ret 4. It sends nothing offline (game work +0x56C), for a copy of the other PC's player (+0x2DA8 == 2) or while aGame's +0x58
// is set; else 0x00792E70 (thiscall on [0x01249C1C]: player, 0x11, cell) -> 0x0078BB80 sends 20 bytes for a cell below 12: the
// player's number, the cell, the record's state (+0x1C), item, count and nine level bytes (+0x20..+0x28), the launcher's round
// kind. The game sends it only for a giver's cell after a give (0x00C65750). The receiving PC's 0x0078BC90 (the co-op
// dispatcher 0x00793C40's type 0x11) writes it into its copy of that player: no item clears the cell's record with its gun
// (0x00C4C4E0 (1)), the same item takes the count, another clears it and makes the record anew (0x00C4B480 with the cell, the
// levels, the player and its hand joint +0x2628/+0x262C), then the state. Its copy's hands follow the game's own stream
// (0x00C65450: the cell in the hands, 4 bits; 0x00B73B50 (cell, 0) when it changes), not the record.
constexpr std::uintptr_t kFnCoopSendRecord = 0x00C64EB0;
// uWp21's hand link (static 2026-12-03): its pre action-update hook (0x00BA4FF0, from the vtable's 0x0102D25C) ties two of
// its joints to the player every frame through two links (0x0085D530, thiscall: parent, joint, offset, turn), the gun's
// at +0x1CD0 to the player's hand and the tank's at +0x1D00 to joint 2. The hand is the player's +0x2628 (Chris's) or
// +0x262C (Sheva's) by +0x1AF9 (kWp21HandLinkHand), but the hand's offset by +0x1AF8, the body
// (kWp21HandLinkBodyCheck): Sheva's body gets 0x010BCB6C (0, -4, 0) and the half turn 0x010BCBE0 (pi, pi, 0), which
// only Sheva's hand needs. The game's own hold table (0x011B28C0 + row * 0xB0; the flamethrower's row 30, its item's
// +0x3C) agrees: its half turn (0, 0, pi) is in the Sheva body + Sheva hand cell only, the Sheva body + Chris hand cell
// all zero. The character table (0x010FC128) gives Sheva's body with Chris's hand to Jill (all four costumes),
// Excella and Rebecca: they held the flamethrower turned round, its flame shot behind or beside them (the user on the
// Deck, 2026-12-03: "it spawn the wrong way on jill battle suit ... shooting backwards or sideways"). The fix (engine
// ApplyCodeFixes) makes the check read +0x1AF9: Chris (0, 0) and Sheva (1, 1) as before, the mixed ones Chris's hand's.
// The jz that follows (0x00BA521A) uses that compare's flags; only movss and xorps lie between them.
constexpr std::uintptr_t kWp21HandLinkBodyCheck = 0x00BA51D4;  // cmp byte [ebx+0x1AF8], 0
constexpr std::uintptr_t kWp21HandLinkHand = 0x00BA5250;       // cmp byte [ebx+0x1AF9], 0; the hand's joint
// The game's renderer and its Direct3D device (2026-12-04, verified-static; a tester's PC refused the mod's throwaway
// probe device, "d3d9 probe device creation failed: 0x80070057", so no overlay and no Rogue menu look): the renderer's
// constructor 0x00451580 stores itself at 0x012345D4 (`mov [0x012345D4], ebx` at 0x00451742); its setup 0x00450F10 keeps
// Direct3DCreate9(0x20) at +0x3C and creates the device into +0x34 (`mov eax, [edi+0x3C]; mov edx, [eax]; lea ecx,
// [edi+0x34]; push ecx` ... `mov edx, [edx+0x40]` IDirect3D9::CreateDevice, 0x00451458), then calls the device at +0x34.
constexpr std::uintptr_t kRenderInstance = 0x012345D4;     // the renderer object (0 until it is built)
constexpr std::uintptr_t kRenderInstanceStore = 0x0045173E;  // mov byte [ebx+0x1C], 1; mov [0x012345D4], ebx
constexpr std::uintptr_t kRenderCreateDevice = 0x00451458;   // the CreateDevice call's out pointer, renderer +0x34
// The camera system, sCamera (sBioCamera, DTI 0x011B1950; static analysis 2026-11-11): its instance
// here (set by its constructor 0x0043FB20, cleared by its destructor), its 8 viewports (property
// mViewport, sCamera::Viewport 0x5E0 bytes each, from +0x30), each with its camera (mpCamera +4)
// and mActive (+0x10). A camera (uCamera, properties 0x004D4010) keeps the far plane +0x18, the near
// +0x1C, the aspect +0x20, the vertical field of view in degrees +0x24, the eye +0x30, the up +0x40
// and the target +0x50; its view (0x00835C20 -> 0x006D1030) and projection (0x00835C50 ->
// 0x006D1650) are right handed with row vectors (rm/screen_fx.h does the same).
constexpr std::uintptr_t kSCameraInstance = 0x0123457C;
// sPlayer's add-player (thiscall on [kSPlayerInstance]: slot, character, costume, a game work value
// for +0x4C0; ret 0x10): refuses a slot in use; fills the save's player entry of that slot from
// the character table (0x00C92D60 on save + slot data + 0x23300: the entry at +0x10 + slot*0x50,
// its items at +0x150 + slot*0x420), sets game work +0x480 (control: 1 = computer), +0x490 (-1)
// and +0x4C0 for the slot, creates the player (0x007E9800 -> 0x007E9730: unit group 6, number
// +0x2D9C) and sets the slot's bit in game work +0x478. The Port stage's own code (0x00741690)
// adds Josh this way: (2, 4, 0, 0), then sets +0x2DAC |= 1 and his position (+0x30).
constexpr std::uintptr_t kFnPlayerAdd = 0x007E9A50;
// The game's per-gun data, indexed by the item's low byte (research/re5-engine-map.md "Gun stat tables").
constexpr std::uintptr_t kWeaponRecords = 0x011B5170;       // 0x140 bytes each (0x00770380)
constexpr std::size_t kWeaponRecordSize = 0x140;
constexpr int kWeaponRecordCount = 0x50;
// A weapon record's "never uses a round" (int32): 1 makes the may-use-a-round check 0x00C4C200 say yes before anything of
// the slot but its infinite bit; the longbow's (0x0F) and the Gatling's (0x15) are 1 in the dump, every gun's 0 (2026-11-30).
// The fire action's update (cPlAction_pl_act_weapon_fire, 0x00C89F30) calls the check, else takes a round (0x00C4C1E0, its
// only caller) and asks the has-rounds check 0x00C4C2F0; the longbow fires through that action too (no other player
// action fires a weapon).
constexpr std::size_t kWeaponRecordNoRounds = 0x14;
// A weapon record's laser sight (int32, the property "mbLaserSight" its property list 0x007EDA30 registers at +0x88; static
// 2026-11-30): 1 for every gun the game draws a laser for (M92F, VZ61, S75, SIG556, PX4, the Gatling, the rocket launcher),
// 0 for the longbow, the stun rod and the knife. Beside it in that list: +0x0C mLaserLength (5000 for the longbow as for the
// handguns, 100000 the S75), +0x8C mFrameDispLaserReadyBegin, +0x90 mFrameDispLaserFireAfter, +0x94 mLaserDir, +0x98
// mScopeType, +0x9C mbKnife. The sight itself is a unit, uLaserSight (DTI 0x011F7364); where the game makes it was not traced.
constexpr std::size_t kWeaponRecordLaserSight = 0x88;
constexpr std::uintptr_t kWeaponCapacityLevels = 0x011C06A0;  // int32 rounds by LvBulletMax
constexpr std::uintptr_t kWeaponReloadLevels = 0x011C0664;    // float time multiplier by LvReloadSpeed
constexpr std::size_t kWeaponLevelStride = 0x1E8;
// The same rows for LvFireSpeed (float: the time between shots; one level per gun in the game, the rest 1.0)
// and LvThrough (float: enemies a shot goes through; levels on the P8, MP5, L. Hawk, M29 and M500), the cItem
// property list's (research/re5-engine-map.md "Gun stat tables").
constexpr std::uintptr_t kWeaponFireLevels = 0x011C0628;
constexpr std::uintptr_t kWeaponPierceLevels = 0x011C0718;
constexpr std::uintptr_t kWeaponCriticalLevels = 0x011C06DC;  // float by LvCritical (0x00B95470; research "Gun stat tables")
// LvPower's row (float: the damage at each level; a level the gun lacks reads 1.0), read for the SHOP's gun numbers
// (gun_stock_read.h; research "Gun stat tables": verified static against the runtime dump, M92F 150 / 170 / 190).
constexpr std::uintptr_t kWeaponPowerLevels = 0x011C05EC;
// A player's execution (a chainsaw's, every enemy kill move, the die_* actions): thiscall (player
// number, or -1 for the first one down). Starts the death camera that ends in the game over; only
// the campaign's mode filters which player it is for (research/re5-engine-map.md).
constexpr std::uintptr_t kFnPlayerDeathEvent = 0x0076D9F0;
// The death event's camera (2026-12-02, static, the user: "dogs killing spawned sheva making the camera stay on her"): it
// hands every live viewport of sCamera ([kSCameraInstance]) the victim's own camera (uPlayer +0x1040, the player's camera
// virtual +0xD4 at 0x0084F6D0) through kFnViewportsCamera (thiscall (sCamera, camera); for each of the 8 viewports whose
// camera's +4 & 7 is 1 or 2, viewport +4 = camera; 32 callers: the event scenes too), and sets sCamera +0x2FF8 = 1, app
// flags 0x200 and the event word's 0x8000 (the cockpit and the grid hidden). kFnDeathCameraReset (fastcall (sCamera))
// clears those three; the match UI 0x009E16A0 calls it, then the death event again for the first dead or frozen player,
// every frame the death camera is on outside the campaign.
constexpr std::uintptr_t kFnViewportsCamera = 0x0076C770;
constexpr std::uintptr_t kFnDeathCameraReset = 0x0076B9E0;
// The dying camera (2026-12-16, static; Discord "Adjule (mutated dog) grab that kills breaks co-op" 1582433213698154596):
// outside the campaign a player whose health comes to 1 (0x00B79CE0, and 0x00B738F0 for a health sent by the other PC) has
// their own camera shown in their partner's viewport (0x0076BD60, thiscall (sCamera, viewport, camera), their only caller:
// the viewport's own camera kept at sCamera +0x3014[viewport], the shown one at +0x3034[viewport], a bit a viewport in the
// byte +7 of [+0x3000]) and uPlayer +0x1BA8 set to [0x011B27B4] +0x3D0 seconds. kFnDyingViewRestore (fastcall (sCamera))
// puts every kept camera back; called when that countdown ends (0x00B7CDD0), when the health rises again, and first thing by
// the death event. The countdown runs in uPlayer's normal update (virtual +0x1D4, 0x00B7EC00, from its state 1's
// 0x00B5A190), and that state ends for good once +0x2D8C has 0x40000000, which the death function 0x00B7A120 sets (state 2's
// 0x00B64B90 only asks for the game over). The dog's kill runs 0x00B7A120 on its first frame (cEm30PlEvent_NeckBiteFinTH,
// 0x0087F590), a second or so after the bite brought the health to 1, and never calls the death event.
constexpr std::uintptr_t kFnDyingViewRestore = 0x0076BCA0;
// One viewport's camera (2026-12-25, static; Discord "Adjule (mutated dog) grab kills (still) breaks co-op" 1585851395037331639):
// thiscall (sCamera, viewport, camera) writes sCamera +0x34 + viewport * 0x5E0 (the viewport's mpCamera) under sCamera's lock;
// the dying swap 0x0076BD60 and a player's own override 0x00B665C0/0x00B66640 (uPlayer +0x2A18 its kept camera, +0x2A1C
// seconds) set a half through it. Which player a viewport shows is sCamera +0x2F68[viewport] (off::kSCameraViewPlayer, read
// by 0x0076A1E0, a player's number to its viewport). Every viewport at once is kFnViewportsCamera, which 0x008380C0 (a
// uCameraCtrl's event begin, from a player's motion that carries a camera: 0x00B56310, its end 0x00838110) calls after
// keeping the viewports' cameras (0x0076B850, two deep at sCamera +0x2FAC/+0x2FB0, given back by 0x0076D7A0) when the
// camera has no owner (+0x140, its player). Which camera the dog's kill leaves in both halves is not known yet: neither
// player's own (the log says "another"), and no cEm30 code calls these; the mod's split-screen fall lines now name it.
constexpr std::uintptr_t kFnViewportCameraSet = 0x00439730;
// The match's game-over check (fastcall (state object), 3 callers in the main loop's states): with
// app +0x10438 & 0x8000000 set it switches the main state to 9, the game over (M10 F6: the flag is
// set by more than the death camera; in a split-screen match one player's death sets it).
constexpr std::uintptr_t kFnGameOverCheck = 0x00719F10;
// A message handler of the match (thiscall (sender, message), ret 8; one of the dispatch table's
// thunks at 0x00792D61, and called with sender -1 from 0x00792ADA): in a split-screen match (game
// work +0x58 mode 2 or 5) it checks the players (0x007E6220, 0x007E6370, 0x00B6B330), then writes
// the Mercenaries phase 2 (game work +0x67C) with message +8 and +0xC into +0x680/+0x690 and asks
// the application for 0x80000000: the match's end. Suspected (2026-11-21, not yet seen) to be what
// one player's fall sends, freezing the other (the user: "the other player's hud weapons and
// movement are disabled, basically is a softlock").
constexpr std::uintptr_t kFnMercEndEvent = 0x00792830;
// The application's request words (thiscall (flags, index), ret 8): ORs `flags` into +0x1043C +
// 4 x index (index 1..3; +0x1043C itself is their OR, rebuilt each frame at 0x0077E380). Word 1's
// 0x400000 stops every player's input (sBioPad's lock bytes); a split-screen fall asks for it from
// the game-over check (0x00719F8B) and from the UI right after the execution event (0x009E1754).
constexpr std::uintptr_t kFnAppRequestWord = 0x00726170;
// uPlayer (thiscall, bool): "dead or frozen" - its virtual +0x15C, or +0x1364 == 1 with +0x1BAC at
// or under 0, or bit 1 of the action flags (+0x2D7C) or of +0x2D98, else the application's freeze
// flag 0x20000000 - and "in the death sequence" (the same without the freeze flag). Some 45 places
// ask them; in a split-screen match a "dead" player freezes the other (the game-over check, the UI
// at 0x009E16A0).
constexpr std::uintptr_t kFnPlayerDeadOrFrozen = 0x00B6B380;
constexpr std::uintptr_t kFnPlayerInDeath = 0x00B6B330;
// aGame (the match's game task: [kLinkUnitRoot] + 0x382C, DTI name "aGame") keeps a byte per player
// at [+0x348][player]: the player is "off" (its read, 0x007162D0, has some 20 callers; the cockpit
// draws no weapon rings for a player that is off). Its setter 0x00719590 (thiscall (player, on,
// every view), ret 0xC) also sets the player's +0x2D64 -> +0x624 byte (0x00B5C470), its views
// (virtual +0xCC) and bit 0x800 of +0x2640 -> +4. A co-op fall does not call it (2026-11-21).
constexpr std::uintptr_t kGameTaskOffset = 0x382C;
constexpr std::uintptr_t kGamePlayerOffBytes = 0x348;
// The setter (thiscall on aGame (player 0..3 as sPlayer's list index, on, every view), ret 0xC): the scenario note
// (0x00CC2D30, cScenarioArg_Note) calls it on its player with 0x00768C10's answer in ECX (no arguments: the link root's
// +0x382C task while its DTI chain holds aGame, else null), and its note then waits for a pad press, so the pad is still
// read. With every view set its virtual +0xCC call is the same on and off (0xF). verified-static (2026-11-29)
constexpr std::uintptr_t kFnPlayerEventMode = 0x00719590;
constexpr std::uintptr_t kFnGameTask = 0x00768C10;
// uIdCockpit00 (the in-match HUD of one view, the weapon rings): its move (0x009F8FC0) first sets
// its player (+0x1A0) and that player's partner (+0x1A4, a live player or null; SetPlayer
// 0x009ED920), then asks its rings decision (thiscall, only the move calls it): it clears +0xC3,
// then sets it to 1 unless the stage is 109, the application is in a menu or frozen (+0x1043C &
// 0x8000, flags & 0x60000600), aGame +0x138 or the player's off byte is set, its player is not a
// live player or is dead (its virtual +0x15C, bit 1 of its action flags), and in a split-screen
// match (game work +0x58 not 1) the same for its partner (null skips it), its player's +0x2DA8,
// game work +0x79C or 0x0076C740 says no. With +0xC3 at 0 the move draws no weapon rings. (The
// inventory grid is another object, uIdWpSlot00 below.)
constexpr std::uintptr_t kFnCockpitRingsCheck = 0x009F1020;
// A player's HUD side (static 2026-11-30). The player's set-up looks its character and costume up in the character table
// (0x007EB9A0: 0x010FC128, 40-byte records keyed (character +4, costume +8); +0x14 into the player's +0x1AF8, +0x18 its size
// into +0x1E10 and the unit's scale, +0x1C into +0x1AF9) and makes its HUD objects (0x00B7E81B..0x00B7E8DC): the cockpit
// (uIdCockpit00, kept at player +0x2640) takes the player's number into +0x1A8 and +0x1AF9 into +0x1AA; the scope
// (uIdScope00, +0x2644) +0x1AF9 into +0x25; the map (uIdMap00, +0x264C) +0x1AF9 == 1 into +0x6DC; the inventory grid
// (uIdWpSlot00, +0x2650) +0x1AF9 into +0x38. The cockpit's layout (0x009ED390, when its +0x18 asks for it) places it at x 128
// with +0x1AA 0 and x 1152 with 1 (the table 0x011F50F0), measured from the right (its anchor 0xD; its pieces spread by +1
// and -1): 0 is the right-hand HUD (Chris's and everyone's), 1 the left-hand one, Sheva's costumes' only (the user's Krauser
// over Sheva's, 2026-11-30: "HUD is still on the left"). +0x1AF9 itself is read in 101 places (actions, enemies, weapons):
// only the HUD objects' copies are the mod's to change.
constexpr std::uintptr_t kPlayerHudSide = 0x1AF9;
constexpr std::uintptr_t kPlayerHudCockpit = 0x2640;
constexpr std::uintptr_t kPlayerHudScope = 0x2644;
constexpr std::uintptr_t kPlayerHudMap = 0x264C;
constexpr std::uintptr_t kPlayerHudWpSlot = 0x2650;
constexpr std::uintptr_t kCockpitSide = 0x1AA;
constexpr std::uintptr_t kCockpitRelayout = 0x18;
constexpr std::uintptr_t kScopeSide = 0x25;
constexpr std::uintptr_t kMapLeftSide = 0x6DC;  // 1: the left-hand HUD's map (+0x1AF9 == 1)
constexpr std::uintptr_t kWpSlotSide = 0x38;
constexpr std::uintptr_t kVtableCockpit = 0x00F9E480;
constexpr std::uintptr_t kVtableScope = 0x00FA8770;
constexpr std::uintptr_t kVtableMap = 0x00FA6B48;
constexpr std::uintptr_t kVtableWpSlot = 0x00FACED4;
constexpr std::uintptr_t kCockpitPlayer = 0x1A0;
constexpr std::uintptr_t kCockpitPartner = 0x1A4;
constexpr std::uintptr_t kCockpitRingsOn = 0xC3;
// The cockpit's two rings (static 2026-12-20, the mod's own health ring, cockpit_hud.h). The move (0x009F8FC0) clears the
// draw byte (kSpriteDraw) of every sprite, brings the rings' states up to date, calls the draw (0x009F8CF0, its only caller)
// and hands the lit sprites on. The draw: the clock (kFnCockpitDrawTimer: digits kCockpitClockFirst..Last), then nothing more
// with +0xC3 at 0; else, +0x1AB at 1, for ring 0 (the player +0x1A0) and 1 (the partner +0x1A4) its gauge, its alert, the
// weapon's heat (ring 0), the name, READY/HELP/DYING or the picture and the digits, and last kFnCockpitGivenItem
// (thiscall (cockpit, ring byte), ret 4): the "given this item" popup left of the ring, nothing of the ring's own. Only that
// draw calls it (0x009F8E04), so what is lit as it starts is the clock, the rings' own sprites and the first ring's popup.
// After both, the ring's flash (sprite kCockpitFlashSprite, its draw byte copied from +0xDE: set by 0x009EF850, taken back
// by 0x009F8100's own timer), then the request, the item got and passed, the tutorial, the reticle, the money, the key items.
constexpr std::uintptr_t kFnCockpitGivenItem = 0x009F8970;
constexpr std::uintptr_t kCockpitRingsDraw = 0x1AB;   // u8: 1 the rings are drawn
constexpr std::uintptr_t kCockpitAlpha = 0x1B8;       // float 0..1: how visible the rings are (their fade in, their idle fade)
constexpr std::uintptr_t kCockpitFlash = 0xDE;        // u8
constexpr int kCockpitFlashSprite = 133;              // [0x01122658]
constexpr int kCockpitClockFirst = 286, kCockpitClockLast = 293;
constexpr std::uintptr_t kSpriteDraw = 0x8;           // u8
constexpr std::uintptr_t kCockpitRingMood = 0x208;    // int32 a ring: 0 as usual, 1 READY, 2 HELP, 3 dying, 4 as good as dead
// A ring's state: cockpit + kCockpitRing + ring * kCockpitRingStride.
constexpr std::uintptr_t kCockpitRing = 0xEC;
constexpr std::uintptr_t kCockpitRingStride = 0x54;
constexpr std::uintptr_t kRingHealth = 0x0, kRingMax = 0x8;
constexpr std::uintptr_t kRingLagging = 0xC;          // the health the gauge's tail still shows after a hit
constexpr std::uintptr_t kRingInfinite = 0x20;        // u8
constexpr std::uintptr_t kRingLoaded = 0x28, kRingCapacity = 0x2C, kRingReserve = 0x34;
constexpr std::uintptr_t kRingEmpty = 0x45;           // u8: EMPTY shows over the picture
constexpr std::uintptr_t kRingGun = 0x46;             // u8: a gun's unit is in the hands
constexpr std::uintptr_t kRingItemKind = 0x50;        // int32: 0 nothing with a count, 2 a gun with rounds to load
// The seconds a dying player has in all (fastcall (uPlayer) -> float on the FPU): kPlayerLastPointTimer starts from it.
constexpr std::uintptr_t kFnPlayerDyingTime = 0x00B65170;
// A weapon unit's heat (the gatling, the laser): shown while the byte +0x1C3F is set; +0x1C40 overheated; +0x1C68 0..1
// (0x009ECC40, 0x009ECF20 for ring 0, from the player's grid's held record's unit, 0x00C4D9B0(0xE) on +0x21A0).
constexpr std::uintptr_t kWeaponHeatOn = 0x1C3F, kWeaponOverheated = 0x1C40, kWeaponHeat = 0x1C68;
// cOpeWpSlot (a player's inventory grid, player +0x2654; vtable 0x010435B0) update, thiscall
// (player, pad), ret 8, from the player's move (0x00B83533, 0x00B8CD65, 0x00B8CE1B): the grid opens
// only off stages 100, 109 and 111, without application flags 0x600 or 0x08001000 (the game over
// among them), aGame +0x138 or the player's aGame bytes (+0x348, +0x34C).
constexpr std::uintptr_t kFnWpSlotUpdate = 0x00C6C420;
// uPlayer's "may act" check (thiscall, bool): no when +0x1364 is 1, when it is dead (virtual +0x15C,
// health at or under 0) or +0x1BCC is above 0, and in a split-screen match (game work +0x58 not 1)
// when its partner (0x00B5BED0 (1)) is dead. The inventory grid's open check (0x00C698B0, also
// application flags 0x60000000, action flags bits 1, 6 and 8, 0x00B5AB30) asks it, and so do five
// of the player's moves (0x00764895, 0x00B828D7, 0x00B840D3, 0x00B898BE, 0x00B89BDE).
constexpr std::uintptr_t kFnPlayerMayAct = 0x00B6A820;
// Whether the boss Jill's prompts are offered (cdecl (enemy, player number), bool): 0x0093CFC0 her grab's (kinds 0, 1, 4 and
// 6), 0x0093CDD0 her partner's call to her (kind 7); registered with her action table at 0x00947E80 through 0x00764480, their
// press 0x0093C210. The clone's (uEm83) grab: 0x009319E0. A press puts the player in cOmEventPL_ActPre (DTI 0x011F74F0), where
// they stand until the enemy's cEm84ActCaught takes over (action 0x3A through its vt+0x390): refused, they stand there for good.
constexpr std::uintptr_t kFnJillGrabPrompt = 0x0093CFC0;
constexpr std::uintptr_t kFnJillCallPrompt = 0x0093CDD0;
constexpr std::uintptr_t kFnCloneGrabPrompt = 0x009319E0;
// uPlayer's partner (thiscall (1), ret 4): its +0x2A74.. links, each kept only while it is a live
// player (0x007E6370).
constexpr std::uintptr_t kFnPlayerPartner = 0x00B5BED0;
// uPlayer's "may take this item" (0x00B65BF0, thiscall (item, ?, ?), ret 0xC; the ground item's
// prompt and its take ask it): a weapon already held says no, then outside the campaign (game
// work +0x58 not 1) it says no while the partner (kFnPlayerPartner, called here) is dead - bit 1
// of its action flags or of +0x2D98 - before it looks at the inventory: a co-op survivor got the
// game's red FULL with 7 of 9 cells free (2026-11-21). The call's own target is replaced.
constexpr std::uintptr_t kPickupPartnerCall = 0x00B65CD7;
// Wesker's L3+R3 (the Wesker and Uroboros Wesker workshop, 2026-12-28, static): the player's action choice from his inputs
// (0x00B83C10, called by 17 of the player's actions' updates) starts the taunt (cPlAction_pl_act_provoke, id 0x2F, through
// 0x00B5D9C0) on the taunt's input flag (+0x253 of its input block) first, then for a class whose id is 3 (pl03, every Wesker:
// 0x00715B90) that may act (0x00B6A8F0: not at 1 health, not dying, not held) on the input flag +0x26B with more health than the
// dash costs (the param table's +0x80, plus 2), cPlAction_pl_act_attack_knee_bazooka_first (id 0x47, through 0x00B5E4A0): his
// health-costing speed dash (knee_bazooka_first/second/fail play his own 0x116/0x117/0x118 and his dash's effects pl0331..34).
// The mod's L3+R3 for him: that call starts the taunt (0x00B5D9C0, the same arguments) and the health check is gone (its JLE
// NOPed), so he taunts as anyone does, his own taunt 0x1BC playing (the provoke's start 0x00C8D8E0 plays 0x1BC for every class).
constexpr std::uintptr_t kWeskerDashChoice = 0x00B83FD4;    // CMP EAX,3 after the class id: the signature's start
constexpr std::uintptr_t kWeskerDashHpJump = 0x00B84006;    // JLE (7E 24) past the dash when his health is too low
constexpr std::uintptr_t kWeskerDashCall = 0x00B8401B;      // CALL 0x00B5E4A0 (E8 80 A4 FD FF): the dash's start
constexpr std::uintptr_t kFnStartProvokeFor = 0x00B5D9C0;   // cdecl (player, his pad, 0, 0, 0.0): ChangeAction(0x2F) on him
constexpr std::uintptr_t kFnStartKneeBazookaFor = 0x00B5E4A0;  // the same for the dash (0x47)
// uIdWpSlot00 (the inventory grid on screen; vtable 0x00FACED4, move 0x00A741B0): its player at
// +0x2C and that player's partner at +0x30 (the move sets it right after this check). Its
// visibility check (thiscall, bool; only the move calls it) says no with request word 0x8000 or
// application flags 0x60000600, aGame +0x138 or the player's aGame byte, on stage 100, when its
// player is not a live player or is dead (virtual +0x15C, bit 1 of the action flags), and in a
// split-screen match (game work +0x58 not 1) when its partner is dead.
constexpr std::uintptr_t kFnWpSlotUiVisible = 0x00A70BE0;
constexpr std::uintptr_t kWpSlotUiPlayer = 0x2C;
constexpr std::uintptr_t kWpSlotUiPartner = 0x30;
// uPlayer's game over (virtual +0x1C4, thiscall): with bit 4 of the action flags it first calls its
// virtual +0x1B4, then, unless +0x2DA8 is 2, sets the application's game over flag 0x08000000
// itself under the application's lock (no request through 0x00726120). A fallen player calls it
// every frame once its death has played out (some 5 s after the fall).
constexpr std::uintptr_t kFnPlayerGameOver = 0x00B64B90;
// uPlayer: the hands take the item of a cell, thiscall (cell, 1), what the game's weapon_change
// action calls at its swap (research/re5-engine-map.md).
constexpr std::uintptr_t kFnPlayerEquipCell = 0x00B73B50;
// The physics system, sBioHavok (vtable kVtblPhysics; its constructor 0x007776F0 stores it in kSystemPhysics). Its base
// (constructor 0x00D06FC0) holds an MtArray of the frame's shots at +0x38 (count off::kPhysicsShotCount, array
// off::kPhysicsShots; each entry a ray and the gun that fired it, off::kPhysicsShotGun). Its step (0x007777E0, vtable +0x18)
// calls the base's (0x00D08060): the shot pass (vtable +0x54, kFnPhysicsShotPass: what each shot hit is pushed, by the
// gun's kind and whether its owner, off::kWeaponOwner, is an enemy), the world's step unless paused, then
// kFnPhysicsShotsClear (thiscall, no arguments: each entry's ray back to its pool, the entries and the array freed). A
// paused world does not step, so the last frame's shots wait for the next one; a gun freed meanwhile faults the pass
// (the Deck, 2026-12-05: 0x007787F8 read a vtable of 1.0f, 0x00778831 a NULL cast, both right after the paused shop sold
// the gun in the hands). Static 2026-12-06.
constexpr std::uintptr_t kSystemPhysics = 0x0120C744;
constexpr std::uintptr_t kVtblPhysics = 0x00F59B90;
constexpr std::uintptr_t kFnPhysicsShotPass = 0x00778700;
constexpr std::uintptr_t kFnPhysicsShotsClear = 0x00D073B0;
// Twin guns (E16 spike): the boss Jill (uEm84) makes two uWp76 units with sItem's create of a uItem
// class (thiscall on [kItemManager]: dti, 0; 0x007BD750, from 0x009398E0), sets their rotation
// (thiscall: float euler[3], 0x00489CE0) and fires them with their +0x1C0 (0x00BB2B20 for uWp76:
// muzzle, direction, a value it returns, mode 3; a shot unit (7, 0x186) owned by the gun, which must
// be attached to a uPawn: the gun's +0x34 (0x00489860) stores parent +0x18 and joint +0x1C).
constexpr std::uintptr_t kFnItemUnitCreate = 0x007BD750;
constexpr std::uintptr_t kFnUnitSetEuler = 0x00489CE0;
constexpr std::uintptr_t kFnUnitAttach = 0x00489860;
constexpr std::uintptr_t kFnWp76Fire = 0x00BB2B20;
// A model's bone in the world (thiscall: out, bone id, offset): the bone id through the byte map at
// +0x31C to a joint of 0x90 bytes at +0x318 (its world matrix at +0x50), the offset transformed by
// it; a negative id takes the unit's own matrix (+0xA0). The boss Jill's fire (0x0093C2E0) puts
// her shots at her bones 11 and 6 (her hands) with the offset 0x01249CF0 (zero).
constexpr std::uintptr_t kFnJointPosition = 0x00B56650;
constexpr std::uintptr_t kDtiWp76 = 0x01204DE8;    // uWp76, the boss Jill's SMG
constexpr std::uintptr_t kItemJointTable = 0x0111C1F0;  // her guns' joints and offsets: 0x30 per (gun * 2 + pose)
// The hand grenade (uWp06, DTI 0x01203F6C, vtable 0x0102AF98, constructor 0x00B9A770; research/re5-engine-map.md "A thrown
// grenade and effects at a place" and "A real explosion"), made with sItem's create as the boss's guns are. Its state (+0x14
// 1, +0x15 2 by its own move, 0x00A75670 -> 0x00A757D0) runs its flight update (vtable +0x188, 0x00B9FF90) every frame;
// that does nothing until its live byte (+0x1BB9, which the game's throw 0x00A79870 and drop 0x00BA8BD0 set) is set, then
// counts its fuse (+0x1C80 by the frame up to its end +0x1C8C, the constructor's 0x00FF0300) and at the end goes off:
// it stops being drawn (+0x88 with 0), starts its explosion's look at its place (cr0014 on the ground through 0x00772200,
// another in the air through 0x00772D70), turns on its four blast attacks (its attack slots at +0x1290, 0x00C442D0: slot n
// takes attack id +0x1C9C + 4n, the constructor's 0x4F..0x52, unless -1, and the filter +0x1CAC + 4n: 0xF, 0xF, 0xFFFF09F0,
// 0xFFFF09F0), and, when its owner chain (+0xFDC, 0x00BC26F0) ends at a uPlayer, plays its explosion's sound through that
// player (0x00B5B340: request 1, 3 or 0x33 of its sound request at +0x1454, which its setup sets; 0 in the constructor
// 0x00B57FC0). Some seconds later it marks itself for deletion (+0x1A8, 0x00B98380: +0x1BD0 = 1).
constexpr std::uintptr_t kDtiWp06 = 0x01203F6C;
constexpr std::uintptr_t kVtableWp06 = 0x0102AF98;
constexpr std::uintptr_t kFnWp06Flight = 0x00B9FF90;
// cEm10ActDeadArmyBomb (Majini action 0x93), its update 0x00C10BA0, step 0: the effect of the
// body's end. In game mode 5 (Reunion) any of uEm10/11/12/14/21/92 (0x00C00770) gets uEm14's
// em140a, which Excella's own archive carries; in mode 2 only uEm14 does and the others ask for
// their class's effect 0x25: em1025 is in no PC archive, and the game ends ("Failed open file
// ... em1025.efl"). Excella's finisher (cEmAction_pl_act_attack_neck, her variant: 350, 440,
// 170 frames) ends in it (user playtest 2026-11-03, the Mines). The check: `cmp [gw+0x58], 5;
// mov ecx, [esi+0x1C]; jnz` at kDeadBombModeCheck, the jnz (75 0B) at kDeadBombModeJump.
constexpr std::uintptr_t kDeadBombModeCheck = 0x00C10BFE;
constexpr std::uintptr_t kDeadBombModeJump = 0x00C10C11;
constexpr std::uintptr_t kFnEm10ActionTable = 0x00868590;
constexpr std::uintptr_t kFnHitGetAttacker = 0x00C49530;  // cUnit* cHit::GetAttacker()
constexpr std::uintptr_t kFnMercAddTime = 0x00718050;     // void ?::MercAddTime(int seconds)
// void cMercs::UpdateCountdown(float dt): counts [this+0x4DC] down, sets the
// time-up state [this+0x4D4] = 1 at zero (or at the 150/400 kill cap) and
// mirrors the value into game work +0x680. Called once per frame in a match.
constexpr std::uintptr_t kFnMercUpdateCountdown = 0x00717850;
// The Mercenaries start, the game's main state 6 (static analysis 2026-11-11): aGame's dispatcher
// 0x00725E80 calls it while aGame's state byte (+4) is 6, aGame in ECX. State 1's step 1 sends a
// Mercenaries match (game work mode 1, 2 or 5) here. It locks every player's controls each frame
// (0x007E63C0(1)); its step (aGame +5) 0x0A sets the match up and fades in, 0x0C starts the intro's
// next camera shot (0x00717640, an event from the table 0x010CA908: four variants of three shots,
// 40..47, each ended by -1), 0x0D waits for it, a pad's press (the skip mask [0x01249C1C]+0x186C,
// 0x00785E40) going to 0x14, and 0x0E waits 0.1 s and goes back to 0x0C. A -1 in the table goes to
// 0x14 too: fade out (0.25 s), the event's state cleared (0x007D8350), the match's resources (steps
// 0x1E, 0x1F), then 0x20 sets main state 2, the match. A run's match goes from 0x0C to 0x14, the
// table's end, so no shot plays (hooks_merc.cpp). The match update's own intro (0x007245D0: game
// work phase 0 counts its +0x4BC down) is not it: alpha.16 set that timer to 0 whenever it read
// more, never logged it (adapter.log 2026-11-11 13:31), and the intro played its 10 s all the same.
constexpr std::uintptr_t kFnMercStartState = 0x0071F840;
// cMercs::AddTime(this, int seconds) (Ghidra FUN_0071CBF0): every countdown bonus (combo
// +5 s, time-bonus pickups) goes through it.
constexpr std::uintptr_t kFnMercAddCountdown = 0x0071CBF0;
// The time-bonus pickup's action update (FUN_00AD9130, vtable slot of the action object at
// 0x00FEFF7C): state byte +0x14 (0 delay, 1 grant, 2 fade out), +0x18 the map object
// (seconds as int16 at +0x1364).
constexpr std::uintptr_t kFnTimeBonusAction = 0x00AD9130;
// In-match cockpit HUD uIdCockpit00 (vtable 0x00F9E480, move 0x009F8FC0 = slot 6): its move
// clears every child sprite's draw byte (+8), copies the Mercenaries countdown (game work
// +0x680) into +0x34C with the show flag +0x344, and its timer draw (FUN_009F0390) then sets
// the six digit sprites and the separators. Skipping the draw leaves the clock off screen.
constexpr std::uintptr_t kFnCockpitDrawTimer = 0x009F0390;
// Mercenaries HUD uIdMerce00 draw tail (FUN_00A1E580, called from its move 0x00A1E650): clears
// the draw byte of every element of its two layout pages (handles at +0x44/+0x48), then (unless
// the game is paused) its helpers switch the score, combo and bonus panels back on.
constexpr std::uintptr_t kFnMerceHudDraw = 0x00A1E580;
// Layout sprite manager (sLayoutSpr) and the two calls that clear loop makes:
// elements = PageElements(this = manager, page) (count at elements+0xC), and
// SetElementDraw(this = manager, draw, page, element) writes the element's draw byte (+8).
constexpr std::uintptr_t kLayoutManager = 0x011B2334;
constexpr std::uintptr_t kFnLayoutPageElements = 0x007C16B0;
constexpr std::uintptr_t kFnLayoutSetElementDraw = 0x007C1600;
// Archive loader (research/re5-engine-map.md, "Resources"): the instance, the commit of the
// list being built (FUN_007D4A10), and the two ways to queue a unit class's archive:
// LoadClassArchive(this, dti, flag) (FUN_007D6770, the class id at dti+0x20) and
// LoadUnitArchive(this, category, id, variant, flag) (FUN_007D5820, class id
// category<<24 | id<<8 | variant; it also queues the class's companions).
constexpr std::uintptr_t kResourceLoader = 0x011B26C4;
constexpr std::uintptr_t kFnLoadListCommit = 0x007D4A10;
constexpr std::uintptr_t kFnLoadClassArchive = 0x007D6770;
constexpr std::uintptr_t kFnLoadUnitArchive = 0x007D5820;
// LoadRequest(this = loader, path, dti or 0, flag) (FUN_007D4960, ret 0xC): queues
// "Image\Archive\<name>" on the list being built (an existing path is only kept).
constexpr std::uintptr_t kFnLoadRequest = 0x007D4960;
// Object manager sObjModel (instance [0x011B2720], vtable 0x00F65240): Create (slot 11,
// this, dti, group, mode, flag; ret 0x10) and the set spawn (slot 13, this, group, id; ret 8).
// Set record of a set manager (sEnemy or sObjModel): GetRecord(this, group, id), record +0xC
// the class name holder (+8 the name), +0x10 the descriptor.
constexpr std::uintptr_t kObjModelManager = 0x011B2720;
constexpr std::uintptr_t kFnObjCreate = 0x007E2410;
constexpr std::uintptr_t kFnObjSetSpawn = 0x007E2480;
constexpr std::uintptr_t kFnSetRecord = 0x007F3D70;
constexpr std::uintptr_t kFnSetRecordCount = 0x007F3DD0;  // RecordCount(this = set manager, group)
// The area load's layout pass (FUN_0072B6B0, thiscall, one stack argument, ret 4: one of the
// stage's four archives): each rLayout resource ("lot", archive +0x60 the resource array, +0x64
// its count; resource +4 its path) goes to RegisterLayout, except that in a Mercenaries match
// (game mode 2) only the ones under `scr\` or `soft\merce\` do: a campaign stage's own object
// layouts (`soft\sNNN_IDfNN_Ins`: its ladders) are skipped. RegisterLayout (FUN_00728D20, one
// stack argument, ret 4) files a `..._Ins` layout with sObjModel (FUN_007F3C60) at the group its
// name gives (`_id` + s 0, m 1, o 2, f 3, times 20, plus the number: IDf01 is 61).
constexpr std::uintptr_t kFnStageLayouts = 0x0072B6B0;
constexpr std::uintptr_t kFnRegisterLayout = 0x00728D20;
// Item manager sItem (instance [0x011B2200], vtable 0x00F63578): Create (slot 11) and set
// spawn (slot 13), the same calls as sObjModel's.
constexpr std::uintptr_t kItemManager = 0x011B2200;
constexpr std::uintptr_t kFnItemCreate = 0x007BE760;
constexpr std::uintptr_t kFnItemSetSpawn = 0x007C0A80;
// sItem's ground item from a descriptor: thiscall on [kItemManager] (desc, a, b, c, d, e), ret 0x18; the item's id is the
// descriptor's word +0x76 (as a ground item's), its count the dword +0x78 (-1: the record's pickup amount). It returns the
// item, or 0 (already taken: its vtable +0x44 test; no class for the id; the create refused), and every caller takes a 0
// (Ghidra, 2026-12-13). Nine call sites, every ground item the game makes: an enemy's drop (0x007BEF80, 0x007BF050 through
// 0x007BEE50, host only), the random drop roll (0x007C0CA0, from 0x007C0EB0 / 0x007C0F20: crates and kills), a unit's set
// item (0x007BEBB0), the stage's set spawn (0x007C0A80), 0x007C0BD0, 0x008C8923, the online copy (0x007887BF), and the
// player's own discard (0x007BF0D0: its call returns to kItemDiscardReturn, after the slot was emptied). The Quartermaster's
// Bet leaves ammo and herb drops out here (world.cpp SetDropBlock), never a discard.
constexpr std::uintptr_t kFnItemFromDesc = 0x007BE550;
constexpr std::uintptr_t kItemDiscardReturn = 0x007BF38A;
// The two callers that make what the stage's maker set (Ghidra, 2026-12-16): the set spawn's and the unit's set item's (a
// crate's, matched by its lot and set numbers). Both give the set record's number as the fifth argument after the
// descriptor; the record's +0x10 is a cSetInfoItem whose item part, the descriptor, is at +0x70.
constexpr std::uintptr_t kItemSetSpawnReturn = 0x007C0B07;
constexpr std::uintptr_t kItemOfUnitReturn = 0x007BEDD6;
// The game's own drops, where kFnItemFromDesc's call returns (Ghidra, 2026-12-23, Discord 1585064615392321729): an enemy's drop
// (0x007BEE50, called by 0x007BEF80 and 0x007BF050, each only on the match's host: game work +0x574 == +0x578) and the random
// drop roll of kills and crates (0x007C0CA0, through 0x007C0EB0 from 0x007C0F20, the same host test), and Uroboros Aheri's
// slime pieces (uEm42Slime: 0x008C8480, called only from 0x008C9070 and 0x008C9290 behind the same host test; it rolls
// 0201/0202/0203/0204/0209 for the guns its four player slots hold, 0201 when none wins). All three build the descriptor on
// their stack. The guest never makes these: the host's event 8 (0x007883F0) sends the item made, its id read from the item
// (+0x1AF6, the item part's +0x76), and the guest makes its copy through 0x007887BF. A crate's own set item (0x007BEBB0,
// kItemOfUnitReturn) is left alone: 0x00B43AC0 and 0x00AADFD0 call it with no host test, so each PC makes some of those itself.
constexpr std::uintptr_t kEnemyDropReturn = 0x007BEF5D;
constexpr std::uintptr_t kDropRollReturn = 0x007C0E8D;
constexpr std::uintptr_t kSlimeDropReturn = 0x008C8928;
// sItem's "take this ground item away" (Ghidra, 2026-12-23): thiscall on [kItemManager] (int handle, bool remove), ret 8.
// It finds the item by its handle (+0xFD0), calls the manager's vtable +0x48 (0, the item's set number +0xD54: a stage
// record's taken flag) and, with `remove`, +0x30 (0x007F3A80: the item is queued to go (the manager's +0x4C/+0x58 list) and
// killed, and its network slot freed: the slot of its +0xD80 no longer names it; kFnItemFromHandle still finds it until the
// manager's next pass). kFnPickUpItem calls it (handle, 1) once the player has taken all of an item; a part taken only lowers
// the item's count (+0x78). Online the other PC's pickup reaches this PC as the item's network number (0x00C64650) and its copy
// of that player takes it through kFnPickUpItem (0x00C64FA0, action 0x58; the other PC sends it only once its own room check
// passed): with no room in the copy's bag here (a herb into 9 full cells) the game leaves the item on this PC's ground, and
// this player can no longer have it (2026-12-22, MrPatriot's herb).
constexpr std::uintptr_t kFnItemTakeOff = 0x007BEAA0;
// A ground item made at a place (Ghidra, 2026-12-15): thiscall on [kItemManager] (const float* pos, const float* rot, uint16
// id, uint16 flag, int count, uint8 effect, float life, int, int), ret 0x24: the item or 0. It builds the descriptor itself
// (the stage's own items' defaults: AutoPosition 1, HitAuto 1) and calls kFnItemFromDesc. Nothing lands it on a floor:
// AutoPosition only adds the record's SetOffset (0x00A79250), so it stands just where `pos` says. Its PICK UP prompt (the
// check 0x00BE77E0, flags 0x101C10 for an item) needs a line from the player, 25 over their feet, to 5 over the item with
// nothing of the seen mesh (kFnSegmentHit's 2) in it: straight down or up and then across, or across and then down. More
// than those 5 under the floor and nobody can take it (2026-12-16, Discord 1582715601405743207; glass_stand.h). Its one
// caller in the game, uOmLoadItem (0x00AE91A0), passes (pos, rot, id, -1, -1, 1, -1.0f, 0, 0xFF): no flag, the record's own
// amount, a life of -1 that never ends (1 is the default drop's). The set spawn copies a record's scale to the item's
// kUnitScale afterwards: the Mercenaries maps' hourglasses have 2.
constexpr std::uintptr_t kFnItemMakeAt = 0x007C0BD0;
// sItem's network table (Ghidra, 2026-12-17, the Hourglasses online workshop): every item kFnItemFromDesc makes gets a slot of
// it (0x007F4CE0; the allocator 0x007F3E10), 12 bytes each at the manager's +0x80 (how many: +0x84): the id (word), its
// state, its owner, the item at +8; the item keeps the id at its +0xD80, 0 none. Online a player's pick-up goes to the other
// PC as that id (0x00C6461D), which looks it up in its OWN table (0x00C64650) and has the player's copy take what stands
// there: an item only one PC knows needs no id. This frees a slot (thiscall on [kItemManager] (slot), ret 4), as the item's
// own removal does (0x007F3A80); the item's +0xD80 is the caller's to clear, as 0x007F4D96 does.
constexpr std::uintptr_t kFnItemNetFree = 0x007F3180;
// The Bonus Time hourglass on the ground (uIt0608, DTI 0x011F71FC; its one archive uIt0608.arc, which only the Mercenaries
// stages load).
constexpr std::uintptr_t kVtIt0608 = 0x00FBA6A0;
// uOmHourGlass (the Mercenaries time-bonus statue, DTI 0x011FCAC0, vtable 0x00FEFFB0):
// constructor (this; returns this), bonus seconds int16 at +0x1364 (default 60).
constexpr std::uintptr_t kFnHourGlassCtor = 0x00AD8CB0;
// Mercenaries match setup (FUN_00BF5050, cdecl, no arguments): stage choice gw+0x5D4 ->
// stage number (table 0x010CB9B0: 400..407) -> the save's progress stage.
constexpr std::uintptr_t kFnMercMatchSetup = 0x00BF5050;
// Save/progress data: [kSaveData] + [+0x20 slot] * 0x5940; +0x273D8 the stage number of the
// current/next match, +0x273DC its room (0 for Mercenaries).
constexpr std::uintptr_t kSaveData = 0x011B2158;
// The engine's fatal error handler: (context, format, ...) formats, calls the context's
// report callback (FatalAppExitA through 0x00422D00) and exits. Callers include
// "ERROR!!!! sActionButton::setResource : no resource" and "Failed open file. %s %d".
constexpr std::uintptr_t kFnGameFatalError = 0x006CFEF0;
// The renderer's dynamic buffer locks (fastcall, the game's buffer in EDX; device_lost.h has its fields): the vertex
// one takes a byte (append: NOOVERWRITE, else DISCARD) and returns with `ret 4`, the index one takes none. Each marks the
// buffer locked (+0xC bit 0x8000), calls Lock (vtable +0x2C) into +0x14 and hands the result to the D3D result check
// 0x0045B3F0 (HRESULT in EAX, the call's text in ECX: any error is the fatal error, `D3DERR_DEVICELOST : mpVertexBuffer->
// Lock(...)`), then returns +0x14. Their callers unlock only a buffer marked locked. The frame build 0x004581F0 calls
// both (0x00458236, 0x0045823B); 0x005EC3A0 copies one vertex buffer into another; 9 and 6 callers in all.
constexpr std::uintptr_t kFnVertexBufferLock = 0x005ECE00;
constexpr std::uintptr_t kFnIndexBufferLock = 0x005ED080;
// rModel's loader (thiscall(rModel, stream), `ret 4`, whether it loaded in AL; only its vtable slot 0x010B61CC names it;
// the game's threads and its loading ones). It reads the file's mesh table, clears a mesh's merge bit when its vertex
// range does not follow the one before it, and fills its static buffers (D3DPOOL_MANAGED): one or two of vertices, one of
// 16-bit indices.
constexpr std::uintptr_t kFnModelLoad = 0x0061F740;
// "Wait for the card": the renderer in EAX, no stack arguments. An event query, then GetData(FLUSH) and Sleep(0) until it
// is answered, without a limit. The device reset 0x00452E80 waits three times, the renderer's destructor once.
constexpr std::uintptr_t kFnWaitForCard = 0x004559A0;
// Class by class id (FUN_006D0690, cdecl): hash buckets at 0x012386A0, chain +0x14, id +0x20.
constexpr std::uintptr_t kFnClassById = 0x006D0690;
// Play menu screen (uIdStartUp01) per-frame move, and the menu input query
// (__stdcall int(int pad, int mode)) it calls first.
constexpr std::uintptr_t kFnPlayMenuMove = 0x00A396C0;
constexpr std::uintptr_t kFnMenuInput = 0x009E3420;
// Play menu row/help draw, called from inside its move(); reads the enabled mask.
constexpr std::uintptr_t kFnPlayMenuDraw = 0x00A373B0;
// A menu row's selection glow (thiscall (index 1..8, message, selected, y), ret 0x10): the
// layout's element "sel_%02d" gets the message's width, is drawn, and with a y of 0 or more
// stands there (+0x54) instead of its own row. The Play menu's draw passes its rows' (-1).
constexpr std::uintptr_t kFnMenuRowGlow = 0x00A17E90;
// A layout's named element: the name (a ref-counted string made by kFnLayoutName, thiscall
// (out, const char*)) is looked up with kFnLayoutElement, thiscall on [kLayoutManager] (the
// name, which it releases, and the screen's layer, screen +0x18).
constexpr std::uintptr_t kFnLayoutName = 0x00425DC0;
constexpr std::uintptr_t kFnLayoutElement = 0x007C1DC0;
constexpr std::size_t kLayoutElementY = 0x54;  // float
constexpr std::uintptr_t kPlayMenuLabelTable = 0x01131D90;  // uint16 message per row
// void DrawMenuText(int message, int x, int y, const uint32_t* argb, float scale)
// (ret 0x14, ignores ecx): draws one menu row label.
constexpr std::uintptr_t kFnMenuDrawLabel = 0x00A17660;
// uIdMenu helpers shared by the uId* screens (all __thiscall on the screen):
//   int Navigate(int cursor, int count): applies up/down (with repeat and
//     wrap) from the pad and returns the new cursor;
//   void RowColor(uint32_t* argb, bool selected, uint8_t alpha, int fade):
//     the list's gray/white row colour with the screen's fade-in alpha;
//   SoundDecide/SoundCancel/SoundDeny: the menu's three UI sounds.
constexpr std::uintptr_t kFnMenuNavigate = 0x009E4BD0;
constexpr std::uintptr_t kFnMenuRowColor = 0x00A17350;
// The player's Steam name (the leaderboards' default name, 2026-12-03): FUN_007144D0(char* buffer, int size), cdecl, copies
// SteamFriends()->GetPersonaName() (the import at 0x00F4A440, its vtable's first slot: no arguments, a string back) into the
// buffer, at most size - 1 characters and always ended; an empty string when it answers none. Callers 0x007F10A0 and
// 0x007B7FC0; 0x0040CAD0 copies the same call's string with memcpy. verified-static (disassembly, 2026-12-03).
constexpr std::uintptr_t kFnSteamPersonaName = 0x007144D0;
constexpr std::uintptr_t kSteamFriendsImport = 0x00F4A440;
constexpr const char* kSteamPersonaNameBytes = "56 FF 15 40 A4 F4 00 8B 10 8B C8 8B 02 FF D0 85 C0";
// The game's sound manager (the shop songs, 2026-12-07: the user's answer "only the game's music goes"): [kSoundManager],
// vtable 0x00F602A0, made by 0x007A4170 (it stores itself there; the menus' sounds go through it too). Each frame its
// update (vtable +0x18, 0x007A44F0) runs 0x007A2F90, which sets sSound's ([kSSound]) five category volumes, 0..127, through
// their setters (0x00494B90 SE, 0x00494BB0 BGM, 0x00494BD0 env, 0x00494BF0 voice, 0x00494C10 system): BGM = (int)(the
// Options music volume (the save's option block, 0..100) * 0.01 * scale * fade * 127), truncated (FLDCW | 0xC00). The fade
// (off::kSoundBgmFade) moves toward a target the game's own volume modes set (0x007A3D70: pauses, loading, its event
// mutes); the scale (off::kSoundBgmScale) is 1.0 from the constructor and written by nothing else in the game, so the mod
// turns the game's music alone down with it. sSound's BgmMasterVol (off::kSSoundBgmMaster) feeds each playing voice's
// level (0x0048E680 by the voice's category, read by 0x0048D5C0 from three voice updates). verified-static (2026-12-07)
constexpr std::uintptr_t kSoundManager = 0x011B1D0C;
constexpr std::uintptr_t kSSound = 0x01249C60;
constexpr std::uintptr_t kFnSoundVolumes = 0x007A2F90;
constexpr std::uintptr_t kFnSoundManagerCtor = 0x007A4170;
constexpr std::uintptr_t kFnSSoundSetBgmMaster = 0x00494BB0;
// The other four categories (desk add-options-for-sound-in-game-in-the-rog, the SOUND tab, 2026-12-22): 0x007A2F90 sets each
// the same way as BGM, one block of 0x5E bytes each (SE at +0x471, BGM +0x4CF, env +0x52D, voice +0x58B, system +0x5E9), each
// = (int)(the option * 0.01 * scale * fade * 127) through its setter: SE (the effects: shots, hits, steps), env (the
// ambience), voice (the characters' voices) and system (the menus' sounds) read the Options effects volume (off::
// kSaveEffectsVolume); their scales are 1.0 from the constructor and written by nothing else in the game, like BGM's. While
// the game is in the background (`[0x012337DC]+0x20` zero) the same function moves every fade toward 0, so a level the mod
// sets from scale * fade is 0 there too. verified-static (disassembly, 2026-12-22)
constexpr std::uintptr_t kFnSSoundSetSeMaster = 0x00494B90;
constexpr std::uintptr_t kFnSSoundSetEnvMaster = 0x00494BD0;
constexpr std::uintptr_t kFnSSoundSetVoiceMaster = 0x00494BF0;
constexpr std::uintptr_t kFnSSoundSetSystemMaster = 0x00494C10;
// RE5's keyboard and mouse keys (OPTIONS > KEYBOARD/MOUSE SETTINGS, uIdOption05; the Sound and keys workshop's KEYS tab,
// 2026-12-22, "checked against the player's own RE5 keys"): 40 int32 in the save's option block (off::kSaveKeys), each the
// game's own key index 0..102 (0 none). kKeyIndexCodes turns an index into a Windows VK code (1..97) or a mouse code (98..102:
// 0 left, 1 right, 2 middle, 8 wheel up, 9 wheel down); the game reads its keyboard through a fixed DirectInput scan code ->
// VK table it builds at boot from the 113 (VK, scan code) byte pairs at kKeyboardVkPairs (sKeyboard 0x006647F0), so a scan
// code presses an action when its VK is the action's. The getter 0x007B6E10 reads slot s at `[0x011B2158] + [+0x20] * 0x8C74
// + 0xA8 + 4 * s` (a jump table of 40); the defaults are 0x00CEDE60's (W S A D, Left Shift, C, Q, mouse right, Space, mouse
// left, F, V, R, the wheel, M, E, 1..9, the arrows, Taunt X, Quick Slash T). The save's load copies them unchecked: an index
// past 102 is none. verified-static (disassembly and data, 2026-12-22)
constexpr std::uintptr_t kFnSaveKeySlotGet = 0x007B6E10;
constexpr std::uintptr_t kKeyIndexCodes = 0x010E5EF0;
constexpr std::uintptr_t kKeyboardVkPairs = 0x010A2C28;
constexpr std::uintptr_t kFnMenuSoundDecide = 0x009E4A70;
constexpr std::uintptr_t kFnMenuSoundCancel = 0x009E4A50;
// M10: the pieces of Navigate and of the menu input query, for one player's own pad. The pad object
// ([kPadInstance]) keeps each pad's menu bits at +pad * off::kPadStride: +off::kPadTrigger (pressed
// this frame, 0x00799820) and +off::kPadRepeat (repeating, 0x007998B0); Navigate ORs its main pad's
// (+0x5D8) with the keyboard's (thiscall on the pad object (1): kFnKeyboardTrigger, kFnKeyboardRepeat)
// and hands both to kFnMenuListStep (thiscall (trigger, repeat, cursor, count), ret 0x10, `this`
// unused), which steps with the masks kMenuMaskDown and kMenuMaskUp. kMenuMaskRight and
// kMenuMaskLeft are the two other directions of the same table (0x01121C70..7F).
constexpr std::uintptr_t kFnKeyboardTrigger = 0x0079B340;
constexpr std::uintptr_t kFnKeyboardRepeat = 0x0079B530;
constexpr std::uintptr_t kFnMenuListStep = 0x009E35D0;
// The characters' names the HUD prints as text (ASCII, by character: Chris, Sheva, Jill, Wesker, ...):
// the inventory tabs (read at 0x00A70529) and a cockpit label (read at 0x009F34D6).
constexpr std::uintptr_t kInventoryNameTable = 0x011341E8;
constexpr std::uintptr_t kCockpitNameTable = 0x01123460;
// The inventory grid's tab names (static 2026-12-06): its draw (0x00A703D0, this = uIdWpSlot00) prints up to two tabs,
// tab i's name the inventory table's entry for the character byte at +0x35 + i; the grid's set-up (0x00A74266) writes
// +0x35 from its owner (+0x2C)'s class id and +0x36 from the owner's partner (kFnPlayerPartner (1), kept at +0x30). The
// read at 0x00A70529 (`mov ebp, [eax*4 + kInventoryNameTable]`, 7 bytes, tab index in ebx, the grid in esi) is hooked so
// each tab prints its own player's name; the hook resumes at 0x00A70530.
constexpr std::uintptr_t kFnInventoryTabName = 0x00A70529;
constexpr std::uintptr_t kInventoryTabNameResume = 0x00A70530;
constexpr std::uintptr_t kWpSlotOwner = 0x2C;
constexpr std::uintptr_t kWpSlotPartner = 0x30;
// The cockpit's ring names (static 2026-12-06): 0x009ED1C0 (thiscall (cockpit, ring), ret 4; ring 0 the cockpit's player
// +0x1A0, 1 its partner +0x1A4) shows the sprite kCockpitNameSprites[ring][state][character] of the cockpit's 0x291
// sprites at +0x12D0 (state +0x1AC: 0 alive, 1 dying; character from the unit's class id, DTI +0x20, bits 8..15:
// Chris 0, Sheva 1, Jill 2, Wesker 3, Josh 4, Excella 5, Barry 6, Rebecca 7): a table of two pointers (rings) to two
// pointers (states) to eight sprite indices (138.. 1p_chris_birth, 167.. 2p_chris_birth, 631.. 1p_barry_birth in
// cp_life_360_dc). A sprite (cSprite) keeps its image rect (mImageRect, four int32 pixels of its texture) at +0x24
// (setter 0x009E32A0); nothing else writes it for these sprites. A cockpit's layout is its own (slot 15 + its player's
// number at +0x194, 0x009F8010): split screen's two cockpits have their own sprites.
constexpr std::uintptr_t kCockpitNameSprites = 0x01122924;
constexpr std::uintptr_t kCockpitSprites = 0x12D0;
constexpr int kCockpitSpriteCount = 0x291;
constexpr std::uintptr_t kSpriteImageRect = 0x24;
// The HUD's item pictures (static 2026-12-07, research/beside.md). A cockpit's sprite of an item's picture: 0x009F1CB0
// (thiscall (cockpit, item), ret 4) walks the {item, sprite index} pairs from kCockpitItemSprites (to item 0: 0x0101.. at
// 46.., 0x0112 at 624) and returns cockpit +0x12D0 + index * 4. Each frame the cockpit's ring picture (kFnCockpitRingPicture,
// thiscall (cockpit, state, ring), ret 8; ring 0 the cockpit's player +0x1A0, 1 its partner +0x1A4; the item at state
// +0x18) copies that sprite's image rect (+0x24, 16 bytes) and texture (+0x48) into its ring sprite (cockpit +0x1CEC +
// ring * 4) and draws it. Each frame its move (0x00A741B0) shows it, the inventory grid's cells (kFnWpSlotCells, fastcall
// (grid)) do the same for its player (+0x2C, p 0) and that one's partner (+0x30, p 1): side = p ^ (+0x38 != 0), cell c's
// record (0x00C4B700 by cell, its item +4) copies its item's sprite of that unit's own cockpit (unit +0x2640) into the
// grid's sprite +0x4A80 + kWpSlotCellSprites[c + side * 9] * 4 (0x00A73D81). Two records of one item draw one picture.
constexpr std::uintptr_t kCockpitItemSprites = 0x01122D10;
constexpr std::uintptr_t kFnCockpitRingPicture = 0x009F1D70;
constexpr std::uintptr_t kCockpitRingStateItem = 0x18;
constexpr std::uintptr_t kFnWpSlotCells = 0x00A732C0;
constexpr std::uintptr_t kWpSlotCellSprites = 0x01133FB8;
constexpr std::uintptr_t kWpSlotSprites = 0x4A80;
constexpr int kWpSlotCells = 9;
constexpr std::uintptr_t kDtiClassId = 0x20;  // a unit class's id: 1 << 24 | character << 8 | costume
// The cockpit's layout (static 2026-12-07): its set-up 0x009F3BF0 (uIdCockpit00's slot 5 0x009F8010 calls it) loads
// "id\cockpit\cp_life_360_dc" (0x00FA04A8, the Gold edition's) in game modes 3, 4 and 5 (game work +0x58; 5 Reunion)
// and "id\cockpit\cp_life_360" (0x00FA04C4) in every other, Mercenaries' 2 too: `mov eax, [ecx+0x58]; cmp eax, 3; jz;
// cmp eax, 4; jz; cmp eax, 5; jz; push 1; push plain; jmp; push 1; push dc`, then the resource get (0x00448B70) with
// load flag 1 (a layout not resident is read from disk: the English one is the loose nativePC_MT\id\eng\cockpit\
// cp_life_360_dc.lsp, the other languages' are in Game2Resource_<lang>.arc, which every stage loads, 0x007D67B4).
// The cockpit binds its sprites by name (0x00CDBED0: 1p_barry_birth to +0x1CAC, sprite 631), so the plain layout
// leaves the Reunion four's name sprites (631..646, cp26) null and their rings name nobody. The dc layout is the plain
// one with 60 sprites more (Reunion's names, the DLC episodes' slots 5-8, key items 5-8 and items: all hidden at the
// start but "score", which the cockpit uses only in modes 3 and 4, 0x009EC2A8) and 12 sprites moved a few pixels.
// kCockpitLayoutModeCheck (the cmp/jz run) becomes `sub eax, 2; cmp eax, 3; jbe dc; nop x7`: modes 2..5 take dc.
constexpr std::uintptr_t kCockpitLayoutModeRead = 0x009F3C0D;
constexpr std::uintptr_t kCockpitLayoutModeCheck = 0x009F3C1C;
constexpr std::uintptr_t kMenuMaskRight = 0x01121C70;
constexpr std::uintptr_t kMenuMaskLeft = 0x01121C74;
constexpr std::uintptr_t kMenuMaskDown = 0x01121C78;
constexpr std::uintptr_t kMenuMaskUp = 0x01121C7C;
constexpr std::uintptr_t kFnMenuSoundDeny = 0x009E4AC0;
// The cursor-move tick (sound id 0x42): the Play menu's move plays it when its cursor changes
// (after Navigate and the sId mouse hit test, 0x00A397DF).
constexpr std::uintptr_t kFnMenuSoundMove = 0x009E4AA0;
// void uIdTopMenu00::SetBallIndex(int item): the planet's highlighted node.
constexpr std::uintptr_t kFnMenuSetBallIndex = 0x00A58170;
// Mercenaries setup screens (move() = vtable slot 6), in play order:
//   uIdStartUp20: "Iniciar/Marcadores" (state 2, cursor +0x48 -> gw+0x5C8),
//     then the Solo/Duo page (state 10, cursor +0x18C -> gw+0x5CC);
//   uIdStartUp21: stage (state 2, cursor +0x48 -> gw+0x5D4);
//   uIdStartUp22: character/costume (state 2, +0x194 -> gw+0x600+4*slot),
//     states 80..82 while the match loads.
constexpr std::uintptr_t kFnStartUp20Move = 0x00A47CE0;
constexpr std::uintptr_t kFnStartUp21Move = 0x00A49C40;
constexpr std::uintptr_t kFnStartUp22Move = 0x00A48260;
constexpr std::uintptr_t kFnOnlineHostSlotsMove = 0x00A487E0; // uIdStartUp23, creates the native session
constexpr std::uintptr_t kFnOnlineReadyMove = 0x00A4A3B0; // uIdStartUp24, also used by split screen
constexpr std::uintptr_t kFnOnlineSearchTypeMove = 0x00A473A0; // uIdStartUp26, Quick / Custom search
// uIdStartUp25 NETWORK: Host and Join are cursor rows 2 and 3; the native decide writes
// gameWork+0x5D0 = cursor - 2, then opens the corresponding session path.
constexpr std::uintptr_t kFnStartUp25Move = 0x00A48C50;
// uIdStartUp28 is RE5's public Steam lobby list (legacy signature name); its result rows use +0x48
// as the selected row and the session manager's result count at +0x190.
constexpr std::uintptr_t kFnStartUp26Move = 0x00A49170;
// Screen fader singleton (uIdStartUp22 fades to black with vtable slot 12
// `(float alpha, int frames)` after the character decide and polls slot 14).
constexpr std::uintptr_t kFadeInstance = 0x011E8804;
// The fader's fade (its +0x20, off::kFaderState): a unit built by 0x009E0E80 (`mov [esi], 0x00F9DA20`, signature
// "fade_unit_ctor") and set again by 0x009E0C10 for each new fade (off::kFadeUnit*).
constexpr std::uintptr_t kFadeUnitVtable = 0x00F9DA20;
// Title-flow script (found with Ghidra, research/ghidra.md). The Mercenaries
// setup script FUN_00BF78B0 runs: state 10 = Step(ctx, 0) (stage screen),
// state 0xB = Step(ctx, 1) (character screen), state 0x14 = start the match.
// Step(ctx, kind) and Step20(ctx) (the Iniciar/Solo screen) create a screen
// when [ctx+0x25] == 0 and return its result (+1 accepted, -1 back, -2) once
// it closes; returning +1 at once skips the screen.
constexpr std::uintptr_t kFnFlowStep = 0x00BF2CF0;
constexpr std::uintptr_t kFnFlowStep20 = 0x00BF2BD0;
// Mercenaries results screen uIdMerceEd00 (vtable 0x00FA71D0): move() = slot 6. It reads
// the menu input query like the setup screens, so a decide can be fed to it; "Aceptar"
// sends the game back to its Mercenaries menu scene (0xB), where the setup script runs again.
constexpr std::uintptr_t kFnMerceResultsMove = 0x00A20890;
// Pause screen uIdPause00 (vtable 0x00FA821C): move() = slot 6, runs every frame of a match.
constexpr std::uintptr_t kFnPauseMove = 0x00A308C0;
// Its main page (research/pause-menu-row.md, 2026-12-09; the RUN card's ROGUE: RUN row): a player panel is
// pause + kPausePanels + seat * kPausePanelStride (active u8 +0, seat +8, page +0x34 (0 the list), row count +0x40, rows
// +0x44: room for 5 page ids). Page 4 (END CO-OP PLAY) is in no Mercenaries row list: the mod's row opens it, and the move
// after the game's turns it into RESUME. The mouse map setter (map, pad; stdcall, ret 8): 0x5A four rows + Back, 0xE1
// five, 0xE6 the guest's three. The row decide and switch read the rows; the label lookup reads u16 message ids by page.
constexpr std::uintptr_t kFnPauseMouseMap = 0x00A2D7F0;
constexpr std::uintptr_t kPauseRowDecide = 0x00A2E29F;
constexpr std::uintptr_t kPauseRowSwitch = 0x00A2E369;
constexpr std::uintptr_t kPauseRowLabel = 0x00A2F0E1;
constexpr std::uintptr_t kPauseLabelTable = 0x0112C2A4;
// sActionButton updates and clears each player's contextual prompt layouts, then draws them.
constexpr std::uintptr_t kFnActionPromptDraw = 0x00766A60;
// This draw takes the player slot at +8 and the two active, visible action records (0x00766B02..0x00766B56).
// Its item draw looks up "itemget" on the record's layer (+8, 0x00765F06) and sets its draw byte at 0x00765FAF.
constexpr std::size_t kPromptPlayerSlot = 0x08;
constexpr std::size_t kPromptActions[] = {0x230, 0x278};
constexpr std::size_t kPromptActive = 0x04, kPromptVisible = 0x05, kPromptLayer = 0x08;
constexpr std::uintptr_t kActionPromptUpdateDrawCalls = 0x007677E0;
constexpr std::uintptr_t kFnActionPromptCheck = 0x00766F00;
constexpr std::uintptr_t kActionPromptCheckCall = 0x0076756C;
// The pause menu pauses the world by setting kAppPauseRequest in the application flags
// (under the application's critical section when it runs threaded) and clears kAppPaused
// when it closes. Import thunks of Enter/LeaveCriticalSection as the game calls them.
constexpr std::uintptr_t kAppForceLock = 0x01249C2E;
constexpr std::uintptr_t kImportEnterCriticalSection = 0x00F4A0F8;
constexpr std::uintptr_t kImportLeaveCriticalSection = 0x00F4A164;
// XInputGetState's import slot and the game's one jump through it (xinput_route.h: RE3Controls points the slot at itself).
constexpr std::uintptr_t kImportXInputGetState = 0x00F4A40C;
constexpr std::uintptr_t kXInputGetStateJump = 0x00E4F5B6;
constexpr std::uintptr_t kFnFlowMercSetup = 0x00BF78B0;
// The split-screen setup script (MODE SELECT row 2, M10 F0): state 0 resets both players' fields
// (gw+0x620/+0x624 present, +0x654/+0x658 pads -1), 0xB Step(ctx, 0) the stage screen, 0xC creates
// the two-player lobby uIdStartUp24 itself (FUN_00A46690) and waits for it, 0x14 starts the match
// (scene request 0x27).
constexpr std::uintptr_t kFnFlowSplitSetup = 0x00BF8070;
// Inventory (found with Ghidra from uPlayer::PickUpItem, FUN_007E9DF0): the
// inventory object is uPlayer+0x21A0; __thiscall helpers on it:
//   int AddToStacks(int item, int count): tops up existing stacks of `item`
//     up to each slot's max, returns what did not fit;
//   int AddAmmo(int item, int count).
// Item ids are (category << 8) | index: 1 weapons, 2 ammo, 4 keys/treasure.
constexpr std::uintptr_t kFnInventoryAddToStacks = 0x00C4BEE0;
constexpr std::uintptr_t kFnInventoryAddAmmo = 0x00C4DA90;
//   void* Create(int item, int count, int a, int b, int c, int flags, int attr[9],
//                uPlayer* player, int position, int zero): new slot; PickUpItem
//     passes (-1, -1, -1, 0xD = find a free slot, the world item's 9 attribute
//     bytes, the player, a default position, 0). Returns the slot or 0.
constexpr std::uintptr_t kFnInventoryCreate = 0x00C4B480;
// Inventory record clear (FUN_00C4C4E0, this = record, flag 1 = also delete the record's
// weapon object +0x2C through the unit manager): the game's own discard; wiping the record
// by hand leaves the weapon model holstered on the character.
constexpr std::uintptr_t kFnInventorySlotClear = 0x00C4C4E0;
// Enemy spawning (roadmap E1/E2). sEnemy::Create(this = [kSEnemyInstance], dti, group, mode,
// flag) is vtable slot 11; the game's set spawn (scripts, Mercenaries waves) is kFnEnemySetSpawn
// (this = sEnemy, group, id, flag). Class lookup by name: kFnClassLookup(name, base DTI).
constexpr std::uintptr_t kFnEnemyCreate = 0x007AF550;
constexpr std::uintptr_t kFnEnemySetSpawn = 0x007AF5F0;
constexpr std::uintptr_t kFnClassLookup = 0x006D05F0;
// The set spawn's own call of it (E8, cdecl (name, base), the set's placement record in EDI): Project Bingo's re4_enemies.dll
// sends it to its own lookup, which knows "uEm10a", "uEm22a", "uEm22b" and "uEm45a" too (bingo_units.cpp calls what it finds here).
constexpr std::uintptr_t kCallSpawnClassLookup = 0x007AF666;
constexpr std::uintptr_t kDtiLookupUnitBase = 0x011AF714;  // base passed by the set spawn for unit classes
constexpr std::uintptr_t kDtiSetInfoPawn = 0x0120BEA0;     // cSetInfoPawn DTI (descriptor base)
constexpr std::uintptr_t kFnLinkUnits = 0x0072CD00;        // this = [[kLinkUnitRoot] + kLinkUnitManager], unit
constexpr std::uintptr_t kLinkUnitRoot = 0x01234578;
constexpr int kEnemyUnitGroup = 9;
// cSetInfoEm10 vtable (dump: slot 6 = apply 0x00CC70E0, the descriptor's "Apply to Pawn").
constexpr std::uintptr_t kSetInfoEm10Vtable = 0x01049C94;
constexpr std::uintptr_t kFnSetInfoEm10Apply = 0x00CC70E0;
// sPlayer::GetPlayer (thiscall (index), ret 4): [this + 0x24 + 4 * index] for index 0..3, else 0. Enemy brains read the
// players only through it, 0x007E6340 (place `index` holds a live unit) and 0x007E6370 (this unit is a live player): no
// brain code (0x0095..0x009F) reads the list itself (the dump, 2026-12-25). Hooked while a co-op player is down: inside a
// brain's update the fallen player's place answers the one standing (director.cpp, coop_targets.h).
// (The search once hooked as "the Executioner's", 0x009CDF80, is uEmIntel84's: its think 0x009D3EB0 is that brain's vtable
// +0x94. uEm20's unit vtable 0x00F748A8 holds uEnemy's shared code in 0x009D..0x009E; its brain is uEmIntel20, vtable
// 0x00F95960, think 0x00982D70. research/re5-engine-map.md "Enemy brains and a fallen player".)
constexpr std::uintptr_t kFnSPlayerGetPlayer = 0x007E6220;
// Campaign shop screen uIdShop00 (vtable 0x00FA8878): the title-flow step FUN_00BF24D0 creates
// it with kFnShopCreate (ECX = kShopCreateThis), sets obj+4 |= 0x2000, registers it with
// kFnUnitRegister(this = [kUnitManager], group 0x1A, obj), waits for obj+0x3C (closed) and
// deletes it with obj->vtable[0x30] after clearing 0x2000.
constexpr std::uintptr_t kFnShopCreate = 0x00A35C10;
constexpr std::uintptr_t kShopCreateThis = 0x011F5608;
constexpr std::uintptr_t kFnUnitRegister = 0x00428B80;
constexpr std::uintptr_t kUnitManager = 0x012340B0;
// Campaign Organize/Buy screen uIdItemBox00 (vtable 0x00FA60A8, 0x5B88 bytes): the match's phase
// 3 (FUN_007189F0) loads Image\Archive\ShopResource (layout id\jpn\itembox\itembox_360 and its
// textures) into loader list 1, creates the screen with kFnItemBoxCreate() (cdecl, allocates and
// constructs), sets obj+4 |= 0x2000, registers it (kFnUnitRegister, group 0x1A), stores it at
// [kGameFlow] + off::kGameFlowItemBox, waits for obj+0x3C and deletes it like the shop screen.
constexpr std::uintptr_t kFnItemBoxCreate = 0x00A07980;
// Item records: [kItemTableRoot + category*4] + index*0x48; dword 2 = magazine (weapons) or
// pickup amount, dword 3 (off::kItemRecordSlotMax) = a new slot's maximum, dword 8 = the mod's own
// stack size (ItemStackMax; -1 for weapons; the game's slot creation never reads it: handgun rounds
// 30 there, 50 in every slot), dword 12 = kind (3 = weapon).
constexpr std::uintptr_t kItemTableRoot = 0x010EACF0;
constexpr std::uint32_t kItemUnarmed = 0x0100;
constexpr std::uint32_t kItemKnife = 0x0101;
constexpr std::uint32_t kItemM92F = 0x0102;
constexpr std::uint32_t kItemHandgunAmmo = 0x0201;
// Scene manager singleton: the title-flow script requests the Mercenaries match with
// FUN_007F1610(this = [kSceneManager], 0xD, 0), which writes this+0xF8 / this+0xFC.
constexpr std::uintptr_t kSceneManager = 0x011B1DD8;
// Game-flow singleton ([kGameFlow]): the Mercenaries results screen leaves the match by
// calling kFnFlowToMercMenu(this) (Ghidra FUN_00794F30), which sets this+0x1304 = 0xB
// (scene), this+0x130C = 0 and this+0x131C = 1 (transition pending) when no transition
// is running (this+0x12E0/0x12E4/0x12F0 == 0) and this+0x38 (current scene) is set.
constexpr std::uintptr_t kGameFlow = 0x01249C1C;
constexpr std::uintptr_t kFnFlowToMercMenu = 0x00794F30;
// Mercenaries game-over screen uIdGameover00 (vtable 0x00FA54A8, "Continue? Yes / No"):
// move() = slot 6. State 1 fades "you are dead" in, 2 waits for the choice (cursor +0x190:
// 0 yes, 1 no). The decide sets +0x196 = 1, a 30-frame delay at +0x198 (the float at
// kGameoverDecideDelay), calls kFnGameoverDecide(this) (the application's retry 0x80000 or
// quit 0x10000 flag) and goes to state 3, then the exit states 0x5A..0x5C. The match's death
// handler (FUN_00725030) then restarts the stage or, on quit, enters the match's quit state
// (FUN_00720A50): it shows a save screen ("data saved", the game's save is written) when the
// Mercenaries phase (game work +0x67C) is set, then changes to the title scene, from where the
// title flow re-enters the Mercenaries menu. Offline, the game-flow requests of these screens
// (kFnFlowToMercMenu, FUN_00794EC0) only record a result: [kGameFlow]+0x38 is null.
constexpr std::uintptr_t kFnGameoverMove = 0x00A00B40;
// The same screen's draw() (vtable slot 15) renders the "you are dead" overlay and its options.
constexpr std::uintptr_t kFnGameoverDraw = 0x00A01120;
// The Organize/Buy screen's per-player panel update (thiscall: the screen, the panel; the panel
// at screen+0x1B0 + player*0xA64): mode byte +0 (0 top menu: Organize, Buy, Exit with the cursor
// at +0x19; 1 the organize grid; 7 Buy; 8 Sell; 10 Upgrade), step +1, player +2. Its tab setter
// (thiscall: the screen, the panel, the tab; 0 the grid's layout) goes with a mode change.
// Static analysis 2026-11-03 (mes_system 0x168 + the help ids name the modes).
constexpr std::uintptr_t kFnItemBoxPanelUpdate = 0x00A0EF00;
constexpr std::uintptr_t kFnItemBoxPanelTab = 0x00A09A40;
// The same screen's item table: 105 records of 12 bytes (u16 item; u16 picture, the layout
// element "item_NNN" cut from cockpit\cp05; u16 most per storage record, 1 for a gun; two flag
// bytes; the model path its preview loads). Its picture lookup (stdcall: buffer, item) names
// "item_094", which the layout lacks, for an item without a record; the grid's draw, the model
// request and the storage sort (by record order) read the records directly, all within
// 0x00A02950..0x00A06D10. Static analysis 2026-11-03 (the layout's rects decoded from cp05).
constexpr std::uintptr_t kFnItemBoxPictureName = 0x00A02A10;
constexpr std::uintptr_t kItemBoxTable = 0x01128C70;
constexpr int kItemBoxTableRecords = 105;
// The match's quit state (fastcall this = the match): its step byte at +5; step 0, in
// Mercenaries (game mode 2), opens the save screen and writes the game's save when the
// Mercenaries phase (game work +0x67C) is set. The game over's "No" and the pause menu's quit
// both end here (2026-11-03: a run quit from the pause menu wrote the save).
constexpr std::uintptr_t kFnMatchQuitState = 0x00720A50;
// The game's save file write: the resource loader's ([0x011B26C4]) step for a request of type 4
// (thiscall: request; the dispatcher 0x007D53E0 calls it while the request's +0x48 lacks bit 4).
// It names the file "savedata.bin" (0x007A5C90), copies 0x5D50 bytes (the file's size) from
// [0x011B1DD8]+0x110, writes, reads back and compares; a write that went through ends with the
// request's +0x48 = 4 and 1 returned. Its step is the loader's byte +0x21 (0 = not begun).
// A pause menu quit of a run wrote the save with no quit state (0x00720A50) on the way (user
// playtests 2026-11-03, 2026-11-04, 2026-11-05).
constexpr std::uintptr_t kFnSaveFileWrite = 0x007D4510;
// The application's request word (thiscall on [kGameRoot]: flags ORed into +0x10438 under its
// lock). 0x10000 makes the running match (main state 2, 0x00724A20) leave for the menus through
// state 0xC, as the pause menu's forced exit does (developer "quitmatch").
constexpr std::uintptr_t kFnAppRequest = 0x00726120;
constexpr std::uintptr_t kFnGameoverDecide = 0x00A00550;
constexpr std::uintptr_t kGameoverDecideDelay = 0x00FF02FC;
// void aGame::NotifyItemGet(int player, int item): the game's "item acquired" notice (uIdItemGet00)
// with the item's own name and icon. The first argument is the picking player's number (uPlayer
// +0x2D9C, kPlayerNumber), not the item: uPlayer::PickUpItem (0x007E9DF0) calls it so for a
// treasure (category 5), after 0x00768C10 with the same two (decompiled 2026-11-24). It stores them
// at +0xF8/+0xFC and sets app flag 0x100. Passing an item id as the player was the split-screen crash
// of 2026-11-21 (a pad read with that "player").
constexpr std::uintptr_t kFnGameNotifyItem = 0x00719B60;
// void uIdMenu::DrawHelp(int message, int y): help line under a menu, shared by
// most uId* screens. The Play menu draws rows at y = (item + 3) * 50 and its
// help at y = 570, which a ninth row (y = 550) would sit under.
constexpr std::uintptr_t kFnMenuDrawHelp = 0x00A17CF0;
constexpr int kPlayMenuHelpY = 570;
constexpr int kPlayMenuFirstRowY = 150;
constexpr int kPlayMenuRowPitch = 50;
constexpr std::uintptr_t kPadInstance = 0x01249C40;
constexpr std::uintptr_t kSMessageInstance = 0x011B26F0;
// Message ids: Play menu item 8 shows label 936 ("NUEVA PARTIDA") through the
// item->label table at 0x01131D90. Row 0 reads the same table cell when it
// turns into "NUEVA PARTIDA", so 936 itself must not be redirected.
constexpr int kMessageItem8Label = 936;
}  // namespace addr

namespace off {
// uCharacter
constexpr std::size_t kHp = 0x1364;     // int16
constexpr std::size_t kMaxHp = 0x1366;  // int16
// A hit that leaves a player at this health or less puts them down: uPlayer::SubHp (0x00B7C950) clamps at 0, then its
// 0x00B79CE0(damage, health before) turns 2 (from above 2) into 1 and starts dying at 0 or 1 (health 1, the bleed-out
// timer +0x1BAC); uPlayer::AddHp (0x00B7C8D0) calls the same and, health before 1 and after above 1, ends the dying
// (0x00B5C2B0). Read from the dump 2026-12-12 (Discord "Sherry's G-Virus"): a cheat death catches that hit.
constexpr int kPlayerDownAtHp = 2;
// uPlayer: the current action object (cPlAction_pl_act_*: relax at rest, weapon_fire while a shot
// lands, attack_* for the hand-to-hand moves, knife_attack).
constexpr std::size_t kPlayerAction = 0x10F8;
constexpr std::size_t kWeaponActionPlayer = 0x18;
constexpr std::size_t kStepSeconds = 0x28;
constexpr std::size_t kUnitTimeRate = 0xFD4;
// [player+2D64]+220 is the local input object (00B8CE5A). 00B8C4CC stores the dead-zoned left stick.
constexpr std::size_t kLocalInput = 0x220;
constexpr std::size_t kInputSuppressed = 0x4;
constexpr std::size_t kInputBlocked = 0x404;
constexpr std::size_t kPlayerFrozen = 0x17F0;
constexpr std::size_t kMoveAxes = 0x410;
constexpr std::size_t kRightAxes = 0x420;
constexpr std::size_t kPlayerZoomInput = 0x2998;
constexpr std::size_t kControlType = 0xA4;  // GameWork, 00C4298A
constexpr std::size_t kControlStride = 0xF4;
// uCharacter actions: the instances, one per id (MtArray at +0x10CC: count +0x10D0, data +0x10DC),
// the requested id (+0x10E0, INT_MIN none) and the yaw (+0x1904, radians: the co-op sync writes a
// packed short times 2 pi / 65536 there; the target of the turn, addr::kFnCharTurnTo).
constexpr std::size_t kCharActionCount = 0x10D0;
constexpr std::size_t kCharActionData = 0x10DC;
constexpr std::size_t kCharActionRequest = 0x10E0;
// The request store (0x00B59340): a request while none is pending moves the last one to +0x10E4,
// and +0x10EC (byte) is set until the action step (0x00B56480) takes it.
constexpr std::size_t kCharActionPrevRequest = 0x10E4;
constexpr std::size_t kCharActionPending = 0x10EC;
constexpr std::size_t kCharYaw = 0x1904;
// uEnemy: its target (a player; cleared by uEm40's update 0x008AE2B0 when it is no unit, read by
// uEm40's far grab 0x008A85E0 to pick its attack). Majini code sets it widely (their search).
constexpr std::size_t kEnemyTarget = 0x1BA4;
// A Bui Kichwa's hold of a player (cEm0bActAtkCatchHit_PL, its let-go check 0x00853BD0): the Bui Kichwa (the player at +0x20).
constexpr std::size_t kEm0bHoldGrabber = 0x24;
// Jill's clone (uEm83, Nightmare Jill's second boss; verified-static 2026-12-18 from the dump, the Nightmare Jill workshop):
// the heading her moves turn her body toward (float radians as kCharYaw: cEm83ActRun's update 0x00931E30 and Ready's
// 0x009327E0 and Fire's 0x00932B60 turn her to it at 40 a frame through 0x00931090; cEm83ActBack's start 0x00934F40 adds pi
// to it and wraps it, 0x00CDDAF0). Her gun object (its vtable +0xDC(10, ...) fires a shot from Fire's update).
constexpr std::size_t kEm83Heading = 0x1B74;
constexpr std::size_t kEm83Gun = 0x1B6C;
// cEm83ActAvoid (vtable 0x00F8E65C, start 0x009352D0): which roll its start plays (dword): 0 forward (em83act 0x0E, 3.6 m),
// 1 to her +x side (0x0F, 3.7 m), 2 back (0x11, 3.3 m), 3 to her -x side (0x10, 3.7 m).
constexpr std::size_t kEm83AvoidWay = 0x10;
// An enemy's AI object (its brain, uEmIntel*): its unit (verified-static 2026-11-30: the Majini search 0x00973920 and
// uEmIntel84's 0x009CDF80 read [ai + 0x280] as the unit whose +0x1BA4 they write; the AI keeps its own copy of the target at
// +0x2C, which its SetTarget, vtable +0x44, writes; research/re5-engine-map.md "Enemy brains and a fallen player").
constexpr std::size_t kEnemyAiUnit = 0x280;
constexpr std::size_t kEnemyAiTarget = 0x2C;
// uEm40: the story's waiting mode (byte, 1 from its constructor): its brain (uEmIntel40) walks it and
// never attacks until story flag 9 clears it (0x0099C39F), and asks for a roar (kEm40WakeRoar) then.
constexpr std::size_t kEm40StoryWait = 0x20C0;
constexpr std::size_t kEm40WakeRoar = 0x1FE9;
// uEm40's arms and head: int16 life, then its maximum (its descriptor's field + 200, 0x008AE1E0).
constexpr std::size_t kEm40ArmLLife = 0x1F74;
constexpr std::size_t kEm40ArmRLife = 0x1F7C;
constexpr std::size_t kEm40HeadLife = 0x1F84;
// uEm40 on s103: the room (0..5, -1 none) of player 0 and player 1, set by its update.
constexpr std::size_t kEm40RoomPlayer1 = 0x20D8;
constexpr std::size_t kEm40RoomPlayer2 = 0x20DC;
constexpr std::size_t kEm41UpdateFlag = 0x2118;  // cleared first by Mkono's update
constexpr std::size_t kPlayerThreatPoint = 0x2E10;  // float x, y, z: what a dodge is relative to
constexpr std::size_t kPlayerDodgeOwner = 0x2D64;   // the dodge prep's object (+0x220)
constexpr std::size_t kDodgePrepOffset = 0x220;
constexpr int kPlActRelax = 0x01;       // cPlAction_pl_act_relax
constexpr int kPlActAvoidFront = 0x51;  // cPlAction_pl_act_avoid_front (toward the threat point)
// cPlAction_pl_act_test: a hold. Its start is only the common one (0x00C8B1E0: the action's step
// bytes) and its update is empty (0x00C76EA0): no motion of its own and it never marks itself
// done, so a motion played over it plays out. (setEventAct_wait, 0x84, marks itself done on its
// second update and the player drops back to wait: user playtest 2026-11-03.)
constexpr int kPlActHold = 0xA8;
// Its vtable (11 slots): slot 6 (+0x18) the start (the thunk 0x00C91600 to 0x00C8B1E0), slot 7
// (+0x1C) the update 0x00C76EA0, slot 8 (+0x20) the end (the default 0x00C71490, which runs slot 10
// until the done bit is set), slot 10 (+0x28) the default 0x00C71510 (sets the done bit). The
// action step 0x00B56480 ends the old action (its slot 8: the done bit set) before it starts the
// new one; other starts clear the flag word (0x00B7A240), the hold's does not, so it began "done"
// and the game asked for wait again the same frame (the mod's runs, 2026-11-05: the request taken,
// wait asked for, before the next tick). Addresses: addr::kVtablePlActTest and the slots' functions.
constexpr std::size_t kActionSlotStart = 0x18;
constexpr std::size_t kActionPlayer = 0x18;  // an action's player
// uPlayer: the current action's flag word. Bit 28 = the action may be left for the next one (set
// when an action is done; hundreds of input checks test it, the action's step loop 0x00C71490
// runs until it is set).
constexpr std::size_t kPlayerActionFlags = 0x2D7C;
constexpr std::uint32_t kPlayerDeathMark = 0x00000002;  // read by uPlayer's dead-or-frozen check
// uPlayer: a second flag word whose bit 1 the "in death" test (kFnPlayerInDeath, 0x00B6B330) and the may-take-item check
// (0x00B65BF0) read like the death mark: the Mercenaries end handler (0x00792830) drops the time-up for a player with it
// set (static, 2026-12-02: the tester's stage change out of the Volcano after Uroboros Wesker, the player at 387 health).
constexpr std::size_t kPlayerDeathFlags2 = 0x2D98;
// uPlayer: the float the "in death" test reads beside the health (health exactly 1 and this at or under 0: in death).
constexpr std::size_t kPlayerLastPointTimer = 0x1BAC;
// uPlayer: the float that counts the dying camera's seconds in the partner's viewport down (addr::kFnDyingViewRestore).
constexpr std::size_t kPlayerDyingViewTime = 0x1BA8;
// uPlayer: a third flag word; this bit (set by the death function 0x00B7A120) ends the unit's normal update for good.
constexpr std::size_t kPlayerStateFlags = 0x2D8C;
constexpr std::uint32_t kPlayerUpdateOver = 0x40000000;
constexpr std::uint32_t kActionDone = 0x10000000;
// Motions (addr::kFnCharSetMotion): the model's motion list slots and layer count, and layer 0's
// motion id (u16), current frame and length.
constexpr std::size_t kMotionLists = 0xA88;
constexpr int kMotionListSlots = 16;
constexpr std::size_t kMotionLayerCount = 0x374;
constexpr std::size_t kMotionLayer0Id = 0x384;
constexpr std::size_t kMotionLayer0Frame = 0x398;
constexpr std::size_t kMotionLayer0Frames = 0x39C;
// Layer n's playback speed (float) at kMotionLayer0Speed + n * kMotionLayerStride. The player's walk
// (0x00C7A220) and run (0x00C7A6E0) start their motions on layers 0..2 once, with their speed, and
// move him by those motions' root tracks; the turn in place (0x00C7AD30) sets layer 0's every frame.
constexpr std::size_t kMotionLayer0Speed = 0x3A4;
constexpr std::size_t kMotionLayerStride = 0xE0;
constexpr std::size_t kModelJointCount = 0x314;
constexpr std::size_t kModelBoneToJoint = 0x31C;  // byte table: a motion track's bone id -> joint (0xFF none)
constexpr std::size_t kModelRestMatrices = 0x68;  // on the model: a pointer to each joint's matrix at rest, 0x40 bytes (0x00585F60)
constexpr std::size_t kVtableChangeAction = 0xDC;
// An enemy's hit check (ApplyDamage asks it before any damage; thiscall: the hit's region, an amount;
// ret 8; nonzero: the hit takes health). Uroboros Aheri's (0x008C0CD0, static 2026-11-22): a region of
// 0x3C and up is core (region / 0x3C - 1): its health at +0x1FC4 + core * 8 (short, max at +0x1FC6)
// goes down, a broken core sets +0x1E2C bit core; with her +0x18DC bit 2 (the main core out) those
// hits add to +0x2154 instead (over 2000: +0x1E2C |= 0x8000). Any other region is her body: the hit
// takes health.
constexpr std::size_t kVtableMayHurt = 0x204;
// Uroboros Aheri (uEm42, static 2026-12-27, the decompiles in research/re5-engine-map.md "Uroboros Aheri's main core"):
// her four cores (uEm42Core) at +0x2104 (4 pointers); each core's health a short at +0x1FC4 + core * 8, its max at
// +0x1FC6 + core * 8 (7000 each from her constructor 0x008BFEB0; a core grown back gets max x a factor, at least 1500,
// 0x008C9CA0); her hit check's marks at +0x1E2C (bit core: broken, 0x20 << core: a flinch; her order 0x0099FEE0 turns
// them into the core's cEm42CActBreak / cEm42CActDamage). Her +0x18DC (kEnemyHitFlags) and each core's: aheri_push.h.
// Her hit check itself, her vtable's kVtableMayHurt slot: the push calls it only when the slot is this one.
constexpr std::size_t kAheriCores = 0x2104;
constexpr std::size_t kAheriCoreHealth = 0x1FC4;
constexpr std::size_t kAheriCoreStride = 8;
constexpr std::size_t kAheriHitMarks = 0x1E2C;
constexpr std::size_t kVtableTurnTo = 0x154;
constexpr std::uint32_t kCollisionMask = 0x3FFFFF00;  // the dodge picker's and the ground snap's
constexpr std::uint32_t kSegmentBlocked = 4;          // the dodge picker's "blocked" bit
constexpr std::uint32_t kSurfaceWater = 0xC0000;      // kFnSegmentHit's out3, its first dword: a water surface (the prompt's lines go on past it)
// uEm10 (Majini) reactions, from its action table.
constexpr int kEm10DmgHead = 0x6D;    // cEm10ActDmgHead: head stagger (the melee prompt's state)
constexpr int kEm10DmgFlyoff = 0x73;  // cEm10ActDmgFlyoff: blown away
constexpr int kEm10DmgYoroke = 0x7C;  // cEm10ActDmgYoroke: stagger
// uPlayer
constexpr std::size_t kWeaponScopeType = 0x98;   // weapon record: not 0 = aims through a scope (the game reads it every frame)
constexpr std::size_t kSlotLevelReload = 0x22;   // byte of the slot's levels (kSlotUpgrades + 2)
constexpr std::size_t kSlotLevelCapacity = 0x23; // byte of the slot's levels (kSlotUpgrades + 3)
// A gun that never runs out: the game's own Infinite Ammo bonus sets this bit of a picked-up gun's
// capacity level (`or byte [slot+0x23], 0x80` at 0x007EA03C, when the player's bonus mask has that
// gun), and the may-use-a-round check 0x00C4C200 calls any capacity level past 13 infinite (before
// the weapon table's own flags). The shot then takes no round (0x00C8A188: the check, else
// 0x00C4C1E0 subtracts one) and the has-rounds check 0x00C4C2F0 says yes at 0 rounds.
constexpr std::uint8_t kSlotInfiniteBit = 0x80;
// Uroboros Wesker (uEm82), addr::kFnEm82SetPose: his pose byte (1: the second form), his flags (the
// rage bit) and his rage timer (float seconds; CoreRev once it is out).
constexpr std::size_t kEm82Pose = 0x1F85;
constexpr std::size_t kEm82Flags = 0x1BB4;
constexpr std::uint32_t kEm82RageBit = 0x1000;
constexpr std::size_t kEm82RageTimer = 0x1F90;
constexpr std::size_t kPlayerWeaponCell = 0x2DD8;  // int32: the grid cell of what is in the hands
// int32: the grid cell the hands go back to once the knife or an item is put away: kept as they take it (the weapon change's
// start 0x00C8C350, 0x00C8D0B0, 0x00C8D2E0; the knife of a melee 0x00B7AAD1), read back by 0x00B5A780, 0x00B6C4E8, 0x00B7AB38
// (9, the knife's own: bare hands). Static analysis 2026-12-20: the cells moved meanwhile, it names another gun (gun_cells.h).
constexpr std::size_t kPlayerReturnCell = 0x2630;
// The motion slot (kMotionLists) of the hold of the gun in the hands: the change of weapon 0x00B73B50 puts the gun's own list
// there (0x00B5A7A0 (cell, 5): the gun's unit slot 1 for Chris's body, 2 for Sheva's, by the byte below), and leaves the old
// one there, without a word, while 0x00C4D9B0 finds the gun's unit not live. Slot 6: the gun being drawn (the weapon_change
// action's start 0x00C8CC50 (cell, 6)). Static analysis 2026-12-15, hands_hold.h.
constexpr int kPlayerHandsMotionSlot = 5;
constexpr std::size_t kPlayerBody = 0x1AF8;     // uint8: 0 Chris's body, else Sheva's (the character table's +0x14)
constexpr std::size_t kPlayerNumber = 0x2D9C;   // uint8, copied into enemy+0x136C on hit
constexpr std::size_t kPlayerControl = 0x2DA8;  // int32 from game work +0x480 + slot*4: 0 the local player, 1 a computer one
// uPlayer's network part (a pointer; its +4 is the player): the give action's online call `mov ecx, [ecx+0x2F30]` before
// 0x00C65750 (0x00C74803), addr::kFnCoopSendRecord. verified-static (2026-12-20)
constexpr std::size_t kPlayerNetPart = 0x2F30;
// uPlayer's partner link: addr::kFnPlayerPartner (1) returns it while it is a live player (0x007E6370) and clears it when
// not; the cockpit's partner (its SetPlayer 0x009ED920), the may-take-item and the may-act checks ask that lookup.
// verified-static (2026-12-02)
constexpr std::size_t kPlayerPartnerLink = 0x2A74;
constexpr std::size_t kPlayerAddFlags = 0x2DAC;  // the Port stage sets bit 0 on the Josh it adds
// Game work's player slots (addr::kFnPlayerAdd): the bits of the players in the match, then per
// slot (4 bytes each) the control, a second value (-1 when added) and the add's last argument.
constexpr std::size_t kGameWorkPlayerBits = 0x478;
constexpr std::size_t kGameWorkPlayerControl = 0x480;
constexpr std::size_t kGameWorkPlayerSecond = 0x490;
constexpr std::size_t kGameWorkPlayerArg = 0x4C0;
// The save's player entries (addr::kFnPlayerAdd): from save + slot data + 0x23310, 0x50 each;
// their items from + 0x23450, 0x420 each.
constexpr std::size_t kSavePlayerEntries = 0x23310;
constexpr std::size_t kSavePlayerEntry = 0x50;
constexpr std::size_t kSavePlayerItems = 0x23450;
constexpr std::size_t kSavePlayerItemsSize = 0x420;
// uPlayer inventory: 24 slots of 0x30 bytes starting at inventory+4.
constexpr std::size_t kPlayerInventory = 0x21A0;
constexpr int kInventorySlots = 0x18;
constexpr std::size_t kInventoryFirstSlot = 0x4;
constexpr std::size_t kInventorySlotSize = 0x30;
// The record of the gun carried on the back, cached by the inventory's lookup 0x00C4B700(0x10) (a
// gatling or longbow first; else kept while the gun in hand is not a back gun). 0x00C4DFF0 attaches
// that record's gun to the back joint after every re-attach (Chris's 0x75, Sheva's 2). Nothing clears
// it when the record is discarded (2026-11-19, research/re5-engine-map.md "The back gun").
constexpr std::size_t kInventoryBackGun = 0x484;
constexpr std::size_t kSlotItemId = 0x4;   // int32
constexpr std::size_t kSlotCount = 0x8;    // int32
constexpr std::size_t kSlotMax = 0xC;      // int32 stack capacity
// An item record's +0xC: the stack capacity a new slot of it gets. The slot builder 0x00C4E290 (from
// Create 0x00C4B480 -> 0x007BD6A0 -> 0x00C4E4F0) writes slot +0xC from it when asked for -1, as the
// stage's loadout and GiveItem do; category 1 (guns, grenades) takes the weapon table's
// [0x011C06A0 + (index*0x7A + level)*4] instead. Ammo (static, 2026-12-05): handgun 50, machine gun
// 150, shotgun and rifle 30, magnum and the six grenade rounds 12; the logs' full stacks agree
// (`inventory snapshot ... 0201 x50`). AddToStacks 0x00C4BEE0 fills slots up to slot +0xC only.
constexpr std::size_t kItemRecordSlotMax = 0xC;
constexpr std::size_t kSlotValid = 0x29;   // uint8 == 1 for a used slot
constexpr std::size_t kSlotEquipped = 0x1C;  // int32: 1 in the hands, 2 for the previous weapon
constexpr std::size_t kSlotCell = 0x18;      // int32: the record's cell of the inventory grid, 0..8 (mod.cpp ORGANIZE)
// A weapon's upgrade levels, one byte per stat over two uint32 (M92F: byte 0 firepower, 2 reload,
// 3 capacity, 5 critical); read live (a reload fills to the capacity level). Mercenaries guns come
// with levels set (M92F 0A000005 00000200: capacity 10 = 50 rounds).
constexpr std::size_t kSlotUpgrades = 0x20;
// The weapon's unit (uWpNN), live once the item manager lists it: the units the game made this tick are not yet.
constexpr std::size_t kSlotUnit = 0x2C;
// The grenade launcher's unit (uWp0c, for every round's item: the unit maker 0x00C4C9B0 writes 0x010C as the record's item at
// 0x00C4CA1E and makes ClassById(7, 0x010C)): its round, u32 0x0140 explosive, 0x0141, 0x0142, 0x014D..0x014F (0x00C4CA55).
// Co-op message 0x11 sends its low byte (0x0078BB80, packet +0x13) and the receiver 0x0078BC90 writes it back | 0x0100.
constexpr std::size_t kLauncherRound = 0x1C80;
// Scene manager ([addr::kSceneManager]): pending scene request and its argument.
constexpr std::size_t kSceneRequest = 0xF8;
constexpr std::size_t kSceneRequestArg = 0xFC;
// Enemy spawning.
constexpr std::size_t kSEnemyVtableCreate = 0x2C;
constexpr std::size_t kSetInfoPosition = 0x20;    // float x, y, z
constexpr std::size_t kSetInfoEm10Weapon = 0xF0;  // cSetInfoEm10 mArmId (0x70100 = default)
constexpr std::size_t kSetInfoEm10Armed = 0xE9;   // cSetInfoEm10 mbArmed (1 in 179 of 187 surveyed descriptors)
constexpr std::size_t kSetInfoEm10Mask = 0x108;   // cSetInfoEm10 mMaskType (-1 in every surveyed descriptor)
// cSetInfoEm34 (the Reaper, uEm34; DTI 0x0120B86C, vtable 0x01049FA4) Startup: s32 at +0xE0 (its property lists 0x00CC8AB0 and
// 0x00CC8B20, "Startup" type 6). Its Apply (0x00CC8C00) sets unit +0x1BB4 |= 0x200000 for 1 (the campaign's s307 and s314
// Reapers) and |= 0x400000 for 2 (every Mercenaries and DLC Reaper: s401, s505, s703, s704); 0 sets neither, and the Reaper
// stayed hidden until hit (a tester's run, 2026-12-04 12:35: "invisible until you hit the spot where it supposedly is").
constexpr std::size_t kSetInfoEm34Startup = 0xE0;
constexpr std::size_t kSetInfoAngleY = 0x34;      // cSetInfoCoord rotation about Y, radians (forward = sin, cos)
constexpr std::size_t kSetInfoVtableApply = 0x18;
constexpr std::size_t kEnemySetGroup = 0xD50;
constexpr std::size_t kEnemySetId = 0xD54;
constexpr std::size_t kLinkUnitManager = 0x3830;
constexpr std::size_t kUnitPosition = 0x30;       // float x, y, z of any uCoord unit
// The hand grenade's (addr::kDtiWp06; its flight update 0x00B9FF90 reads them).
constexpr std::size_t kGrenadeOwner = 0xFDC;        // the unit that threw it (its owner chain, 0x00BC26F0)
constexpr std::size_t kWeaponOwner = 0xFDC;         // any uWeapon's owner (a Majini's: 0x0085DC60; read by kFnPhysicsShotPass)
// sBioHavok's shots of the frame (addr::kSystemPhysics, its base's MtArray at +0x38).
constexpr std::size_t kPhysicsShotCount = 0x3C;    // int32
constexpr std::size_t kPhysicsShots = 0x48;        // the entries' pointers
constexpr std::size_t kPhysicsShotGun = 0x4;       // an entry's gun (uWeapon)
constexpr std::size_t kGrenadeSoundRequest = 0x1454;  // its sound request, set by its setup (0 until then)
constexpr std::size_t kGrenadeLive = 0x1BB9;        // byte: thrown (the flight update does nothing until it is set)
constexpr std::size_t kGrenadeFuse = 0x1C80;        // float: its fuse, counted up by the frame ...
constexpr std::size_t kGrenadeFuseEnd = 0x1C8C;     // float: ... to this, then it goes off
constexpr std::size_t kGrenadeAttackIds = 0x1C9C;   // 4 x s32: its blast attacks' ids (-1: that one is not turned on)
constexpr std::size_t kGrenadeGoneOff = 0x1C98;     // byte: set as it goes off
constexpr std::size_t kEnemyArmId = 0x1BE4;       // uEm10 weapon id copied from the descriptor (+4: count)
// uEm10's plaga type (mPlagaType: 1 Cephalo, 2 Duvalia, 4 Kipepeo, 8 Bui Kichwa; 0 none), copied from the descriptor's +0xFC by
// cSetInfoEm10's apply (0x00CC70E0, with +0x100 to +0x1F90 and the arm to kEnemyArmId). RE5's enemy message (event 6) sends
// this byte for every unit that is a uEm10 (DTI 0x011EA8D4, packet byte 0x1A, the sender near 0x0078823E) and the receiver
// writes it into the partner's copy (0x0078FEF1), so a carrier's plaga crosses with the enemy itself (verified-static,
// 2026-12-23, research/re5-engine-map.md "Enemy message's plaga").
constexpr std::size_t kEnemyPlagaType = 0x1F8C;
constexpr std::size_t kUnitRotation = 0x40;       // quaternion x, y, z, w of any uCoord unit (MT uCoord layout)
// A uCoord unit attached to another (a gun in a hand): its parent and the parent's joint (the attach, uCoord vtable +0x34,
// 0x00489860, writes them).
constexpr std::size_t kUnitAttachParent = 0x18;
// x, y, z scale of a uCoord unit: MT's uCoord keeps position, rotation, scale, then its local
// matrix (+0x60) and world matrix (+0xA0, read by 0x00B56650). Seen 2026-11-08 on the
// flamethrower (scripts/test_flame_hide.sh): 0.001 there hides its tank and hose; the game sets
// 1 again when it is equipped. The mod writes it only where it reads (1, 1, 1) or its own value.
constexpr std::size_t kUnitScale = 0x50;
// sItem's live items (addr::kItemManager; read by 0x007BEA20): how many, and the pointer to their pointers.
constexpr std::size_t kItemUnitCount = 0x24;
constexpr std::size_t kItemUnits = 0x30;
// sItem's network table (addr::kFnItemNetFree): its slots, how many, a slot's size, its item; an item's id in it.
constexpr std::size_t kItemNetTable = 0x80;
constexpr std::size_t kItemNetCount = 0x84;
constexpr std::size_t kItemNetSlot = 12;
constexpr std::size_t kItemNetSlotUnit = 8;
constexpr std::size_t kItemNetId = 0xD80;
// A unit's state (its low three bits: 1 and 2 live, 3 marked for the engine's cleanup by 0x00433C00).
constexpr std::size_t kUnitState = 0x04;
// sCamera and its cameras (addr::kSCameraInstance)
constexpr std::size_t kSCameraViewports = 0x30;
constexpr int kSCameraViewportCount = 8;
constexpr std::size_t kViewportSize = 0x5E0;
constexpr std::size_t kViewportCamera = 0x04;
constexpr std::size_t kViewportActive = 0x10;
constexpr std::size_t kViewportRegion = 0x14;
constexpr std::size_t kSCameraDeathCamera = 0x2FF8;  // uint8, 1 while the death camera is on (addr::kFnDeathCameraReset)
constexpr std::size_t kSCameraDeathPlayer = 0x2FFC;  // int32, the player the death event took
// The dying camera's swaps (addr::kFnDyingViewRestore), a pointer a viewport: its own camera (0: none) and the one shown.
constexpr std::size_t kSCameraSwapSaved = 0x3014;
constexpr std::size_t kSCameraSwapShown = 0x3034;
constexpr std::size_t kSCameraKeptDepth = 0x2FAC;   // int32: how deep the viewports' cameras are kept (0x0076B850), -1 none
constexpr std::size_t kSCameraViewPlayer = 0x2F68;  // int32[4]: the player (number) each viewport shows, -1 none
// 00B76B00 sets up the local beam. 00B69280 / 00B68E10 resolve +2700 before 00B95F70 fires.
constexpr std::size_t kAimLaser = 0x26DC;
constexpr std::size_t kAimOrigin = 0x26F0;
constexpr std::size_t kAimHit = 0x2700;
constexpr std::size_t kPlayerSightReady = 0x2760;
constexpr std::size_t kPlayerSightBlocked = 0x2763;
constexpr std::size_t kLaserActive = 0x204;
constexpr std::size_t kLaserHasDot = 0x205;
constexpr std::size_t kLaserShowLocal = 0x2FA;
constexpr std::size_t kLaserSpecial = 0x2FC;
// Each group is RGB floats followed by a separate alpha that belongs to RE5.
inline constexpr std::size_t kLaserColours[] = {0x250, 0x260, 0x270, 0x280, 0x2A0, 0x2C0};
// 004DE240 submits the laser unit itself. Type zero is a list of sprites (0051CC10).
constexpr std::size_t kLaserPartCount = 0x1B0;
constexpr std::size_t kLaserParts = 0x1BC;
constexpr std::size_t kLaserPartStride = 0x220;
constexpr std::size_t kLaserPartKind = 0x1D;
constexpr std::size_t kLaserSpriteNext = 0x04;
constexpr std::size_t kLaserSpriteColours = 0x48;
constexpr std::size_t kLaserStart = 0x210;
constexpr std::size_t kLaserEnd = 0x220;
constexpr std::size_t kLaserSeat = 0x2F4;
constexpr std::size_t kLaserDrawView = 0x34;
constexpr std::size_t kCockpitSightVisible = 0x370;
constexpr std::size_t kCockpitSightType = 0x375;
constexpr std::size_t kCockpitSightSprite = 0x1C94;
constexpr std::size_t kSightSpriteVisible = 8;
// 00B86CD0 splits input yaw (degrees), 008454E0 reads normalised pitch.
constexpr std::size_t kAimYaw = 0x450;
constexpr std::size_t kAimTurn = 0x454;
constexpr std::size_t kAimRawYaw = 0x4B4;
constexpr std::size_t kAimRawPitch = 0x4B8;
constexpr std::size_t kGunPitchUp = 0xA4;
constexpr std::size_t kGunPitchDown = 0xA8;
constexpr std::size_t kCameraAiming = 0x1B1;
constexpr std::size_t kCameraAimPitch = 0x1D0;
// 00B793B0 reads the mouse pair. 00B66DE0 selects the camera ray or cursor ray.
constexpr std::size_t kAimMouseDelta = 0x914;
constexpr std::size_t kAimMousePitch = 0x2908;
constexpr std::size_t kAimMouseStoredPitch = 0x290C;
constexpr std::size_t kAimMousePoint = 0x2910;
constexpr std::size_t kAimMouseLive = 0x291C;
constexpr std::size_t kAimMouseMode = 0x291F;
constexpr std::size_t kAimMouseHeading = 0x2A24;
constexpr std::size_t kPlayerCamera = 0x1040;        // uPlayer: its own camera (uCameraCtrl; the virtual +0xD4 reads it)
constexpr std::size_t kCameraFar = 0x18;
constexpr std::size_t kCameraNear = 0x1C;
constexpr std::size_t kCameraAspect = 0x20;
constexpr std::size_t kCameraFov = 0x24;
constexpr std::size_t kCameraEye = 0x30;
constexpr std::size_t kCameraUp = 0x40;
constexpr std::size_t kCameraTarget = 0x50;
// uWp21, the flamethrower (addr::kFnWp21Fire)
constexpr std::size_t kWp21Firing = 0x1C10;        // uint8, set by its fire
constexpr std::size_t kWp21AttackData = 0x1C80;
constexpr std::size_t kWp21StreamEffect = 0x1C8C;  // uint32, the stream effect's id (0: none)
// A view's filter block (addr::kFnLightApply): its exposure (the picture is 1 / (grey x the scene's light), the light held
// between least and most), its fog (start, end, then red, green, blue and the most it hides; 0: none).
constexpr std::size_t kViewLightSize = 0x4A0;
constexpr std::size_t kLinkerViewLight = 0x100;  // in sLightLinker: each view's, made anew there every frame (2)
constexpr std::size_t kViewMidGray = 0x48;
constexpr std::size_t kViewLeastLight = 0x4C;
constexpr std::size_t kViewMostLight = 0x50;
constexpr std::size_t kViewFogStart = 0x334;
constexpr std::size_t kViewFogEnd = 0x338;
constexpr std::size_t kViewFogColour = 0x360;
// sLightLinker's colour filter of each view (uColorCorrectFilter*, 2), and that filter's sixteen steps: an on byte (+4, on
// from its constructor), a type (0 none) and a factor (3 floats). The game sets steps 0-3, 10 and 11.
constexpr std::size_t kLinkerColourFilter = 0x74;
constexpr std::size_t kCorrectorFirst = 0x30;
constexpr std::size_t kCorrectorStride = 0x30;
constexpr std::size_t kCorrectorType = 0x8;
constexpr std::size_t kCorrectorFactor = 0x10;
constexpr std::size_t kCorrectorSecond = 0x20;
constexpr std::size_t kCorrectorOn = 0x04;
constexpr std::size_t kStageColours = 0x110;  // ViewFilter+100 has four steps from +10, stride 30 (007C2F80)
// The player camera (uCameraCtrl) and its zone camera (addr::kFnAreaCameraCheck): bit 0 of the
// flags is a forced zone (a script's), the zone it stands in, the zone camera's index (-1 none)
// and the one before.
// The enemy hit check's fields: the hit record (its +0x48: a hit pending), the block byte, the
// flags (bit 0x80 refuses), five cooldown floats (any over 0 refuses).
constexpr std::size_t kEnemyHitRecord = 0x129C;
constexpr std::size_t kHitRecordPending = 0x48;
constexpr std::size_t kEnemyHitBlock = 0x1E24;
constexpr std::size_t kEnemyWasHit = 0x1E25;  // set by uEnemy::OnHit: the brain's update then picks the reaction (0x00963C90)
constexpr std::size_t kEnemyHitFlags = 0x18DC;
constexpr std::size_t kEnemyHitCooldowns = 0x1DFC;
constexpr std::uint32_t kEnemyDeathMark = 0x80;  // in kEnemyHitFlags (addr::kFnEnemyMarkDead)
constexpr std::size_t kEnemyBrain = 0x1B68;      // an enemy's brain (uEmIntelNN), and the brain's unit
constexpr std::size_t kBrainUnit = 0x18;
// A dog's (uEm30) head torn open: uint8, 0 from its constructor (0x00883640), 1 by cEm30ActTearHead's start (0x00885660), which
// also sets its health to its maximum (0x0088576F).
constexpr std::size_t kDogHeadTorn = 0x1F90;
// Where a hit landed (2026-12-02, the user: "really check headshots, the chris gunslinger doesn't give anything back on
// headshot"; his M29's kills went straight to cEm10ActDeadNormal, no head reaction to see). The hit record uEnemy::OnHit
// (0x009E0840) takes has its region byte at +0x49 (ApplyDamage 0x009DEA50 passes it to the may-hurt check, vtable +0x204);
// below 0x3C it is the unit's own, at 0x3C and up a part's (region - 0x3C). The unit's part table at +0x1290 turns a region
// into a part kind (0x00C44150, thiscall on unit + 0x1290: kinds at +0x30, their count at +0x34; past the count 0). For the
// Majini (uEm10's +0x20C 0x00860450, +0x208 0x0085F7B0) kind 2 is the head: a helmeted class's kind-2 hit does no damage
// (0x011EA988) or breaks its headgear piece by piece (0x011EA9F4, effects 0x30..0x32), and a kind-2 hit scores the
// shooter's Versus event 9, 10 or 11 by the gun's type (0x00721840). verified-static; the mod logs each player hit's region
// and kind (`hit part:`) to see it in a run.
constexpr std::size_t kHitRegion = 0x49;               // uint8
constexpr std::size_t kEnemyPartTable = 0x1290;
constexpr std::size_t kPartTableKinds = 0x30;          // int32*, a kind per region
constexpr std::size_t kPartTableCount = 0x34;          // int32
constexpr std::uint8_t kRegionPartsFrom = 0x3C;        // regions from here are a part's
constexpr int kPartKindHead = 2;
// The player camera's current camera (uCameraCtrl +0x1B0: its own +0xDF0 or the event one +0x2DE0)
// and the zone check's answer (+0x30F0).
constexpr std::size_t kCamCtrlCurrent = 0x1B0;
constexpr std::size_t kCamCtrlOwner = 0x140;
constexpr std::size_t kCamCtrlNormal = 0xDF0;  // pointer, as copied at 00841F87
constexpr std::size_t kCamCtrlZoneAnswer = 0x30F0;
// The fader (addr::kFadeInstance, vtable 0x00F67828, built by 0x007F1B70): its state +0x20..+0x2C.
constexpr std::size_t kFaderState = 0x20;
// The fader's fade at its +0x20 (addr::kFadeUnitVtable; 0x009E0C10 sets these): the colour (ARGB; a fade in starts at alpha
// 0xFF, a fade out at 0), the frames as asked (+0x28 and +0x2C; 0x007F1CD0 reads +0x2C back) and the kind (1 in, 2 out). Its
// FadeIn/FadeOut (fader vtable +0x24/+0x28: 0x007F1E50/0x007F1F40) make or reuse it; the fader's step (vtable +0x18, 0x007F1DE0)
// lets go of one that has ended.
constexpr std::size_t kFadeUnitColour = 0x20;
constexpr std::size_t kFadeUnitFrames = 0x2C;
constexpr std::size_t kFadeUnitKind = 0x30;
constexpr std::size_t kCamCtrlAreaFlags = 0x30E8;
constexpr std::size_t kCamCtrlArea = 0x30EC;
constexpr std::size_t kCamCtrlZoneCamera = 0x30F4;
constexpr std::size_t kCamCtrlPrevZoneCamera = 0x30F8;
// cSetInfoEnemy reflected fields (property list FUN_00CCE070): the enemy's starting behaviour.
constexpr std::size_t kSetInfoEnemyFirst = 0x70;  // mInAir; the enemy fields run to mbForceMoveFSM (+0xD5)
constexpr std::size_t kSetInfoIsForNet = 0x84;
constexpr std::size_t kSetInfoIsFindPl = 0x85;    // bool mIsFindPL
constexpr std::size_t kSetInfoIsGoto = 0x86;
constexpr std::size_t kSetInfoSearchType = 0xB0;  // u32 mSearchType; +0xB4 mSearchForward, +0xB8 mSearchCircle (float)
constexpr std::size_t kSetInfoAreaKeepType = 0xC0;  // u32; +0xC4 mAreaKeepDist (float), +0xC8 mAreaKeepHitNo
// Application object ([addr::kGameRoot]): flags and the lock around them.
constexpr std::size_t kAppLock = 0x4;
constexpr std::size_t kAppThreadedFlag = 0x1C;
constexpr std::size_t kAppFlags = 0x10438;
constexpr std::size_t kAppRequests = 0x1043C;
// More application flags. Uroboros Wesker's StageChange (his transformation) sets 0x100000, 0x80000000
// and 0x20000000 here and 0x200 in kAppFlags as it begins (0x0092C6A0) and clears them as it ends
// (0x0092C990, which also applies his second form through 0x00921220).
constexpr std::size_t kAppEventFlags = 0x10448;
constexpr std::uint32_t kEm82StageChangeEventFlags = 0x100000u | 0x80000000u | 0x20000000u;
constexpr std::uint32_t kEm82StageChangeAppFlags = 0x200u;
// A scene's "no input" in kAppFlags: sBioPad's update (0x0079AB35) switches every pad off (+0x600) while it is set. The same
// bit as the StageChange's; Uroboros Wesker's tornado sets it with its kill (boss_holds.h kHeldKills, 2026-12-21).
constexpr std::uint32_t kAppNoInput = 0x200u;
constexpr std::size_t kAppScreenFlags = 0x10434;     // & kAppScreensPaused: screens' moves skip a frame
constexpr std::uint32_t kAppScreensPaused = 0x500;
// aGame: +0x348 points at a byte per player; the cockpit HUD draws its other mode (the item
// screen, hypothesis 2026-11-03) while that byte is 1 (FUN_007162D0).
constexpr std::size_t kGameItemScreen = 0x348;
constexpr std::uint32_t kAppPauseRequest = 0x800;
constexpr std::uint32_t kAppPaused = 0x1000;
// uEnemy
constexpr std::size_t kEnemyLastHitPlayer = 0x136C;  // int32 player number or -1
// The time-bonus pickup's action (vtable 0x00FEFF60, its update addr::kFnTimeBonusAction): +0xC the uPlayer it was started for,
// the statue's opener (2026-12-29, verified-static). The statue's open (uOm0100 vtable +0x188, 0x00AD8AB0) starts it through
// the unit's set-action (+0xDC, 0x00B59030, which writes its target argument to the action's +0xC) with GetPlayer(the opener's
// slot); its start (0x00AD8F70) plays that player's open motion and its update grants only when +0xC is a uPlayer
// (0x00920C50). Online the guest's open reaches the host's statue with the guest's slot (0x00A83370 sends event 3, the host's
// 0x0078C410 calls 0x00A83370 again there with it), so the host's PC breaks every statue, each for its own opener.
constexpr std::size_t kTimeBonusActionPlayer = 0xC;
// sPlayer
constexpr std::size_t kSPlayerList = 0x24;   // uPlayer*[4]
constexpr std::size_t kSPlayerCount = 0x34;  // uint32
// sEnemy
constexpr std::size_t kSEnemyCount = 0x24;  // uint32
constexpr std::size_t kSEnemyArray = 0x30;  // uEnemy**
// sEnemy's networked units: an entry per network id (a unit's +0xD80), its owner's slot and the unit. The game's own "is it
// this PC's" (0x007F2930): no entry for the unit (offline), or its owner is this PC's slot (game work +0x574).
constexpr std::size_t kSEnemyNetUnits = 0x80;
constexpr std::size_t kNetUnitSize = 0xC;
constexpr std::size_t kNetUnitOwner = 0x3;  // uint8
constexpr std::size_t kNetUnitUnit = 0x8;
constexpr std::size_t kUnitNetworkId = 0xD80;
// An enemy's "for the network" byte: ChangeAction (0x00B59030) asks 0x00793670 to send the enemy's new action to the other PCs
// only when it is set, the unit has a network id (+0xD80), the owner test 0x007F2930 holds and the call's net flag (bit 0) is
// clear (engine::StartAction passes 0). Read for the log alone (the host's thrown enemies online).
constexpr std::size_t kEnemyForNet = 0x1980;
constexpr std::size_t kGameNetworked = 0x56C;  // byte checked by the player's position and aim senders
constexpr std::size_t kGameOwnSlot = 0x574;   // int32: this PC's player slot online
constexpr std::size_t kGameHostSlot = 0x578;  // int32: the host's player slot online (== kGameOwnSlot on the host)
// cHit
constexpr std::size_t kHitValid = 0x48;  // uint8
// app object -> game work
constexpr std::size_t kGameWork = 0x1042C;
// game work
constexpr std::size_t kGameMode = 0x58;       // int32; Mercenaries code checks 2 and 5
// aS705 (addr::kFnS705Update): the four presses (uOmS705ceil, set ids 11 to 14; looked up until found), the step of the
// count of the enemies they crush (uint8: 0 starts it, 2 and 3 read the presses), and the step of the story's way in
// (uint8: 0 asks for room 0, 1 waits for two players, 2 puts both in aS705::Motion; 10 when the room is another).
constexpr std::size_t kS705Presses = 0x658;
constexpr std::size_t kS705PressStep = 0x6EE;
constexpr std::size_t kS705IntroStep = 0x6EC;
constexpr std::size_t kPathFinderMesh = 0x14;  // the path finder: its stage walk mesh (0: none loaded)
// A stage scene (aSNNN): its two collision meshes' handles (int32 each: sNNNh_scr, then sNNNh_eff; -1 none), as
// addr::kFnStageCollisionPart reads them.
constexpr std::size_t kSceneCollisionMeshes = 0x2D8;
constexpr std::size_t kGameStage = 0x574;     // int32: not a stage (kGameOwnSlot: this PC's player slot online); only logged
constexpr std::size_t kMercTimer = 0x680;     // float seconds remaining (display mirror, rewritten each frame)
constexpr std::size_t kMercKills = 0x58C;     // int32 Mercenaries kill counter (150/400 cap ends the match)
constexpr std::size_t kMercScore = 0x6B4;     // int32 (from the 2021 trainer's pointer path)
// save data ([addr::kSaveData])
constexpr std::size_t kSaveSlot = 0x20;
constexpr std::size_t kSaveSlotStride = 0x5940;
constexpr std::size_t kSaveStage = 0x273D8;
constexpr std::size_t kGameFlowItemBox = 0x1840;  // [kGameFlow]: the open Organize/Buy screen (uIdItemBox00)
// Mercenaries match object (`this` of kFnMercUpdateCountdown)
constexpr std::size_t kMercCountdown = 0x4DC;  // float seconds remaining (authoritative)
constexpr std::size_t kMercState = 0x4D4;      // int32: 0 running, 1 time up / finished
// aGame (the game's main state machine, addr::kFnMercStartState)
constexpr std::size_t kGameStateStep = 0x05;      // uint8, the main state's step
constexpr std::uint8_t kMercStartShot = 0x0C;     // kFnMercStartState: the intro's next camera shot
constexpr std::uint8_t kMercStartShotWait = 0x0D; // ... its shot playing (a pad's press skips)
constexpr std::uint8_t kMercStartShotPause = 0x0E; // ... 0.1 s between two shots
constexpr std::uint8_t kMercStartEnd = 0x14;      // ... the intro over: fade out, then the match
// Play menu (uIdStartUp01: CONTINUAR ... CONTENIDO EXTRA)
constexpr std::size_t kMenuState = 0x14;       // uint8 state machine; 2 = waiting for input
// uIdMerceEd00: set once its option list has run (state 10 the second time); its option
// handler checks the menu input's cancel bit (8) before the fade gate.
constexpr std::size_t kResultsOptionsFlag = 0x2BC;
constexpr std::uint32_t kMenuInputCancelBit = 0x8;
// uIdMerceEd00 exit path: 0x5A requests the flow change, 0x5B waits, 0x5C closes the screen.
constexpr std::uint8_t kResultsExitState = 0x5A;
// uIdGameover00 (see addr::kFnGameoverMove).
constexpr std::uint8_t kGameoverInputState = 2;
constexpr std::uint8_t kGameoverDecidedState = 3;
constexpr std::size_t kMatchQuitStep = 0x05;  // uint8, kFnMatchQuitState's step
constexpr std::size_t kLoaderStep = 0x21;           // uint8, addr::kFnSaveFileWrite's step (0 = not begun)
constexpr std::size_t kLoaderRequestState = 0x48;   // int32, a loader request's state (bit 4 = done)
constexpr std::int32_t kLoaderRequestDone = 4;
constexpr std::size_t kGameoverCursor = 0x190;   // int32: 0 yes (retry), 1 no (quit)
constexpr std::size_t kGameoverDecided = 0x196;  // uint8
constexpr std::size_t kGameoverDelay = 0x198;    // float: frames until the exit states
constexpr std::size_t kGameWorkMercPhase = 0x67C;  // int32 Mercenaries phase (0 the intro, 1 the match; 2, 3 at its end)
constexpr std::size_t kMenuCursor = 0x48;      // int32 selected item
constexpr std::size_t kMenuItemCount = 0x190;  // int32: 7, or 8 with "Contenido extra"
constexpr std::size_t kMenuExtraContentRow = 0x198;  // uint8: the init gave it that eighth row
// game work: the Play menu's enabled rows, copied to kMenuEnabledMask every frame (bit 6 The Mercenaries)
constexpr std::size_t kGameWorkPlayMenuMask = 0x20;
// app: set at start-up when Steam says Extra Content (DLC 352000 or 352001) is owned
constexpr std::size_t kAppOwnsExtraContent = 0x10568;
constexpr std::size_t kAppOwnsExtraContent2 = 0x10567;
// sMessage (addr::kSMessageInstance): the other way the Play menu gets its eighth row
constexpr std::size_t kMessageExtraContent = 0x2F658;
constexpr std::size_t kMenuEnabledMask = 0x194; // uint32 bit per item; clear bits draw red
constexpr std::size_t kMenuBlink = 0x3D;        // uint8: selected row pulses while set
constexpr std::size_t kMenuTopMenu = 0x128;     // uIdTopMenu00* (planet and side labels)
constexpr std::size_t kFadeVtableIn = 0x2C;    // fader vtable slot 11: FadeIn(float alpha, int frames)
constexpr std::size_t kFadeVtableOut = 0x30;   // fader vtable slot 12: FadeOut(float alpha, int frames)
constexpr std::size_t kMenuModeCursor = 0x18C;  // uIdStartUp20 Solo/Duo page: int32 cursor
constexpr std::size_t kMenuCharacterIndex = 0x194;  // uIdStartUp22: int32 selected costume slot
// game work: Mercenaries setup written by those screens
constexpr std::size_t kGameWorkMercItem = 0x5C8;   // int32: 0 Iniciar, 1 Marcadores
constexpr std::size_t kGameWorkMercMode = 0x5CC;   // int32: 0 Solo, 1 Duo (online), 2 Split screen (MODE SELECT)
constexpr std::size_t kGameWorkStage = 0x5D4;      // int32 stage index (0..7)
constexpr std::size_t kGameWorkCharacter = 0x600;  // int32[4] costume slot per player
// int32[4] each online seat's kind: 0 closed, 1 public, 2 private (friends); the host slots screen (uIdStartUp23) writes
// seats 0 and 1, a joiner takes a free seat of its own kind (0x00C42EE0). verified-static (2026-11-29)
constexpr std::size_t kGameWorkSeatKind = 0x630;
constexpr std::size_t kGameWorkSeatState = 0x620;  // 4 int32, 1 present, 2 ready (0x00795580)
constexpr std::size_t kNetworkMemberStride = 0x70;
constexpr std::size_t kNetworkMemberSeat = 0xA4;  // 0x00795150, high bit seated, low two bits player slot
constexpr std::size_t kGameWorkMercFlag = 0x79E;   // uint8 set by the Solo/Duo page's 4th option
constexpr std::size_t kFlowStepState = 0x25;       // script ctx: 0 create, 1 wait, 2 done
constexpr std::size_t kFlowScreen = 0x18;          // script ctx: the screen it waits on
// A setup screen's result bytes (the script's Step reads them once +0x3C is set): +0x3E back
// (-1), +0x3F the other way out (-2), neither: accepted (+1).
constexpr std::size_t kScreenDone = 0x3C;
constexpr std::size_t kScreenBack = 0x3E;
// Pad singleton: decide/cancel button masks for the menu input bits.
constexpr std::size_t kPadDecideMask = 0x5B4;
constexpr std::size_t kPadCancelMask = 0x5B8;
// M10: the pad object's per-pad menu bits (addr::kFnMenuListStep's note) and its switches: no input
// at all while +0x5DC is set, and the player the keyboard belongs to (+0x614). The menu input query
// also answers nothing while the application's +0x10428 is set.
constexpr std::size_t kPadStride = 0x2C0;
constexpr std::size_t kPadTrigger = 0x198;
constexpr std::size_t kPadRepeat = 0x1A4;
constexpr std::size_t kPadsInputOff = 0x5DC;
constexpr std::size_t kPadsGamepad = 0x5F0;
constexpr std::size_t kPadsKeyboardPlayer = 0x614;
constexpr std::size_t kAppMenuInputOff = 0x10428;
// sMessage -> rMessage for etc\message\mes_system_<lang>
// One loaded rMessage per language and file, at +kMessageFirstTable + (language * 19 + file) * 0x3A0
// (0x007D9F50). mes_system is file 0. Languages: 0 j, 1 e, 2 g, 3 f, 4 s, 5 i, 6 r, 7 p, 8 c, 9 chT, 10 chS.
constexpr std::size_t kMessageFirstTable = 0x1B4;
constexpr std::size_t kMessageLanguageStride = 19 * 0x3A0;
constexpr int kMessageLanguages = 11;
// The language they were loaded for: [kSaveData] + [+kSaveSlotIndex] * kSaveLanguageStride + kSaveLanguage.
constexpr std::size_t kSaveSlotIndex = 0x20;
constexpr std::size_t kSaveLanguageStride = 0x8C74;
constexpr std::size_t kSaveLanguage = 0x70;
constexpr std::size_t kSaveAimReverse = 0x9C;
// The same option block's music and effects volumes, 0..100 (Options' sliders): 0x007A2F90 reads +0x74 for the BGM category
// and +0x78 for the others.
constexpr std::size_t kSaveMusicVolume = 0x74;
// The sound manager ([addr::kSoundManager]): the BGM category's scale (1.0; the mod's), its fade (0..1, the game's), the
// last level it set (0..127); sSound's ([addr::kSSound]) BgmMasterVol (0..127).
constexpr std::size_t kSoundBgmScale = 0x564;
constexpr std::size_t kSoundBgmFade = 0x54C;
constexpr std::size_t kSoundBgmLevel = 0x520;
constexpr std::size_t kSSoundBgmMaster = 0x3FDD4;
constexpr std::size_t kSaveEffectsVolume = 0x78;  // Options' effects slider (0..100): SE, env, voice and system
// The other categories' scale, fade and sSound master, as BGM's (addr::kFnSSoundSetSeMaster and on).
constexpr std::size_t kSoundSeScale = 0x560;
constexpr std::size_t kSoundSeFade = 0x548;
constexpr std::size_t kSSoundSeMaster = 0x3FDD0;
constexpr std::size_t kSoundEnvScale = 0x568;
constexpr std::size_t kSoundEnvFade = 0x550;
constexpr std::size_t kSSoundEnvMaster = 0x3FDD8;
constexpr std::size_t kSoundVoiceScale = 0x56C;
constexpr std::size_t kSoundVoiceFade = 0x554;
constexpr std::size_t kSSoundVoiceMaster = 0x3FDDC;
constexpr std::size_t kSoundSystemScale = 0x570;
constexpr std::size_t kSoundSystemFade = 0x558;
constexpr std::size_t kSSoundSystemMaster = 0x3FDE0;
// The same option block's 40 key slots (addr::kFnSaveKeySlotGet): slot 0 move forward ... 38 taunt, 39 quick slash.
constexpr std::size_t kSaveKeys = 0xA8;
constexpr int kSaveKeyCount = 40;
constexpr int kKeyIndexCount = 103;        // addr::kKeyIndexCodes' entries, 0..102
constexpr int kKeyboardVkPairCount = 113;  // addr::kKeyboardVkPairs' (VK, scan code) pairs
constexpr std::size_t kRMessagePath = 0x04;    // char[] resource path
constexpr std::size_t kRMessageTypeCrc = 0x5C; // 0x10C460E6 for rMessage
constexpr std::size_t kRMessageTable = 0x60;   // const uint16_t** per-message pointers
constexpr std::size_t kRMessageData = 0x64;    // raw MSG2 file: "MSG2" magic, u16 count at +0x1C
constexpr std::size_t kMsg2Count = 0x1C;
// uEm43 (U-8): the unit its grab holds. cEm43ActCatchKill's start (0x008D15C0) reads it, checks it is a uPlayer and
// starts cEm43ActCatchKill_Pl on it through its vtable +0xE0. verified-static (2026-11-29)
constexpr std::size_t kU8CaughtUnit = 0x1BA4;
// uEm43: its mouth open while down (cEm43ActDown's start 0x008D0820 sets it, its update clears it near the end), and its
// vtable +0x234, the grenade's start (0x008CE820: (player index, 0, 0) starts cEm43ActGrenadDamageStart on it and
// cEm43GrenadDamageStart_Pl on that player). verified-static (2026-11-29, u8_grenade.h)
constexpr std::size_t kU8MouthOpen = 0x216C;
constexpr std::size_t kU8VtableGrenadeStart = 0x234;
// uEm43: the level it is on (0 the ceiling, 1 the platform's edge, 2 the shaft under it; heights at +0x2158, +0x215C, +0x2160).
// Its setup (0x008CDD90) writes 1; a cEm43ActShift writes the level it went to (0x00F809A0 by action id - 3, +0xC) as it ends.
// verified-static (2026-12-20, boss_holds.h U8Away)
constexpr std::size_t kU8Level = 0x2184;
// uEm32 (the Licker): its tongue, a unit of its own (uEm32::Tongue, a uPawn with no health) with actions of its own
// (cEm32TongueActWait 0, Attack 1, Catch 2-3, Release 4-5, Damage 6); the Licker's attack starts it (0x00888530), and it goes
// back to Wait (hidden, no collision) by itself. Its state flags: 0x8 off the ground (each of its leaps, falls and blows back
// sets it on leaving the ground and clears it as it lands); 0x90000 hurt (cEm32ActDmgS's start writes 0x10000: a player's
// tongue or pounce event ends on either). verified-static (2026-12-20)
constexpr std::size_t kLickerTongue = 0x1FDC;
constexpr std::size_t kLickerState = 0x1BB4;
constexpr std::uint32_t kLickerOffGround = 0x8;
constexpr std::uintptr_t kFnU8GrenadeStart = 0x008CE820;
// The ready lobby's characters (uIdStartUp24): each seat's costume slot is game work +0x600 + 4 * seat (the lobby's copy at
// +0x62C + 4 * seat, its own seat at +0x188). Its left/right (0x00A43C30) writes both, calls kFnLobbySeatCostume (thiscall
// on the lobby, (seat): game work +0x610 + 4 * seat) and kFnSendSeatCostume (thiscall on [kNetworkManagerGlobal], (seat):
// message 8 {1, seat, costume, +0x610}); the partner's receiver (0x0078F905) writes that seat's two values. Each machine
// sends only its own seat; a seat that joins or leaves is reset to 0 (even seats) or 3 (odd: Sheva) by 0x00C42F80.
// verified-static (2026-11-29: the guest's Wesker had gone to +0x600, its seat 1 stayed Sheva on both machines)
constexpr std::size_t kLobbySeat = 0x188;
constexpr std::size_t kLobbySeatKind = 0x58C;  // mirror skips disabled seats here

constexpr std::size_t kLobbyCostume = 0x62C;
constexpr std::uintptr_t kFnLobbySeatCostume = 0x00A43360;
constexpr std::uintptr_t kFnSendSeatCostume = 0x0078FB30;
// kFnLobbySeatCostume is the seat's rank: it reads RE5's record for (lobby +0x588, lobby +0x5A8, the seat's costume slot)
// through 0x00CEF230 and keeps min(rank, 6) at game work +0x610 + 4 * seat (6 for an empty record). The record lookup knows
// the Mercenaries characters only: row < 3, stage < 8 and slot < 10 while game work +0x58 is 2, else row < 2, stage < 8 and
// slot < 8, and answers null for anything else; the rank reads it unchecked (0x00A43403: the host crashed on READY with
// Rebecca, slot 17, three times on 2026-11-29). Its other callers either check null or loop inside the bounds.
// verified-static (2026-11-29)
constexpr std::size_t kLobbyRecordRow = 0x588;
constexpr std::size_t kLobbyRecordStage = 0x5A8;
constexpr std::size_t kGameWorkRecordMode = 0x58;
constexpr std::size_t kGameWorkSeatRank = 0x610;
// The renderer ([addr::kRenderInstance]): its IDirect3DDevice9* and IDirect3D9*.
constexpr std::size_t kRenderDevice = 0x34;
constexpr std::size_t kRenderDirect3D = 0x3C;
// MtObject
constexpr std::size_t kVtableGetDti = 0x10;  // vtable slot 4
// MtDTI
constexpr std::size_t kDtiName = 0x04;
constexpr std::size_t kDtiParent = 0x10;
}  // namespace off

struct Signature {
    const char* name;
    std::uintptr_t va;
    const char* bytes;  // hex, space separated
    /// > 0: another mod may hook this function before us (shared_hooks.h, RE5 Photo Mode): with a jump at its first byte,
    /// its first `shared` bytes (the jump and what the hook overwrote) are not compared, the rest still is.
    unsigned shared = 0;
};

// Expected bytes at every site we hook, call or rely on for a layout fact.
inline constexpr Signature kSignatures[] = {
    {"enemy_on_hit", addr::kFnEnemyOnHit, "56 57 8B 7C 24 0C 85 FF 8B F1"},
    {"character_sub_hp", addr::kFnCharacterSubHp, "66 8B 44 24 04 66 29 81 64 13 00 00"},
    // `ret` and the padding up to the next function (0x00A75410, `push esi; mov esi, ecx`).
    {"enemy_no_appearance_init", addr::kFnEnemyNoAppearanceInit, "C3 CC CC CC CC CC CC CC CC CC CC CC CC CC CC CC 56 8B F1"},
    {"player_sub_hp", addr::kFnPlayerSubHp, "56 8B F1 66 8B 4C 24 08 57 0F BF BE 64 13 00 00"},
    {"player_add_hp", addr::kFnPlayerAddHp, "66 8B 44 24 04 56 8B F1 57 0F BF BE 64 13 00 00 66 01 86 64 13 00 00"},
    {"player_hit_reaction", addr::kFnPlayerHitReaction, "55 8B EC 83 E4 F0 81 EC 94 00 00 00 B8 28 00 00 00 89 44 24 3C"},
    {"pickup_item", addr::kFnPickUpItem, "83 EC 38 56 8B 74 24 40 57 6A 01 8B CE E8 CE 20 37 00"},
    {"item_from_handle", addr::kFnItemFromHandle, "53 55 56 8B D9 8B 43 24 57 33 FF 85 C0 76 55 8B 6C 24 14 85"},
    {"player_dodge_prep", addr::kFnPlayerDodgePrep, "8B 44 24 04 8B 80 8C 2D 00 00 8B D0 C1 EA 08 F6"},
    // `... lea eax, [esp+0x10]; push eax; mov esi, ecx; call GetEuler; mov eax, [ebp+8]; cmp eax, 1`.
    {"char_turn_to", addr::kFnCharTurnTo, "55 8B EC 83 E4 F0 83 EC 1C 56 8D 44 24 10 50 8B F1 E8 9A 4A 93 FF 8B 45 08 83 F8 01"},
    {"resource_get", addr::kFnResourceGet, "55 8B EC 83 E4 F8 83 EC 0C 8B 45 08 53 56 57 50 8B 45 0C 8B F9 E8 76 08 00 00 80 7F"},
    // `push esi; mov esi, eax; xor bl, bl; cmp [esi+0x1C], bl ...`: the manager in EAX.
    {"resource_release", addr::kFnResourceRelease, "53 56 8B F0 32 DB 38 5E 1C 75 08 38 1D 2E 9C 24 01 74 0A 8D 46 04 50 FF 15 F8 A0 F4"},
    // `... mov edi, [esi+ebx*4+0xA88]; test edi, edi; jz; mov eax, [kResourceManager]; call release`.
    {"motion_list_set", addr::kFnMotionListSet, "53 8B 5C 24 0C 56 8B F1 57 8B BC 9E 88 0A 00 00 85 FF 74 15 A1 80 45 23 01 E8 32 A2"},
    // `push esi; mov esi, [esp+8]; cmp esi, -1; push edi; mov edi, ecx; jle; cmp esi, 4; jge;
    // cmp [edi+esi*4+0x24], 0; jz; pop edi; xor eax, eax`.
    {"player_death_event", addr::kFnPlayerDeathEvent, "51 55 8B E9 89 6C 24 04 E8 A3 E2 FF FF 8B 0D DC 27 1B 01 E8 48 90 07 00"},
    // `push ecx; push ebx; push ebp; push esi; mov esi, ecx; cmp byte [esi+0x1C], 0; push edi; jnz; cmp byte [0x01249C2E], 0;
    // jz; lea eax, [esi+4]; push eax; call [0x00F4A0F8]` (the lock).
    {"viewports_camera", addr::kFnViewportsCamera, "51 53 55 56 8B F1 80 7E 1C 00 57 75 09 80 3D 2E 9C 24 01 00 74 0A 8D 46 04 50 FF 15 F8 A0 F4 00"},
    // `push ebx; push ebp; mov ebp, [0x00F4A0F8]; push esi; mov byte [ecx+0x2FF8], 0; mov esi, [0x012340A4]; ...`.
    {"death_camera_reset", addr::kFnDeathCameraReset, "53 55 8B 2D F8 A0 F4 00 56 C6 81 F8 2F 00 00 00 8B 35 A4 40 23 01 80 7E 1C 00 57 8D 7E 1C"},
    // `push ecx; push esi; mov esi, ecx; cmp byte [esi+0x1C], 0; jnz; cmp byte [0x01249C2E], 0; jz; lea eax, [esi+4]; push eax;
    // call [0x00F4A0F8]; mov eax, [esi+0x3000]; test eax, eax; jz; cmp byte [eax+7], 0; jz`.
    {"dying_view_restore", addr::kFnDyingViewRestore, "51 56 8B F1 80 7E 1C 00 75 09 80 3D 2E 9C 24 01 00 74 0A 8D 46 04 50 FF 15 F8 A0 F4 00 8B 86 00 30 00 00 85 C0 74 78 80 78 07 00"},
    // `push esi; mov esi, ecx; cmp byte [esi+0x1C], 0; jnz; cmp byte [0x01249C2E], 0; jz; lea eax, [esi+4]; push eax;
    // call [0x00F4A0F8]; mov ecx, [esp+8]; mov edx, [esp+0xC]; imul ecx, ecx, 0x5E0; mov [ecx+esi+0x34], edx`.
    {"viewport_camera_set", addr::kFnViewportCameraSet, "56 8B F1 80 7E 1C 00 75 09 80 3D 2E 9C 24 01 00 74 0A 8D 46 04 50 FF 15 F8 A0 F4 00 8B 4C 24 08 8B 54 24 0C 69 C9 E0 05 00 00 89 54 31 34"},
    {"game_over_check", addr::kFnGameOverCheck, "51 A1 A4 40 23 01 53 55 8B D9 8B 88 2C 04 01 00 83 79 58 01 56 57 89 5C"},
    {"merc_end_event", addr::kFnMercEndEvent, "8B 54 24 04 53 55 8B E9 8B 0D A4 40 23 01 8B 81 2C 04 01 00"},
    {"player_dead_or_frozen", addr::kFnPlayerDeadOrFrozen, "56 8B F1 8B 06 8B 90 5C 01 00 00 FF D2 84 C0 75 2F 66 83 BE 64 13 00 00 01"},
    {"player_game_over", addr::kFnPlayerGameOver, "56 8B F1 8B 86 7C 2D 00 00 C1 E8 04 A8 01 74 0A 8B 16 8B 82 B4 01 00 00 FF D0 83 BE A8 2D 00 00 02"},
    {"wpslot_ui_visible", addr::kFnWpSlotUiVisible, "A1 A4 40 23 01 F7 80 3C 04 01 00 00 80 00 00 53 56 8B F1 8B 5E 30 57 8B 7E 2C 74 06"},
    {"player_partner", addr::kFnPlayerPartner, "56 8B F1 8B 86 74 2A 00 00 85 C0 74 1A 8B 0D DC 27 1B 01 50 E8 87 A4 C8"},
    {"pickup_partner_call", 0x00B65CC2, "A1 A4 40 23 01 8B 88 2C 04 01 00 83 79 58 01 74 30 6A 01 8B CD E8 F4 61 FF FF"},
    {"wesker_dash_choice", addr::kWeskerDashChoice,
     "83 F8 03 75 53 8B CE E8 10 69 FE FF 84 C0 74 48 80 BF 6B 02 00 00 00 74 3F 8B 15 B4 27 1B 01 0F BF 82 80 00 00 00 0F BF 8E 64 13 00 00 83 C0 02 3B C8"},
    {"player_may_act", addr::kFnPlayerMayAct,
     "56 8B F1 66 83 BE 64 13 00 00 01 75 04 32 C0 5E C3 8B 06 8B 90 5C 01 00 00 FF D2 3C 01 74 EE 80 BE CC 1B 00 00 00 7F E5 A1 A4 40 23 01"},
    {"jill_grab_prompt", addr::kFnJillGrabPrompt,
     "55 8B EC 83 E4 F0 83 EC 18 56 8B 75 08 8B 06 8B 50 10 57 8B CE FF D2 8B 0D 18 1F 1F 01 39 48 04 74 22 8B 40 10 85 C0 74 13"},
    {"jill_call_prompt", addr::kFnJillCallPrompt,
     "55 8B EC 83 E4 F0 81 EC A8 00 00 00 56 57 8B 7D 08 8B 07 8B 50 10 8B CF FF D2 8B 0D 18 1F 1F 01 39 48 04 74 1F 8B 40 10"},
    {"clone_grab_prompt", addr::kFnCloneGrabPrompt,
     "55 8B EC 83 E4 F0 83 EC 18 56 8B 75 08 8B 06 8B 50 10 57 8B CE FF D2 8B 0D A8 19 1F 01 39 48 04 74 22 8B 40 10 85 C0 74 13"},
    {"wpslot_update", addr::kFnWpSlotUpdate, "51 56 8B F1 C6 46 7E 00 A1 58 21 1B 01 8B 48 20 69 C9 40 59 00 00 8B 84 01 D8 73 02 00 83 F8 64"},
    {"cockpit_rings_check", addr::kFnCockpitRingsCheck, "56 8B F1 C6 86 C3 00 00 00 00 A1 58 21 1B 01 8B 48 20 69 C9 40 59 00 00", 10},
    {"player_in_death", addr::kFnPlayerInDeath, "56 8B F1 8B 06 8B 90 5C 01 00 00 FF D2 84 C0 74 04 B0 01 5E C3 66 83 BE 64 13 00 00 01"},
    {"app_request_word", addr::kFnAppRequestWord,
     "56 8B F1 80 7E 1C 00 75 09 80 3D 2E 9C 24 01 00 74 0A 8D 46 04 50 FF 15 F8 A0 F4 00 0F B6 4C 24 0C 8B 54 24 08 09 94 8E 3C 04 01 00"},
    // Project Bingo V3 (re4_enemies.dll, 2026-12-18) hooks its start: a jump over its first 6 bytes (`push esi; push edi;
    // mov edi, [esp+0xC]`, which its hook runs before it comes back at +6) that refuses a change of weapon to the player on
    // its El Gigante's back and lets every other one through. V2 left it alone.
    {"player_equip_cell", addr::kFnPlayerEquipCell, "56 57 8B 7C 24 0C 83 FF 0F 8B F1 75 13 57 8D 8E A0 21 00 00 E8 97 7F 0D 00", 6},
    {"coop_send_record", addr::kFnCoopSendRecord, "A1 A4 40 23 01 56 8B F1 8B 88 2C 04 01 00 80 B9 6C 05 00 00 00 74 42 8B 56 04 83 BA A8 2D 00 00"},
    // The shot pass reads the count at +0x3C (`cmp dword [edi+0x3C], 0`) after its lock; the clear walks +0x3C/+0x48.
    {"physics_shot_pass", addr::kFnPhysicsShotPass, "55 8B EC 83 E4 F0 81 EC 24 04 00 00 53 56 57 8B F9 8B 4F 24 89 7C 24 40"},
    {"physics_shots_clear", addr::kFnPhysicsShotsClear,
     "51 55 8B E9 8B 45 3C 57 33 FF 3B C7 89 44 24 08 7E 53 53 56 8B 45 48 8B 1C B8 8B 33 85 F6 74 2F"},
    {"weapon_record", 0x00770380, "8B 44 24 04 8B C8 81 E1 00 FF 00 00 81 F9 00 01 00 00 74 03 33 C0 C3 25 FF 00 00 00 8D 04 80 C1 E0 06 05 70 51 1B 01 C3"},
    {"weapon_scope_read", 0x00B699E2, "83 B8 98 00 00 00 00 75 24 A1 58 21 1B 01"},
    // `push ebp; mov ebp, esp; and esp, -16; sub esp, 0x14; push ebx; mov ebx, [ebp+8]; test ebx, ebx;
    // push esi; push edi; mov edi, ecx; jnz`: the effect creator (the list in EBX, the manager in EDI).
    {"effect_create", addr::kFnEffectCreate, "55 8B EC 83 E4 F0 83 EC 14 53 8B 5D 08 85 DB 56 57 8B F9 75 0B"},
    // `push ebp; mov ebp, esp; and esp, -16; sub esp, 0x38; push esi; push edi; mov edi, [ebp+8]; test edi, edi; jnz`.
    {"effect_create_at", addr::kFnEffectCreateAt, "55 8B EC 83 E4 F0 83 EC 38 56 57 8B 7D 08 85 FF 75 0A"},
    // `cmp byte [esp+4], 0; je; or dword [ecx+4], 0x800; ret 4`.
    {"unit_set_draw", addr::kFnUnitSetDraw, "80 7C 24 04 00 74 0A 81 49 04 00 08 00 00 C2 04"},
    // An enemy's own start of an effect: `mov ecx, [kEffectManager]; push settings; push 4; push offset; push -1`.
    {"effect_call_site", 0x00853DEF, "8B 0D 5C 9C 24 01 68 B0 3B 0E 01 6A 04 68 F0 9C 24 01 6A FF"},
    // `push esi; push edi; mov edi, ecx; cmp byte [edi+0x1C], 0; ...; mov esi, [edi+0x260]; xor eax, eax`.
    {"effect_stop", addr::kFnEffectStop,
     "56 57 8B F9 80 7F 1C 00 75 09 80 3D 2E 9C 24 01 00 74 0A 8D 47 04 50 FF 15 F8 A0 F4 00 8B B7 60 02 00 00 33"},
    // `sub esp, 0x10; push esi; push edi; mov edi, [esp+0x1C]; push edi; mov esi, ecx; call 0x00B95810;
    // mov eax, [esi+0x1C8C]; test eax, eax; je; mov ecx, [kEffectManager]; push eax; call kFnEffectStop`.
    // `push ebp; mov ebp, esp; and esp, -16; sub esp, 0x1C; movss xmm0, [0x01032584]; movss xmm1,
    // [0x01032580]; push esi; mov esi, ecx`.
    {"wp21_charge", addr::kFnWp21Charge, "55 8B EC 83 E4 F0 83 EC 1C F3 0F 10 05 84 25 03 01 F3 0F 10 0D 80 25 03 01 56 8B F1"},
    // `mov eax, [esp+4]; sub esp, 0x48; push ebx; mov ebx, [esp+0x54]; cmp eax, ebx; jne +0xC; mov eax, 2; pop ebx`.
    {"give_item", addr::kFnGiveItem, "8B 44 24 04 83 EC 48 53 8B 5C 24 54 3B C3 75 0C B8 02 00 00 00 5B"},
    // `sub esp, 0x14; mov eax, [0x012340A4]; push edi; mov edi, ecx; mov ecx, [eax+0x1042C]; cmp byte [ecx+0x56C], 0`.
    {"net_give_item", addr::kFnNetGiveItem, "83 EC 14 A1 A4 40 23 01 57 8B F9 8B 88 2C 04 01 00 80 B9 6C 05 00 00 00"},
    // `sub esp, 0x1C; mov eax, [0x012340A4]; push ebx; push ebp; push esi; mov esi, [esp+0x34]; mov ebp, ecx;
    // mov ecx, [eax+0x1042C]; push edi`.
    {"net_receive_item", addr::kFnNetReceiveItem, "83 EC 1C A1 A4 40 23 01 53 55 56 8B 74 24 34 8B E9 8B 88 2C 04 01 00 57"},
    {"wp21_fire", addr::kFnWp21Fire,
     "83 EC 10 56 57 8B 7C 24 1C 57 8B F1 E8 FF 09 FF FF 8B 86 8C 1C 00 00 85 C0 74 0C 8B 0D 5C 9C 24 01 50 E8 99 C4 BC FF"},
    {"weapon_reload_levels", 0x00A34A70, "8B 44 24 04 3D 50 01 00 00 72 03 D9 EE C3 8B C8 81 E1 00 FF 00 00 81 F9 00 01 00 00 75 ED 25 FF 00 00 00 6B C0 7A 03 44 24 08 D9 04 85 64 06 1C 01 C3"},
    {"weapon_capacity_levels", 0x00C4C0AD, "0F B6 49 23 25 FF 00 00 00 6B C0 7A 03 C1 8B 04 85 A0 06 1C 01 C2 04 00"},
    {"player_add", addr::kFnPlayerAdd, "56 8B 74 24 08 83 FE FF 57 8B F9 7E 13 83 FE 04 7D 0E 83 7C B7 24 00 74 07 5F 33 C0"},
    {"item_unit_create", addr::kFnItemUnitCreate, "8B 54 24 04 56 8B 35 90 60 1F 01 39 72 04 74 19 8B 42 10 85"},
    // `push ebp; mov ebp, esp; and esp, -16; sub esp, 0x154; push ebx; push esi; push edi; mov esi, ecx; call 0x00B97280;
    // xor ebx, ebx; cmp byte [esi+0x1C98], bl`: the hand grenade's flight update, its fields as the layout has them.
    {"wp06_flight", addr::kFnWp06Flight, "55 8B EC 83 E4 F0 81 EC 54 01 00 00 53 56 57 8B F1"},
    // In it: `xor ebx, ebx; cmp [esi+0x1C98], bl; jne ...; cmp [esi+0x1BB9], bl; je` (gone off, live) ...
    {"wp06_flight_live", 0x00B9FFA6, "33 DB 38 9E 98 1C 00 00 0F 85 CE 0D 00 00 38 9E B9 1B 00 00 0F 84"},
    // ... `addss xmm0, [esi+0x1C80]; movss xmm1, [esi+0x1C8C]; comiss xmm0, xmm1; movss [esi+0x1C80], xmm0` (the fuse) ...
    {"wp06_flight_fuse", 0x00BA0194, "F3 0F 58 86 80 1C 00 00 F3 0F 10 8E 8C 1C 00 00 0F 2F C1 F3 0F 11 86 80 1C 00 00"},
    // ... `mov eax, [esi+0x1C9C]; cmp eax, -1` (its first blast attack) and `mov ecx, [esi+0x1454]` (its sound request).
    {"wp06_flight_attack", 0x00BA08E8, "8B 86 9C 1C 00 00 83 F8 FF"},
    {"wp06_flight_sound", 0x00BA0CF8, "8B 8E 54 14 00 00"},
    {"unit_set_euler", addr::kFnUnitSetEuler, "55 8B EC 83 E4 F0 83 EC 74 0F 57 C0 F3 0F 10 25 34 34 0A 01"},
    {"unit_attach", addr::kFnUnitAttach, "8B 44 24 04 8B 54 24 08 89 41 18 89 51 1C C2 08 00"},
    {"wp76_fire", addr::kFnWp76Fire, "55 8B EC 83 E4 F0 81 EC 84 00 00 00 53 56 8B F1 57 8B 7E 18"},
    {"joint_position", addr::kFnJointPosition, "55 8B EC 83 E4 F0 8B 45 0C 83 EC 40 83 F8 FF 0F 8F C7 00 00 00 F3 0F 10 81 A4 00 00 00"},
    {"char_set_motion", addr::kFnCharSetMotion, "53 56 8B F1 8B 8E 74 19 00 00 85 C9 57 74 05 E8 7C 1B 40 00 8B 7C 24 10 85 FF 8B 5C"},
    // `mov edx, [kGameRoot]; mov eax, [edx+0x1042C]; cmp [eax+0x58], 5; mov ecx, [esi+0x1C]; jnz +0B;
    // push ecx; call 0x00C00770; add esp, 4; jmp +0A; push uEm14 DTI; call IsKindOf`.
    {"dead_bomb_mode_check", addr::kDeadBombModeCheck,
     "8B 15 A4 40 23 01 8B 82 2C 04 01 00 83 78 58 05 8B 4E 1C 75 0B 51 E8 57 FB FE FF 83 C4 04 EB 0A 68 D0 A9 1E 01"},
    // `cmp byte [ebx+0x1AF8], 0; movss xmm0, [0x01249CF0]; movss xmm1, [0x01249CF4]; movss xmm2, [0x01249CF8]`
    // (checked before the fix writes its +0x1AF9 there).
    {"wp21_hand_link_body", addr::kWp21HandLinkBodyCheck,
     "80 BB F8 1A 00 00 00 F3 0F 10 05 F0 9C 24 01 F3 0F 10 0D F4 9C 24 01 F3 0F 10 15 F8 9C 24 01"},
    // `cmp byte [ebx+0x1AF9], 0; jnz +8; mov eax, [ebx+0x2628]; jmp +6; mov eax, [ebx+0x262C]`.
    {"wp21_hand_link_hand", addr::kWp21HandLinkHand, "80 BB F9 1A 00 00 00 75 08 8B 83 28 26 00 00 EB 06 8B 83 2C 26 00 00"},
    {"render_instance_store", addr::kRenderInstanceStore, "C6 43 1C 01 89 1D D4 45 23 01 F3 0F 11 43 28"},
    {"render_create_device", addr::kRenderCreateDevice, "8B 47 3C 8B 10 8D 4F 34 51"},
    {"segment_hit", addr::kFnSegmentHit, "55 8B EC 83 E4 F0 8B 55 08 F3 0F 10 52 08 F3 0F 5C 52 18"},
    {"change_action", addr::kFnChangeAction, "56 57 8B 7C 24 0C 81 FF 00 00 00 80 8B F1 74 5C"},
    {"player_change_action", addr::kFnPlayerChangeAction, "56 8B F1 80 BE 6C 2D 00 00 00 75 6C 8B 86 74 2A"},
    {"enemy_change_action", addr::kFnEnemyChangeAction, "C6 81 A0 1B 00 00 00 C7 44 24 14 00 00 00 00 E9"},
    {"player_action_table", addr::kFnPlayerActionTable, "B8 80 AF 13 01 C3"},
    {"em10_action_table", addr::kFnEm10ActionTable, "B8 50 59 11 01 C3"},
    {"hit_get_attacker", addr::kFnHitGetAttacker, "56 57 8B F9 8B 77 20"},
    // MercAddTime reads [kGameRoot]+kGameWork and adds to +kMercTimer.
    {"merc_add_time", addr::kFnMercAddTime, "A1 A4 40 23 01 56 8B 74 24 08 57 8B F9 8B 88 2C 04 01 00"},
    // `push ecx; push esi; mov esi, ecx; mov ecx, [sPlayer]; push 1; call lock; mov al, [esi+5];
    // movzx ecx, al; cmp ecx, 0x20; ja`: the step's switch.
    {"merc_start_state", addr::kFnMercStartState,
     "51 56 8B F1 8B 0D DC 27 1B 01 6A 01 E8 6F 6B 0C 00 8A 46 05 0F B6 C8 83 F9 20 0F 87 A7 04 00 00"},
    {"merc_timer_store", 0x007180E6, "F3 0F 11 89 80 06 00 00"},
    {"merc_update_countdown", addr::kFnMercUpdateCountdown,
     "A1 A4 40 23 01 8B 80 2C 04 01 00 57 8B F9 8B 88 74 05 00 00 3B 88 78 05 00 00"},
    // sPlayer::GetPlayer(i) returns [this + i*4 + 0x24] for i in [0,4).
    {"splayer_get_player", addr::kFnSPlayerGetPlayer, "8B 44 24 04 83 F8 FF 7F 05 33 C0 C2 04 00 83 F8 04 7D F6 8B 44 81 24"},
    // uEnemy::ApplyDamage calls the SubHp virtual (+0x114) that the base hook covers.
    {"enemy_apply_damage_subhp", 0x009DEB02, "8B 06 8B 90 14 01 00 00 57 8B CE"},
    // Play menu: move entry, decide-mask test, cursor/count use, label table.
    {"playmenu_move", addr::kFnPlayMenuMove, "53 56 57 6A FF 6A FF 8B F1 E8 52 9D FA FF 8B F8"},
    {"smessage_load", 0x007D9F50, "81 EC 14 01 00 00 33 C0 38 84 24 18 01 00 00 89 0C 24 0F 95 C0 57 89 81 58 F6 02 00 8B 0D 58 21 1B 01 8B 51 20 69 D2 74 8C 00 00"},
    {"playmenu_extra_content", 0x00A395EB, "A1 F0 26 1B 01 39 88 58 F6 02 00 75 0D A1 A4 40 23 01 38 88 68 05 01 00"},
    {"playmenu_decide_mask", 0x00A39745, "8B 0D 40 9C 24 01 85 B9 B4 05 00 00"},
    {"playmenu_cursor_count", 0x00A397A2, "8B 86 90 01 00 00 8B 4E 48 50 51 8B"},
    {"playmenu_label_table", 0x01131D90, "A9 03 AA 03 AB 03 AD 03 AC 03 B0 03 AF 03 AE 03 A8 03"},
    {"menu_input", addr::kFnMenuInput, "A1 A4 40 23 01 80 B8 28 04 01 00 00 74 05 33 C0 C2 08 00"},
    // M10: one player's own menu input (addr::kFnMenuListStep's note).
    {"pad_trigger_bits", 0x00799820, "80 B9 DC 05 00 00 00 74 05 33 C0 C2 04 00 8B 44 24 04 69 C0 C0 02 00 00 8B 84 08 98 01 00 00"},
    {"pad_repeat_bits", 0x007998B0, "80 B9 DC 05 00 00 00 74 05 33 C0 C2 04 00 8B 44 24 04 69 C0 C0 02 00 00 8B 84 08 A4 01 00 00"},
    {"keyboard_trigger", addr::kFnKeyboardTrigger, "8A 81 DC 05 00 00 84 C0 8B 15 74 9C 24 01 53 56 75 23 80 B9 F0 05 00 00 01"},
    {"keyboard_repeat", addr::kFnKeyboardRepeat, "8A 81 DC 05 00 00 84 C0 8B 15 74 9C 24 01 53 56 75 23 80 B9 F0 05 00 00 01"},
    {"menu_list_step", addr::kFnMenuListStep, "A1 78 1C 12 01 8B 54 24 08 56 8B 74 24 08 85 C6 57 74 07 B9 01 00 00 00"},
    {"menu_navigate_keyboard", 0x009E4BE7, "8B 0D 40 9C 24 01 8B 81 D8 05 00 00 50 E8 B7 4C DB FF 8B 0D 40 9C 24 01 6A 01 8B F8 E8 28 69 DB FF"},
    {"menu_direction_masks", addr::kMenuMaskRight, "20 00 02 00 80 00 08 00 40 00 04 00 10 00 01 00"},
    // A gun that never runs out (off::kSlotInfiniteBit): the check's level test, and the shot's call of it.
    {"weapon_infinite_check", 0x00C4C233, "80 7F 23 0D 76 07 5F B0 01 5E C2 04"},
    // Boss tuning (2026-11-22): Uroboros Wesker's second form switch and his picker's rage checks; the
    // boss Jill's three table reads and the tables as the game ships them.
    {"em82_set_pose", addr::kFnEm82SetPose, "55 8B EC 83 E4 F0 51 8A 45 08 53 56 BB 01 00 00 00 38 5D 0C 8B F1 57 88 86 85 1F 00 00"},
    {"em82_pick_rage", 0x009C88FB, "8B 8A B4 1B 00 00 C1 E9 0C 83 C4 04 F6 C1 01"},
    {"em82_rage_timer", 0x009C8B3E, "8B 88 B4 1B 00 00 8B D1 C1 EA 0C F6 C2 01 74 1E 0F 57 C0 0F 2F 80 90 1F 00 00"},
    {"em84_chance_read", 0x009D041F, "D9 04 B5 64 0A 12 01"},
    {"em84_dieblow_gameover", 0x00947032, "8B 0D A4 40 23 01 68 00 00 00 08 E8 DE F0 DD FF"},
    {"em84_cooldown_a_read", 0x009CE3D1, "D9 04 85 B8 09 12 01"},
    {"em84_cooldown_b_read", 0x009D04F7, "D9 04 85 A8 0A 12 01"},
    {"em84_chance_data", addr::kJillAttackChance, "00 00 00 00 00 00 00 00 9A 99 99 3E 9A 99 99 3E 66 66 66 3F 00 00 80 3F"},
    {"em84_cooldown_a_data", addr::kJillFireCooldownA, "00 00 20 40 CD CC 0C 40 66 66 E6 3F 00 00 C0 3F 9A 99 99 3F 66 66 66 3F"},
    {"em84_cooldown_b_data", addr::kJillFireCooldownB, "00 00 20 40 CD CC 0C 40 66 66 E6 3F 00 00 C0 3F 9A 99 99 3F 66 66 66 3F"},
    {"shot_infinite_check", 0x00C8A188, "E8 73 20 FC FF 84 C0 0F 85"},
    // The HUD's text names (addr::kInventoryNameTable): the two reads of the tables.
    {"inventory_name_read", 0x00A70529, "8B 2C 85 E8 41 13 01 C1 E1 18 8D 7C 24 50"},
    // The inventory grid's tab characters (+0x35 the owner's, from +0x2C's class id) and the cockpit's name sprite pick
    // (addr::kCockpitNameSprites, +0x1AC the state, +0x12D0 the sprites).
    {"inventory_tab_owner", 0x00A74266, "8B 4E 2C 8B 11 8B 42 10 FF D0 8B 40 20 C1 E8 08 3C 08 88 46 35"},
    // `mov ecx, [kGameRoot]; mov ecx, [ecx+0x1042C]; mov eax, [ecx+0x58]; cmp eax, 3; jz +13; cmp eax, 4; jz +0E;
    // cmp eax, 5; jz +09; push 1; push 0x00FA04C4; jmp +07; push 1; push 0x00FA04A8` (addr::kCockpitLayoutModeCheck).
    {"cockpit_layout_mode", addr::kCockpitLayoutModeRead,
     "8B 0D A4 40 23 01 8B 89 2C 04 01 00 8B 41 58 83 F8 03 74 13 83 F8 04 74 0E 83 F8 05 74 09 6A 01 68 C4 04 FA 00 EB 07 6A 01 68 A8 04 FA 00"},
    {"cockpit_name_sprite", 0x009ED1F4,"8B 40 20 C1 E8 08 25 FF FF 00 00 83 F8 08 7C 02 33 C0 8B 96 AC 01 00 00 0F B6 CB 8B 0C 8D 24 29 12 01 8B 14 91 8B 04 82 3D 91 02 00 00"},
    {"cockpit_name_read", 0x009F34D6, "8B 04 85 60 34 12 01 8D 54 24 7C 83 C4 0C"},
    // The HUD's item pictures (addr::kCockpitItemSprites): the sprite lookup (its table, +0x12D0 the sprites), the ring's
    // head (+0x1A0 / +0x1A4 by its ring byte), its item read (`mov eax, [ebp+0x18]; cmp eax, 0x135`) and copy (`movzx ecx,
    // ring; mov esi, [edi+ecx*4+0x1CEC]`, +0x24 and +0x2C, +0x48), the grid's head and its cell's copy (`mov ecx,
    // [edx*4+kWpSlotCellSprites]; mov edi, [esi+ecx*4+0x4A80]`, +0x24 and +0x2C).
    {"cockpit_item_sprite", 0x009F1CB0,
     "A1 10 2D 12 01 85 C0 56 BA 10 2D 12 01 74 12 8B 74 24 08 3B F0 74 10 8B 42 08 83 C2 08 85 C0 75 F2 33 C0 5E C2 04 00 8B 42 04 8B 84 81 D0 12 00 00 5E C2 04 00"},
    {"cockpit_ring_picture", addr::kFnCockpitRingPicture, "83 EC 08 80 7C 24 10 00 57 8B F9 75 08 8B 87 A0 01 00 00 EB 06 8B 87 A4 01 00 00 8B 0D DC 27 1B 01", 8},
    {"cockpit_ring_item", 0x009F1DA4, "8B 45 18 3D 35 01 00 00"},
    {"cockpit_ring_copy", 0x009F1DCC,
     "0F B6 4C 24 18 56 8B B4 8F EC 1C 00 00 85 F6 0F 84 92 00 00 00 C6 46 08 01 F3 0F 7E 40 24 66 0F D6 46 24 F3 0F 7E 40 2C 66 0F D6 46 2C 8B 50 48"},
    {"wpslot_cells", addr::kFnWpSlotCells, "55 8B EC 83 E4 F8 83 EC 70 53 55 56 8B F1 83 7E 2C 00 57", 6},
    {"wpslot_cell_copy", 0x00A73D81, "8B 0C 95 B8 3F 13 01 8B BC 8E 80 4A 00 00 85 FF 74 23 F3 0F 7E 40 24 66 0F D6 47 24 F3 0F 7E 40 2C 66 0F D6 47 2C"},
    {"smessage_get_dti", 0x007E06E0, "B8 F4 26 1B 01 C3"},
    {"menu_row_glow", addr::kFnMenuRowGlow, "83 EC 20 56 8B F1 83 7E 78 09 57 0F 85 BC 00 00 00"},
    {"layout_name", addr::kFnLayoutName, "53 8B 5C 24 08 85 DB 56 8B F1 74 5C"},
    {"layout_element", addr::kFnLayoutElement, "8B 44 24 08 83 F8 5C 56 57 73 1E 8B 0D 34 23 1B 01"},
    {"playmenu_draw", addr::kFnPlayMenuDraw, "83 EC 0C 56 57 8B F1 E8 C4 C3 FA FF 33 FF 39 BE 90 01 00 00"},
    // Row y = (item + 3) * 50, then `push 640; push label; mov ecx, esi; call DrawMenuText`.
    {"playmenu_row_y", 0x00A373D2, "8D 5F 03 6B DB 32"},
    {"playmenu_label_call", 0x00A374D4, "68 80 02 00 00 55 8B CE E8 7F 01 FE FF"},
    {"menu_draw_label", addr::kFnMenuDrawLabel, "8B 44 24 04 8B 54 24 10 F3 0F 10 44 24 14 F3 0F 59 05 14 2E"},
    {"menu_navigate", addr::kFnMenuNavigate, "A1 A4 40 23 01 80 B8 28 04 01 00 00 53 56 57 8B D9"},
    {"menu_row_color", addr::kFnMenuRowColor, "0F B6 54 24 0C 8B 44 24 10 0F AF 54 81 78"},
    {"menu_sound_decide", addr::kFnMenuSoundDecide, "51 8B 0D 0C 1D 1B 01 6A 45 E8"},
    // The sound manager stores itself (`mov [esi], 0x00F602A0; mov [0x011B1D0C], esi`); its BGM volume (`mov eax,
    // [0x011B2158]; mov ecx, [eax+0x20]; imul ecx, ecx, 0x8C74; ... fild [ecx+eax+0x74]; ... fmul [0x00F59C04]; fmul
    // [esi+0x564]; fmul [esi+0x54C]; fmul [0x010BCB50]; ... fistp; mov [esi+0x520], eax; mov ecx, [0x01249C60]`); sSound's
    // BGM setter (clamps to 127, `mov [ecx+0x3FDD4], eax`).
    {"sound_manager_ctor", addr::kFnSoundManagerCtor + 0x11, "C7 06 A0 02 F6 00 89 35 0C 1D 1B 01"},
    {"sound_bgm_volume", addr::kFnSoundVolumes + 0x4CF,
     "A1 58 21 1B 01 8B 48 20 69 C9 74 8C 00 00 D9 7C 24 06 DB 44 01 74 0F B7 44 24 06 0D 00 0C 00 00 89 44 24 08 D8 0D 04 9C F5 00 D8 8E 64 05 00 00 D8 8E 4C 05 00 00 D8 0D 50 CB 0B 01 D9 6C 24 08 DF 7C 24 08 8B 44 24 08 89 86 20 05 00 00 8B 0D 60 9C 24 01"},
    {"ssound_set_bgm_master", addr::kFnSSoundSetBgmMaster, "8B 44 24 04 83 F8 7F 76 05 B8 7F 00 00 00 89 81 D4 FD 03 00 C2 04 00"},
    // The other four categories' blocks in 0x007A2F90 (SE, env, voice, system: the option at +0x78, `fmul [esi+scale]; fmul
    // [esi+fade]`, `mov [esi+level], eax`) and their sSound setters (clamp to 127, `mov [ecx+master], eax`).
    {"sound_se_volume", addr::kFnSoundVolumes + 0x471,
     "A1 58 21 1B 01 D9 7C 24 06 8B 50 20 69 D2 74 8C 00 00 DB 44 02 78 0F B7 44 24 06 0D 00 0C 00 00 89 44 24 08 D8 0D 04 9C F5 00 D8 8E 60 05 00 00 D8 8E 48 05 00 00 D8 0D 50 CB 0B 01 D9 6C 24 08 DF 7C 24 08 8B 44 24 08 89 86 1C 05 00 00 8B 0D 60 9C 24 01"},
    {"sound_env_volume", addr::kFnSoundVolumes + 0x52D,
     "A1 58 21 1B 01 8B 50 20 69 D2 74 8C 00 00 D9 7C 24 06 DB 44 02 78 0F B7 44 24 06 0D 00 0C 00 00 89 44 24 08 D8 0D 04 9C F5 00 D8 8E 68 05 00 00 D8 8E 50 05 00 00 D8 0D 50 CB 0B 01 D9 6C 24 08 DF 7C 24 08 8B 44 24 08 89 86 28 05 00 00 8B 0D 60 9C 24 01"},
    {"sound_voice_volume", addr::kFnSoundVolumes + 0x58B,
     "A1 58 21 1B 01 8B 48 20 69 C9 74 8C 00 00 D9 7C 24 06 DB 44 01 78 0F B7 44 24 06 0D 00 0C 00 00 89 44 24 08 D8 0D 04 9C F5 00 D8 8E 6C 05 00 00 D8 8E 54 05 00 00 D8 0D 50 CB 0B 01 D9 6C 24 08 DF 7C 24 08 8B 44 24 08 89 86 2C 05 00 00 8B 0D 60 9C 24 01"},
    {"sound_system_volume", addr::kFnSoundVolumes + 0x5E9,
     "A1 58 21 1B 01 8B 50 20 D9 7C 24 06 69 D2 74 8C 00 00 DB 44 02 78 0F B7 44 24 06 0D 00 0C 00 00 89 44 24 08 D8 0D 04 9C F5 00 D8 8E 70 05 00 00 D8 8E 58 05 00 00 D8 0D 50 CB 0B 01 D9 6C 24 08 DF 7C 24 08 8B 44 24 08 89 86 30 05 00 00 8B 0D 60 9C 24 01"},
    {"ssound_set_se_master", addr::kFnSSoundSetSeMaster, "8B 44 24 04 83 F8 7F 76 05 B8 7F 00 00 00 89 81 D0 FD 03 00 C2 04 00"},
    {"ssound_set_env_master", addr::kFnSSoundSetEnvMaster, "8B 44 24 04 83 F8 7F 76 05 B8 7F 00 00 00 89 81 D8 FD 03 00 C2 04 00"},
    {"ssound_set_voice_master", addr::kFnSSoundSetVoiceMaster, "8B 44 24 04 83 F8 7F 76 05 B8 7F 00 00 00 89 81 DC FD 03 00 C2 04 00"},
    {"ssound_set_system_master", addr::kFnSSoundSetSystemMaster, "8B 44 24 04 83 F8 7F 76 05 B8 7F 00 00 00 89 81 E0 FD 03 00 C2 04 00"},
    // RE5's keys: the slot getter (`cmp edx, 0x27` .. `mov eax, [ecx+0x20]; imul eax, eax, 0x8C74; mov eax, [eax+ecx+0xA8]`), the
    // key index table's first entries (none, Backspace, Tab, Enter, Enter, Left Shift) and the scan code pairs' (Esc, 1, 2).
    {"save_key_slot_get", addr::kFnSaveKeySlotGet,
     "8B 54 24 04 33 C0 83 FA 27 0F 87 FC 02 00 00 FF 24 95 20 71 7B 00 8B 41 20 69 C0 74 8C 00 00 8B 84 08 A8 00 00 00 C2 04 00"},
    {"key_index_codes", addr::kKeyIndexCodes, "00 00 00 00 08 00 00 00 09 00 00 00 0D 00 00 00 0D 00 00 00 A0 00 00 00"},
    {"keyboard_vk_pairs", addr::kKeyboardVkPairs, "1B 01 31 02 32 03 33 04 34 05 35 06"},
    {"menu_sound_cancel", addr::kFnMenuSoundCancel, "51 8B 0D 0C 1D 1B 01 6A 4E E8"},
    {"menu_sound_deny", addr::kFnMenuSoundDeny, "51 8B 0D 0C 1D 1B 01 6A 47 E8"},
    {"menu_sound_move", addr::kFnMenuSoundMove, "51 8B 0D 0C 1D 1B 01 6A 42 E8"},
    {"menu_ball_index", addr::kFnMenuSetBallIndex, "8B 41 5C 85 C0 74 0A 8B 4C 24 04 89 88 58 0D 00 00"},
    // Play menu move: `test [edx+0x5B8], edi` is the cancel check after decide.
    {"playmenu_cancel_mask", 0x00A39774, "85 BA B8 05 00 00 75 6A"},
    {"startup20_move", addr::kFnStartUp20Move, "53 56 57 6A FF 6A FF 8B F1 E8 32 B7 F9 FF 33 DB"},
    {"startup21_move", addr::kFnStartUp21Move, "53 55 56 57 6A FF 6A FF 8B F1 E8 D1 97 F9 FF 6A"},
    {"startup22_move", addr::kFnStartUp22Move, "53 55 56 8B F1 8B 86 88 01 00 00 8B 8E 8C 01 00"},
    {"startup25_move", addr::kFnStartUp25Move, "51 56 57 6A FF 6A FF 8B F1 E8 C2 A7 F9 FF 6A FF"},
    {"online_host_slots_move", addr::kFnOnlineHostSlotsMove, "53 55 56 57 6A FF 6A FF 8B F1 E8 31 AC F9 FF 8B"},
    {"online_ready_move", addr::kFnOnlineReadyMove, "51 A1 A4 40 23 01 53 55 56 57 8B F1 8B 88 2C 04"},
    {"online_search_type_move", addr::kFnOnlineSearchTypeMove, "56 57 6A FF 6A FF 8B F1 E8 73 C0 F9 FF 8B F8 8B"},
    {"startup26_move", addr::kFnStartUp26Move, "55 56 57 6A FF 6A FF 8B F1 E8 A2 A2 F9 FF 6A FF"},
    // uIdStartUp21 decide: `mov edx,[esi+0x48]; mov [ecx+0x5D4], edx` (stage).
    {"startup21_stage_write", 0x00A49F01, "8B 56 48 89 91 D4 05 00 00"},
    // uIdStartUp22 decide: `mov [eax+ecx*4+0x600], edx` (costume slot).
    {"startup22_character_write", 0x00A48573, "89 94 88 00 06 00 00"},
    // uIdStartUp22: `fld1; mov ecx,[fader]; ...; push 0x20; push ecx; fstp; call [vt+0x30]`.
    {"startup22_fade_out", 0x00A4867D, "D9 E8 8B 0D 04 88 1E 01 8B 11 8B 42 30 6A 20 51 D9 1C 24 FF D0"},
    {"flow_step", addr::kFnFlowStep, "56 8B F1 0F BE 46 25 83 E8 00 74 6A 83 E8 01 74"},
    {"merce_results_move", addr::kFnMerceResultsMove, "53 56 57 6A FF 6A FF 8B F1 E8 82 2B FC FF 8B 0D"},
    {"gameover_move", addr::kFnGameoverMove, "53 55 56 8B F1 8B 0D 78 45 23 01 57 E8 BF 80 D6 FF"},
    {"gameover_move_slot", 0x00FA54C0, "40 0B A0 00"},
    {"gameover_draw", addr::kFnGameoverDraw, "51 53 55 56 8B F1 BB 01 00 00 00 38 9E 95 01 00 00 57 0F 84 4A 03 00 00"},
    {"gameover_draw_slot", 0x00FA54E4, "20 11 A0 00"},
    {"gameover_decide", addr::kFnGameoverDecide, "83 B9 90 01 00 00 00 56 57 8B 3D A4 40 23 01 8D 77 1C 75 4C"},
    // The move's decide: `movss xmm0, [delay]; mov ecx, esi; mov [esi+0x196], bl;
    // movss [esi+0x198], xmm0; call Decide`.
    {"gameover_decide_block", 0x00A00D66, "F3 0F 10 05 FC 02 FF 00 8B CE 88 9E 96 01 00 00 F3 0F 11 86 98 01 00 00 E8 CD F7 FF FF"},
    {"itembox_panel_update", addr::kFnItemBoxPanelUpdate, "57 8B F9 E8 68 40 FF FF 85 C0 0F 85 99 01 00 00"},
    {"itembox_panel_tab", addr::kFnItemBoxPanelTab, "8A 44 24 08 56 8B 74 24 08 88 46 18"},
    // The picture lookup's scan of the item table (`movzx edi, word [eax + 0x01128C70]`).
    {"itembox_picture_name", addr::kFnItemBoxPictureName, "8B 54 24 08 56 33 C9 57 BE 94 00 00 00 33 C0 90 0F B7 B8 70 8C 12 01"},
    {"match_quit_state", addr::kFnMatchQuitState, "57 8B F9 8A 47 05 0F B6 C8 83 F9 0C 0F 87 A1 00 00 00"},
    {"save_file_write", addr::kFnSaveFileWrite, "81 EC 04 02 00 00 53 55 56 8B F1 0F B6 46 21 32 DB BD 08 00 00 00 3B C5"},
    {"app_request", addr::kFnAppRequest, "56 8B F1 80 7E 1C 00 75 09 80 3D 2E 9C 24 01 00 74 0A 8D 46 04 50 FF 15 F8 A0 F4 00"},
    {"pause_move", addr::kFnPauseMove, "A1 A4 40 23 01 F7 80 34 04 01 00 00 05 00 00 56 8B F1 75 67", 8},
    {"pause_mouse_map", addr::kFnPauseMouseMap, "8B 44 24 04 8B 0D C4 20 1B 01 56 8B 74 24 0C 56 50 E8"},
    {"pause_row_decide", addr::kPauseRowDecide, "8B 46 3C 8B 44 86 44 85 C0 7E 13 83 F8 04 7E 05 83 F8 07 75 09 80 BF F6 01 00 00 00"},
    {"pause_row_switch", addr::kPauseRowSwitch, "80 7E 02 00 74 7F 8B 56 3C 8D 44 96 44 C6 46 02 00 83 38 0D 74 15 8B 4E 34 89 4E 38 8B 10"},
    {"pause_row_label", addr::kPauseRowLabel, "83 F8 0D 74 36 0F B7 2C 45 A4 C2 12 01"},
    {"pause_label_table", addr::kPauseLabelTable, "46 07 29 07 2B 07 37 07 32 07 30 07 3C 07 3E 07 A4 08 3E 07"},
    {"action_prompt_draw", addr::kFnActionPromptDraw, "A1 A4 40 23 01 83 EC 18 F7 80 3C 04 01 00 00 00 00 02 56 8B F1"},
    {"action_prompt_draw_calls", addr::kActionPromptUpdateDrawCalls, "8B CE E8 A9 FB FF FF 8B CE E8 72 F2 FF FF"},
    {"action_prompt_check", addr::kFnActionPromptCheck, "53 56 8B F1 8B 46 0C 32 DB 33 C9 3B C1 88 5E 05 74 52"},
    // `jmp [0x00F4A40C]` (XInputGetState), then `jmp [0x00F4A404]` (XInputSetState).
    {"xinput_get_state_jump", addr::kXInputGetStateJump, "FF 25 0C A4 F4 00 FF 25 04 A4 F4 00"},
    {"action_prompt_check_call", addr::kActionPromptCheckCall, "8B 53 08 52 8D 43 10 50 8B CE E8 85 F9 FF FF 3C 01 75 07"},
    {"inventory_slot_clear", addr::kFnInventorySlotClear, "8B 44 24 04 53 56 57 50 8B F1 E8 B1 EE FF FF 6A 2C 33 DB 8D"},
    {"enemy_create", addr::kFnEnemyCreate, "8B 15 50 4F 1F 01 56 8B F1 8B 4C 24 08 39 51 04 74 20 8B 41"},
    {"enemy_set_spawn", addr::kFnEnemySetSpawn, "56 8B F1 8B 06 8B 50 40 FF D2 3C 01 75 06 33 C0 5E C2 0C 00"},
    {"class_lookup", addr::kFnClassLookup, "56 8B 74 24 08 85 F6 75 04 33 C0 5E C3 53 56 E8 0C 73 01 00"},
    {"link_units", addr::kFnLinkUnits, "53 57 8B D9 33 FF 39 BB E8 05 00 00 76 65 55 8B 6C 24 10 56"},
    {"shop_create", addr::kFnShopCreate, "8B 0D 94 F2 1A 01 8B 01 8B 50 14 56 6A 10 68 C4 1D 00 00 FF"},
    {"unit_register", addr::kFnUnitRegister, "56 8B 74 24 0C 85 F6 57 8B F9 75 07 5F 32 C0 5E C2 08 00 80"},
    {"itembox_create", addr::kFnItemBoxCreate, "8B 0D 94 F2 1A 01 8B 01 8B 50 14 6A 10 68 88 5B 00 00 FF D2"},
    {"merc_add_countdown", addr::kFnMercAddCountdown, "A1 A4 40 23 01 56 8B F1 8B 88 2C 04 01 00 8B 41 58 85 C0 0F"},
    {"time_bonus_action", addr::kFnTimeBonusAction, "55 8B EC 83 E4 F0 83 EC 24 53 56 57 8B F1 E8 6D FC FF FF 83"},
    // Countdown update: `cmp [eax+0x58C], edx; jl` is the kill cap (150, or 400) ending the match.
    {"merc_kill_cap", 0x007178FD, "39 90 8C 05 00 00 7C 0A C7 87 D4 04 00 00 01 00"},
    {"cockpit_draw_timer", addr::kFnCockpitDrawTimer, "51 A1 A4 40 23 01 F7 80 38 04 01 00 00 04 00 70 57 8B F9 0F 85"},
    {"cockpit_move_slot", 0x00F9E498, "C0 8F 9F 00"},
    // The mod's own health ring (cockpit_hud.h): the popup the rings' draw ends with, its one call (push ring; mov ecx, the
    // cockpit; call), the flash's sprite index and the dying time.
    {"cockpit_given_item", addr::kFnCockpitGivenItem, "83 EC 14 57 8B F9 80 BF AB 01 00 00 00 0F 84 62 03 00 00 8B 87 A0 01 00 00 8B 0D DC 27 1B 01 50 E8", 13},
    {"cockpit_given_call", 0x009F8E01, "57 8B CE E8 67 FB FF FF 83 C7 01 83 FF 02 0F 8C"},
    {"cockpit_flash_sprite", 0x01122658, "85 00 00 00"},
    {"player_dying_time", addr::kFnPlayerDyingTime, "51 56 8B F1 8B 86 74 2A 00 00 85 C0 74 1A 8B 0D DC 27 1B 01 50 E8"},
    // The timer draw's digit tables: templates 0..9 = cockpit sprites 276..285; targets
    // (hundredths, seconds, minutes, units first) = 291..286.
    {"cockpit_digit_templates", 0x01122BF8, "14 01 00 00 15 01 00 00 16 01 00 00 17 01 00 00 18 01 00 00 19 01 00 00 1A 01 00 00 1B 01 00 00 1C 01 00 00 1D 01 00 00"},
    {"cockpit_digit_targets", 0x01122C20, "23 01 00 00 22 01 00 00 21 01 00 00 20 01 00 00 1F 01 00 00 1E 01 00 00"},
    {"merce_hud_draw", addr::kFnMerceHudDraw,
     "51 53 55 56 8B E9 57 8D 5D 44 C7 44 24 10 02 00 00 00 8B 03 8B 0D 34 23 1B 01 50 E8"},
    {"layout_page_elements", addr::kFnLayoutPageElements, "8B 44 24 04 83 F8 5C 73 19 8B 44 81 20 85 C0 74 11 8B 40 08 85 C0 74 0A"},
    {"layout_set_element_draw", addr::kFnLayoutSetElementDraw, "8B 44 24 08 83 F8 5C 73 38 56 8B 74 81 20 85 F6 74 2E 8B 46 08 85 C0 74"},
    {"load_list_commit", addr::kFnLoadListCommit, "51 53 55 57 8B F9 8B 87 D0 07 02 00 8D 04 80 33 ED 33 C9 8D 04 87 33 DB"},
    {"load_class_archive", addr::kFnLoadClassArchive, "8B 44 24 04 85 C0 74 21 8B 40 20 8B 54 24 08 52 0F B6 D0 52 8B D0 C1 EA"},
    {"load_request", addr::kFnLoadRequest, "53 8B 5C 24 08 85 DB 57 8B F9 0F 84 99 00 00 00 83 BF D0 07 02 00 04 75"},
    {"load_unit_archive", addr::kFnLoadUnitArchive, "81 EC 08 01 00 00 8B 84 24 0C 01 00 00 0F B6 94 24 14 01 00 00 53 8B 9C"},
    // The Mercenaries set loader queues each record's class on the loader instance:
    // `mov ecx, [0x011B26C4]; push ebx; push 0; push esi; call LoadClassArchive`.
    {"loader_instance_use", 0x0072AB6D, "8B 0D C4 26 1B 01 53 6A 00 56 E8"},
    {"obj_create", addr::kFnObjCreate, "8B 44 24 10 8B 54 24 08 56 57 50 8B 44 24 10 8B F9 8B 4C 24 18 51 52 50"},
    {"obj_set_spawn", addr::kFnObjSetSpawn, "83 EC 6C 57 8B F9 8B 07 8B 50 40 FF D2 3C 01 75 09 33 C0 5F 83 C4 6C C2"},
    {"set_record_count", addr::kFnSetRecordCount, "8A 44 24 04 0F B6 D0 3B 51 60 73 1F 8B 49 6C 0F BE C0 83 3C"},
    {"set_record", addr::kFnSetRecord, "8A 44 24 04 0F B6 D0 3B 51 60 56 73 21 8B 49 6C 0F BE C0 83 3C 81 00 8D"},
    {"stage_layouts", addr::kFnStageLayouts, "83 EC 14 53 89 4C 24 08 8B 4C 24 1C 33 DB 3B CB 0F 84 59 03 00 00 33 C0"},
    {"register_layout", addr::kFnRegisterLayout, "81 EC 3C 01 00 00 53 55 8B AC 24 48 01 00 00 56 57 8D 5D 04 6A 5F 53 BE"},
    // sObjModel vtable slots 11..13: Create, the shared 0x007F3A80, the set spawn.
    {"obj_model_vtable", 0x00F6526C, "10 24 7E 00 80 3A 7F 00 80 24 7E 00"},
    {"item_create", addr::kFnItemCreate, "8B 44 24 10 8B 54 24 08 56 57 50 8B 44 24 10 8B F9 8B 4C 24 18 51 52 50"},
    {"item_set_spawn", addr::kFnItemSetSpawn, "56 8B F1 8B 06 8B 50 40 FF D2 3C 01 75 06 33 C0 5E C2 08 00 80 7C 24 08"},
    // sItem's ground item from a descriptor (its taken test through vtable +0x44 first), and the player's discard calling it
    // (`mov ecx,[sItem]; mov [esp+0xEC],al; call kFnItemFromDesc`, returning to kItemDiscardReturn).
    {"item_from_desc", addr::kFnItemFromDesc, "56 57 8B 7C 24 0C 8B F1 0F B7 4F 74 8B 06 8B 50 44 51 6A 00 8B CE FF D2 84 C0 74 07"},
    {"item_discard_call", addr::kItemDiscardReturn - 18, "8B 0D 00 22 1B 01 88 84 24 EC 00 00 00 E8 C6 F1 FF FF"},
    // ... and the stage's own two (`push 1; push record; push 0; push 0xFF; push 0; ...; call kFnItemFromDesc`).
    {"item_set_spawn_call", addr::kItemSetSpawnReturn - 23, "6A 01 53 6A 00 68 FF 00 00 00 6A 00 8D 57 70 52 8B CE E8 49 DA FF FF"},
    {"item_of_unit_call", addr::kItemOfUnitReturn - 23, "52 50 56 68 FF 00 00 00 56 8D 4C 24 34 51 8B 4C 24 2C E8 7A F7 FF FF"},
    // ... the game's own drops: an enemy's (`movss xmm0,[esp+3C]; push edx; mov ecx,esi; movss [esp+70],xmm0; call`) and the
    // random drop roll's (`movss xmm0,[esp+4C]; push ecx; mov ecx,edi; movss [esp+80],xmm0; call`).
    {"enemy_drop_call", addr::kEnemyDropReturn - 20, "F3 0F 10 44 24 3C 52 8B CE F3 0F 11 44 24 70 E8 F3 F5 FF FF"},
    {"drop_roll_call", addr::kDropRollReturn - 23, "F3 0F 10 44 24 4C 51 8B CF F3 0F 11 84 24 80 00 00 00 E8 C3 D6 FF FF"},
    // (`movss [esp+11C],xmm1; movss [esp+17C],xmm0; call kFnItemFromDesc`: the slime's)
    {"slime_drop_call", addr::kSlimeDropReturn - 24, "00 F3 0F 11 8C 24 1C 01 00 00 F3 0F 11 84 24 7C 01 00 00 E8 28 5C EF FF"},
    {"item_take_off", addr::kFnItemTakeOff, "53 57 8B F9 8B 47 24 33 DB 85 C0 0F 86 8D 00 00 00 55 8B 6C"},
    {"item_net_free", addr::kFnItemNetFree, "56 8B 74 24 08 85 F6 57 8B F9 74 50 80 7F 1C 00"},
    {"item_make_at", addr::kFnItemMakeAt, "55 8B EC 83 E4 F0 81 EC AC 00 00 00 56 8B F1 8D 4C 24 10 E8"},
    {"item_vtable", 0x00F635A4, "60 E7 7B 00 80 3A 7F 00 80 0A 7C 00"},
    {"hourglass_ctor", addr::kFnHourGlassCtor, "56 8B F1 E8 C8 B2 FA FF 33 C0 88 86 70 19 00 00 89 86 58 13 00 00 C7 06"},
    {"merc_match_setup", addr::kFnMercMatchSetup, "83 EC 08 A1 A4 40 23 01 8B 80 2C 04 01 00 8B 88 DC 05 00 00 8B 90 D4 05"},
    // `movzx ebx, word [edx*2 + 0x010CB9B0]`: the stage choice's stage number.
    {"merc_stage_table_use", 0x00BF506B, "0F B7 1C 55 B0 B9 0C 01"},
    {"game_fatal_error", addr::kFnGameFatalError, "8B 4C 24 08 81 EC 00 04 00 00 8D 84 24 0C 04 00 00 50 51 8D"},
    {"vertex_buffer_lock", addr::kFnVertexBufferLock,
     "8B 4A 0C F7 C1 00 80 00 00 74 05 33 C0 C2 04 00 8B 42 10 81 C9 00 80 00 00 85 C0 89 4A 0C 74 EB 56 8D 72 14 C7 06 00 00 00 00 F6 C1 02"},
    {"index_buffer_lock", addr::kFnIndexBufferLock,
     "8B 42 0C A9 00 80 00 00 74 03 33 C0 C3 8B 4A 10 0D 00 80 00 00 85 C9 89 42 0C 74 EE A8 02 56 8D 72 14 C7 06 00 00 00 00"},
    {"model_load", addr::kFnModelLoad, "55 8B EC 83 E4 F0 B8 04 11 00 00 E8 F0 41 84 00 8B 45 08 53 56 57 8B F9"},
    // `cmp word [esp+0x44], 0x99` ... the merge bit: `mov dl, [eax+0xA]; and dl, 0xFE; mov [eax+0xA], dl`.
    {"model_load_merge_bit", 0x006205A3, "0F B7 54 0B DA 8D 04 0B 0F B7 48 2A 83 C2 01 3B D1 74 09 8A 50 0A 80 E2 FE 88 50 0A"},
    {"wait_for_card", addr::kFnWaitForCard,
     "51 8B 40 34 8D 14 24 52 C7 44 24 04 00 00 00 00 8B 08 6A 08 50 8B 81 D8 01 00 00 FF D0"},
    {"class_by_id", addr::kFnClassById, "8B 4C 24 04 8B C1 C1 E8 04 25 FF 0F 00 00 8B 04 85 A0 86 23 01 85 C0 74"},
    // The element count the clear loop reads: `mov eax, [ecx+0xC]; ret`.
    {"layout_element_count", 0x00CDADA0, "8B 41 0C C3"},
    {"flow_step20", addr::kFnFlowStep20, "56 8B F1 0F BE 46 25 83 E8 00 74 57 83 E8 01 74"},
    {"flow_merc_setup", addr::kFnFlowMercSetup, "56 8B F1 0F BE 46 24 83 F8 15 0F 87 AE 01 00 00"},
    {"flow_split_setup", addr::kFnFlowSplitSetup, "56 8B F1 0F BE 46 24 83 F8 15 0F 87 48 02 00 00"},
    {"inventory_add_to_stacks", addr::kFnInventoryAddToStacks, "83 EC 64 53 8B 5C 24 6C 55 56 57 33 FF 33 C0 89"},
    {"inventory_add_ammo", addr::kFnInventoryAddAmmo, "53 8B 5C 24 0C 55 8B 6C 24 0C 56 57 8B F9 33 F6"},
    {"inventory_create", addr::kFnInventoryCreate, "8B 44 24 48 8B 54 24 44 50 8B 44 24 44 52 8B 54"},
    {"game_notify_item", addr::kFnGameNotifyItem, "8B 44 24 04 8B 54 24 08 89 81 F8 00 00 00 89 91"},
    // uPlayer::PickUpItem: `lea ecx,[esi+0x21A0]; call AddToStacks`.
    {"player_pickup_inventory", 0x007EA134, "8D 8E A0 21 00 00 E8 A1 1D 46 00"},
    {"menu_draw_help", addr::kFnMenuDrawHelp, "51 8B 51 78 69 D2 FF 00 00 00 B8 39 8E E3 38 F7 EA"},
    // Play menu draw: `push 570; push eax; mov ecx, esi; call DrawHelp`.
    {"playmenu_help_call", 0x00A37566, "68 3A 02 00 00 50 8B CE E8 7D 07 FE FF"},
    // getDTI stubs prove the DTI addresses above.
    {"splayer_get_dti", 0x007EA880, "B8 E0 27 1B 01 C3"},
    {"uplayer_get_dti", 0x00B7F080, "B8 D8 31 20 01 C3"},
    {"uenemy_get_dti", 0x009E0B70, "B8 4C 4F 1F 01 C3"},
    {"ucharacter_get_dti", 0x0084F720, "B8 88 A0 1E 01 C3"},
    // Area cameras: the zone check (`cmp [0x011E9F44], 0`, `test byte [edi+0x30E8], 1`), its "no
    // zone" end (`+0x30F8 = +0x30F4`, `+0x30F4 = -1`, `push 1; push eax; call 0x0083D530`,
    // `+0x30EC = esi`), the forced zone and the camera set; rAHCamera's getDTI.
    {"area_camera_check", addr::kFnAreaCameraCheck,
     "55 8B EC 83 E4 F0 83 EC 44 83 3D 44 9F 1E 01 00 53 56 57 8B F9 89 7C 24 14 0F 84 1E 03 00 00 F6 87 E8 30 00 00 01"},
    {"area_camera_none", 0x00841B29,
     "8B 8F F4 30 00 00 89 8F F8 30 00 00 74 0E 8B 56 08 8B 42 04 89 87 F4 30 00 00 EB 0A C7 87 F4 30 00 00 FF FF FF FF "
     "8B 87 F4 30 00 00 3B C8 74 0A 6A 01 50 8B CF E8 CD B9 FF FF 85 F6 89 B7 EC 30 00 00"},
    {"area_camera_force", addr::kFnAreaCameraForce, "56 57 8B 3D 44 9F 1E 01 85 FF 8B F1 75 07 5F 32 C0 5E C2 04 00"},
    {"area_camera_set", addr::kFnAreaCameraSet, "55 8B EC 83 E4 F0 81 EC D4 00 00 00 53 56 8B 75 08 83 FE FF 8B D9 57"},
    {"rahcamera_get_dti", 0x007F71C0, "B8 4C 89 1E 01 C3"},
    // A stage's light: the hand-over (`cmp edi, 1`, `mov eax, [0x011B2384]`, `cmp [eax+edi*4+0x5C], ebx` ...), its one call
    // (`mov edx, [esp+0x3C]`, `push esi`, `push edx`, the call, `add esp, 0x18`: cdecl) and the colour filter's fold.
    {"light_apply", addr::kFnLightApply, "57 8B 7C 24 08 83 FF 01 0F 87 95 02 00 00 A1 84 23 1B 01 53 33 DB 39 5C B8 5C"},
    {"light_apply_call", 0x007CFF98, "8B 54 24 3C 56 52 E8 CD 9C FF FF 83 C4 18"},
    {"colour_filter_move", addr::kFnColourFilterMove,
     "55 8B EC 83 E4 F0 F3 0F 10 05 60 F8 1A 01 81 EC A4 00 00 00 53 56 8B F1 F3 0F 11 86 30 03 00 00"},
    // The camera's view: `and esp, -16`, `lea eax, [ecx+0x40]`, `lea edx, [ecx+0x50]`, `add ecx, 0x30`, then its call.
    // A material's maps: `mov ebx, [esp+8]`, `mov esi, ecx`, `mov edi, [esi+0x24]` (colour) / `[esi+0xD0]` (normal).
    // Models: the set (`mov ebx, ecx`, `mov edi, [ebx+0xA80]`, `cmp edi, [ebp+8]`), its +0x48 keeping +0x120, a layer's
    // motion (`cmp edx, [ebx+0x374]`, ret 0x18), the layer count, uOmPlCopy_Wep's new (0x1A20 bytes) and its vtable.
    {"model_set", addr::kFnModelSet, "55 8B EC 83 E4 F0 83 EC 34 53 56 8B D9 57 8B BB 80 0A 00 00 3B 7D 08 0F 84"},
    {"model_set_keep", addr::kFnModelSetKeep, "8B 44 24 04 56 57 8B F1 8B BE 20 01 00 00 50"},
    {"model_set_motion", addr::kFnModelSetMotion, "8B 54 24 04 53 8B D9 3B 93 74 03 00 00 72 06 32 C0 5B C2 18 00"},
    {"model_set_layers", addr::kFnModelSetLayers, "51 57 8B F9 83 BF 80 0A 00 00 00 75 0F 8B 44 24 0C 89 87 74 03 00 00 5F 59 C2 04 00"},
    // The joint-to-joint link's apply (`mov esi, ecx`, `mov ebx, [esi+4]` its parent model, `test ebx, ebx`).
    {"joint_link_apply", addr::kFnJointLinkApply, "55 8B EC 83 E4 F0 81 EC 64 01 00 00 53 56 8B F1 8B 5E 04 85 DB 57 0F 84"},
    // The end message's send: `sub esp, 0x10`, `mov esi, ecx`, `mov ecx, [kGameRoot]`, `mov eax, [ecx+0x1042C]`.
    {"merc_end_send", addr::kFnMercEndSend, "83 EC 10 56 8B F1 8B 0D A4 40 23 01 8B 81 2C 04 01 00"},
    {"prop_new", addr::kFnPropNew, "8B 0D 94 F2 1A 01 8B 01 8B 50 14 6A 10 68 20 1A 00 00 FF D2 85 C0 74 07 8B C8"},
    {"material_set_colour_map", addr::kFnMaterialSetColourMap, "53 8B 5C 24 08 56 8B F1 57 8B 7E 24 3B DF"},
    {"material_set_normal_map", addr::kFnMaterialSetNormalMap, "53 8B 5C 24 08 56 8B F1 57 8B BE D0 00 00 00 3B DF"},
    {"camera_view", addr::kFnCameraView, "55 8B EC 83 E4 F0 83 EC 0C 56 8B 75 08 8D 41 40 8D 51 50 50 83 C1 30 52 51 8B CE E8", 8},
    {"gameplay_mode", 0x007D4F8B, "8B 48 58 85 C9 75 2E A1 58 21 1B 01"},
    {"gameplay_versus", 0x007D4FC0, "83 F9 01 75 21 8B 88 D4 05 00 00 8B 14 8D 9C 92 0E 01"},
    {"aim_laser_update", addr::kFnLaserUpdate, "55 8B EC 83 E4 F0 A1 A4 40 23 01 83 EC 64"},
    {"aim_laser_fade", addr::kLaserFade, "80 BE F8 02 00 00 00 74 09 80 BE FC 02 00 00 01 75 09 80 BE FA 02 00 00"},
    {"aim_laser_base_rgb", addr::kLaserBaseRgb, "D9 86 50 02 00 00 D9 58 30 83 C0 30"},
    {"aim_laser_owner_rgb", addr::kLaserOwnerRgb, "F3 0F 10 8E 70 02 00 00 F3 0F 10 96 74 02 00 00 F3 0F 10 9E 78 02 00 00"},
    {"aim_laser_other_rgb", addr::kLaserOtherRgb, "F3 0F 10 96 80 02 00 00 F3 0F 10 9E 84 02 00 00 F3 0F 10 A6 88 02 00 00"},
    {"aim_laser_live_rgb", addr::kLaserLiveRgb, "F3 0F 11 8E 60 02 00 00 F3 0F 11 96 64 02 00 00 F3 0F 11 9E 68 02 00 00"},
    {"aim_laser_inner_rgb", addr::kLaserInnerRgb, "D9 86 A0 02 00 00 D9 05 64 CA 0B 01"},
    {"aim_laser_outer_rgb", addr::kLaserOuterRgb, "D9 86 C0 02 00 00"},
    {"aim_laser_dot_draw", addr::kLaserDotDraw, "80 BE FC 02 00 00 01 74 36 80 7E 06 01 75 30 80 BE 05 02 00 00 00"},
    {"aim_laser_weapon_ready", addr::kLaserWeaponReady, "80 BE 60 27 00 00 00 0F 84 71 04 00 00"},
    {"aim_laser_disabled", addr::kLaserDisabled, "80 BE 63 27 00 00 00 0F 85 CC 03 00 00"},
    {"aim_laser_input_mode", addr::kLaserInputMode, "88 9F FA 02 00 00 33 DB 33 FF"},
    {"aim_laser_mouse_hit", addr::kLaserMouseHit, "F3 0F 11 96 00 27 00 00 F3 0F 11 8E 04 27 00 00 F3 0F 11 86 08 27 00 00"},
    {"aim_dot_count", addr::kDotCount, "0F B7 86 B0 01 00 00 85 C0"},
    {"aim_dot_parts", addr::kDotParts, "8B 9E BC 01 00 00 03 5C 24 1C 8B CE 53"},
    {"aim_dot_stride", addr::kDotStride, "0F B7 8E B0 01 00 00 81 44 24 1C 20 02 00 00"},
    {"aim_dot_channels", addr::kDotChannels, "8D 54 87 48 83 F0 01 51 8D 74 87 48"},
    {"aim_dot_type", addr::kDotType, "0F B6 43 1D 83 F8 1E"},
    {"aim_dot_next", addr::kDotNext, "8B 47 04 85 C0 0F 84 38"},
    {"aim_beam", addr::kFnLaserDraw, "55 8B EC 83 E4 F0 81 EC 34 01 00 00 53 56 8B F1 8B 06"},
    {"aim_reticle", addr::kFnReticleUpdate, "55 8B EC 83 E4 F0 81 EC B4 00 00 00 53 56 57 8B F9"},
    {"aim_controls", addr::kFnAimControls, "55 8B EC 83 E4 F0 83 EC 64 53 56 57 8B 7D 08 8B F1 32 C9"},
    {"aim_angles", addr::kFnAimAngles, "55 8B EC 83 E4 F0 83 EC 24 53 56 57 8B F9 80 BF A0 02 00 00"},
    {"aim_ray", addr::kFnAimRay, "55 8B EC 83 E4 F0 81 EC 74 02 00 00 53 56 8B F1 57"},
    {"aim_laser_fields", addr::kLaserFields, "8A 44 24 04 88 81 04 02 00 00 8B 44 24 08 D9 00"},
    {"aim_cursor", addr::kAimCursorRead, "F3 0F 2C 8E 10 29 00 00 85 C9 8B D8 A1 D4 45 23 01"},
    {"aim_pose", addr::kAimPoseCopy, "D9 80 50 04 00 00 D9 99 54 19 00 00 8B 81 64 2D 00 00"},
    {"aim_mouse_reverse", addr::kAimMouseReverse, "69 C9 74 8C 00 00 8B 84 01 9C 00 00 00"},
    {"aim_split", addr::kAimSplit, "F3 0F 10 8E B4 04 00 00 F3 0F 5C C2 0F 2F C1"},
    {"camera_projection", addr::kFnCameraProjection, "55 8B EC 83 E4 F0 D9 41 20 F3 0F 10 41 24 F3 0F 59 05 50 CA 0B 01", 8},
    {"qol_action_ids", 0x0113B058, "8C 9E 20 01 00 00 00 00 B0 9E 20 01 00 00 00 00 D4 9E 20 01 00 00 00 00 F8 9E 20 01 00 00 00 00 1C 9F 20 01"},
    {"camera_normal", 0x00841F87, "8B 96 F0 0D 00 00 89 96 B0 01 00 00"},
    {"stage_colours", 0x007C9D7B, "8B 15 84 23 1B 01 8B 44 BA 74 50 8D 8E 00 01 00 00 E8"},
    {"qol_ready_begin", addr::kFnReadyBegin, "55 8B EC 83 E4 F0 83 EC 14 53 56 8B F1 8B 4E 18 85 C9 57"},
    {"qol_ready_loop", addr::kFnReadyLoop, "51 56 8B F1 8B 46 18 85 C0 0F 84 AF 02 00 00 55 57"},
    {"qol_fire", addr::kFnFireUpdate, "83 EC 18 56 8B F1 8B 46 18 57 33 FF 3B C7 0F 84 AE 0C 00 00"},
    {"qol_reload", addr::kFnReloadUpdate, "83 EC 0C 56 8B F1 8B 46 18 85 C0 0F 84 BA 03 00 00"},
    {"qol_step_clock", 0x00C7A518, "8B 0D 9C 20 1B 01 F3 0F 11 4C 24 18 F3 0F 10 49 28"},
    {"qol_local_input", 0x00B8CE5A, "8D 8E 20 02 00 00 E8"},
    {"qol_move_axes", 0x00B8C4CC, "F3 0F 11 83 10 04 00 00 F3 0F 10 44 24 64 F3 0F 11 83 14 04 00 00"},
    {"qol_right_axes", 0x00B8C54F, "F3 0F 11 83 20 04 00 00 F3 0F 10 44 24 64 F3 0F 11 83 24 04 00 00"},
    {"qol_input_update", addr::kFnLocalInput, "55 8B EC 83 E4 F0 81 EC 84 00 00 00 53 56 57 8B D9 8D 43 04 68 00 02 00"},
    {"qol_dead_zone", addr::kFnStickDeadZone, "8B 0D B4 27 1B 01 8B 44 24 04 F3 0F 10 00 F3 0F 10 91 58 02 00"},
    {"qol_pad_mode", 0x00799AF0, "8B 44 24 04 85 C0 7C 0A 3B 81 14 06 00 00 B0 01 75 06 8A 81 F0 05 00 00 C2 04"},
    {"qol_control_type", 0x00C4298A, "69 F6 F4 00 00 00 8B 84 3E A4 00 00 00 5F 5E"},
    {"qol_zoom_input", 0x00B86D42, "80 BF 98 29 00 00 00 0F 84 D7 03 00 00"},
    {"qol_aim_stick", 0x00B87449, "83 F8 03 74 12 F3 0F 10 45 0C F3 0F 11 44 24 34 F3 0F 10 45 10 EB 10 F3 0F 10 45 14"},
    {"qol_move_key", addr::kFnMovementKey, "8B 4C 24 08 85 C9 A1 40 9C 24 01 7C 08 3B 88 14 06 00 00 75 0A"},
    {"qol_freeze", 0x00B8A514, "80 BE F0 17 00 00 00"},
    {"qol_input_lock", 0x00B8A58C, "8B 0D A4 40 23 01 32 C0 F7 81 3C 04 01 00 00 00 80 00 75 08 38 83 04 04 00 00"},
    {"qol_suppressed", 0x00B82BF0, "56 8B F1 57 8D 8E E8 04 00 00 C6 46 04 01"},
    {"qol_leg_solve", addr::kFnLegSolve, "55 8B EC 83 E4 F0 8B 55 08 81 EC A4 02 00 00 53 8B 5D 0C 56 8B F1 8B 8A 1C 03 00 00"},
    {"qol_leg_call", 0x00589217, "0F B6 56 06 DD D8 0F B6 4E 07 DD D8 52 8D 44 24 34 50 53 E8"},
    {"qol_can_sync", addr::kFnCanSyncPlayer, "A1 A4 40 23 01 8B 90 2C 04 01 00 80 BA 6C 05 00 00 00 75 03 32 C0"},
    {"qol_sync", addr::kFnSyncPlayer, "A1 A4 40 23 01 57 8B F9 8B 88 2C 04 01 00 80 B9 6C 05 00 00"},
    {"qol_send_position", 0x00790560, "55 8B EC 83 E4 F0 83 EC 34 8B 44 24 18 53 8B 5D 0C 83 E0 F1"},
    {"qol_receive_position", 0x00789EE0, "55 8B EC 83 E4 F0 A1 A4 40 23 01 83 EC 14 F7 80 38 04 01 00"},
    // The enemy hit check: `mov ebp, [esp+8]` (the part), `cmovz eax, esi`, `mov edi, [eax+0x129C]`.
    // Uroboros Wesker's "may this hit hurt": `cmp ax, 0x3C`, `mov ecx, [esi+0x1F50]`; his getDTI.
    {"em82_may_hurt", addr::kFnEm82MayHurt, "8B 44 24 04 53 33 DB 66 3D 3C 00 56 8B F1 72 38 8B 8E 50 1F 00 00 83 C0 C4 0F B7 C0"},
    {"em45_may_hurt", addr::kFnEm45MayHurt, "0F B7 44 24 04 83 EC 18 57 8B F9 50 8D 8F 90 12 00 00 E8 59 27 36 00 83 C0 FF 83 F8 05 77 20"},
    // Uroboros Aheri's "may this hit hurt": `mov esi, ecx`, `mov ecx, [esp+8]` (the region), `cmp cx, 0x3C`, then region / 0x3C.
    {"aheri_may_hurt", addr::kFnAheriMayHurt, "56 8B F1 8B 4C 24 08 66 83 F9 3C 72 22 0F B7 D1 B8 89 88 88 88 F7 E2 C1 EA 05 0F B7 C2"},
    // An enemy brain's update: `mov eax, [esi+0x2C]` (its target), `and eax, 7`, `cmp eax, 2`; uEnemy's move: `mov eax,
    // [esi+0x1BA4]`, `xor ebx, ebx`.
    {"enemy_brain_update", addr::kFnEnemyBrainUpdate, "56 8B F1 8B 46 2C 85 C0 74 17 8B 40 04 83 E0 07 83 F8 02 74 0C 83 F8 01"},
    {"enemy_move", addr::kFnEnemyMove, "53 56 8B F1 8B 86 A4 1B 00 00 33 DB 3B C3 74 16 8B 40 04 83 E0 07 83 F8 02"},
    {"uem82_get_dti", 0x0092F860, "B8 60 12 1F 01 C3"},
    // Uroboros Mkono's update (its refill: `movzx ecx, word [esi+0x1366]`, `call [eax+0x10C]`), the
    // Uroboros' update and Mkono's getDTI.
    {"em41_update", addr::kFnEm41Update, "56 8B F1 C6 86 18 21 00 00 00 E8 61 82 FF FF 0F B7 8E 66 13 00 00 8B 06 8B 90 0C 01 00 00 51 8B"},
    {"em40_update", addr::kFnEm40Update, "55 8B EC 83 E4 F0 83 EC 24 53 56 8B F1 8B 86 A4 1B 00 00 33"},
    {"uem41_get_dti", 0x008BA110, "B8 38 D4 1E 01 C3"},
    // cEm0bActDieCatchBomb's start: `sub esp, 0x10; push esi; push edi; mov esi, ecx; call 0x00855BD0; mov ecx, esi;
    // call 0x00853F50; fld1; mov ecx, [esi+0x1C]; push 0; sub esp, 0xC`; then its let-go: `mov ecx, [esi+0x1C];
    // mov edi, [ecx+0x1BA4]; mov ecx, [0x011B27DC]; push edi; call 0x007E6370; cmp al, 1; jne; ...; push 0x83; mov ecx, edi;
    // call eax` (the target's ChangeAction).
    {"em0b_die_catch_bomb", addr::kFnEm0bDieCatchBombStart, "83 EC 10 56 57 8B F1 E8 54 F6 FF FF 8B CE E8 CD D9 FF FF D9 E8 8B 4E 1C 6A 00 83 EC 0C"},
    {"em0b_die_catch_bomb_release", addr::kFnEm0bDieCatchBombRelease,
     "8B 4E 1C 8B B9 A4 1B 00 00 8B 0D DC 27 1B 01 57 E8 A8 FD F8 FF 3C 01 75 73 8B 17 8B 82 DC 00 00 00 55 6A 00 6A FF 6A 00 6A 01 68 83 00 00 00 8B CF FF D0"},
    {"em40_can_dive", addr::kFnEm40CanDive, "56 8B F1 80 BE C0 20 00 00 00 74 04 32 C0 5E C3 53 57 E8 29 F7 FF FF 8B F8 85 FF 0F 84 1C 01 00"},
    {"em40_ctor_story_wait", 0x008AE09C, "C6 86 C0 20 00 00 01 88 9E C1 20 00 00"},
    {"em40_intel_release", 0x0099C39F, "8B 86 80 02 00 00 88 98 C0 20 00 00 C6 80 E9 1F 00 00 01"},
    {"em40_part_life_apply", 0x008AE1E0, "56 8B 74 24 08 85 F6 0F 84 B5 00 00 00 66 8B 86 E0 00 00 00 66 05 C8 00 66 85 C0 0F B7 D0 66 89 81 74 1F 00 00"},
    // The Sewers' update: `push ebp; mov ebp, esp; and esp, -16; sub esp, 0x74; mov eax, [0x012340A4]; test [eax+0x10434], 0x500;
    // push ebx; push esi; mov esi, ecx`; and the read that crashed: `xor ecx, ecx; lea edx, [ebx+0x658]; mov eax, [edx];
    // mov eax, [eax+0x10E0]; cmp eax, 2`.
    {"s705_update", addr::kFnS705Update, "55 8B EC 83 E4 F0 83 EC 74 A1 A4 40 23 01 F7 80 34 04 01 00 00 05 00 00 53 56 8B F1"},
    // The Refinery's setup: `sub esp, 0x18; push esi; mov esi, ecx; call 0x0072D240`, `test [eax+0x10434], 0x500`. The story
    // allies' calls: what each pushes for the add-player (slot 2, character 4 or 0x86, 0, 0).
    {"s207_setup", addr::kFnS207Setup, "83 EC 18 56 8B F1 E8 25 8C FE FF A1 A4 40 23 01 F7 80 34 04 01 00 00 05"},
    {"s203_guest", 0x00741701, "6A 00 6A 00 6A 04 6A 02 E8"},
    {"s204_guest", 0x00741F3C, "6A 02 E8 0D 7B 0A 00"},
    {"s207_guest", 0x0074454F, "6A 00 6A 00 68 86 00 00 00 6A 02 E8"},
    {"s209_guest", 0x007452A7, "6A 00 6A 00 6A 04 6A 02 E8"},
    {"s705_press_read", 0x00761F38, "33 C9 8D 93 58 06 00 00 8B 02 8B 80 E0 10 00 00 83 F8 02"},
    // The collision part switch: `mov eax, [0x01234578]; mov ecx, [eax+0x3830]; mov edx, [esp+4]; mov eax, [ecx+edx*4+0x2D8];
    // cmp eax, -1; je; mov ecx, [0x01249C64]`; and the presses' table of parts (data, sewers_scene.h kSewersPressParts).
    {"stage_collision_part", addr::kFnStageCollisionPart,
     "A1 78 45 23 01 8B 88 30 38 00 00 8B 54 24 04 8B 84 91 D8 02 00 00 83 F8 FF 74 0F 8B 0D 64 9C 24 01"},
    // The walk mesh's switch: the path finder's lookup (`mov eax, [esp+4]; push eax; sub esp, 0x24; mov eax, esp; mov
    // [eax], 0x010B00D8`), the box switch's prologue, and the press's own call (`mov edx, [ebp+8]; mov ecx, [0x011B1894];
    // push 0x011AF860; push edx; lea eax, [esp+0x68]; push eax; push 0; call`).
    {"path_finder", addr::kFnPathFinder, "8B 44 24 04 50 83 EC 24 8B C4 C7 00 D8 00 0B 01"},
    {"walk_mesh_box", addr::kFnWalkMeshBox, "55 8B EC 83 E4 F0 81 EC 74 01 00 00 8B 45 08 53 56 57 8B D9 50 8D 4C 24 64"},
    {"s705_press_walk_mesh", 0x00B32220, "8B 55 08 8B 0D 94 18 1B 01 68 60 F8 1A 01 52 8D 44 24 68 50 6A 00 E8"},
    {"s705_press_parts", addr::kS705PressParts,
     "05 00 00 00 06 00 00 00 0B 00 00 00 03 00 00 00 0B 00 00 00 03 00 00 00 04 00 00 00 0A 00 00 00 02 00 00 00 0A 00 00 00 "
     "01 00 00 00 02 00 00 00 09 00 00 00 01 00 00 00 09 00 00 00 07 00 00 00 08 00 00 00 0C 00 00 00 04 00 00 00 0C 00 00 00"},
    // s308's setup: `sub esp, 0x14; push ebp; mov ebp, ecx; call 0x0072D240`, `test [eax+0x10434], 0x500`;
    // its read of the flamethrower's fuel (`mov edx, [ebp+0x664]; mov eax, [edx+0x1AF8]`); the
    // model lookup; the base setup; aS308's getDTI.
    {"s308_setup", addr::kFnS308Setup, "83 EC 14 55 8B E9 E8 85 02 FE FF A1 A4 40 23 01 F7 80 34 04 01 00 00 05"},
    {"s308_fuel_read", 0x0074D124, "8B 95 64 06 00 00 8B 82 F8 1A 00 00"},
    {"find_model", addr::kFnFindModel, "51 53 55 56 8B D9 8B 6B 24 57 33 FF 85 ED 76 5F 8B 43 30 83 3C B8 00"},
    {"scene_base_setup", addr::kFnSceneBaseSetup, "83 EC 08 53 55 89 4C 24 0C 8B 0D 64 9C 24 01 56"},
    {"as308_get_dti", 0x0074DC70, "B8 F4 0D 1B 01 C3"},
    // Native online custom-message parser. Developer probe reserves currently-unhandled kind 15.
    {"network_custom_message", addr::kFnNetworkProcessCustomMessage,
     "55 8B EC 83 E4 F8 83 EC 08 53 8B 5D 08 83 FB 01 56 8B F0 72 37 83 C3 FF 8A 07 88 44 24 0B 74 0E"},
    {"network_session_update", addr::kFnNetworkSessionUpdate, "55 8B EC 83 E4 F8 81 EC 80 00 00 00 53 55 56 57 8B F9 8B 0D"},
    {"network_connection_update", addr::kFnNetworkSessionUpdate + 0x30,
     "0F BE C0 69 C0 70 21 00 00 8B 9C 38 C4 08 05 00 85 DB 8D 2C 38 89 5C 24 24 0F 84 CD 0B 00 00 8B 13 8B 42 10 8B CB FF D0"},
    // Lobby/session coroutines, observed by online_sessions. UI actions use the high-level manager
    // helpers below to queue them; do not call a coroutine with a fabricated request object.
    {"network_create_session", addr::kFnNetworkCreateSession,
     "55 8B EC 83 E4 F8 83 EC 64 53 56 8B 75 08 8B D9 8B 4E 28 85 C9 57 77 1C"},
    {"network_join_session", addr::kFnNetworkJoinSession,
     "55 8B EC 83 E4 F8 81 EC A4 00 00 00 53 8B 5D 08 56 33 F6 80 7D 10 00"},
    {"network_search_sessions", addr::kFnNetworkSearchSessions,
     "55 8B EC 83 E4 F8 83 EC 34 53 56 57 8B 7D 08 8B D9 8B 4F 28 85 C9 77 1C"},
    {"network_inquire_sessions", addr::kFnNetworkInquireSessions,
     "55 8B EC 83 E4 F8 83 EC 1C 53 56 8B 75 08 57 8B F9 8B 4E 28 33 DB 3B CB"},
    {"network_ping_sessions", addr::kFnNetworkPingSessions,
     "55 8B EC 83 E4 F8 81 EC B4 00 00 00 53 56 8B 75 08 57 8B F9 8B 4E 28 33 DB"},
    // High-level request helpers used by RE5's own online setup screens. These queue the
    // manager's existing coroutines; do not invoke the coroutine entries with fabricated requests.
    {"network_request_host", addr::kFnNetworkRequestHost,
     "80 B9 18 13 00 00 00 B8 01 00 00 00 74 33 83 B9 E4 12 00 00 00 0F 85 BD 00 00 00"},
    {"network_request_search", addr::kFnNetworkRequestSearch,
     "53 33 DB 38 99 18 13 00 00 B8 01 00 00 00 74 30 39 99 E4 12 00 00 0F 85 A3 00 00 00"},
    {"network_request_join", addr::kFnNetworkRequestJoin,
     "33 C0 39 81 E4 12 00 00 75 2F 39 81 E0 12 00 00 75 27 39 81 F0 12 00 00 75 1F 39 41 38 75 1D C7"},
    {"enemy_hit_check", addr::kFnEnemyHitCheck, "55 8B 6C 24 08 56 85 ED 8B F1 8B C5 0F 44 C6 57 8B B8 9C 12 00 00 85 FF"},
    {"enemy_mark_dead", addr::kFnEnemyMarkDead,
     "53 56 57 68 4C 4F 1F 01 8B F9 E8 11 1A 11 00 8B F0 80 8E DC 18 00 00 80 33 DB 88 5F 15 88 5F 16 88 5F 17 B0 02 88 47 14"},
    // The fader's constructor: `mov [esi], 0x00F67828; mov [0x011E8804], esi; [esi+0x20..0x2C] = 0`.
    {"fader_ctor", 0x007F1B78, "33 C0 C7 06 28 78 F6 00 89 35 04 88 1E 01 89 46 20 89 46 24 89 46 28 89 46 2C"},
    // The fader's fade's constructor (after its base call): `... mov [esi], 0x00F9DA20; mov [eax], ecx` (addr::kFadeUnitVtable).
    {"fade_unit_ctor", 0x009E0E88, "8B 54 24 10 51 8B 4C 24 18 8B C4 C7 06 20 DA F9 00 89 08"},
};

}  // namespace re5
