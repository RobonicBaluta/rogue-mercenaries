#pragma once

// Engine hooks. Detours translate raw engine calls into the plain structs
// below and forward them to a single HookSink owned by the mod layer.

#include <vector>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>

#include "online_survivors.h"

namespace rmre5 {

struct OutgoingHit {
    std::uintptr_t enemy = 0;
    std::uintptr_t attacker = 0;
    bool attackerIsPlayer = false;
    bool attackerIsLocal = false;
    int damage = 0;  // value the game is about to subtract
    int targetHp = 0;
    int targetMaxHp = 0;
    int region = -1;  // the hit's region and its part kind (engine::ReadHitPart; -1 unread): re5::off::kPartKindHead a head
    int part = -1;
};

struct OnlineEnemyHitBinding {
    std::uint64_t epoch = 0;
    std::uint64_t ticket = 0;
};

struct EnemyHitResult {
    std::uintptr_t enemy = 0;
    std::uintptr_t attacker = 0;
    bool attackerIsPlayer = false;
    bool attackerIsLocal = false;
    int hpBefore = 0;
    int hpAfter = 0;
    int maxHp = 0;
    int rawDamage = 0;     // damage before our multiplier (0 if SubHp not reached)
    int appliedDamage = 0; // damage passed to the game
    bool killed = false;
    int region = -1;  // as OutgoingHit's
    int part = -1;
    OnlineEnemyHitBinding onlineBinding{};
};

struct IncomingHit {
    std::uintptr_t player = 0;
    std::uintptr_t attacker = 0;  // the hit's maker (its record's, uCharacter +0x129C); 0 outside a hit
    int damage = 0;
    int hp = 0;
    int maxHp = 0;
};

struct IncomingDecision {
    double multiplier = 1.0;  // doubles, as the core's: the hook rounds amount x it exactly as the core's killing-blow check
    bool preventDeath = false;
    int leaveHp = 1;
    bool noReaction = false;  // the hit takes no reaction either (a transformation's "don't even flinch")
};

struct PlayerHitResult {
    std::uintptr_t player = 0;
    int rawDamage = 0;
    int appliedDamage = 0;
    int hpBefore = 0;
    int hpAfter = 0;
    int maxHp = 0;
    bool rescued = false;  // a cheat death caught it (its health lifted or the blow cut to its share)
};

class HookSink {
public:
    virtual ~HookSink() = default;
    // Game thread. Return the multiplier for a pending enemy HP subtraction.
    virtual float OutgoingMultiplier(const OutgoingHit& hit) = 0;
    // Capture the live spawn before the native hit can run, including on worker threads.
    virtual OnlineEnemyHitBinding BindOnlineEnemyHit(std::uintptr_t) { return {}; }
    // Any thread (the game's hit jobs), for an enemy at zero health about to take a hit: true when the mod counted it dead.
    // The mod's own damage (a skill, a burn) takes health outside a hit, so the game never marks that enemy dead, and a
    // later hit's damage puts an enemy at zero back to 1 health when it may not die then: the hook puts it back to zero.
    virtual bool CountedDeadAtZero(std::uintptr_t enemy) { (void)enemy; return false; }
    virtual void EnemyHitDone(const EnemyHitResult& result) = 0;
    virtual IncomingDecision Incoming(const IncomingHit& hit) = 0;
    virtual void PlayerHitDone(const PlayerHitResult& result) = 0;
    // Game thread, once per input poll (about once per frame).
    virtual void GameTick() = 0;
    // True while the overlay owns input; the game sees neutral input.
    virtual bool BlockGameInput() = 0;
    // True while the game must see no key or button, only the sticks and the mouse's movement (a
    // run's arena start, until its inventory is laid out). Nothing is latched: what is still held
    // when it ends reaches the game at once.
    virtual bool HoldGameButtons() { return false; }
    // With HoldGameButtons: the movement too (an XInput pad's left stick; the keyboard is all held already), the camera stick
    // and the mouse's movement staying (the pose at the stage clear, clear_pose.h). A DirectInput pad's axes stay: their
    // centre depends on its range.
    virtual bool HoldGameMoves() { return false; }
    // Game thread: the local player's health is about to rise by `amount` (a healing item);
    // returns the amount to apply.
    virtual int HealAmount(std::uintptr_t player, int amount) { (void)player; return amount; }
};

// The last raw input the game polled (before the overlay hides anything): DirectInput keyboard
// scancodes, DirectInput joystick buttons and the XInput gamepad's button bits.
/// Inputs the mod owns during a run (M8 specials): hidden from the game while held, so the
/// game's own action on them (the knife) does not happen too. A binding of several buttons held
/// together holds its first ones back for a moment: completed in time it is the mod's, else they
/// reach the game late. `joy` holds DirectInput joystick buttons, one bit per button number.
struct OwnedInput {
    int key = -1;                 // DirectInput keyboard scancode, -1 none
    unsigned short xinput = 0;    // XInput buttons held together
    unsigned joy = 0;             // DirectInput joystick buttons held together
    unsigned windowMs = 100;      // a combo's first buttons wait this long for the rest before the game has them
    unsigned short xinputLead = 0;  // the button the combo starts with (LB): its others without it are the game's at once
    unsigned joyLead = 0;           // the same on the DirectInput pad (combo_hold.h)
};
/// The bindings owned now (none: an empty list); set from the game thread. They are player 1's:
/// the keyboard, the DirectInput pad and the XInput pad of the primary user (SetPrimaryPadUser).
void SetOwnedInputs(const std::vector<OwnedInput>& inputs);
/// A key held now: a DirectInput scan code, or 0x100 + a mouse button (the KEYS tab's mouse keys, rm/key_binds.h).
bool RawKeyDown(int scancode);
bool RawJoyButton(int index);
bool RawJoySeen();  // the game has polled a DirectInput pad
/// The primary XInput user's buttons (player 1's pad; user 0 unless set).
unsigned short RawXInputButtons();
/// M10 local co-op: the XInput user whose pad is player 1's (0 by default, -1 none: the keyboard);
/// another user's buttons, whether it answered its last poll, and the button combos the mod owns
/// on that user's pad (another player's specials; XInput bits, each combo held together).
void SetPrimaryPadUser(int user);
int PrimaryPadUser();
unsigned short RawXInputButtonsOf(int user);
/// That user's left trigger (0..255) at its last poll.
unsigned char RawXInputLeftTriggerOf(int user);
/// ...and right trigger.
unsigned char RawXInputRightTriggerOf(int user);
bool XInputConnected(int user);
void SetOwnedPadInputs(int user, const std::vector<unsigned short>& combos);
/// The game's taunt on a DirectInput pad (both stick clicks; their button numbers in the game's config.ini [JOYPAD], one
/// bit per number; 0 unknown): an owned combo still waiting for its other buttons lets them through when these are all
/// down (combo_hold.h; XInput pads need nothing: their stick clicks are fixed bits).
void SetGameTauntJoy(unsigned buttons);
/// Split screen's CHARACTERS with both players at once (split_pick.h): player 2's pad (an XInput user; -1 none) reads as
/// idle to the game, so the menu's own input is player 1's; the mod still reads it (RawXInputButtonsOf and the stick).
/// Set again every menu frame: 0.3 s without it frees the pad.
void SetMenuMutedPad(int user);
/// That user's left stick at its last poll; false when it is not connected.
bool RawXInputLeftStickOf(int user, short* x, short* y);
/// ...and its right stick (the camera's while down online, drone_view_drive.inc).
bool RawXInputRightStickOf(int user, short* x, short* y);
/// The mouse's movement since the last call (DirectInput counts: right, down), as the game read it: its polled state and its
/// buffered records alike, before any hiding. The game thread (the drone view's turn).
void TakeMouseMotion(long* dx, long* dy);

/// Developer mode (M10 F0, local co-op research): a virtual XInput gamepad on `user` (0..3). While
/// `on`, XInputGetState and XInputGetCapabilities answer for that user with this state, connected
/// whatever the hardware, so a test can play a second player's pad.
struct VirtualPad {
    bool on = false;
    unsigned short buttons = 0;  // XINPUT_GAMEPAD_* bits
    unsigned char lt = 0, rt = 0;
    short lx = 0, ly = 0, rx = 0, ry = 0;
};
void SetVirtualPad(int user, const VirtualPad& pad);
VirtualPad GetVirtualPad(int user);
/// How often the game polled XInputGetState for `user` (0..3) since the start.
unsigned long XInputPolls(int user);
/// M10 local co-op: while on, a human player's death (the death camera that ends the match) is held
/// back as long as another human player has health left.
void SetCoopDeathHold(bool on);
// The exact owner and peer bound to a managed online arena. Zero clears it.
// With it, the trip's state (online_maps::TravelEndPasses): this PC hosts, a trip is armed (the next arena, an arena loading
// again, the way back to the menus), this PC asked its match's end.
void SetOnlineDeathPair(std::uintptr_t owner, int ownerSlot, std::uintptr_t peer, int peerSlot, bool host = false,
                        bool travelArmed = false, bool travelEnding = false);
/// The online pair the last tick set (SetOnlineDeathPair), as it is now: `listed` both its players still in the game's list
/// in their slots, `hidden` a fall hidden (one down, the other standing). online_maps::EndFallHold reads it as a trip ends.
struct OnlinePairNow {
    bool listed = false, hidden = false;
};
OnlinePairNow ReadOnlinePairNow();
/// The same pair kept one more tick after its match ended for a trip, every end message passing (`travelArmed`, `ending`).
void KeepOnlineDeathPair(bool travelArmed, bool travelEnding);
/// How many match end messages came from the partner's game (sender >= 0) and passed, since the start. A guest whose count
/// moved since its trip was armed has the host's end in hand: the match it leaves is ending (TickOnlineMapRematch).
std::uint32_t PartnerMatchEndsPassed();
/// How dead an online player is as this PC sees it (online_survivors.h DeathSigns), `hp` its health as just read. The death
/// hooks and the host's own fall check read it the same way.
online_survivors::DeathSigns OnlineDeathSigns(std::uintptr_t player, int hp);
/// The match's freeze on a fall taken off (the game sets it once and never lifts it itself).
void ReleaseFallFreeze();
/// Bits of the application's flags (re5::off::kAppFlags) off, under the application's lock as the game writes them.
void ClearAppFlags(std::uint32_t bits);
/// Developer: let the execution event through even while a co-op player stands (M10 fall tests).
void SetDeathEventPass(bool pass);
/// M10: the human players standing (hp above 0) as the game tick last saw them; a co-op player who
/// falls while one of them stands is not "dead" to the game's own checks (no split-screen freeze).
void SetCoopStanding(std::uintptr_t first, std::uintptr_t second);
/// A unique beside its base gun shows its own picture in the HUD (mod.cpp DriveBesideModels, research/beside.md): a unit's
/// record whose picture is another cut of the item picture sheet than its item's, with its top left at (x, y) (the size
/// stays the item's). The cockpit's ring draws it while the record is in the hands, the inventory grid in the record's cell.
struct BesidePicture {
    std::uintptr_t unit = 0, record = 0;
    std::uint32_t item = 0;  // the record's item (+4)
    int x = 0, y = 0;
    bool operator==(const BesidePicture& o) const {
        return unit == o.unit && record == o.record && item == o.item && x == o.x && y == o.y;
    }
};
/// Mod tick: every local player's records that draw a picture of their own now (empty: none; the hooks then do nothing).
void SetBesidePictures(std::vector<BesidePicture> pictures);
/// M10: the may-take-item check's partner lookup through the mod (on) or the game's own (off).
bool SetPickupPartnerPatch(bool on);
/// Wesker's L3+R3 starts his taunt (on) or the game's health-costing dash (off): re5_layout.h kWeskerDashCall.
bool SetWeskerTauntPatch(bool on);
/// M10: the match's game task (aGame), or 0.
std::uintptr_t GameTask();
/// M10: aGame's "off" byte of a player (-1 without the task).
int GamePlayerOff(int player);

void SetHookSink(HookSink* sink);

struct HookStatus {
    bool combat = false;
    bool input = false;
    bool xinput = false;
    bool d3d9 = false;
    unsigned long gameThreadId = 0;
    unsigned long long ticks = 0;
    unsigned long long enemyHits = 0;
    unsigned long long playerHits = 0;
    unsigned long long presents = 0;
};
const HookStatus& Status();

// Mercenaries countdown (applied inside the game's countdown update).
struct MercTimerView {
    std::uintptr_t object = 0;
    bool recent = false;  // updated within the last 500 ms (a match is running)
    float countdown = 0.0f;
    int state = -1;       // 0 running, 1 finished
};
void SetMercTimerFloor(float seconds);  // <= 0 disables the floor; > 0 also holds off the kill cap
void SetMercHudHidden(bool hidden);     // clock and score panels off screen
void SetMercHudCounter(int value);      // hidden HUD: 0..99 in the clock's big digits, < 0 none
bool MercCounterShows();                // hidden HUD: the game would draw that counter now (no pause, cutscene or Photo Mode)
void RequestMercMatchEnd();
void ClearMercMatchEnd();  // drop a pending request (a new match must not inherit it)
/// M10: the mod itself is ending the match now (a route's stage change, the run's end): the
/// match's end message then goes through even while a co-op player is down.
void SetCoopMatchEndWanted(bool wanted);
void SuppressMercAddTime(bool suppress);  // countdown bonuses ignored (a run holds the countdown)
void SkipMercIntro(bool skip);  // the match's intro (its camera shots, controls locked) ends at once
bool MercStartRunning();        // the Mercenaries start (main state 6) ran in the last 300 ms
bool MercIntroShotsPlaying();   // ... at one of its intro's shots (the run's skip did not end it)
int TakeTimeBonusPickups();               // time-bonus pickups collected since the last call
/// The oldest pickup's statue, its place and (opener) the uPlayer it opened for: online the host's PC breaks the guest's too.
bool TakeTimeBonusPosition(float pos[3], std::uintptr_t* openedUnit = nullptr, std::uintptr_t* opener = nullptr);
void SimulateTimeBonusPickup();           // developer: count one pickup
MercTimerView ReadMercTimer();
/// Developer: the in-match cockpit HUD objects the timer draw has seen (0 and 1 in a split screen).
std::uintptr_t CockpitObject(int index);
bool InstallMercHooks();

// Drives HookSink::GameTick from the game's main thread.
void TickGame(const char* source);

// Install* only create and queue hooks; the caller enables them with one
// MH_ApplyQueued() and calls MarkHooksInactive() if that fails.
bool InstallCombatHooks();
/// Developer: every call of the enemy hit check for `unit` (0: off) with a hit pending is logged
/// with what the check reads (block, flags, cooldowns) and its answer.
void SetHitProbe(std::uintptr_t unit);
/// Developer: queues the attach probe's hook (developer mode only). SetAttachProbe(parent) logs the
/// joint and parent changes of units attached to `parent` (0: off); false without the hook.
bool InstallAttachProbe();
bool SetAttachProbe(std::uintptr_t parent);
/// The run's boss (0: none): when its class's own "may this hit hurt" says no (Uroboros Wesker:
/// anything but his open core), the hit hurts anyway, the game's own damage then (2026-11-08).
void SetBossTakesGunfire(std::uintptr_t unit);
/// The boss's adds that are bosses themselves (Uroboros Mkono in Wesker's arena; at most 8): their own
/// full-health refill is lifted as the run's boss's is, so gunfire wears them down.
void SetBossAddUnits(const std::vector<std::uintptr_t>& units);
/// The share of a body hit Uroboros Wesker takes when his own check refused it (not his open core;
/// maps.json boss tuning "body_damage"; 1: all of it).
void SetBossBodyShare(float share);
/// The boss Jill in an armoured attack (boss_armor.h; 0: none): her hurt reactions (cEm84ActDmg...) are refused while it
/// lasts, whoever asks for them, so gunfire does not break it. The refusals since the last call.
void SetActionArmor(std::uintptr_t unit);
int TakeArmorRefusals();
/// The boss Jill who cannot be saved (0: none): every step of the story's rescue (boss_armor.h RescueStep: the device's
/// stagger that opens the prompt, being caught or pinned, the device torn off) is refused. The refusals since the last call.
void SetNoRescue(std::uintptr_t unit);
int TakeRescueRefusals();
/// An online arena's boss whose own death is refused (online_bosses.h RefusedDeath: Uroboros Aheri's cEm42ActDead; 0: none),
/// whoever asks for it. The refusals since the last call.
void SetDeathRefused(std::uintptr_t unit);
int TakeDeathRefusals();
/// A Nightmare's crew whose grabs never finish a player (EconomyConfig::Nightmare::Own::crew_finish false; Nightmare U-8's
/// Lickers): while on, a Licker's cEm32ActMountFinish (the kill at the end of its pounce) is started as its flinch cEm32ActDmgS,
/// which lets the player go. How many were turned so since the last call.
void SetCrewNoFinish(bool on);
int TakeCrewFinishesTurned();
/// Nightmare Jill's clone (jill_pair.h; 0: none). shrug: her reels (cEm83ActDmg...) refused unless AllowCloneHurt allows one
/// (an explosion, the mod's own flinch); noGrab: a player's grab of her refused; SetCloneArmor: every reel refused (an
/// armoured attack). The refusals since the last call: each a reel the mod turns into a roll (mod.cpp DriveJillClone).
void SetCloneRules(std::uintptr_t unit, bool shrug, bool noGrab);
void SetCloneArmor(bool on);
void AllowCloneHurt(unsigned ms);
struct CloneRefusals {
    int shrugged = 0, armoured = 0, grabs = 0;
};
CloneRefusals TakeCloneRefusals();
/// Her move the mod holds against her own brain (jillpair::Hold as an int; 0: none) for at most `ms` from now: her brain's
/// requests that would end it are refused (jillpair::HoldRefuses); the mod's own pass (engine::InModActionRequest). The mod
/// renews it each tick while it holds. The refusals since the last call.
void SetCloneHold(int hold, unsigned ms);
int TakeCloneHoldRefusals();
/// The two Jills of Nightmare Jill (0, 0: none): a hit on one by the other or by what she holds is dropped whole (no
/// damage, no reel). The hits dropped since the last call.
void SetJillPair(std::uintptr_t a, std::uintptr_t b);
int TakePairHitsDropped();
/// A hit's attacker is `unit`, attached to it (a gun in its hand) or a weapon or shot whose owner chain leads to it.
bool HitComesFrom(std::uintptr_t by, std::uintptr_t unit);
/// The run's boss while he has a phase left (0: none): no damage takes his last health point, so the
/// game's own death never marks him dead (its mark turns every later hit away); the mod puts him down.
void SetBossKeepsLastHealth(std::uintptr_t unit);
/// A champion his men still guard (The Executioner's Promise, 0: none): he takes no damage at all, from a hit or anything
/// else that goes through the game's SubHp (burns, the mod's own blows, an instant kill's full health). The refused damage
/// since the last call: how many times and how much.
void SetGuardedUnit(std::uintptr_t unit);
std::pair<int, int> TakeGuardedRefusals();
/// A champion with more health than the game's can hold (RunController::ChampionDamageScale; 0 or a scale of 1: none): every
/// damage to him through SubHp, a hit's or a burn's, is that share of itself (at least 1).
void SetToughUnit(std::uintptr_t unit, float scale);
/// A run's match is on: game overs a boss's own death asks for are dropped (the boss Jill's blow-away
/// death asks for the story's "partner died").
void SetRunMatchHooks(bool on);
/// The computer partner of this arena (0: none): an execution of that player does not start the
/// death camera that ends the match (2026-11-09: a chainsaw killed Josh's Sheva, game over). `which` 1: the second backup
/// partner (Two Joshes, 2026-12-23: Jill, called while Sheva is out), the same rules.
void SetPartnerUnit(std::uintptr_t unit, int which = 0);
/// Online (desk josh-online, Josh's Call for Backup on both PCs): that partner's hits leave her above the game's dying line
/// (re5::off::kPlayerDownAtHp), so she never falls on either machine. Off with no partner.
void SetPartnerStaysUp(bool on);
/// The local player's flamethrower (its uWp21 `unit`) fires `path`'s effect list at its nozzle in
/// place of its flame (and `companion`'s, when not empty, in place of the flame's second list),
/// whose hits go with it (the flame's hits are its particles'); unit 0 or an empty path: the game's
/// own flame (2026-11-11, the user: "flamethrower electric doesn't do what I said, it still does
/// flame").
/// `loops`: the look keeps going by itself as the game's flame does (it is started once a pull,
/// never again while firing); else it is started again every 0.3 s. `scale`: its size.
/// `seat` (M10 local co-op): the player whose flamethrower it is (0 in solo); each player's look is
/// its own.
void SetFlameStream(int seat, std::uintptr_t unit, const std::string& path, const std::string& companion = {}, bool loops = false,
                    float scale = 1.0f);
/// GetTickCount of that flamethrower's last fire with the look in place of its flame (0: none).
unsigned long FlameStreamFiredAt(int seat);
/// That look's flamethrower's stream id now (its +0x1C8C; 0 with no look set or no flamethrower): the silent id while a fire
/// with the look goes on, 0 once the game ended it, another the game's own stream (flame_streams.h).
std::uint32_t FlameStreamIdOf(int seat);
/// While `firing`, keeps the look going at the nozzle (started again every so often); else stops it.
void KeepFlameStreamLook(int seat, bool firing);
/// The flame's sound with an element's look in its place (adapter.json "flame_stream_sound", on by default).
void SetFlameStreamSound(bool on);
void MarkHooksInactive();
bool InstallInputHooks(void* realDirectInput8Create);
/// The overlay's Present and Reset: through a throwaway probe device, else through the game's own device once it is
/// made. `gameDeviceOnly` (a developer's flag file, d3d9_game_device.flag in the data folder): no probe, the game's device
/// straight away (the way a PC that refuses the probe goes).
bool InstallD3d9Hooks(bool gameDeviceOnly = false);
/// device_lost.cpp: the renderer's dynamic buffer locks (0x005ECE00, 0x005ED080) as the game's, but a device lost at the
/// lock hands the frame spare memory instead of the game's fatal error (device_lost.h). Queued with the other hooks.
bool InstallBufferLockHooks();
/// device_lost.cpp: the renderer's wait for the card (0x004559A0) as the game's, but it ends: a card that never answers
/// left the screen black for good (device_lost.h, WaitForCard). Queued with the other hooks.
bool InstallCardWaitHook();
/// model_guard.cpp: the game's model loader (0x0061F740), each model checked as it is done with it: parts that point past
/// the model's vertices are mended (model_guard.h). Queued with the other hooks.
bool InstallModelGuard();
/// The game's Present result as the game hears it (`device` an IDirect3DDevice9*): the same, but an out of memory a
/// device reset may cure as D3DERR_DEVICELOST (device_lost.h, PresentMemory); logged. The Reset result, for the log.
long AnswerDevicePresent(void* device, long hr);
void NoteDeviceReset(long hr);
/// A Reset's result `hr`: D3DERR_DEVICELOST (the game's fatal error) is tried again with `again` once the device may be reset,
/// for devicelost::kResetAgainMs at most; any other is handed back as it is.
long ResetWhileLost(void* device, long hr, const std::function<long()>& again);
/// A developer's check of that way back (present_oom_test.flag in the data folder, read at each match start): the next
/// `count` good Presents count as out of memory.
void ArmPresentOutOfMemoryTest(int count);
/// The physics system's shot pass (re5::addr::kFnPhysicsShotPass) skips a frame's shots when one names a gun that is gone
/// (shot_guard.h). Queued with the other hooks.
bool InstallShotPassGuard();
void RecordDirectInputCreate(const void* riid);

}  // namespace rmre5
