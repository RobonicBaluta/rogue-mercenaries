#pragma once

// Read-mostly view of RE5 engine state built on re5_layout.h. Every function
// tolerates missing singletons (menus, loading) and returns empty results.

#include <array>
#include <cstdint>
#include <optional>
#include <vector>
#include <string>

#include "back_gun.h"

namespace rmre5::engine {

// Capability flags filled by VerifySignatures(); hooks and queries check them.
struct Verified {
    bool buildIdentity = false;
    bool players = false;    // sPlayer list + HP layout
    bool enemies = false;    // sEnemy list
    bool enemyOnHit = false;
    bool characterSubHp = false;
    bool playerSubHp = false;
    bool playerAddHp = false;   // healing items (M8: a build's heals)
    bool playerHitReaction = false;  // a hit taken without a reaction refuses the reaction's ChangeAction (hooks_combat.cpp)
    bool pickupItem = false;    // ground item pickups (M8: a build's drops)
    bool itemDrops = false;     // the ground items the game makes (the Quartermaster's Bet leaves some out)
    bool itemSets = false;      // ... told apart: those the stage's maker set (floor_pickups.h)
    bool itemMake = false;      // a ground item made at a place (Bonus Time's hourglass on a map without any)
    bool itemNet = false;       // a ground item taken out of the game's network table (online: each PC makes its own)
    bool teamDrops = false;     // the game's own drops told apart (an enemy's, the drop roll's, the slime's): ammo for the team's guns
    bool itemTakeOff = false;   // a ground item taken away by its handle (online: what the partner took and their copy here could not)
    bool collision = false;     // segment casts against the world (M8: Wesker's moves)
    bool matchQuit = false;     // the match's quit state (a run's quit writes no save)
    bool saveGuard = false;     // the game's save file write (none while a run is on)
    bool appRequest = false;    // the application's request word (developer "quitmatch")
    bool itemBoxGuard = false;  // the Organize screen's panels (no Buy or Upgrade with a run in it)
    bool itemBoxPictures = false;  // the Organize screen's item table (pictures for the run's guns)
    bool actions = false;       // character actions by id (M8: staggers)
    bool dodge = false;         // the player's dodge, started the game's way (M8: Wesker's moves)
    bool turn = false;          // a character turned the game's way (M8: Wesker faces his lunge's target)
    bool motions = false;       // motion lists looked up, bound to a model and played (M8: boss moves)
    bool effects = false;       // effect lists started on a unit the game's way (the elements' looks)
    bool effectStop = false;    // an effect the mod started stopped by its id
    bool effectsAt = false;     // effect lists started at a world position (the hand grenade's explosion's way)
    bool unitDraw = false;      // a unit's draw switch (the grenades' and the bare model units')
    bool flameStream = false;   // the flamethrower's fire with an element's look in place of its flame
    bool flameCharge = false;   // the flamethrower's charge mode (a run never lets it go to the story's pump)
    bool giveGuard = false;     // the game's Give to the partner (a run's guns stay with their owner: give_guard.h)
    bool partner = false;       // a computer player added the game's way (E22: Josh's backup)
    bool partnerDeath = false;  // a partner's execution does not end the run
    bool partnerCamera = false; // a fallen computer partner's camera taken off the screen (kFnViewportsCamera)
    bool dyingView = false;     // a dying player's camera taken out of the other half of a split screen (kFnDyingViewRestore)
    bool viewCamera = false;    // one viewport's camera set (kFnViewportCameraSet): a split screen's half given its own back
    bool equipCell = false;     // the game's own change of the item in the hands
    bool physicsShots = false;  // the physics system's shots of the frame, read and dropped (QueuedShots, DropQueuedShots)
    bool weaponLevels = false;  // a gun's capacity and reload levels (a SHOP upgrade raises them)
    bool weaponScope = false;   // a gun's scope can be turned off (sniper rifles aim like any gun)
    bool gameplayView = false;
    bool gameplaySight = false;
    bool gameplayAim = false;
    bool gameplayTint = false;
    bool gameplayWalk = false;
    bool twinGuns = false;      // the boss Jill's SMG units on the player (E16 spike, developer commands)
    bool jointPosition = false; // a character's bone in the world (E16: the twin guns' shots leave her hands)
    bool grenadeBlasts = false; // the game's own hand grenade made and set off at a place (MakeBlastGrenade)
    bool hitAttacker = false;
    bool gameWork = false;   // mode/stage/merc timer layout
    bool mercCountdown = false;
    bool mercIntro = false;      // the match's intro can be skipped (main state 6, kFnMercStartState)
    bool playMenu = false;  // native "Rogue Mercenaries" entry in the Play menu
    bool menuMoveSound = false;  // the menus' cursor-move tick (the mod's lists, mouse or keys)
    bool musicVolume = false;    // the game's music alone turned down (the sound manager's BGM scale: the shop songs)
    bool soundKinds = false;     // the game's other four sound kinds turned down each alone (effects, voices, ambience, menus)
    bool gameKeys = false;       // RE5's keyboard and mouse keys read (OPTIONS > KEYBOARD/MOUSE SETTINGS), for the KEYS tab
    bool setupScreens = false;  // Mercenaries setup screens (direct start)
    bool onlineSetupScreen = false;  // native Mercenaries Host/Join picker (O0 menu handoff)
    bool onlineBrowserScreen = false; // native Steam host list, wrapped by Rogue's lobby browser
    bool fader = false;         // the game's screen fader (black-out while the autopilot runs)
    bool flowScript = false;    // title-flow script steps (direct start without screens)
    bool splitScreen = false;   // M10: the split-screen setup script (a co-op run's matches)
    bool gameOverCheck = false; // M10: the match's game-over check (a co-op run's fallen player)
    bool mercEndEvent = false;  // M10: the match's end message (a co-op fall must not end it)
    bool appRequestWord = false;  // M10: the application's request words (a co-op fall's input lock)
    bool playerDeathChecks = false;  // M10: uPlayer's dead and dying checks (a co-op fall stays the fallen one's)
    bool cockpitRings = false;  // M10: the cockpit's weapon rings check (a co-op fall keeps the other's)
    bool ownRings = false;      // the cockpit's rings can be read and hidden (cockpit_hud.h: the mod's own health ring)
    bool menuRowGlow = false;  // the Play menu's ninth row gets the selection glow
    bool hudNameTables = false;  // the HUD's text names (the inventory tabs) can be the characters' own
    bool hudTabNames = false;    // each inventory tab can print its own player's name (the tab name hook)
    bool hudRingSprites = false; // the cockpit's ring name sprites are the known tables (a player's own name spot)
    bool besidePictures = false; // the HUD's ring and grid item pictures are the known code (a unique's own beside its base gun)
    bool infiniteAmmo = false;  // a gun can be marked the game's own way to never run out (re5_layout.h kSlotInfiniteBit)
    bool em82Tuning = false;    // Uroboros Wesker's second form and rage can be set (maps.json boss tuning)
    bool renderDevice = false;  // the game's own Direct3D device can be read (the overlay's way in when no probe device can be made)
    bool em84Tuning = false;    // the boss Jill's attack chance and fire cooldown tables can be patched
    bool em84DieBlow = false;   // the boss Jill's blow-away death's game over can be told apart (hooks_combat)
    bool seatMenuInput = false;  // M10: each split-screen player's own menu input (their screens of their own)
    bool jillPrompts = false;   // the boss Jill's and her clone's grab prompts (one that cannot be saved offers none)
    bool playerMayAct = false;  // M10: uPlayer's may-act check (a co-op fall keeps the other's inventory)
    bool pickupPartner = false;  // M10: the may-take-item check's partner (a co-op fall keeps the other's pickups)
    bool weskerTaunt = false;    // Wesker's L3+R3: the game's choice of his health-costing dash (re5_layout.h kWeskerDashCall)
    bool playerGameOver = false;  // M10: uPlayer's own game over (a co-op fall does not set it)
    bool wpSlotUiVisible = false;  // M10: the inventory grid's visibility (a co-op fall keeps the other's)
    bool inventory = false;     // uPlayer inventory layout and add helpers
    bool coopSendRecord = false;  // o-looks: co-op message 0x11 sends a cell of this PC's grid to the partner's copy of it
    bool resultsScreen = false; // Mercenaries results screen move (auto-accept between stages)
    bool gameoverScreen = false; // game-over screen move and decide (a run's death answers "no")
    bool gameoverDraw = false;   // game-over overlay draw (a queued co-op stage hides it)
    bool pauseScreen = false;   // pause screen move (host of the in-match screens)
    bool pauseRunRow = false;   // its main page's rows, labels and mouse map (the RUN card's ROGUE: RUN row)
    bool actionPrompts = false;
    bool padImport = false;     // the import slot the game polls its controllers through (xinput_route.h)
    bool timeBonus = false;     // time-bonus pickups and the countdown add (chests)
    bool fatalHandler = false;  // the engine's fatal error handler (its message is logged)
    bool bufferLocks = false;   // the renderer's dynamic buffer locks (a device lost there is survived)
    bool modelLoad = false;     // rModel's loader (a model whose parts point past its vertices is mended, model_guard.h)
    bool waitForCard = false;   // the renderer's wait for the card, made to end (device_lost.h)
    bool itemBox = false;       // the campaign Organize/Buy screen can be created (M7, research)
    bool matchSetup = false;    // the Mercenaries match setup and the save's stage field
    bool worldObjects = false;  // the object manager: set spawn, create, set records
    bool stageLayouts = false;  // the area load's layout pass and its register call (a campaign area's ladders)
    bool resources = false;     // the archive loader: list commit and the unit archive requests
    bool mercHud = false;       // the clock (cockpit) and score (Mercenaries HUD) draws, the kill cap
    bool slotClear = false;     // the game's inventory record clear (releases weapon models)
    bool gameShop = false;      // campaign shop screen constructor and unit registration
    bool enemySpawn = false;    // sEnemy::Create, the set spawn, class lookup (director)
    bool sceneCamera = false;   // a camera's view function (areacams::SetSceneCamera)
    bool materialMaps = false;  // a material's colour and normal map setters (TextureResource, SetMaterialMaps)
    bool models = false;        // a unit's model set, bare model units and their motions (LoadedModel, SetModel, CreateProp)
    bool areaCameras = false;   // the player camera's zone cameras (a run's campaign areas keep its own)
    bool sceneLook = false;     // a stage's light and fog, changed as the game hands them to a view (night, fog)
    bool hitCheckProbe = false; // developer: the enemy hit check, logged (dev "hitprobe")
    bool enemyDeathMark = false; // the game's own death mark, for a dog killed outside a hit (MarkDead)
    bool bossGunfire = false;   // Uroboros Wesker as a run's boss takes gunfire anywhere (his own check: only his open core)
    bool aheriMayHurt = false;  // Uroboros Aheri's answer to a hit is the known code (her cores' push: mod.cpp PaceAheri)
    bool em45MayHurt = false;   // the Ndesu's answer to a hit is the known code (Project Bingo's Giant: bingo_units.cpp)
    bool em45Brain = false;     // the Ndesu's brain and move are the known code (the Giant's brain moved with him: bingo_units.cpp)
    bool enemyBrains = false;   // every enemy brain's update and sPlayer::GetPlayer are the known code (a fallen co-op player: director.h)
    bool bossNoRefill = false;  // Uroboros Mkono as a run's boss keeps its damage (its update refills its health)
    bool bossBrain = false;     // the Uroboros' own brain can be released from the story's waiting mode
    bool em0bLetGo = false;     // a Bui Kichwa dying mid-leap lets go only of a player it holds (hooks_combat.cpp)
    bool faderState = false;    // developer: the fader's state, logged (dev "screenwatch")
    bool fadeUnit = false;      // the fader's fade can be told by its vtable (mod.cpp WatchArenaView)
    bool stage308Setup = false; // s308's setup can be kept from its null read (stage_fixes.cpp)
    bool stage705Update = false; // s705's update can be kept from its null read (stage_fixes.cpp)
    bool stage705PressWalkMesh = false; // and its cell's walk mesh set as an empty cell's (stage_fixes.cpp)
    bool stage705PressParts = false; // a hidden Sewers press's collision can be switched off as the game does (stage_fixes.cpp)
    bool stage207Setup = false; // s207's setup can be left out: the fires on its pipes (stage_fixes.cpp)
    bool storyGuests = false;   // the stages' own calls for a story ally can be refused (stage_guests.h)
    bool onlineProbe = false;   // developer: native online custom-message ping hook
    bool networkSessionUpdate = false;
    bool onlineSessions = false; // Steam lobby create/join/search/QoS entry points
    bool onlineSessionActions = false; // native high-level host/search/join request helpers
};
const Verified& Caps();
/// Four game bindings (forward, back, left, right) for this player's keyboard. A fault retires walking.
bool WalkKeys(int player, float& right, float& forward);
/// Use the game's local-player check and position sender without changing the weapon's aim timer.
bool WalkNetwork(std::uintptr_t player, bool send);
std::uintptr_t JointTarget(std::uintptr_t unit, unsigned bone);

// Waits for the packed executable to finish unpacking, then checks the PE
// header identity and every signature. Returns false if the build differs.
bool VerifySignatures(unsigned timeoutMs);

std::uintptr_t DtiOf(std::uintptr_t object);
bool IsKindOf(std::uintptr_t object, std::uintptr_t dti);
std::string DtiName(std::uintptr_t dti);
std::string ClassName(std::uintptr_t object);
/// True while the player's current action (re5::off::kPlayerAction) is a hand-to-hand move
/// (cPlAction_pl_act_attack_*) or the knife attack: a hit then is a melee hit.
bool InMeleeAction(std::uintptr_t player);

struct CharacterHp {
    int hp = 0;
    int max = 0;
};
std::optional<CharacterHp> ReadHp(std::uintptr_t character);
bool WriteHp(std::uintptr_t character, int hp);
/// Sets a character's health and maximum to `hp` (bosses: the game's own suits story weapons).
bool SetHealth(std::uintptr_t character, int hp);
/// A segment cast against the world with the game's own query (re5::addr::kFnSegmentHit, the
/// mask its dodge picker uses). `flags` is its raw result: non-zero hit something,
/// re5::off::kSegmentBlocked set is what the dodge picker treats as a wall; `hit` is where.
/// `surface`: the kind of surface hit (re5::off::kSurfaceWater: a water surface).
struct SegmentResult {
    unsigned flags = 0;
    float hit[3] = {};
    std::uint32_t surface = 0;
    [[nodiscard]] bool Blocked() const;
};
/// The stage has two collision meshes: `Walked` (`sNNNh_scr`, what characters stand on and walk into) and `Seen` (`sNNNh_eff`,
/// finer: what is seen and shot, and what an item's PICK UP prompt looks through). They differ by up to some 20 cm.
enum class StageMesh { Walked = 1, Seen = 2 };
std::optional<SegmentResult> CastSegment(const float from[3], const float to[3], StageMesh mesh = StageMesh::Walked);
/// Starts a character's action by id through its own ChangeAction (vtable 0xDC, one of the
/// known implementations), with the arguments the game's dodges and co-op sync use. Only when
/// the action instance at that id is of class `expectedClass`. False when refused or unsafe.
/// A character at zero health is refused unless `atZeroHp` (the Wesker bosses fight on there).
bool StartAction(std::uintptr_t character, int id, const char* expectedClass, bool atZeroHp = false);
/// The same for a part of a character that is a unit with actions of its own and no health (a Licker's tongue).
bool StartPartAction(std::uintptr_t part, int id, const char* expectedClass);
/// True while StartAction/StartPartAction is in the game's ChangeAction on this thread: hooks tell the mod's own requests from
/// the game's (Jill's clone's held moves, hooks SetCloneHold).
bool InModActionRequest();
/// The game's death mark on an enemy (re5::addr::kFnEnemyMarkDead): its brain leaves it alone, no hit lands any more, and the
/// partner's PC hears it online. A killing hit sets it by itself; one killed outside a hit has none. Start the death action
/// right after, as the game does. True when the mark is set (already, or now).
bool MarkDead(std::uintptr_t enemy);
bool DeathMarked(std::uintptr_t enemy);
/// Whether this PC runs the enemy (the game's 0x007F2930, read here): offline always; online a dog biting the partner is the
/// partner's PC's for the while, and only its owner's PC tells the other one of its death and its actions.
bool EnemyOwnedHere(std::uintptr_t enemy);
/// The player's hold (cPlAction_pl_act_test, re5_layout.h kVtablePlActTest) gets a start that
/// clears the "action done" bit after its own, like the game's other starts do. Applied once, in
/// game memory only, when `player`'s action 0xA8 is that class with the vtable and slots expected;
/// logs what it found. True when the start is in place.
bool EnsureHoldStartClearsDone(std::uintptr_t player);
/// The ids in a character's action table whose action is of class `cls`, lowest first.
std::vector<int> ActionIdsOf(std::uintptr_t character, const char* cls);
/// The class of every action in a character's table, by id ("" for an empty slot).
std::vector<std::string> ActionNames(std::uintptr_t character);
/// The id of the character's current action in its table (-1: none or not in the table).
int CurrentActionId(std::uintptr_t character);
/// The player's own forward dodge toward `toward`, started the way the game's dodge picker
/// starts one (threat point, prep, avoid_front). False when refused (another action holds).
bool StartDodge(std::uintptr_t player, const float toward[3]);
/// The class of the character's current action (re5::off::kPlayerAction; "" without one).
std::string CurrentActionName(std::uintptr_t character);
/// Turns a character to face `yaw` (radians; facing (sin, cos) on the ground plane) the game's
/// way (re5::addr::kFnCharTurnTo): at once under 2 frames, else over that many frames.
bool TurnTo(std::uintptr_t character, float yaw, int frames);

/// Motions borrowed from another unit's archive (M8: the boss Jill's twin-SMG sweep on the
/// playable Jill, the boss Wesker's moves on his; re5_layout.h "Motions"). Every player model
/// shares one skeleton, and the boss lists' tracks name its bones (checked offline).
/// The motion list at `path` (e.g. "pawn\em\em84\motion\em84atk") when its archive is loaded,
/// with a reference held for the caller (ReleaseResource); 0 when not: looked up, never loaded.
std::uintptr_t LoadedMotionList(const char* path);
void ReleaseResource(std::uintptr_t resource);
/// An effect list (rEffectList; "effect\efl\wp\wp21\wp2103", no extension): the cached one with
/// a reference held for the caller (ReleaseResource), else 0; with `load`, read from its file now
/// when it is not cached. A missing file is the game's own fatal error: load only files that exist
/// (EffectFileExists).
std::uintptr_t EffectList(const char* path, bool load);
/// Starts the effect list at `path` ("effect\efl\core\cr000c", no extension) on `unit` (it follows
/// it), the game's way (re5::addr::kFnEffectCreate). Only a list already in memory plays (looked up,
/// never loaded): false when it is not, or when effects are off.
bool PlayEffect(const char* path, std::uintptr_t unit);
/// As PlayEffect, at the unit's `joint` (-1 its root), `scale` times its own size (the start's
/// settings +0x10..+0x18, the effect's mScale), and returns the effect's id for StopEffect (0: not started).
std::uint32_t StartEffect(const char* path, std::uintptr_t unit, int joint, float scale = 1.0f);
/// As StartEffect, at the world position `pos` (follows nothing), the game's way of a grenade's explosion
/// (re5::addr::kFnEffectCreateAt). Only a list already in memory plays. 0: not started.
std::uint32_t StartEffectAt(const char* path, const float pos[3], float scale = 1.0f);
/// Draws `unit`'s model or not, as a grenade hides itself as it explodes (its vtable +0x88, checked to be the game's draw
/// switch, re5::addr::kFnUnitSetDraw). False when it could not.
bool SetUnitDrawn(std::uintptr_t unit, bool drawn);
/// Stops an effect StartEffect (or the game) started; false when it could not.
bool StopEffect(std::uint32_t id);
/// The shots the physics system holds for its next step (re5::addr::kSystemPhysics): how many, and how many a gun of
/// `owner` fired (its off::kWeaponOwner). Count -1: not readable.
struct QueuedShots {
    int count = -1;
    int fromOwner = 0;
};
QueuedShots ReadQueuedShots(std::uintptr_t owner);
/// Drops them the way the physics step does after its pass (re5::addr::kFnPhysicsShotsClear). False when it could not.
bool DropQueuedShots();
/// A texture (rTexture) by path, a reference held (ReleaseResource): looked up, else loaded as the game's ice look
/// loads its own (0x009DAE90, flags 1). 0: none.
std::uintptr_t TextureResource(const char* path);
/// A material's colour and normal maps through its own setters (re5::addr::kFnMaterialSetColourMap and ..NormalMap);
/// false when one faulted.
bool SetMaterialMaps(std::uintptr_t material, std::uintptr_t colour, std::uintptr_t normal);
/// Models (re5_layout.h "Models"; Uroboros Wesker on the player, 2026-11-24). The model (rModel) at `path`
/// ("pawn\em\em82\model\em8200") with a reference held for the caller (ReleaseResource); 0 when it is not in memory
/// (looked up, never loaded).
std::uintptr_t LoadedModel(const char* path);
/// Every resource in memory whose path starts with `prefix` (the table holds them in lower case: "pawn\wp\rm\fwp02gold\"),
/// as "path (type hash)", sorted; at most `most`.
std::vector<std::string> ResourcesUnder(const std::string& prefix, std::size_t most);
/// The players' voice in memory (2026-12-18, Discord "Jacket Leon has the wrong voice"): every resource under
/// sound\se\pl\se_pl and sound\bgm\emo_vo as "path type from" (type: pkg, req, motion, attr, data, stream; from: "arc"
/// when an archive brought it, the resource's +0x48 bit 7, else "loose", the game's own file under nativePC_MT), its
/// state byte (+0x4C) and references (+0x44); a voice stream request's first line's file. At most `most`.
std::vector<std::string> VoiceResources(std::size_t most);
/// The archive (rArchive) at `path` ("Image\Archive\rmFinish_fwp02gold", no extension) with a reference held for the caller
/// (ReleaseResource): looked up, else loaded now from nativePC_MT (with every resource it holds). Only for an archive whose
/// file is there (resources::ArchiveFileThere): a missing one ends the game. `loaded` says which. 0: none, or the DTI is not
/// the one this build knows.
std::uintptr_t ArchiveResource(const char* path, bool& loaded);
/// The unit's own model (+0xA80) with a reference of the caller's (looked up again by its path); 0: none.
std::uintptr_t HoldModel(std::uintptr_t unit);
/// Puts `model` on the unit through its own set (vtable +0x48: the base set, the unit's +0x120 kept; the set holds its
/// own reference and lets the old model's go): true when the unit wears it after.
bool SetModel(std::uintptr_t unit, std::uintptr_t model);
/// A bare model unit (uOmPlCopy_Wep, the game's player copies' guns: no stage data, no AI) wearing `model` with one
/// motion layer, attached to `parent`'s `joint` (-1: its root) at no offset, registered as the game registers its
/// copies' guns; 0 when refused or faulted. DeleteUnit takes it away.
std::uintptr_t CreateProp(std::uintptr_t model, std::uintptr_t parent, int joint);
/// Registered independently in world space. Check identity before updating or removing it.
std::uintptr_t CreateWorldProp(std::uintptr_t model);
bool WorldPropMatches(std::uintptr_t prop, std::uintptr_t model);
/// Links joints of `unit` to joints of `parent`, the way Uroboros Wesker's arm takes his body's every frame (uEm8c's
/// start, 0x0094FED0): a ConstraintJointToJoint (vtable 0x00F71918, 0x30 bytes: +4 the parent model, +8 its bone id,
/// +0x10 an offset, +0x20 a turn) on each joint's +0xC, which the matrix update applies (0x0058B340). `links` (count x
/// 0x30 bytes, 16-aligned) is the caller's and must outlive the links; pairs are (own bone id, parent bone id). The
/// joints linked; UnlinkJoints takes them off (before the unit goes).
struct JointLink {
    int own;
    int parent;
};
int LinkJoints(std::uintptr_t unit, std::uintptr_t parent, const JointLink* pairs, int count, void* links);
void UnlinkJoints(std::uintptr_t unit, const void* links, int count);
/// The Mercenaries time-up sent again (re5_layout.h kFnMercEndSend), as the countdown's update sends it: false when the
/// signature or the session manager is missing or the call faulted.
bool ResendMercTimeUp(float countdown);
/// The game's own "in death" test on a player (re5_layout.h kFnPlayerInDeath, 0x00B6B330), the one the Mercenaries end
/// handler asks before it takes the time-up: 1 in death, 0 not, -1 when it could not be asked.
int PlayerInDeath(std::uintptr_t player);
/// Every live viewport of sCamera handed `camera` (re5_layout.h kFnViewportsCamera, the death event's switch): false when
/// it was not called (no capability, no sCamera, no camera, a fault).
bool ShowCameraInViewports(std::uintptr_t camera);
/// The death camera's marks cleared (re5_layout.h kFnDeathCameraReset: sCamera +0x2FF8, app 0x200, the event word's
/// 0x8000): false when it was not called.
bool ResetDeathCamera();
/// Every viewport that shows a dying player's camera given its own back (re5_layout.h kFnDyingViewRestore): false when it was
/// not called.
bool RestoreDyingViews();
/// Viewport `viewport` (0..7) shows `camera`, through the game's own setter (re5_layout.h kFnViewportCameraSet): false when it
/// was not called.
bool ShowCameraInViewport(int viewport, std::uintptr_t camera);
/// True while `prop` still looks like a bare model unit attached to `parent` (before deleting it).
bool PropAttachedTo(std::uintptr_t prop, std::uintptr_t parent);
/// Plays motion (slot, index) on layer 0 of any model unit through the base call (re5_layout.h kFnModelSetMotion;
/// `loop`: flags 0 as the game's waits, else 4 as its attacks). False when refused.
bool PlayLayerMotion(std::uintptr_t unit, int slot, int index, float blend, float speed, bool loop);
/// True when the effect list at `path` is in memory (looked up, never loaded).
bool EffectInMemory(const char* path);
/// Every effect list in memory now (the resource manager's table), sorted.
std::vector<std::string> LoadedEffectLists();
/// The camera the game draws the world with: the first active viewport's (sCamera).
struct CameraView {
    int viewport = -1;
    std::uintptr_t camera = 0;
    float eye[3] = {}, target[3] = {}, up[3] = {};
    float fov = 0.0f, aspect = 0.0f, nearPlane = 0.0f, farPlane = 0.0f;
    std::int32_t region[4] = {};  // the viewport's mRegion as it reads (diagnostics)
};
/// False when there is none, or its numbers do not look like a camera's.
bool ReadCameraView(CameraView& out);
/// Every active viewport's camera that looks like one (M10: a split screen has one per player, each
/// in its region of the screen).
std::vector<CameraView> ReadCameraViews();
/// True when nativePC_MT\<path>.efl exists next to the game.
bool EffectFileExists(const std::string& path);
/// Puts `list` into one of the unit's motion list slots through the game's own (reference
/// counted) setter: the slot holding it already, else the highest free one. The slot, or -1.
int BindMotionList(std::uintptr_t unit, std::uintptr_t list);
/// The path of the motion list in the unit's slot `slot` ("pawn\pl\pl1c\face\face"); "" when the slot is empty.
std::string MotionListPathAt(std::uintptr_t unit, int slot);
/// Puts `list` into the unit's slot `slot` through the game's own setter (the old list let go, the new one held, the layers
/// told to refresh): true when the slot holds it after.
bool SetMotionListAt(std::uintptr_t unit, int slot, std::uintptr_t list);
/// A resource's path as the game names it ("pawn\pl\pl1c\model\pl1c00"); "" for none.
std::string ResourcePath(std::uintptr_t resource);
/// Of motion `index` in the unit's slot: its bone tracks, how many of them reach a joint of the
/// unit's model, the same for the body's bones (ids under 64: spine, limbs, head; the rest are
/// clothing, which a costume may not have), and its length in frames (empty: no such motion).
struct MotionFit {
    int tracks = 0;
    int mapped = 0;
    int bodyTracks = 0;
    int bodyMapped = 0;
    float frames = 0.0f;
};
std::optional<MotionFit> CheckMotion(std::uintptr_t unit, int slot, int index);
/// Plays motion `index` of the unit's slot on its body layer (0), once, the way enemies start
/// theirs (re5::addr::kFnCharSetMotion), from `startFrame` (a taunt cut from a long idle). False when refused.
bool PlayMotion(std::uintptr_t unit, int slot, int index, float blendFrames, float speed, float startFrame = 0.0f);
/// Holds the two joints the player's back gun hangs on at rest (back_gun.h), and puts them back there when they are off it. For
/// the mod's tick, again and again: a model put on comes with new joints. Nothing on a model without such a place.
backgun::Kept KeepBackGun(std::uintptr_t player);
/// The body layer's motion: its id (slot << 8 | index), current frame and length.
struct BodyMotion {
    int id = 0xFFFF;
    float frame = 0.0f;
    float frames = 0.0f;
};
std::optional<BodyMotion> ReadBodyMotion(std::uintptr_t unit);

/// A computer-controlled player (ROADMAP E22: Josh's backup), added the way the Port stage adds its
/// Josh (re5::addr::kFnPlayerAdd): `character` (0 Chris, 1 Sheva, 2 Jill, 3 Wesker, 4 Josh ...)
/// in `costume`, in a free `slot` (0..3, slot 0 only for a trio seated elsewhere). The game fills the save's player entry and
/// game work's slot fields on the way: the caller keeps copies (SavePlayerArea) and puts them
/// back. 0 when refused or faulted. The class's archive must be loaded, else the game ends.
std::uintptr_t AddPlayer(int slot, int character, int costume);
/// The save's player entries, their items and the slots' extra blocks (save + slot data + 0x23300,
/// 0x1600 bytes), the area the add writes; empty without a save.
std::vector<std::uint8_t> SavePlayerArea();
bool RestorePlayerArea(const std::vector<std::uint8_t>& copy);
/// The player class the add creates for (character, costume): the class lookup by id (category 1).
std::string PlayerClassName(int character, int costume);

/// The boss Jill's SMG units on the player (E16 spike; re5::addr::kFnItemUnitCreate): a uWp76 unit
/// from sItem (its archive must be loaded, else the game ends), attached to `parent`'s `joint` with a
/// local offset and rotation as the boss attaches hers (the gun's owner at +0xFDC), fired from
/// `muzzle` along `dir` (a shot unit the gun owns; whether it hurts enemies is what the spike is
/// for), deleted the MT way (+4 &= ~0x2000, +0x30). 0 / false when refused or faulted.
std::uintptr_t CreateTwinGun();
bool AttachTwinGun(std::uintptr_t gun, std::uintptr_t parent, int joint, const float offset[3], const float euler[3]);
/// The player it hangs on is gone: it hangs on nobody (nothing of that player is touched), to be deleted next.
void DetachTwinGun(std::uintptr_t gun);
/// A real explosion (the user, 2026-12-06: "explosive should have explosions. Real ones"): the game's own hand grenade
/// (uWp06, re5::addr::kDtiWp06) made at `pos` with sItem's create, as the boss's guns are; not drawn, not lit, its four
/// blast attacks taken off (it hurts nobody: the mod deals the blast's damage). uWp06's archive must be loaded, else the
/// game ends. 0 when refused or faulted.
std::uintptr_t MakeBlastGrenade(const float pos[3]);
/// Its setup has given it its sound request (it plays its explosion's sound through its owner).
bool BlastGrenadeSoundReady(std::uintptr_t grenade);
/// Lights it at once: owned by `owner` (a player: the game plays the explosion's sound through a thrown grenade's
/// thrower; 0: none), its fuse at its end and live. Its next update hides it and plays the hand grenade's explosion where it
/// is (the look, the sound, the scorch); it deletes itself a few seconds later. False when it is not one (gone) or faulted.
bool SetOffBlastGrenade(std::uintptr_t grenade, std::uintptr_t owner);
/// It has gone off (its own byte, set by its flight update).
bool BlastGrenadeGoneOff(std::uintptr_t grenade);
/// It is still a hand grenade (its vtable and flight update; false once the game took it away).
bool BlastGrenadeThere(std::uintptr_t grenade);
bool FireTwinGun(std::uintptr_t gun, const float muzzle[3], const float dir[3]);
/// Where bone `bone` of `unit`'s model is in the world, the game's way (0x00B56650, which the
/// boss Jill's guns use for their muzzles: her bones 11 and 6, the hands); a bone the model lacks
/// gives the origin offset. False without the capability `jointPosition` or on a fault.
bool JointPosition(std::uintptr_t unit, int bone, float out[3]);
/// The unit's own world position, through the same game function with a negative id (its matrix at +0xA0):
/// an attached unit's (a gun in a hand) where it is drawn.
bool UnitWorldPosition(std::uintptr_t unit, float out[3]);
/// A point of the unit in its own space (`local`, engine units) in the world, through its matrix as above: the game's
/// function multiplies the offset by the matrix (row vectors, 0x00B5680A). A gun's barrel tip (Twin Fury, 2026-12-14).
bool UnitWorldPoint(std::uintptr_t unit, const float local[3], float out[3]);
/// The enemy's own hit check (re5::off::kVtableMayHurt) with a hit of `amount` on `region`, as the
/// game's ApplyDamage asks it: its answer (1: the hit takes health; its low byte), nothing when it faulted.
std::optional<std::uint32_t> EnemyMayHurt(std::uintptr_t enemy, int region, int amount);
bool DeleteUnit(std::uintptr_t unit);

/// Fixes of the game's own code for what Mercenaries mode 2 never met before the mod (in memory,
/// each behind its signature): Excella's finisher on a Majini (re5::addr::kDeadBombModeJump); the flamethrower in
/// the hands of Jill, Excella and Rebecca (re5::addr::kWp21HandLinkBodyCheck).
void ApplyCodeFixes();
bool PartySupported();
bool PartyMode(bool enabled);
void EndPartyMode();
/// Writes `size` code bytes at `address` when the bytes there are `expectedHex` ("75 0B"); false,
/// nothing written, when they differ.
bool WriteCode(std::uintptr_t address, const char* expectedHex, const unsigned char* bytes, std::size_t size);
/// Moves a unit: every copy of its position in the object (the first 16 KB: transform, previous
/// and movement positions) gets `pos`; writing +0x30 alone is undone by its movement. Returns
/// the copies written (0: not moved). Verified on the player (s304: stays, walks on the floor).
int WarpUnit(std::uintptr_t unit, const float pos[3]);
/// WarpUnit in two halves, for a unit moved every tick (a thrown body, the Uroboros Wesker Oomph workshop, 2026-12-10): the
/// offsets of its position's copies (none: not placed yet, or implausibly many), then `pos` written to them.
std::vector<std::size_t> PositionCopies(std::uintptr_t unit);
int WritePositionCopies(std::uintptr_t unit, const std::vector<std::size_t>& copies, const float pos[3]);

struct PlayerInfo {
    std::uintptr_t object = 0;
    int slot = -1;
    int number = -1;   // uPlayer+0x2D9C
    int control = -1;  // uPlayer+0x2DA8
    CharacterHp hp;
    std::string className;
};
struct PlayersSnapshot {
    int count = 0;
    std::array<PlayerInfo, 4> players{};
    int localSlot = -1;  // best guess, see LocalPlayerSlot()
};
PlayersSnapshot ReadPlayers();
/// The game's own IDirect3DDevice9 (its renderer's, re5_layout.h kRenderInstance), 0 before the game made it or without
/// Caps().renderDevice.
std::uintptr_t GameD3dDevice();
/// The player the mod plays for: the local one (the first human player, control 0), or on this
/// thread the unit an ActingPlayerScope names (M10 local co-op: the second player's turn).
std::uintptr_t LocalPlayer();
/// M10 local co-op: a human player's sPlayer slot (control 0; a split-screen match's player 1 is
/// slot 0, player 2 slot 1), -1 for any other unit; the human player in a slot, 0 when none.
int HumanPlayerSlot(std::uintptr_t unit);
std::uintptr_t HumanPlayerInSlot(int slot);
/// The mod's online run is in a match on this PC (mod.cpp InRogueOnlineMatch: every phase, map loads and preparations too),
/// set every tick (online_stage_engine_runtime.inc BindOnlineDeathPair) for hooks that act only in a run (give_guard.h). A
/// value older than 1.5 s reads as off.
void SetRogueOnlineMatch(bool on);
bool RogueOnlineMatch();
/// While alive, LocalPlayer() on this thread answers `unit` (0: no change).
class ActingPlayerScope {
public:
    explicit ActingPlayerScope(std::uintptr_t unit);
    ~ActingPlayerScope();
    ActingPlayerScope(const ActingPlayerScope&) = delete;
    ActingPlayerScope& operator=(const ActingPlayerScope&) = delete;

private:
    std::uintptr_t previous_ = 0;
};

struct EnemiesSnapshot {
    int listed = 0;
    int alive = 0;
};
EnemiesSnapshot ReadEnemies();
struct EnemyState {
    std::uintptr_t object = 0;
    int hp = 0;
    int max = 0;
};
/// Every listed uEnemy with its health (empty without the enemy list).
std::vector<EnemyState> ReadEnemyStates();

struct GameWork {
    std::uintptr_t object = 0;
    int mode = -1;
    int mercMode = -1;  // setup selection: 0 Solo, 1 online Duo, 2 split screen
    int stage = -1;
    float mercTimer = 0.0f;
    int mercScore = 0;
    int mercKills = 0;
};
std::optional<GameWork> ReadGameWork();
bool WriteMercTimer(float seconds);

// The game's own cHit::GetAttacker (thiscall). Only call on the game thread
// from inside a hit callback where the cHit is known to be live.
std::uintptr_t HitAttacker(std::uintptr_t hit);

/// Where a hit record (the one uEnemy::OnHit takes) lands on `unit`: its region byte (re5::off::kHitRegion) and that region's
/// part kind in the unit's part table (re5::off::kEnemyPartTable; kind re5::off::kPartKindHead is the Majini's head).
struct HitPart {
    int region = -1;  // -1: unreadable
    int kind = -1;    // -1: unreadable, or a part's own region (re5::off::kRegionPartsFrom and up)
};
HitPart ReadHitPart(std::uintptr_t unit, std::uintptr_t hit);

/// The player's Steam name as Steam gives it (UTF-8), through the game's own SteamFriends call (re5::addr::kFnSteamPersonaName);
/// empty when its bytes differ, Steam answers none or the call faults. Game or menu thread.
std::string SteamPersonaName();

/// The game's music alone at `scale` (0..1) of what it would be: the sound manager's BGM scale, and sSound's BGM master
/// set to match at once (re5_layout.h addr::kSoundManager). Clicks, buys, voices and the other sounds stay as they are.
/// False (nothing written) without Caps().musicVolume or the manager; a fault turns the capability off. Any thread.
bool SetMusicScale(float scale);
/// The Options music volume, 0..100 (the save's option block); -1 when it cannot be read.
int OptionsMusicVolume();
/// The Options effects volume, 0..100 (the save's option block: effects, voices, ambience and the menus' sounds); -1 unread.
int OptionsEffectsVolume();

/// The game's five sound kinds, each its own category in the sound manager (re5_layout.h addr::kFnSSoundSetSeMaster).
enum class SoundKind { Effects, Music, Ambience, Voices, Menu };
/// One kind at `scale` (0..1) of what Options gives it, as SetMusicScale does for the music (which it is for Music); sSound's
/// master for the kind set to match at once when `now` (a MOD SETTINGS step: heard before the next frame). False (nothing
/// written) without the kind's capability or the manager; a fault turns the capability off. Any thread.
bool SetSoundScale(SoundKind kind, float scale, bool now);

/// RE5's keyboard and mouse keys as its OPTIONS have them now (re5_layout.h addr::kFnSaveKeySlotGet): for each of its 40
/// actions, the mod's codes that press it: DirectInput scan codes (through the game's own scan code -> VK table, so every
/// key the game takes as it), 0x100 + the mouse's button for its left, right and middle (rm/key_binds.h kMouseMiddle). An
/// action with none: empty. False (nothing read) without Caps().gameKeys or the save. Any thread (aligned reads).
bool ReadGameKeys(std::array<std::vector<int>, 40>& out);
int AimInversion();

// Character id used by the core for a uPlayer subclass ("chris", "sheva", ...).
std::string CharacterIdForClass(const std::string& className);

}  // namespace rmre5::engine
