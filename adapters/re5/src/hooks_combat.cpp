#include <windows.h>

#include <MinHook.h>
#include <intrin.h>
#include <cstring>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <string>

#include "bingo_units.h"
#include "dev_audio.h"
#include "engine.h"
#include "flame_streams.h"
#include "hook_create.h"
#include "hooks.h"
#include "log.h"
#include "memory.h"
#include "re5_layout.h"
#include "late_hooks.h"
#include "launcher_pictures.h"
#include "boss_armor.h"
#include "jill_pair.h"
#include "give_guard.h"
#include "player_rescues.h"
#include "online_survivors.h"
#include "online_map_rematch.h"
#include "online_bosses.h"

namespace rmre5 {

namespace detail {
HookSink* g_sink = nullptr;
HookStatus g_status;
}  // namespace detail

using detail::g_sink;
using detail::g_status;

void SetHookSink(HookSink* sink) { g_sink = sink; }
void MarkHooksInactive() {
    g_status.combat = false;
    g_status.input = false;
    g_status.xinput = false;
    g_status.d3d9 = false;
}
const HookStatus& Status() { return g_status; }

namespace {

// The enemy hit currently being processed on this thread. OnHit -> ApplyDamage
// -> SubHp is a synchronous chain, so a thread-local stack ties the base
// SubHp call back to the hit (and attacker) that caused it.
struct HitScope {
    std::uintptr_t enemy = 0;
    std::uintptr_t attacker = 0;
    bool attackerIsPlayer = false;
    bool attackerIsLocal = false;
    int rawDamage = 0;
    int appliedDamage = 0;
    bool bodyHit = false;  // Uroboros Wesker: his own check refused it (not his open core), the mod let it through
    engine::HitPart part;  // where it landed (read before the game handles the record)
    HitScope* previous = nullptr;
};
thread_local HitScope* t_hit = nullptr;

using EnemyOnHitFn = void(__thiscall*)(std::uintptr_t self, std::uintptr_t hit);
using SubHpFn = void(__thiscall*)(std::uintptr_t self, std::int16_t amount);

EnemyOnHitFn g_origEnemyOnHit = nullptr;

// Developer probe of the enemy hit check (dev "hitprobe <class>").
using HitCheckFn = std::uint32_t(__thiscall*)(std::uintptr_t self, std::uintptr_t part);
HitCheckFn g_origHitCheck = nullptr;
std::atomic<std::uintptr_t> g_hitProbe{0};

// Uroboros Wesker as a run's boss: his own check lets only his open core be hurt (the story opens
// it with the partner's help); in a run every hit of his body hurts too. His own check still runs
// first, so his gauges drain and he staggers and opens his core as he would.
using MayHurtFn = std::uint32_t(__thiscall*)(std::uintptr_t self, std::uint32_t region, std::uint32_t amount);
MayHurtFn g_origEm82MayHurt = nullptr;
std::atomic<std::uintptr_t> g_gunfireBoss{0};
std::atomic<int> g_gunfireLogged{0};
// The share of a body hit Uroboros Wesker takes (maps.json boss tuning "body_damage"; 1: all of it).
std::atomic<float> g_bossBodyShare{1.0f};
// A boss's adds that are bosses themselves (Uroboros Mkono called in by Wesker): their own refills
// are lifted as the run's boss's are (SetBossAddUnits).
constexpr int kBossAddSlots = 8;
std::atomic<std::uintptr_t> g_bossAdds[kBossAddSlots] = {};
// One of the boss's adds that is a boss itself (not the arena's boss): a hit never takes its last
// health, so the game never starts its own death (the Uroboros' is a cinematic with the story's calls).
bool IsBossAddUnit(std::uintptr_t self) {
    if (self == 0 || self == g_gunfireBoss.load(std::memory_order_relaxed)) return false;
    for (const auto& a : g_bossAdds) {
        if (a.load(std::memory_order_relaxed) == self) return true;
    }
    return false;
}
// The run's boss while he has a phase left (SetBossKeepsLastHealth; 0: none): his health never
// reaches 0. At 0 the game's own enemy death (0x00963660) runs and marks him dead, +0x18DC bit 0x80,
// which the enemy hit check (0x009E0700) turns every later hit away by: Uroboros Wesker's second form
// took nothing, the user's fights 2026-11-22 ("takes no damage, tried rockers, tried ak in normal,
// chest core, back core, nothing"; dev watch: flags 22190000 to 22190080 at the killing hit). At 1
// the mod puts him down (mod.cpp DetectEnemyDeaths: a boss counts dead at 1).
std::atomic<std::uintptr_t> g_lastHealthBoss{0};
// A champion his men still guard (SetGuardedUnit; 0: none): the game's SubHp is not called for him, so his health never
// moves and the game's damage application (0x009DEA50, after SubHp) never sees him at 0. The Executioner (uEm20, vtable
// 0x00F748A8) keeps uCharacter's SubHp (+0x114 = 0x0084F7C0), the function hooked here (verified in the unpacked image).
std::atomic<std::uintptr_t> g_guardedUnit{0};
std::atomic<int> g_guardedRefused{0};
std::atomic<int> g_guardedRefusedDamage{0};
// A champion with more health than the game's can hold (SetToughUnit): his damage times g_toughScale.
std::atomic<std::uintptr_t> g_toughUnit{0};
std::atomic<float> g_toughScale{1.0f};
bool KeepsLastHealth(std::uintptr_t self) {
    return self != 0 && (self == g_lastHealthBoss.load(std::memory_order_relaxed) || IsBossAddUnit(self));
}
bool IsRunBoss(std::uintptr_t self) {
    if (self == 0) return false;
    if (self == g_gunfireBoss.load(std::memory_order_relaxed)) return true;
    for (const auto& a : g_bossAdds) {
        if (a.load(std::memory_order_relaxed) == self) return true;
    }
    return false;
}

std::uint32_t __fastcall Em82MayHurtDetour(std::uintptr_t self, void*, std::uint32_t region, std::uint32_t amount) {
    const std::uint32_t own = g_origEm82MayHurt(self, region, amount);
    if ((own & 0xFFu) != 0 || self == 0 || self != g_gunfireBoss.load(std::memory_order_relaxed)) return own;
    if (g_gunfireLogged.fetch_add(1) < 3) {
        RM_LOGI("boss: %s takes a hit its own check refused (region %u)", engine::ClassName(self).c_str(), region & 0xFFFFu);
    }
    if (t_hit != nullptr && t_hit->enemy == self) t_hit->bodyHit = true;  // its damage is scaled where it is taken
    return 1;
}

// Uroboros Wesker's form switch (re5_layout.h addr::kFnEm82SetPose: thiscall (pose, apply), ret 8): with
// apply 1 and pose 1 it takes the story's giant lava model and turns off his hit shapes 3 to 5 (the
// finale the story's rockets end). His own actions call it so (0x00922060, 0x00922A50 StageChange's
// step, 0x00929B4A). For a run's boss it only ever sets his pose byte: the second form's moves on his
// own body. (Nothing hurting him in that form, 2026-11-22, was the dead mark: g_lastHealthBoss.)
using Em82SetPoseFn = void(__thiscall*)(std::uintptr_t self, int pose, int apply);
Em82SetPoseFn g_origEm82SetPose = nullptr;
std::atomic<int> g_em82PoseLogged{0};

// Uroboros Mkono (uEm41) as a run's boss: its update (0x008B6040) runs the Uroboros' (0x008AE2B0)
// and then sets its health back to its maximum (vtable +0x10C, the same call its grab kills the
// player with), so gunfire never wears it down (2026-11-08: 15000 -> 14920, then 15000 again; its
// end in the story is the flamethrower room's). The run's boss runs the update without that.
using UpdateFn = void(__fastcall*)(std::uintptr_t self, void* edx);
UpdateFn g_origEm41Update = nullptr;
std::atomic<int> g_em41Logged{0};

// The Uroboros goes under the floor and comes up nearer the players when they are out of its sight
// in other rooms (its brain's own way past doors, the user's "maybe make that he can open doors"). The
// check wants both players in those rooms; a run has one, and the second's room stays -1, so it could
// never pass. For the run's boss the second player counts as standing with the first.
using Em40CanDiveFn = std::uint32_t(__fastcall*)(std::uintptr_t self, void* edx);
Em40CanDiveFn g_origEm40CanDive = nullptr;
std::uint32_t __fastcall Em40CanDiveDetour(std::uintptr_t self, void* edx) {
    if (self == 0 || self != g_gunfireBoss.load(std::memory_order_relaxed)) return g_origEm40CanDive(self, edx);
    auto* second = reinterpret_cast<std::int32_t*>(self + re5::off::kEm40RoomPlayer2);
    const std::int32_t own = *second;
    if (own < 0) *second = *reinterpret_cast<std::int32_t*>(self + re5::off::kEm40RoomPlayer1);
    const std::uint32_t answer = g_origEm40CanDive(self, edx);
    *second = own;
    return answer;
}

// A Bui Kichwa (uEm0b) killed while it leaps at a player dies through cEm0bActDieCatchBomb, whose start puts the player it
// was after in action 0x83, the let-go stagger of its hold, held or not (the user, 2026-12-14: "The spider enemy staggers the
// player on kill, that's wrong"). Its target is kept from it unless the player is in a Bui Kichwa's hold (cEm0b..._PL) of
// this one (or of one not found): then it lets go as the game does. The rest of its death (motion, burst, flags) is the game's.
using ActionStartFn = void(__fastcall*)(std::uintptr_t self, void* edx);
ActionStartFn g_origEm0bDieCatchBomb = nullptr;
std::atomic<int> g_em0bLetGoLogged{0};
void __fastcall Em0bDieCatchBombDetour(std::uintptr_t self, void* edx) {
    const auto unit = ReadOr<std::uintptr_t>(self + 8, 0);  // the action's owner (its base start copies it to +0x1C)
    const auto target = unit ? ReadOr<std::uintptr_t>(unit + re5::off::kEnemyTarget, 0) : 0;
    if (!target) return g_origEm0bDieCatchBomb(self, edx);
    const auto hold = ReadOr<std::uintptr_t>(target + re5::off::kPlayerAction, 0);
    const std::string name = hold ? engine::ClassName(hold) : std::string();
    const bool em0bHold = name.rfind("cEm0b", 0) == 0 && name.size() > 3 && name.compare(name.size() - 3, 3, "_PL") == 0;
    const auto grabber = em0bHold ? ReadOr<std::uintptr_t>(hold + re5::off::kEm0bHoldGrabber, 0) : 0;
    // Held by this one (or by one the hold does not name): the game's let-go frees them.
    if (em0bHold && (grabber == 0 || grabber == unit)) {
        if (g_em0bLetGoLogged.fetch_add(1) < 10) RM_LOGI("spider: a Bui Kichwa died holding a player (%s): it lets go", name.c_str());
        return g_origEm0bDieCatchBomb(self, edx);
    }
    auto* slot = reinterpret_cast<std::uintptr_t*>(unit + re5::off::kEnemyTarget);
    *slot = 0;
    g_origEm0bDieCatchBomb(self, edx);
    if (*slot == 0) *slot = target;
    if (g_em0bLetGoLogged.fetch_add(1) < 10) {
        RM_LOGI("spider: a Bui Kichwa died mid-leap at a player it did not hold (the player was in %s): no let-go stagger",
                name.empty() ? "no action" : name.c_str());
    }
}

// A player's execution (0x0076D9F0) starts the death camera that ends in the game over. In the campaign
// it filters by player; in Mercenaries it runs for anyone, so a chainsaw on a computer partner ended
// the run with the player unhurt (the user, 2026-11-09). Health at zero by itself never came this way:
// she just lies there and the match goes on (E22). -1 is the game's own pick of the first one down.
using DeathEventFn = void(__fastcall*)(std::uintptr_t self, void* edx, int player);
DeathEventFn g_origDeathEvent = nullptr;
std::atomic<std::uintptr_t> g_partnerUnit{0};
std::atomic<std::uintptr_t> g_partnerUnit2{0};  // SetPartnerUnit(unit, 1): the second backup partner (Two Joshes, 2026-12-23: Jill)
// Either backup partner the mod added (SetPartnerUnit).
bool BackupPartnerUnit(std::uintptr_t self) {
    return self != 0 && (self == g_partnerUnit.load(std::memory_order_relaxed) || self == g_partnerUnit2.load(std::memory_order_relaxed));
}
std::atomic<bool> g_partnerStaysUp{false};  // SetPartnerStaysUp: online, PlayerSubHpDetour keeps her above the dying line
std::atomic<int> g_partnerDeathLogged{0};
std::atomic<bool> g_coopDeathHold{false};  // SetCoopDeathHold
std::atomic<bool> g_coopEndWanted{false};  // SetCoopMatchEndWanted
std::atomic<bool> g_deathEventPass{false};  // SetDeathEventPass (developer)

bool MarkedDead(std::uintptr_t player, int hp);

std::atomic<std::uintptr_t> g_onlineDeathOwner{0}, g_onlineDeathPeer{0};
std::atomic<int> g_onlineDeathOwnerSlot{-1}, g_onlineDeathPeerSlot{-1};
std::atomic<ULONGLONG> g_onlineDeathSeen{0};
std::atomic<bool> g_onlineReplayEnding{false};  // this PC asked its map travel's end (SetOnlineDeathPair)
std::atomic<bool> g_onlineTravelArmed{false}, g_onlineTravelHost{false};
std::atomic<std::uint32_t> g_partnerEndsPassed{0};  // the partner's end messages passed (PartnerMatchEndsPassed)
}  // namespace
online_survivors::DeathSigns OnlineDeathSigns(std::uintptr_t player, int hp) {
    online_survivors::DeathSigns s;
    s.hp = hp;
    s.mark = (ReadOr<std::uint32_t>(player + re5::off::kPlayerActionFlags, 0) & re5::off::kPlayerDeathMark) != 0;
    s.inDeath = (ReadOr<std::uint32_t>(player + re5::off::kPlayerDeathFlags2, 0) & re5::off::kPlayerDeathMark) != 0;
    // The action's name is only read when it decides (every frame, several checks).
    if (hp <= 0 && !s.mark) {
        const std::string action = engine::CurrentActionName(player);
        s.dieAction = action.rfind("cPlAction_pl_act_die", 0) == 0;
        s.killAction = !action.empty() && action.rfind("cPlAction_", 0) != 0;
    }
    return s;
}
namespace {
struct OnlineDeathPair {
    std::uintptr_t owner = 0, peer = 0;
    online_survivors::DeathPair sides;
    bool Survivor() const { return sides.Survivor(); }
    bool OwnerStands() const { return sides.owner.Standing(); }
    std::uintptr_t Fallen() const { return sides.OwnerFell() ? owner : sides.PeerFell() ? peer : 0; }
};
// `anyAge`: also a pair not set again within 1.5 s (ReadOnlinePairNow: mod.cpp clears it on every tick it is not held, so a
// pair still set is the last tick's, however long that tick ago was).
OnlineDeathPair ReadOnlineDeathPair(bool anyAge = false) {
    OnlineDeathPair pair;
    pair.owner = g_onlineDeathOwner.load();
    pair.peer = g_onlineDeathPeer.load();
    if (!pair.owner || !pair.peer || pair.owner == pair.peer || (!anyAge && GetTickCount64() - g_onlineDeathSeen.load() > 1500))
        return pair;
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kSPlayerInstance, 0);
    if (!manager) return pair;
    const auto read = [&](int slot, int control, std::uintptr_t actor, online_survivors::DeathSigns& signs) {
        if (slot < 0 || slot >= 4 || ReadOr<std::uintptr_t>(manager + re5::off::kSPlayerList + slot * 4, 0) != actor ||
            ReadOr<int>(actor + re5::off::kPlayerControl, -1) != control) return false;
        const auto hp = engine::ReadHp(actor);
        if (!hp || hp->max <= 0) return false;
        signs = OnlineDeathSigns(actor, hp->hp);
        return true;
    };
    pair.sides.valid = read(g_onlineDeathOwnerSlot.load(), 0, pair.owner, pair.sides.owner) &&
                       read(g_onlineDeathPeerSlot.load(), 2, pair.peer, pair.sides.peer);
    // A kill under way on the partner's copy (U-8's), said once each.
    static std::atomic<bool> killTold{false};
    const bool kill = pair.sides.PeerFell() && pair.sides.peer.BeingKilled();
    if (kill && !killTold.exchange(true)) {
        static std::atomic<int> logged{0};
        if (logged.fetch_add(1) < 12)
            RM_LOGI("co-op: online: the partner is in a scripted kill (%s, health %d here): this player fights on, not frozen",
                    engine::CurrentActionName(pair.peer).c_str(), pair.sides.peer.hp);
    } else if (!kill && pair.sides.valid) {
        killTold = false;
    }
    return pair;
}

// The two online players for the death event (online_survivors::HeldExecution), read as ReadOnlineDeathPair reads them.
bool ReadOnlineExecutionSides(online_survivors::ExecutionSide& owner, online_survivors::ExecutionSide& peer) {
    const auto ownerUnit = g_onlineDeathOwner.load(), peerUnit = g_onlineDeathPeer.load();
    if (!ownerUnit || !peerUnit || ownerUnit == peerUnit || GetTickCount64() - g_onlineDeathSeen.load() > 1500) return false;
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kSPlayerInstance, 0);
    if (!manager) return false;
    const auto read = [&](int slot, int control, std::uintptr_t actor, online_survivors::ExecutionSide& side) {
        if (slot < 0 || slot >= 4 || ReadOr<std::uintptr_t>(manager + re5::off::kSPlayerList + slot * 4, 0) != actor ||
            ReadOr<int>(actor + re5::off::kPlayerControl, -1) != control) return false;
        const auto hp = engine::ReadHp(actor);
        if (!hp || hp->max <= 0) return false;
        side.present = true;
        side.number = ReadOr<std::uint8_t>(actor + re5::off::kPlayerNumber, 0xFF);
        side.hp = hp->hp;
        side.marked = (ReadOr<std::uint32_t>(actor + re5::off::kPlayerActionFlags, 0) & re5::off::kPlayerDeathMark) != 0;
        return true;
    };
    return read(g_onlineDeathOwnerSlot.load(), 0, ownerUnit, owner) && read(g_onlineDeathPeerSlot.load(), 2, peerUnit, peer);
}

// The match's players as the fall checks see them (player_rescues.h's PlayerSeen).
std::vector<PlayerSeen> SeenPlayers() {
    std::vector<PlayerSeen> seen;
    for (const auto& p : engine::ReadPlayers().players) {
        if (p.object) seen.push_back(PlayerSeen{p.control, MarkedDead(p.object, p.hp.hp)});
    }
    return seen;
}

// Human players with health left (M10: a co-op match goes on while one stands).
int StandingHumans() {
    if (g_onlineDeathOwner.load()) {
        const auto pair = ReadOnlineDeathPair();
        return pair.Survivor() ? 1 : 0;
    }
    return rmre5::StandingHumans(SeenPlayers());
}

// The application's request (thiscall (flags), re5::addr::kFnAppRequest): every way the game ends a
// match on a player's death asks for the game over with kAppGameOver (twelve callers, 2026-11-17: the
// death camera is only one of them). In a co-op run it is dropped while a human player stands, until
// a route-selected stage transition deliberately ends the match.
using AppRequestFn = void(__fastcall*)(std::uintptr_t app, void* edx, std::uint32_t flags);
AppRequestFn g_origAppRequest = nullptr;
constexpr std::uint32_t kAppGameOver = 0x08000000;

// The match's game-over check (re5::addr::kFnGameOverCheck) reads the game over flag each frame; in
// a co-op run it finds it cleared while a human player stands, whoever set it. When a stage is queued,
// let that flow reach the game-over screen so autopilot can answer "No" and continue the run.
//
// It also freezes a split-screen match (game work +0x58 not 1) the moment any player is dead: it
// loops over sPlayer's four players (0x007E6220, valid 0x007E6340, dead 0x00B6B380) and asks the
// application for 0x20000000 (0x00726120) and for 0x400000 in its request word 1 (0x00726170:
// +0x1043C + 4) - every player's input stops and the HUD goes (the sBioPad lock bytes +0x600,
// +0x678, +0x6E0 follow it). It lifts them (0x0031A020, 0x0031A062) only once no player is still in
// the death sequence (0x00B6B330); a co-op run keeps the fallen one there, so the other player was
// frozen for good (2026-11-21, the user: "if any of the playes dire, be it first or seconds player,
// the other player's hud weapons and movement are disabled, basically is a softlock"; found live
// with a virtual player 2: app flags 0x00020000 -> 0x20020000 and +0x1043C/+0x10440 0x400000 at
// the fall, player 1 still at the same spot with W held). While one player is down, one stands and
// the mod is not ending the match itself, the check is not run and the freeze is taken back. The
// fallen unit can be an AI backup: a player controlled by the game can also trigger this split-screen
// freeze, even with both human seats still alive.
using GameOverCheckFn = std::uint32_t(__fastcall*)(std::uintptr_t self, void* edx);
GameOverCheckFn g_origGameOverCheck = nullptr;
using LockFn = void(__stdcall*)(void* cs);
constexpr std::uint32_t kAppCoopFreeze = 0x20000000;   // app flags: the split screen's fall freeze
constexpr std::size_t kAppRequestWord1 = 0x10440;      // the request words (+0x1043C + 4 x index)
constexpr std::uint32_t kAppInputLock = 0x00400000;    // request word 1: no player input

bool AnyPlayerDown();
bool CoopFallWithSurvivor();

// `change` made to the application's words under its lock, as the game writes them.
template <typename Change>
void UnderAppLock(std::uintptr_t app, Change change) {
    const bool threaded = ReadOr<std::uint8_t>(app + re5::off::kAppThreadedFlag, 0) != 0 ||
                          ReadOr<std::uint8_t>(re5::addr::kAppForceLock, 0) != 0;
    const auto enter = ReadOr<std::uintptr_t>(re5::addr::kImportEnterCriticalSection, 0);
    const auto leave = ReadOr<std::uintptr_t>(re5::addr::kImportLeaveCriticalSection, 0);
    void* cs = reinterpret_cast<void*>(app + re5::off::kAppLock);
    if (threaded && enter && leave) reinterpret_cast<LockFn>(enter)(cs);
    change();
    if (threaded && enter && leave) reinterpret_cast<LockFn>(leave)(cs);
}

// The freeze bits off.
void ReleaseCoopFreeze() {
    const auto app = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
    if (!app) return;
    const std::uint32_t flags = ReadOr<std::uint32_t>(app + re5::off::kAppFlags, 0);
    const std::uint32_t word = ReadOr<std::uint32_t>(app + kAppRequestWord1, 0);
    if ((flags & (kAppCoopFreeze | kAppGameOver)) == 0 && (word & kAppInputLock) == 0) return;
    UnderAppLock(app, [app] {
        SafeStore<std::uint32_t>(app + re5::off::kAppFlags, ReadOr<std::uint32_t>(app + re5::off::kAppFlags, 0) & ~(kAppCoopFreeze | kAppGameOver));
        SafeStore<std::uint32_t>(app + kAppRequestWord1, ReadOr<std::uint32_t>(app + kAppRequestWord1, 0) & ~kAppInputLock);
    });
    static std::atomic<int> logged{0};
    if (logged.fetch_add(1) < 8) {
        RM_LOGI("co-op: the game's freeze on a fall taken back (flags %08X, request word %08X): the living human player(s) fight on", flags,
                word);
    }
}

}  // namespace
void ReleaseFallFreeze() { ReleaseCoopFreeze(); }
void ClearAppFlags(std::uint32_t bits) {
    const auto app = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
    if (!app) return;
    UnderAppLock(app, [app, bits] {
        SafeStore<std::uint32_t>(app + re5::off::kAppFlags, ReadOr<std::uint32_t>(app + re5::off::kAppFlags, 0) & ~bits);
    });
}
namespace {

// uPlayer's "dead or frozen" and "in the death sequence" checks (re5::addr::kFnPlayerDeadOrFrozen,
// kFnPlayerInDeath). In a split-screen match the game freezes everyone as soon as one player is dead
// by them (the game-over check, the UI's 0x009E16A0, and more). While a co-op player who fell has a
// partner standing (as the game tick last saw it: SetCoopStanding) and the mod is not ending the
// match, the fallen one is neither to them: the other fights on. The fallen one still lies there (its
// execution event stays blocked) until the next arena; once the last one falls the checks answer
// as the game's own, and its game over ends the run.
using PlayerCheckFn = bool(__fastcall*)(std::uintptr_t self, void* edx);
PlayerCheckFn g_origDeadOrFrozen = nullptr;
PlayerCheckFn g_origInDeath = nullptr;
std::atomic<std::uintptr_t> g_standing[2];

bool HiddenFall(std::uintptr_t self) {
    if (!g_coopDeathHold.load(std::memory_order_relaxed) || g_coopEndWanted.load(std::memory_order_relaxed) || !self) return false;
    if (const auto owner = g_onlineDeathOwner.load()) {
        if (self != owner && self != g_onlineDeathPeer.load()) return false;
        return ReadOnlineDeathPair().Fallen() == self;
    }
    const std::uintptr_t a = g_standing[0].load(std::memory_order_relaxed);
    const std::uintptr_t b = g_standing[1].load(std::memory_order_relaxed);
    const bool partner = (a != 0 && a != self) || (b != 0 && b != self);
    if (!partner || ReadOr<std::int32_t>(self + re5::off::kPlayerControl, -1) != 0) return false;
    const auto hp = engine::ReadHp(self);
    if (!hp || !MarkedDead(self, hp->hp)) return false;
    // A partner standing as of the last tick must still stand now (both may fall in one frame).
    const std::uintptr_t other = a != 0 && a != self ? a : b;
    const auto otherHp = engine::ReadHp(other);
    return otherHp && !MarkedDead(other, otherHp->hp);
}

// A run's match is on (mod.cpp, as autopilot::SetRunMatch): the boss Jill's blow-away death asks for
// no game over then, nor a computer partner's fall (ComputerPartnerFall).
std::atomic<bool> g_runMatchHooks{false};

// uPlayer +0x2DA8 (re5::off::kPlayerControl): 0 a player at this machine, 1 the computer (Josh's backup, a stage's own
// partner: adapter.log "control 1"), 2 an online player (ReadOnlineDeathPair's peer). kControlComputer: player_rescues.h.

// A player at this machine with health and without the death mark.
bool HumanStands(std::uintptr_t self) {
    if (!self || ReadOr<std::int32_t>(self + re5::off::kPlayerControl, -1) != 0) return false;
    const auto hp = engine::ReadHp(self);
    return hp && !MarkedDead(self, hp->hp);
}

// A computer partner's fall in a run (Josh's backup, a stage's own partner): the game sets that partner's own "partner
// died" game over once the fall has played out, as in the story (2026-12-02, a tester's 0.3.3a log: the backup Sheva
// executed at 01:16:04, "partner: executed; the match goes on", then the match ended at 01:16:12 and the run was lost; the
// user: "sheva from Josh died and it was game over"). In a run the human player fights on while one stands. Outside the
// campaign the game also takes the HUD, the pickups and the inventory from a player whose partner is dead (the cockpit's,
// the inventory grid's, the may-take-item and may-act checks below; the user's run 2026-12-02 08:07: "my hp bar and normal
// HUD was gone and I couldn't pick up anything from the floor, but I could finish"): those checks do not see this fall.
// Josh's backup partner online (desk josh-online): down for good past PlayerSubHpDetour's cap (an execution's kill) while a
// player at this machine stands. Online the run-match checks are off (no solo run there), and on the guest's PC her copy is
// the network's (control 2), which they never take for a computer partner: this is hers on both PCs.
bool OnlineBackupFell(std::uintptr_t self) {
    if (!self || !g_partnerStaysUp.load(std::memory_order_relaxed) || !BackupPartnerUnit(self)) return false;
    const auto hp = engine::ReadHp(self);
    if (!hp || !MarkedDead(self, hp->hp)) return false;
    for (const auto& p : engine::ReadPlayers().players) {
        if (p.object && p.object != self && p.control == 0 && !MarkedDead(p.object, p.hp.hp)) return true;
    }
    return false;
}
bool OnlineBackupFell() {
    if (!g_partnerStaysUp.load(std::memory_order_relaxed)) return false;
    return OnlineBackupFell(g_partnerUnit.load(std::memory_order_relaxed)) || OnlineBackupFell(g_partnerUnit2.load(std::memory_order_relaxed));
}

bool ComputerPartnerFall(std::uintptr_t self) {
    if (OnlineBackupFell(self)) {
        static std::atomic<int> logged{0};
        if (logged.fetch_add(1) < 2) RM_LOGI("partner: online, Josh's backup partner %08X is down; the match goes on", static_cast<unsigned>(self));
        return true;
    }
    if (!self || !g_runMatchHooks.load(std::memory_order_relaxed)) return false;
    if (ReadOr<std::int32_t>(self + re5::off::kPlayerControl, -1) != kControlComputer) return false;
    const auto hp = engine::ReadHp(self);
    if (!hp || !MarkedDead(self, hp->hp)) return false;
    bool listed = false;
    bool standing = false;
    for (const auto& p : engine::ReadPlayers().players) {
        if (!p.object) continue;
        if (p.object == self) listed = true;
        else if (p.control == 0 && !MarkedDead(p.object, p.hp.hp)) standing = true;
    }
    return listed && standing;
}

// Some computer partner is down in a run's match while a player at this machine stands, and the mod is not ending the
// match: the game's freeze on a fall (the game-over check) and its input lock (the UI at 0x009E16A0 asks for it every
// frame while any player is dead, outside the campaign) are not wanted.
bool ComputerPartnerDown() {
    if (!g_runMatchHooks.load(std::memory_order_relaxed) || g_coopEndWanted.load(std::memory_order_relaxed)) return false;
    return rmre5::ComputerPartnerDown(SeenPlayers());
}

// The computer player a death event names (its player number; -1, the game's own pick: one at zero health) in a run's
// match while a player at this machine stands, else 0. Josh's backup has its own check (g_partnerUnit); this one is for
// any other, a stage's own partner (the Port stage's Josh, slot 2).
std::uintptr_t ComputerPlayerExecuted(int player) {
    if (!g_runMatchHooks.load(std::memory_order_relaxed)) return 0;
    std::uintptr_t named = 0;
    bool standing = false;
    for (const auto& p : engine::ReadPlayers().players) {
        if (!p.object) continue;
        if (p.control == 0 && !MarkedDead(p.object, p.hp.hp)) standing = true;
        if (p.control == kControlComputer && (p.number == player || (player == -1 && p.hp.hp <= 0))) named = p.object;
    }
    return standing ? named : 0;
}

bool __fastcall DeadOrFrozenDetour(std::uintptr_t self, void* edx) {
    if (HiddenFall(self)) return false;
    return g_origDeadOrFrozen(self, edx);
}

bool __fastcall InDeathDetour(std::uintptr_t self, void* edx) {
    if (HiddenFall(self)) return false;
    return g_origInDeath(self, edx);
}

// The cockpit's weapon rings check (re5::addr::kFnCockpitRingsCheck). In a split-screen match it
// also wants the cockpit's partner alive, so a co-op fall took the weapon rings from the player
// still standing too (2026-11-21, the user: "you need to fix the ring and inventory"). While that
// partner is a hidden fall and the cockpit's own player stands, the check runs without the partner:
// its field is null for the call (the game's own helpers take a null partner as none) and put back
// right after, so the partner's ring still shows, dimmed. The same for a computer partner's fall in a
// run (ComputerPartnerFall: the cockpit's partner is its player's partner link, 0x009ED920).
using CockpitCheckFn = void(__fastcall*)(std::uintptr_t cockpit, void* edx);
CockpitCheckFn g_origCockpitRings = nullptr;

void __fastcall CockpitRingsDetour(std::uintptr_t cockpit, void* edx) {
    const std::uintptr_t partner = ReadOr<std::uintptr_t>(cockpit + re5::addr::kCockpitPartner, 0);
    const std::uintptr_t player = ReadOr<std::uintptr_t>(cockpit + re5::addr::kCockpitPlayer, 0);
    const bool pair = partner != 0 && player != 0 && partner != player;
    const bool coop = pair && HiddenFall(partner) && !HiddenFall(player);
    const bool computer = pair && !coop && HumanStands(player) && ComputerPartnerFall(partner);
    if (!coop && !computer) {
        g_origCockpitRings(cockpit, edx);
        return;
    }
    static std::atomic<int> logged{0};
    static std::atomic<int> loggedPartner{0};
    if (computer) {
        if (loggedPartner.fetch_add(1) < 2) {
            RM_LOGI("partner: cockpit %08X keeps its rings; its computer partner %08X is down (a run)", static_cast<unsigned>(cockpit),
                    static_cast<unsigned>(partner));
        }
    } else if (logged.fetch_add(1) < 2) {
        RM_LOGI("co-op: cockpit %08X keeps its rings; its partner %08X is down", static_cast<unsigned>(cockpit), static_cast<unsigned>(partner));
    }
    SafeStore<std::uintptr_t>(cockpit + re5::addr::kCockpitPartner, 0);
    g_origCockpitRings(cockpit, edx);
    SafeStore<std::uintptr_t>(cockpit + re5::addr::kCockpitPartner, partner);
}

// uPlayer's own game over (re5::addr::kFnPlayerGameOver). A fallen co-op player sets the game over
// flag itself every frame once its death has played out; the game-over check took it back once a
// frame, but in between the other player's inventory grid saw it and stayed shut. For a hidden fall
// only its first part runs (virtual +0x1B4 with bit 4 of the action flags), not the flag; the same for
// a computer partner's fall in a run (ComputerPartnerFall).
using PlayerGameOverFn = void(__fastcall*)(std::uintptr_t self, void* edx);
PlayerGameOverFn g_origPlayerGameOver = nullptr;

void __fastcall PlayerGameOverDetour(std::uintptr_t self, void* edx) {
    const bool computer = !HiddenFall(self) && ComputerPartnerFall(self);
    if (!computer && !HiddenFall(self)) {
        g_origPlayerGameOver(self, edx);
        return;
    }
    static std::atomic<int> logged{0};
    static std::atomic<int> loggedPartner{0};
    if (computer) {
        if (loggedPartner.fetch_add(1) < 2) {
            RM_LOGI("partner: %08X fell; its game over is not set while a player stands (a run)", static_cast<unsigned>(self));
        }
    } else if (logged.fetch_add(1) < 2) {
        RM_LOGI("co-op: %08X fell; its game over is not set while the other player stands", static_cast<unsigned>(self));
    }
    if ((ReadOr<std::uint32_t>(self + re5::off::kPlayerActionFlags, 0) & 0x10u) != 0) {
        const auto vtable = ReadOr<std::uintptr_t>(self, 0);
        const auto fn = vtable ? ReadOr<std::uintptr_t>(vtable + 0x1B4, 0) : 0;
        if (fn) reinterpret_cast<void(__fastcall*)(std::uintptr_t, void*)>(fn)(self, nullptr);
    }
}

// The inventory grid's visibility (re5::addr::kFnWpSlotUiVisible). In a split-screen match the
// grid shows only while the partner lives, so after a co-op fall the player still standing opened
// the inventory and saw nothing. While that partner is a hidden fall and the grid's own player
// stands, the check runs without the partner (null for the call; the grid's move sets it again
// right after). The same for a computer partner's fall in a run (ComputerPartnerFall).
using WpSlotUiVisibleFn = bool(__fastcall*)(std::uintptr_t self, void* edx);
WpSlotUiVisibleFn g_origWpSlotUiVisible = nullptr;

bool __fastcall WpSlotUiVisibleDetour(std::uintptr_t self, void* edx) {
    const std::uintptr_t partner = ReadOr<std::uintptr_t>(self + re5::addr::kWpSlotUiPartner, 0);
    const std::uintptr_t player = ReadOr<std::uintptr_t>(self + re5::addr::kWpSlotUiPlayer, 0);
    const bool pair = partner != 0 && player != 0 && partner != player;
    const bool coop = pair && HiddenFall(partner) && !HiddenFall(player);
    const bool computer = pair && !coop && HumanStands(player) && ComputerPartnerFall(partner);
    if (!coop && !computer) {
        return g_origWpSlotUiVisible(self, edx);
    }
    static std::atomic<int> logged{0};
    static std::atomic<int> loggedPartner{0};
    if (computer) {
        if (loggedPartner.fetch_add(1) < 2) {
            RM_LOGI("partner: inventory grid of %08X shown with its computer partner %08X down (a run)", static_cast<unsigned>(player),
                    static_cast<unsigned>(partner));
        }
    } else if (logged.fetch_add(1) < 2) {
        RM_LOGI("co-op: inventory grid of %08X shown with its partner down", static_cast<unsigned>(player));
    }
    SafeStore<std::uintptr_t>(self + re5::addr::kWpSlotUiPartner, 0);
    const bool shown = g_origWpSlotUiVisible(self, edx);
    SafeStore<std::uintptr_t>(self + re5::addr::kWpSlotUiPartner, partner);
    return shown;
}

// ---- a unique beside its base gun: its own picture in the HUD (re5::addr::kCockpitItemSprites, research/beside.md) ----
// The game draws both records of one item from the item's one picture sprite (the user, 2026-12-07: "the icon is still the
// normal pistol"). The ring's picture (kFnCockpitRingPicture) is drawn with the sprite's rect moved to the unique's spot
// for that one call while its record is in the hands; the grid's cell of its record (kFnWpSlotCells) gets the moved rect
// after the game filled it from the sprite. The sprite itself is the game's again before anything else reads it.
std::mutex g_besidePicturesMutex;
std::vector<BesidePicture> g_besidePictures;
std::atomic<bool> g_anyBesidePicture{false};

struct SpriteRect {
    std::int32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    bool operator==(const SpriteRect& o) const { return x0 == o.x0 && y0 == o.y0 && x1 == o.x1 && y1 == o.y1; }
};

// The cockpit's sprite of `item`'s picture, as the game's 0x009F1CB0 finds it; 0 for none.
std::uintptr_t CockpitItemSprite(std::uintptr_t cockpit, std::uint32_t item) {
    if (!cockpit || item == 0) return 0;
    for (std::uintptr_t entry = re5::addr::kCockpitItemSprites;; entry += 8) {
        const auto it = ReadOr<std::uint32_t>(entry, 0);
        if (it == 0 || entry >= re5::addr::kCockpitItemSprites + 8 * 512) return 0;
        if (it != item) continue;
        const auto index = ReadOr<std::int32_t>(entry + 4, -1);
        if (index < 0 || index >= re5::addr::kCockpitSpriteCount) return 0;
        return ReadOr<std::uintptr_t>(cockpit + re5::addr::kCockpitSprites + static_cast<std::uintptr_t>(index) * 4, 0);
    }
}

// The pictures of `unit` whose record is still a valid record of its item.
std::vector<BesidePicture> BesidePicturesOf(std::uintptr_t unit) {
    std::vector<BesidePicture> out;
    if (!unit) return out;
    std::lock_guard lock(g_besidePicturesMutex);
    for (const BesidePicture& p : g_besidePictures) {
        if (p.unit != unit || ReadOr<std::uint8_t>(p.record + re5::off::kSlotValid, 0) != 1 ||
            ReadOr<std::uint32_t>(p.record + re5::off::kSlotItemId, 0) != p.item) {
            continue;
        }
        out.push_back(p);
    }
    return out;
}

SpriteRect MovedRect(const SpriteRect& game, int x, int y) { return {x, y, x + (game.x1 - game.x0), y + (game.y1 - game.y0)}; }

using RingPictureFn = void(__fastcall*)(std::uintptr_t cockpit, void* edx, std::uintptr_t state, std::uint32_t ring);
RingPictureFn g_origRingPicture = nullptr;

void __fastcall RingPictureDetour(std::uintptr_t cockpit, void* edx, std::uintptr_t state, std::uint32_t ring) {
    if (!g_anyBesidePicture.load(std::memory_order_relaxed) || !state) return g_origRingPicture(cockpit, edx, state, ring);
    const auto unit = ReadOr<std::uintptr_t>(cockpit + ((ring & 0xFF) == 0 ? re5::addr::kCockpitPlayer : re5::addr::kCockpitPartner), 0);
    const auto item = ReadOr<std::uint32_t>(state + re5::addr::kCockpitRingStateItem, 0);
    const BesidePicture* own = nullptr;
    const std::vector<BesidePicture> pictures = item != 0 && item != 0x135 ? BesidePicturesOf(unit) : std::vector<BesidePicture>{};
    for (const BesidePicture& p : pictures) {
        // A launcher's record (0x010C) draws the picture of the rounds it holds (launcher_pictures.h).
        const bool itsPicture = p.item == item || (p.item == launcherpics::kRecord && launcherpics::IsPicture(item));
        if (itsPicture && ReadOr<std::int32_t>(p.record + re5::off::kSlotEquipped, 0) == 1) own = &p;
    }
    const std::uintptr_t sprite = own != nullptr ? CockpitItemSprite(cockpit, item) : 0;
    SpriteRect game;
    if (!sprite || !SafeRead(sprite + re5::addr::kSpriteImageRect, game) ||
        !SafeStore(sprite + re5::addr::kSpriteImageRect, MovedRect(game, own->x, own->y))) {
        return g_origRingPicture(cockpit, edx, state, ring);
    }
    static std::atomic<int> logged{0};
    if (logged.fetch_add(1) < 4) {
        RM_LOGI("beside: the ring of %08X shows record %08X's own picture at %d,%d (item %04X's is at %d,%d)", static_cast<unsigned>(unit),
                static_cast<unsigned>(own->record), own->x, own->y, item, game.x0, game.y0);
    }
    g_origRingPicture(cockpit, edx, state, ring);
    SafeStore(sprite + re5::addr::kSpriteImageRect, game);
}

using WpSlotCellsFn = void(__fastcall*)(std::uintptr_t grid, void* edx);  // ends in a plain ret
WpSlotCellsFn g_origWpSlotCells = nullptr;

void __fastcall WpSlotCellsDetour(std::uintptr_t grid, void* edx) {
    g_origWpSlotCells(grid, edx);
    if (!g_anyBesidePicture.load(std::memory_order_relaxed) || !grid) return;
    const bool swapped = ReadOr<std::uint8_t>(grid + re5::addr::kWpSlotSide, 0) != 0;
    for (int p = 0; p < 2; ++p) {
        const auto unit = ReadOr<std::uintptr_t>(grid + (p == 0 ? re5::addr::kWpSlotUiPlayer : re5::addr::kWpSlotUiPartner), 0);
        const std::vector<BesidePicture> pictures = BesidePicturesOf(unit);
        if (pictures.empty()) continue;
        const auto cockpit = ReadOr<std::uintptr_t>(unit + re5::addr::kPlayerHudCockpit, 0);
        const int side = p ^ (swapped ? 1 : 0);
        for (const BesidePicture& b : pictures) {
            const auto cell = ReadOr<std::int32_t>(b.record + re5::off::kSlotCell, -1);
            if (cell < 0 || cell >= re5::addr::kWpSlotCells) continue;
            const auto index = ReadOr<std::int32_t>(re5::addr::kWpSlotCellSprites + static_cast<std::uintptr_t>(cell + side * re5::addr::kWpSlotCells) * 4, -1);
            const auto target = index >= 0 ? ReadOr<std::uintptr_t>(grid + re5::addr::kWpSlotSprites + static_cast<std::uintptr_t>(index) * 4, 0) : 0;
            SpriteRect game, now;
            if (!target || !SafeRead(target + re5::addr::kSpriteImageRect, now)) continue;
            // Only a cell the game just filled from the item's picture (its rect the sprite's): any other is left alone. A
            // launcher's record is filled from the picture of the rounds it holds (launcher_pictures.h): any of them.
            bool filled = false;
            for (const std::uint32_t item : launcherpics::PicturesOf(b.item)) {
                const auto source = CockpitItemSprite(cockpit, item);
                if (source && SafeRead(source + re5::addr::kSpriteImageRect, game) && now == game) {
                    filled = true;
                    break;
                }
            }
            if (!filled) continue;
            SafeStore(target + re5::addr::kSpriteImageRect, MovedRect(game, b.x, b.y));
            static std::atomic<int> logged{0};
            if (logged.fetch_add(1) < 4) {
                RM_LOGI("beside: the grid's cell %d of %08X shows record %08X's own picture at %d,%d (item %04X's is at %d,%d)", cell,
                        static_cast<unsigned>(unit), static_cast<unsigned>(b.record), b.x, b.y, b.item, game.x0, game.y0);
            }
        }
    }
}

// The may-take-item check's partner (re5::addr::kPickupPartnerCall). Its one call of the
// partner lookup goes here instead: while the player is the only one standing in a co-op match
// (the partner a fall) it has no partner, so a pickup is decided by the player's own inventory;
// otherwise the game's own lookup answers. Only this call: every other partner lookup is the game's.
// The same for a player standing in a run whose computer partner is down (ComputerPartnerFall).
using PlayerPartnerFn = std::uintptr_t(__fastcall*)(std::uintptr_t self, void* edx, int which);

bool OnlyOneStanding(std::uintptr_t self);

std::uintptr_t __fastcall PickupPartner(std::uintptr_t self, void* edx, int which) {
    const std::uintptr_t partner = reinterpret_cast<PlayerPartnerFn>(re5::addr::kFnPlayerPartner)(self, edx, which);
    if (partner == 0) return partner;
    const bool coop = OnlyOneStanding(self) && HiddenFall(partner);
    const bool computer = !coop && partner != self && HumanStands(self) && ComputerPartnerFall(partner);
    if (!coop && !computer) return partner;
    static std::atomic<int> logged{0};
    static std::atomic<int> loggedPartner{0};
    if (computer) {
        if (loggedPartner.fetch_add(1) < 2) {
            RM_LOGI("partner: %08X picks up with its computer partner %08X down (its own inventory decides; a run)",
                    static_cast<unsigned>(self), static_cast<unsigned>(partner));
        }
    } else if (logged.fetch_add(1) < 2) {
        RM_LOGI("co-op: %08X picks up with its partner down (its own inventory decides)", static_cast<unsigned>(self));
    }
    return 0;
}

// uPlayer's may-act check (re5::addr::kFnPlayerMayAct). In a split-screen match it says no while
// a partner is dead, so after a co-op fall a living human could not move or open the inventory.
using PlayerMayActFn = bool(__fastcall*)(std::uintptr_t self, void* edx);
PlayerMayActFn g_origPlayerMayAct = nullptr;
bool CoopHumanMayAct(std::uintptr_t self);

bool OnlyOneStanding(std::uintptr_t self) {
    if (!self || !g_coopDeathHold.load(std::memory_order_relaxed) || g_coopEndWanted.load(std::memory_order_relaxed)) return false;
    if (g_onlineDeathOwner.load()) {
        const auto pair = ReadOnlineDeathPair();
        return pair.Survivor() && self == pair.owner && pair.OwnerStands();
    }
    const std::uintptr_t a = g_standing[0].load(std::memory_order_relaxed);
    const std::uintptr_t b = g_standing[1].load(std::memory_order_relaxed);
    return (a == self && b == 0) || (b == self && a == 0);  // the tick fills g_standing in a co-op match only
}

bool __fastcall PlayerMayActDetour(std::uintptr_t self, void* edx) {
    if (g_origPlayerMayAct(self, edx)) return true;
    if (ReadOr<std::int16_t>(self + 0x1364, 0) == 1 || ReadOr<std::int8_t>(self + 0x1BCC, 0) > 0) return false;
    if (CoopHumanMayAct(self)) {
        static std::atomic<int> logged{0};
        if (logged.fetch_add(1) < 4) RM_LOGI("co-op: %08X may act (inventory and moves) while another player is down", static_cast<unsigned>(self));
        return true;
    }
    // A computer partner's fall in a run: the partner the check asked about (re5::addr::kFnPlayerPartner (1), the
    // player's partner link) is down, and nothing else said no.
    const std::uintptr_t partner = ReadOr<std::uintptr_t>(self + re5::off::kPlayerPartnerLink, 0);
    if (partner == 0 || partner == self || !HumanStands(self) || !ComputerPartnerFall(partner)) return false;
    static std::atomic<int> loggedPartner{0};
    if (loggedPartner.fetch_add(1) < 4) {
        RM_LOGI("partner: %08X may act (inventory and moves) with its computer partner %08X down (a run)", static_cast<unsigned>(self),
                static_cast<unsigned>(partner));
    }
    return true;
}

// The request words (re5::addr::kFnAppRequestWord). While any match player is down and a human
// stands, word 1's 0x400000 (no player input) is dropped, whoever asks for it.
using AppRequestWordFn = void(__fastcall*)(std::uintptr_t app, void* edx, std::uint32_t flags, int index);
AppRequestWordFn g_origAppRequestWord = nullptr;

void __fastcall AppRequestWordDetour(std::uintptr_t app, void* edx, std::uint32_t flags, int index) {
    // A computer partner down in a run (any run, one player too): the UI asks for the input lock every frame while a
    // player is dead outside the campaign; the player at this machine fights on.
    // ... and online Josh's backup partner down (OnlineBackupFell: the co-op hold is on there).
    if (index == 1 && (flags & kAppInputLock) != 0 &&
        ((!(g_coopDeathHold.load(std::memory_order_relaxed) && !g_coopEndWanted.load(std::memory_order_relaxed)) && ComputerPartnerDown()) ||
         (!g_coopEndWanted.load(std::memory_order_relaxed) && OnlineBackupFell()))) {
        static std::atomic<int> logged{0};
        if (logged.fetch_add(1) < 4) {
            RM_LOGI("partner: request word %d %08X from %08X with a computer partner down: the input lock dropped (a run)", index, flags,
                    static_cast<unsigned>(reinterpret_cast<std::uintptr_t>(_ReturnAddress())));
        }
        flags &= ~kAppInputLock;
        if (flags == 0) return;
    }
    if (g_coopDeathHold.load(std::memory_order_relaxed) && !g_coopEndWanted.load(std::memory_order_relaxed) && CoopFallWithSurvivor()) {
        static std::atomic<int> logged{0};
        const auto caller = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
        const bool lock = index == 1 && (flags & kAppInputLock) != 0;
        if (logged.fetch_add(1) < 16) {
            RM_LOGI("co-op: request word %d %08X from %08X while a player is down%s", index, flags, static_cast<unsigned>(caller),
                    lock ? ": the input lock dropped" : "");
        }
        if (lock) {
            flags &= ~kAppInputLock;
            if (flags == 0) return;
        }
    }
    g_origAppRequestWord(app, edx, flags, index);
}

std::uint32_t __fastcall GameOverCheckDetour(std::uintptr_t self, void* edx) {
    // player_rescues.h's AnswerGameOverCheck: a co-op fall with a player standing, or (one player too) a computer partner
    // down in a run: outside the campaign the check freezes the match for any dead player (app flags 0x20000000: no HUD, no
    // inventory; request word 1's input lock); not while one stands here.
    const bool hold = g_coopDeathHold.load(std::memory_order_relaxed);
    const bool endWanted = g_coopEndWanted.load(std::memory_order_relaxed);
    const bool runMatch = g_runMatchHooks.load(std::memory_order_relaxed);
    const bool fallWithSurvivor = hold && !endWanted && CoopFallWithSurvivor();
    const bool computerDown = !hold && runMatch && !endWanted && ComputerPartnerDown();
    // Josh's backup partner down online (OnlineBackupFell): no freeze while a player here stands, as a computer partner's in a run.
    if (!endWanted && !fallWithSurvivor && OnlineBackupFell()) {
        static std::atomic<int> logged{0};
        if (logged.fetch_add(1) < 2) RM_LOGI("partner: online, Josh's backup partner is down; the match is not frozen while a player stands");
        ReleaseCoopFreeze();
        return 0;
    }
    switch (AnswerGameOverCheck(hold, endWanted, runMatch, fallWithSurvivor, computerDown)) {
        case GameOverAnswer::CoopFall:
            ReleaseCoopFreeze();
            return 0;
        case GameOverAnswer::PartnerFall: {
            static std::atomic<int> logged{0};
            if (logged.fetch_add(1) < 2) RM_LOGI("partner: a computer partner is down; the match is not frozen while a player stands (a run)");
            ReleaseCoopFreeze();
            return 0;
        }
        case GameOverAnswer::Game:
            break;
    }
    if (g_coopDeathHold.load(std::memory_order_relaxed) && !g_coopEndWanted.load(std::memory_order_relaxed)) {
        const auto app = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
        const auto flags = app ? ReadOr<std::uint32_t>(app + re5::off::kAppFlags, 0) : 0;
        if ((flags & kAppGameOver) != 0) {
            const int standing = StandingHumans();
            if (standing > 0 && SafeStore<std::uint32_t>(app + re5::off::kAppFlags, flags & ~kAppGameOver)) {
                static std::atomic<int> logged{0};
                if (logged.fetch_add(1) < 8) RM_LOGI("co-op: the game over flag cleared (%d player(s) standing)", standing);
            }
        }
    }
    return g_origGameOverCheck(self, edx);
}

// (g_runMatchHooks: above, by HiddenFall.)

void __fastcall AppRequestDetour(std::uintptr_t app, void* edx, std::uint32_t flags) {
    // The boss Jill's blow-away death (re5_layout.h kJillDieBlowGameOverReturn): the story's "partner
    // died" game over, in a run only her fall (the arena clears on her death).
    if ((flags & kAppGameOver) != 0 && g_runMatchHooks.load(std::memory_order_relaxed) && engine::Caps().em84DieBlow &&
        reinterpret_cast<std::uintptr_t>(_ReturnAddress()) == re5::addr::kJillDieBlowGameOverReturn) {
        static std::atomic<int> logged{0};
        if (logged.fetch_add(1) < 4) RM_LOGI("boss: Jill's blow-away death asked for the game over; not in a run");
        flags &= ~kAppGameOver;
        if (flags == 0) return;
    }
    if ((flags & kAppGameOver) != 0 && g_coopDeathHold.load(std::memory_order_relaxed) &&
        g_coopEndWanted.load(std::memory_order_relaxed) && StandingHumans() > 0) {
        // The mod ends this co-op match with a player down and someone standing: the game over is only its way to the
        // next arena (answered "No" behind the fader), so its sound is not heard (2026-11-29).
        MuteForTransition("a co-op match ends with a player down");
    }
    if ((flags & kAppGameOver) != 0 && g_coopDeathHold.load(std::memory_order_relaxed) &&
        !g_coopEndWanted.load(std::memory_order_relaxed)) {
        const int standing = StandingHumans();
        if (standing > 0) {
            static std::atomic<int> logged{0};
            if (logged.fetch_add(1) < 8) RM_LOGI("co-op: the game over is held back (%d player(s) standing)", standing);
            flags &= ~kAppGameOver;
            if (flags == 0) return;
        }
    }
    g_origAppRequest(app, edx, flags);
}

// A human player at zero health (a co-op fall).
// A player the game counts as dead: no health, or the death mark (bit 1 of the action flags, which
// the die actions carry; 0x00B6B380 reads it).
bool MarkedDead(std::uintptr_t player, int hp) {
    return hp <= 0 || (ReadOr<std::uint32_t>(player + re5::off::kPlayerActionFlags, 0) & re5::off::kPlayerDeathMark) != 0;
}

bool AnyPlayerDown() {
    if (g_onlineDeathOwner.load()) return ReadOnlineDeathPair().Fallen() != 0;
    const auto snap = engine::ReadPlayers();
    for (const auto& p : snap.players) {
        if (p.object && MarkedDead(p.object, p.hp.hp)) return true;
    }
    return false;
}

bool CoopFallWithSurvivor() {
    if (g_onlineDeathOwner.load()) return ReadOnlineDeathPair().Survivor();
    return FallWithSurvivor(SeenPlayers());
}

bool CoopHumanMayAct(std::uintptr_t self) {
    if (!self || !g_coopDeathHold.load(std::memory_order_relaxed) || g_coopEndWanted.load(std::memory_order_relaxed) ||
        ReadOr<std::int32_t>(self + re5::off::kPlayerControl, -1) != 0) return false;
    if (g_onlineDeathOwner.load()) return OnlyOneStanding(self);
    const auto snap = engine::ReadPlayers();
    bool thisHumanStanding = false;
    bool anyoneDown = false;
    for (const auto& p : snap.players) {
        if (!p.object) continue;
        const bool down = MarkedDead(p.object, p.hp.hp);
        if (p.object == self && p.control == 0 && !down) thisHumanStanding = true;
        if (down) anyoneDown = true;
    }
    return thisHumanStanding && anyoneDown;
}

// The match's end message (re5::addr::kFnMercEndEvent). In a co-op run one player's fall must
// not end the match for the other; the mod's own ends (time-up for a stage change, the run over)
// pass. Every call is logged (a few), with what the message holds.
using MercEndFn = void(__fastcall*)(std::uintptr_t self, void* edx, int sender, std::uintptr_t message);
MercEndFn g_origMercEnd = nullptr;

void __fastcall MercEndDetour(std::uintptr_t self, void* edx, int sender, std::uintptr_t message) {
    const bool hold = g_coopDeathHold.load(std::memory_order_relaxed) && !g_coopEndWanted.load(std::memory_order_relaxed);
    const int standing = hold ? StandingHumans() : 0;
    const bool down = hold && AnyPlayerDown();
    const bool travel = online_maps::TravelEndPasses(g_onlineTravelHost.load(), g_onlineTravelArmed.load(),
                                                     g_onlineReplayEnding.load(), sender);
    const bool block = hold && standing > 0 && down && !travel;
    // Every one held back or passed with a player down is logged (a few), apart from the passed ones' budget: a long run's
    // later arena changes used it up (2026-12-25: MrPatriot's arena changes with a player down, from the sixth on, said nothing).
    static std::atomic<int> logged{0}, heldLogged{0};
    if (hold && standing > 0 && down ? heldLogged.fetch_add(1) < 16 : logged.fetch_add(1) < 24) {
        const auto app = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
        const auto work = app ? ReadOr<std::uintptr_t>(app + re5::off::kGameWork, 0) : 0;
        RM_LOGI("co-op: the match's end message (sender %d, +4 %d, +8 %.2f, +C %d; mode %d, Mercenaries phase %d; hold %d, "
                "standing %d, a player down %d, travel %d): %s",
                sender, message ? ReadOr<std::int32_t>(message + 4, -1) : -1, message ? ReadOr<float>(message + 8, 0.0f) : 0.0f,
                message ? ReadOr<std::int32_t>(message + 0xC, -1) : -1, work ? ReadOr<std::int32_t>(work + 0x58, -1) : -1,
                work ? ReadOr<std::int32_t>(work + re5::off::kGameWorkMercPhase, -1) : -1, hold ? 1 : 0, standing, down ? 1 : 0,
                travel ? 1 : 0,
                block ? "held back (the living human player(s) fight on)"
                      : hold && standing > 0 && down ? "passed (the online travel's end, a player down)" : "passed");
    }
    if (block) return;
    if (sender >= 0) g_partnerEndsPassed.fetch_add(1);
    g_origMercEnd(self, edx, sender, message);
}

void __fastcall DeathEventDetour(std::uintptr_t self, void* edx, int player) {
    // M10: a co-op run goes on while a human player stands; the fallen one lies where they fell
    // until the next arena (the game would end the match for both).
    if (g_coopDeathHold.load(std::memory_order_relaxed) && !g_deathEventPass.load(std::memory_order_relaxed)) {
        // Online: the executed player falls even before the death mark or a die action (online_survivors::HeldExecution).
        online_survivors::ExecutionSide owner, peer;
        if (g_onlineDeathOwner.load() && ReadOnlineExecutionSides(owner, peer)) {
            if (const int held = online_survivors::HeldExecution(player, owner, peer); held >= 0) {
                static std::atomic<int> logged{0};
                if (logged.fetch_add(1) < 8) {
                    const std::uintptr_t victim = held == 0 ? g_onlineDeathOwner.load() : g_onlineDeathPeer.load();
                    const auto& v = held == 0 ? owner : peer;
                    RM_LOGI("co-op: online: the death event for player %d (%s %08X, %s, hp %d, death mark %d) held back: the other player "
                            "stands, no death camera on this PC",
                            player, held == 0 ? "this PC's" : "the partner's", static_cast<unsigned>(victim),
                            engine::CurrentActionName(victim).c_str(), v.hp, v.marked ? 1 : 0);
                }
                return;
            }
        }
        const int standing = StandingHumans();
        if (standing > 0) {
            static std::atomic<int> logged{0};
            if (logged.fetch_add(1) < 8) RM_LOGI("co-op: player %d is down; the match goes on (%d standing)", player, standing);
            return;
        }
    }
    // Either backup partner (Two Joshes, 2026-12-23: Sheva and Jill).
    for (const std::atomic<std::uintptr_t>* held : {&g_partnerUnit, &g_partnerUnit2}) {
        const std::uintptr_t partner = held->load(std::memory_order_relaxed);
        if (!partner) continue;
        const int number = ReadOr<std::uint8_t>(partner + re5::off::kPlayerNumber, 0xFF);
        const auto local = engine::LocalPlayer();
        const auto localHp = local ? engine::ReadHp(local) : std::nullopt;
        const auto partnerHp = engine::ReadHp(partner);
        if (player == number || (player == -1 && localHp && localHp->hp > 0 && partnerHp && partnerHp->hp <= 0)) {
            if (g_partnerDeathLogged.fetch_add(1) == 0) RM_LOGI("partner: executed; the match goes on (player %d)", player);
            return;
        }
    }
    // Any other computer player in a run (a stage's own partner) while a player stands.
    if (const std::uintptr_t computer = ComputerPlayerExecuted(player)) {
        static std::atomic<int> logged{0};
        if (logged.fetch_add(1) < 4) {
            RM_LOGI("partner: computer player %08X executed (player %d); the match goes on (a run)", static_cast<unsigned>(computer), player);
        }
        return;
    }
    // One that goes on to the game in a run's match with a computer player listed (2026-12-02, the user: "dogs killing
    // spawned sheva making the camera stay on her"): logged with whom it named, so a path the checks above miss shows
    // itself. The event hands the screen the named player's own camera; mod.cpp's DriveFallenPartnerCamera takes a fallen
    // computer partner's off it.
    if (g_runMatchHooks.load(std::memory_order_relaxed)) {
        static std::atomic<int> logged{0};
        if (logged.load(std::memory_order_relaxed) < 6) {
            const auto local = engine::LocalPlayer();
            const auto localHp = local ? engine::ReadHp(local) : std::nullopt;
            for (const auto& p : engine::ReadPlayers().players) {
                if (!p.object || p.control != kControlComputer) continue;
                logged.fetch_add(1);
                RM_LOGI("partner: the death event for player %d goes to the game (computer player %08X, number %d, hp %d, death mark %d; "
                        "the player's hp %d)",
                        player, static_cast<unsigned>(p.object), p.number, p.hp.hp, MarkedDead(p.object, p.hp.hp) ? 1 : 0,
                        localHp ? localHp->hp : -1);
                break;
            }
        }
    }
    g_origDeathEvent(self, edx, player);
}

void __fastcall Em82SetPoseDetour(std::uintptr_t self, void*, int pose, int apply) {
    if ((apply & 0xFF) == 1 && (pose & 0xFF) == 1 && IsRunBoss(self)) {
        if (g_em82PoseLogged.fetch_add(1) < 4) RM_LOGI("boss: uEm82's giant form asked for: his pose only (he stays hittable)");
        apply = 0;
    }
    g_origEm82SetPose(self, pose, apply);
}

void __fastcall Em41UpdateDetour(std::uintptr_t self, void* edx) {
    if (!IsRunBoss(self)) {
        g_origEm41Update(self, edx);
        return;
    }
    *reinterpret_cast<std::uint8_t*>(self + re5::off::kEm41UpdateFlag) = 0;
    reinterpret_cast<UpdateFn>(re5::addr::kFnEm40Update)(self, nullptr);
    if (g_em41Logged.fetch_add(1) == 0) RM_LOGI("boss: uEm41 updates without its full-health refill");
}
std::atomic<int> g_hitProbeLines{0};

std::uint32_t __fastcall HitCheckDetour(std::uintptr_t self, void*, std::uintptr_t part) {
    const std::uintptr_t probe = g_hitProbe.load(std::memory_order_relaxed);
    if (probe == 0 || self != probe) return g_origHitCheck(self, part);
    const std::uintptr_t unit = part ? part : self;
    const auto record = ReadOr<std::uintptr_t>(unit + re5::off::kEnemyHitRecord, 0);
    const auto pending = record ? ReadOr<std::uint8_t>(record + re5::off::kHitRecordPending, 0) : 0;
    const auto block = ReadOr<std::uint8_t>(self + re5::off::kEnemyHitBlock, 0);
    const auto flags = ReadOr<std::uint32_t>(self + re5::off::kEnemyHitFlags, 0);
    float cool[5];
    for (int k = 0; k < 5; ++k) cool[k] = ReadOr<float>(self + re5::off::kEnemyHitCooldowns + k * 4, -1.0f);
    const std::uint32_t result = g_origHitCheck(self, part);
    if (pending && g_hitProbeLines.fetch_add(1) < 400) {
        RM_LOGW("hitprobe: %s part %08X (%s) record %08X pending %u; block %u flags80 %u cooldowns %.2f %.2f %.2f %.2f %.2f -> %u",
                engine::ClassName(self).c_str(), static_cast<unsigned>(part), part ? engine::ClassName(part).c_str() : "body",
                static_cast<unsigned>(record), pending, block, (flags & 0x80u) ? 1u : 0u, cool[0], cool[1], cool[2], cool[3], cool[4],
                result & 0xFFu);
    }
    return result;
}
SubHpFn g_origCharacterSubHp = nullptr;
SubHpFn g_origPlayerSubHp = nullptr;
SubHpFn g_origPlayerAddHp = nullptr;  // the game's own AddHp (MinHook's trampoline: not the build's heal scaling below)

// The player's hit reaction (re5::addr::kFnPlayerHitReaction) applies a hit's damage (the SubHp hook below) before it picks
// the reaction, so a hit the sink takes without one (noReaction: Wesker's dodge, his transformation, an unstoppable skill)
// refuses every ChangeAction for the rest of that call (ChangeActionDetour): the player goes on with what he was doing.
using PlayerHitReactionFn = void(__fastcall*)(std::uintptr_t);
PlayerHitReactionFn g_origPlayerHitReaction = nullptr;
thread_local std::uintptr_t t_reactingPlayer = 0;  // the player whose hit reaction runs on this thread (0 none)
thread_local bool t_reactionRefused = false;       // its hit was taken without a reaction: its ChangeActions refused
std::atomic<int> g_reactionRefusals{0};

void __fastcall PlayerHitReactionDetour(std::uintptr_t self) {
    const std::uintptr_t outerPlayer = t_reactingPlayer;
    const bool outerRefused = t_reactionRefused;
    t_reactingPlayer = self;
    t_reactionRefused = false;
    g_origPlayerHitReaction(self);
    t_reactingPlayer = outerPlayer;
    t_reactionRefused = outerRefused;
}

int ClampDamage(double value) {
    if (value < 1.0) {
        return 1;
    }
    if (value > 32767.0) {
        return 32767;
    }
    return static_cast<int>(std::lround(value));
}

}  // namespace

// A hit's attacker is `unit`, something attached to it (its gun in her hand: the parent), or a weapon or shot whose owner
// chain (+0xFDC: a shot's gun, a gun's holder) leads to it.
bool HitComesFrom(std::uintptr_t by, std::uintptr_t unit) {
    if (by == 0 || unit == 0) return false;
    std::uintptr_t at = by;
    for (int depth = 0; depth < 3 && at != 0; ++depth) {
        if (at == unit || ReadOr<std::uintptr_t>(at + re5::off::kUnitAttachParent, 0) == unit) return true;
        if (engine::ClassName(at).rfind("uWp", 0) != 0) return false;  // only a weapon or a shot names an owner
        at = ReadOr<std::uintptr_t>(at + re5::off::kWeaponOwner, 0);
    }
    return false;
}

namespace {

std::atomic<std::uintptr_t> g_pairA{0}, g_pairB{0};
std::atomic<int> g_pairHitsDropped{0};
std::atomic<int> g_pairHitLines{0};

bool PairHit(std::uintptr_t self, std::uintptr_t hit) {
    const std::uintptr_t a = g_pairA.load(std::memory_order_relaxed), b = g_pairB.load(std::memory_order_relaxed);
    if (a == 0 || b == 0 || (self != a && self != b)) return false;
    const std::uintptr_t partner = self == a ? b : a;
    const std::uintptr_t by = engine::HitAttacker(hit);
    if (by == 0 || engine::IsKindOf(by, re5::addr::kDtiUPlayer)) return false;
    const std::uintptr_t parent = ReadOr<std::uintptr_t>(by + re5::off::kUnitAttachParent, 0);
    const bool partners = HitComesFrom(by, partner);
    // Who else hits a Jill that is no player (the first few): what her partner's hits come as, if not her or her gun.
    if (g_pairHitLines.fetch_add(1, std::memory_order_relaxed) < 8) {
        RM_LOGI("jill pair: a hit on %s %08X by %s %08X (parent %08X): %s", engine::ClassName(self).c_str(), static_cast<unsigned>(self),
                engine::ClassName(by).c_str(), static_cast<unsigned>(by), static_cast<unsigned>(parent),
                partners ? "her partner's, dropped" : "not her partner's, taken");
    }
    if (partners) g_pairHitsDropped.fetch_add(1, std::memory_order_relaxed);
    return partners;
}

void __fastcall EnemyOnHitDetour(std::uintptr_t self, void*, std::uintptr_t hit) {
    ++g_status.enemyHits;
    const auto before = engine::ReadHp(self);
    // One the mod counted dead at zero (its own damage, outside a hit: no death mark of the game's) still takes hits, and
    // the game's damage (ApplyDamage 0x009DEA50) either gives it the game's own death or puts it back at 1 when it may not
    // die then (the Very Invisible Reaper, 2026-12-12: a blast put a Reaper the Overcharge bolt had killed back at 1 of
    // 1500, uncounted, and its grab killed). The hit goes through, so the game's death can still come; at 1 after it, it is
    // put back to zero here, before the game looks at it again, and mod.cpp's zero-health watch drives its death. The mod
    // counted it already: nothing more of this hit is the mod's.
    if (before && before->hp <= 0 && g_sink && g_sink->CountedDeadAtZero(self)) {
        g_origEnemyOnHit(self, hit);
        const auto after = engine::ReadHp(self);
        static std::atomic<int> backLines{0}, leftLines{0};
        if (after && after->hp > 0) {
            const bool zeroed = engine::WriteHp(self, 0);
            if (backLines.fetch_add(1) < 24) {
                RM_LOGW("zero health: a hit put %s %08X, counted dead at zero, back at %d of %d health: %s", engine::ClassName(self).c_str(),
                        static_cast<unsigned>(self), after->hp, after->max, zeroed ? "back to zero" : "COULD NOT put it back to zero");
            }
        } else if (after && leftLines.fetch_add(1) < 8) {
            RM_LOGI("zero health: a hit on %s %08X, counted dead at zero, left it at %d (%s)", engine::ClassName(self).c_str(),
                    static_cast<unsigned>(self), after->hp, engine::CurrentActionName(self).c_str());
        }
        return;
    }
    // The two Jills of Nightmare Jill never hurt each other (SetJillPair; the Nightmare Jill workshop, 2026-12-18): a hit on one
    // by the other, or by what the other holds (her gun: attached, its parent the other), is dropped whole: no damage, no reel.
    if (hit && PairHit(self, hit)) return;
    HitScope scope;
    scope.enemy = self;
    scope.previous = t_hit;
    const auto binding = g_sink ? g_sink->BindOnlineEnemyHit(self) : OnlineEnemyHitBinding{};
    if (hit) {
        scope.attacker = engine::HitAttacker(hit);
        scope.attackerIsPlayer = scope.attacker && engine::IsKindOf(scope.attacker, re5::addr::kDtiUPlayer);
        scope.attackerIsLocal = scope.attackerIsPlayer && engine::HumanPlayerSlot(scope.attacker) >= 0;
        if (scope.attackerIsPlayer) scope.part = engine::ReadHitPart(self, hit);
    }
    t_hit = &scope;
    bingounits::GiantHitBegins(self, hit);
    g_origEnemyOnHit(self, hit);
    bingounits::GiantHitEnds();
    t_hit = scope.previous;

    const auto after = engine::ReadHp(self);
    if (!g_sink || !before || !after || (before->hp == after->hp && scope.rawDamage == 0)) {
        return;
    }
    EnemyHitResult result;
    result.enemy = self;
    result.attacker = scope.attacker;
    result.attackerIsPlayer = scope.attackerIsPlayer;
    result.attackerIsLocal = scope.attackerIsLocal;
    result.hpBefore = before->hp;
    result.hpAfter = after->hp;
    result.maxHp = after->max;
    result.rawDamage = scope.rawDamage;
    result.appliedDamage = scope.appliedDamage;
    result.killed = before->hp > 0 && after->hp <= 0;
    result.region = scope.part.region;
    result.part = scope.part.kind;
    result.onlineBinding = binding;
    g_sink->EnemyHitDone(result);
}

void __fastcall CharacterSubHpDetour(std::uintptr_t self, void*, std::int16_t amount) {
    HitScope* scope = t_hit;
    if (amount > 0 && self != 0 && self == g_guardedUnit.load(std::memory_order_relaxed)) {
        // Guarded by his men: nothing taken (the hit's raw damage is still counted; its applied damage stays 0).
        g_guardedRefused.fetch_add(1, std::memory_order_relaxed);
        g_guardedRefusedDamage.fetch_add(amount, std::memory_order_relaxed);
        if (scope && scope->enemy == self) scope->rawDamage += amount;
        return;
    }
    const float toughScale = amount > 0 && self != 0 && self == g_toughUnit.load(std::memory_order_relaxed)
                                 ? g_toughScale.load(std::memory_order_relaxed) : 1.0f;
    if (scope && scope->enemy == self && amount > 0 && g_sink) {
        const auto hp = engine::ReadHp(self);
        OutgoingHit hit;
        hit.enemy = self;
        hit.attacker = scope->attacker;
        hit.attackerIsPlayer = scope->attackerIsPlayer;
        hit.attackerIsLocal = scope->attackerIsLocal;
        hit.damage = amount;
        hit.targetHp = hp ? hp->hp : 0;
        hit.targetMaxHp = hp ? hp->max : 0;
        hit.region = scope->part.region;
        hit.part = scope->part.kind;
        float multiplier = g_sink->OutgoingMultiplier(hit);
        // A body hit on Uroboros Wesker counts for its share only (the core takes it all).
        if (scope->bodyHit) multiplier *= g_bossBodyShare.load(std::memory_order_relaxed);
        int applied = std::isfinite(multiplier) ? ClampDamage(amount * static_cast<double>(multiplier)) : amount;
        if (toughScale < 1.0f && toughScale > 0.0f) applied = ClampDamage(applied * static_cast<double>(toughScale));
        // A boss's add that is a boss itself, and the boss with a phase left, keep their last health
        // point: the mod ends the one and puts the other down (mod.cpp).
        if (KeepsLastHealth(self) && hit.targetHp > 0 && applied >= hit.targetHp) applied = std::max(0, hit.targetHp - 1);
        scope->rawDamage += amount;
        scope->appliedDamage += applied;
        amount = static_cast<std::int16_t>(applied);
    } else if (amount > 0 && KeepsLastHealth(self)) {
        // Damage outside a hit (a burn, the game's own scripts) keeps it too.
        if (const auto hp = engine::ReadHp(self); hp && hp->hp > 0 && amount >= hp->hp) amount = static_cast<std::int16_t>(hp->hp - 1);
    } else if (toughScale < 1.0f && toughScale > 0.0f) {
        // Damage outside a hit (a burn) on a champion tougher than his health: its share too.
        amount = static_cast<std::int16_t>(ClampDamage(amount * static_cast<double>(toughScale)));
    }
    if (amount > 0 && bingounits::IsGiant(self)) {
        // El Gigante's health stands for his fight, not for the damage (bingo_cuts.h): the player's numbers show the damage.
        const bingounits::GiantTaken took = bingounits::GiantTakes(self, amount);
        if (scope && scope->enemy == self) scope->appliedDamage += took.counted - amount;
        if (took.health <= 0) return;
        amount = static_cast<std::int16_t>(took.health);
    }
    g_origCharacterSubHp(self, amount);
}

void __fastcall PlayerSubHpDetour(std::uintptr_t self, void*, std::int16_t amount) {
    // Josh's backup partner online (desk josh-online): no hit downs her, on either PC (her fall, its death camera and death
    // event are no PC's to settle between two machines): a hit leaves her above the game's dying line. An execution that
    // kills outside this hook leaves her lying there, the match going on (OnlineBackupFell).
    if (amount > 0 && self != 0 && g_partnerStaysUp.load(std::memory_order_relaxed) && BackupPartnerUnit(self)) {
        const auto hp = engine::ReadHp(self);
        const int take = hp ? std::clamp(hp->hp - (re5::off::kPlayerDownAtHp + 1), 0, static_cast<int>(amount)) : 0;
        static std::atomic<int> logged{0};
        if (take < amount && logged.fetch_add(1) < 6) {
            RM_LOGI("partner: online, a hit of %d on her at %d health cut to %d (she stays up)", static_cast<int>(amount), hp ? hp->hp : -1, take);
        }
        if (take > 0) g_origPlayerSubHp(self, static_cast<std::int16_t>(take));
        return;
    }
    if (amount <= 0 || !g_sink || engine::HumanPlayerSlot(self) < 0) {
        g_origPlayerSubHp(self, amount);
        return;
    }
    ++g_status.playerHits;
    const auto before = engine::ReadHp(self);
    IncomingHit hit;
    hit.player = self;
    // The hit being taken (the player's hit record, uCharacter +0x129C, its byte +0x48 set while it is live:
    // the reactions' 0x00B7B730 reads the same): who made it (Safari Chris's blasts, 2026-11-23).
    if (const auto record = ReadOr<std::uintptr_t>(self + re5::off::kEnemyHitRecord, 0); record && ReadOr<std::uint8_t>(record + 0x48, 0) != 0) {
        hit.attacker = engine::HitAttacker(record);
    }
    hit.damage = amount;
    hit.hp = before ? before->hp : 0;
    hit.maxHp = before ? before->max : 0;
    const IncomingDecision decision = g_sink->Incoming(hit);
    int applied = amount;
    if (std::isfinite(decision.multiplier)) {
        // A zero multiplier (developer invulnerability) skips the hit entirely.
        applied = decision.multiplier <= 0.0 ? 0 : ClampDamage(amount * decision.multiplier);
    }
    // A cheat death (Sherry's G-Virus, Second Wind): the player gets up with leaveHp (player_rescues.h CheatDeathOutcome),
    // the health lifted with the game's own AddHp, which also gets a dying player up.
    const int scaled = applied;
    int liftTo = 0;
    if (decision.preventDeath && before) {
        const CheatDeathStep step = CheatDeathOutcome(before->hp, before->max, applied, decision.leaveHp, re5::off::kPlayerDownAtHp);
        applied = step.damage;
        liftTo = step.liftTo;
    }
    if (applied > 0) {
        g_origPlayerSubHp(self, static_cast<std::int16_t>(applied));
    }
    if (liftTo > 0 && before && liftTo > before->hp) {
        if (g_origPlayerAddHp) {
            g_origPlayerAddHp(self, static_cast<std::int16_t>(liftTo - before->hp));
        } else {
            engine::WriteHp(self, liftTo);
        }
    }
    if (decision.preventDeath && before) {
        const auto now = engine::ReadHp(self);
        RM_LOGI("cheat death: a hit of %d (%d scaled) at %d/%d health: %s, now %d", static_cast<int>(amount), scaled, before->hp,
                before->max, liftTo > 0 ? "lifted to its share" : (applied < scaled ? "cut to its share" : "not a killing blow here"),
                now ? now->hp : -1);
    }
    if (decision.noReaction) {
        // Not even a flinch: the hit record's pending byte cleared (a later frame finds nothing to react to), and the reaction
        // this hit is part of (PlayerHitReactionDetour: its damage comes first) refused, unless the hit leaves him at the
        // game's dying line (its fall is the game's).
        if (const auto record = ReadOr<std::uintptr_t>(self + re5::off::kEnemyHitRecord, 0); record != 0) {
            SafeStore<std::uint8_t>(record + re5::off::kHitRecordPending, 0);
        }
        if (self == t_reactingPlayer) {
            const auto now = engine::ReadHp(self);
            t_reactionRefused = now && now->hp > re5::off::kPlayerDownAtHp;
        }
    }
    const auto after = engine::ReadHp(self);
    PlayerHitResult result;
    result.player = self;
    result.rawDamage = amount;
    result.appliedDamage = applied;
    result.hpBefore = hit.hp;
    result.hpAfter = after ? after->hp : 0;
    result.maxHp = after ? after->max : hit.maxHp;
    result.rescued = decision.preventDeath;
    g_sink->PlayerHitDone(result);
}

// A healing item on the local player: the sink may change the amount (a build's heals).
void __fastcall PlayerAddHpDetour(std::uintptr_t self, void*, std::int16_t amount) {
    if (amount > 0 && g_sink && engine::HumanPlayerSlot(self) >= 0) {
        const int wanted = g_sink->HealAmount(self, amount);
        amount = static_cast<std::int16_t>(wanted < 0 ? 0 : (wanted > 32767 ? 32767 : wanted));
    }
    g_origPlayerAddHp(self, amount);
}

// The flamethrower with an element's look in place of its flame (SetFlameStream).
using Wp21FireFn = void(__thiscall*)(std::uintptr_t self, std::uintptr_t attack);
Wp21FireFn g_origWp21Fire = nullptr;
std::mutex g_streamMutex;
// One per player (M10: each player's flamethrower has its own look; index = seat).
struct StreamLook {
    std::uintptr_t unit = 0;
    std::string path, companion;
    bool loops = false;
    float scale = 1.0f;
    std::uint32_t effect = 0;           // the look the mod started at the nozzle (0: none)
    std::uint32_t companionEffect = 0;  // and its companion's
    DWORD effectAt = 0;
    DWORD firedAt = 0;
    int fireLogs = 0;
};
StreamLook g_streams[2];
constexpr DWORD kStreamLookRestartMs = 300;

StreamLook* StreamOfSeat(int seat) { return seat >= 0 && seat < 2 ? &g_streams[seat] : nullptr; }

StreamLook* StreamOfUnit(std::uintptr_t unit) {
    for (StreamLook& s : g_streams) {
        if (unit != 0 && s.unit == unit) return &s;
    }
    return nullptr;
}

// The flame's sound with an element's look (the user, 2026-11-24: "and flamethrower sound is gone?"): the
// flamethrower's update (0x00BBC8C0) plays the flame's sounds while its stream id (+0x1C8C, mEffIdFire) is set and
// stops them once it is 0, and makes its flame hits only from the effect that id finds (0x00770510, a walk of the
// effect manager's list; nothing for an id no effect has). Fire with the look sets this id, which no effect has
// (the manager counts its ids up from 1): the sound plays, no flame hits come; the look's end puts 0 back. The game's own fire
// end (the weapon's vtable +0x1D0, 0x00B9B0C0) writes 0 too: flame_streams.h.
using flamestream::kSilentStreamId;
std::atomic<bool> g_streamSound{true};

void StopStreamLookLocked(StreamLook& s) {
    if (s.effect != 0) engine::StopEffect(s.effect);
    if (s.companionEffect != 0) engine::StopEffect(s.companionEffect);
    s.effect = 0;
    s.companionEffect = 0;
    if (s.unit != 0 && ReadOr<std::uintptr_t>(s.unit, 0) == re5::addr::kVtableWp21 &&
        ReadOr<std::uint32_t>(s.unit + re5::off::kWp21StreamEffect, 0) == kSilentStreamId) {
        SafeStore<std::uint32_t>(s.unit + re5::off::kWp21StreamEffect, 0);  // its sound ends with it
    }
}

// With g_streamMutex held: the look at the nozzle (joint 0, where the flame starts) and its
// companion, the last ones stopped first; with `force` (a fire, as the game starts its flame again
// at each), else only when kStreamLookRestartMs have passed.
void RefreshStreamLookLocked(StreamLook& s, bool force) {
    if (ReadOr<std::uintptr_t>(s.unit, 0) != re5::addr::kVtableWp21) return;  // not (or no longer) the flamethrower
    const DWORD now = GetTickCount();
    if (!force && s.effect != 0 && now - s.effectAt < kStreamLookRestartMs) return;
    StopStreamLookLocked(s);
    s.effect = engine::StartEffect(s.path.c_str(), s.unit, 0, s.scale);
    if (!s.companion.empty()) s.companionEffect = engine::StartEffect(s.companion.c_str(), s.unit, 0, s.scale);
    s.effectAt = now;
}

// The game's fire (re5::addr::kFnWp21Fire) without its flame: the firing flag, the old stream
// stopped, no stream kept (so no flame, no flame hits; its sound by kSilentStreamId), the attack
// data; the element's look at the nozzle instead.
// Online the partner's copy's flamethrower fires through here too (the fire action's start calls the gun in hand's fire on
// either PC), so each PC's look slot 1 swaps the copy's flame as slot 0 its own player's (flame_streams.h).
void __fastcall Wp21FireDetour(std::uintptr_t self, void*, std::uintptr_t attack) {
    std::unique_lock lock(g_streamMutex);
    StreamLook* s = StreamOfUnit(self);
    const auto streamId = flamestream::StreamIdAtFire(s != nullptr && !s->path.empty(), g_streamSound.load(std::memory_order_relaxed));
    if (!streamId) {
        lock.unlock();
        g_origWp21Fire(self, attack);
        return;
    }
    SafeStore<std::uint8_t>(self + re5::off::kWp21Firing, 1);
    std::uint32_t old = 0;
    if (SafeRead(self + re5::off::kWp21StreamEffect, old) && flamestream::StopsOldStream(old)) engine::StopEffect(old);
    // No stream the game's update could read hits from; the silent id keeps its flame's sound (kSilentStreamId).
    SafeStore<std::uint32_t>(self + re5::off::kWp21StreamEffect, *streamId);
    SafeStore<std::uintptr_t>(self + re5::off::kWp21AttackData, attack);
    RefreshStreamLookLocked(*s, true);
    const DWORD now = GetTickCount();
    const DWORD before = s->firedAt;
    s->firedAt = now;
    if (s->fireLogs < 4) {
        ++s->fireLogs;
        RM_LOGI("flamethrower: %08X (look slot %d) fired with %s in place of its flame (look %u; %lu ms since its last fire)",
                static_cast<unsigned>(self), static_cast<int>(s - g_streams), s->path.c_str(), s->effect,
                before != 0 ? static_cast<unsigned long>(now - before) : 0ul);
    }
}

// The flamethrower's charge mode (re5::addr::kFnWp21Charge) in a run's match: never (the user,
// 2026-11-23: "in public assembly in the house with 3 stories there's always the "recharge
// flamethrower" prompt and if you press it, the character puts the flamethrower never to be attained
// again"). It sends the gun to the story's pump spot, wherever the player is; the mod refills its fuel
// itself (RefuelFlamethrower). The put's motion plays and the flamethrower stays the player's.
using Wp21ChargeFn = void(__thiscall*)(std::uintptr_t self);
Wp21ChargeFn g_origWp21Charge = nullptr;
std::atomic<int> g_chargeRefused{0};

void __fastcall Wp21ChargeDetour(std::uintptr_t self, void*) {
    if (g_runMatchHooks.load(std::memory_order_relaxed)) {
        if (g_chargeRefused.fetch_add(1) < 8) {
            RM_LOGI("flamethrower: %08X would go to the story's pump (its charge mode); kept with the player", static_cast<unsigned>(self));
        }
        return;
    }
    g_origWp21Charge(self);
}

// The game's Give to the partner in a run (give_guard.h; the Discord report "Sharing guns results in gun reverting to
// common", 2026-12-11): a gun's roll is its owner's seat's, so the record alone must not change hands. The give of a gun is
// refused the way the game refuses one itself (re5_layout.h kFnGiveItem, kFnNetGiveItem): the hand-over motion plays and
// nothing moves. A gun the partner holds out in exchange is put back the game's way (state 3 to 0, as 0x00C4BCE0 does) and
// the give goes on without the exchange; online that happens on the receiving PC (kFnNetReceiveItem), which owns the
// record. A run's match: an offline run's (solo or split screen; SetRunMatchHooks), the mod's online run in any phase
// (engine::RogueOnlineMatch), or a managed online arena (SetOnlineDeathPair, fresh).
using GiveItemFn = int(__stdcall*)(std::uintptr_t giver, std::uintptr_t receiver, int cell);
GiveItemFn g_origGiveItem = nullptr;
using NetGiveItemFn = void(__fastcall*)(std::uintptr_t self, void* edx);
NetGiveItemFn g_origNetGiveItem = nullptr;
using NetReceiveItemFn = void(__fastcall*)(std::uintptr_t self, void* edx, std::uintptr_t receiver, std::uint32_t item, std::uint32_t count);
NetReceiveItemFn g_origNetReceiveItem = nullptr;
std::atomic<int> g_giveGuardLines{0};

bool GiveGuardOn() {
    if (g_runMatchHooks.load(std::memory_order_relaxed) || engine::RogueOnlineMatch()) return true;
    return g_onlineDeathOwner.load() && g_onlineDeathPeer.load() && GetTickCount64() - g_onlineDeathSeen.load() <= 1500;
}

// A player's grid record slot (valid) by its grid cell (cell >= 0), else by its state (+0x1C: 1 in the hands). 0 for none.
std::uintptr_t GridRecordSlot(std::uintptr_t player, int cell, int state) {
    if (!player) return 0;
    const auto inv = player + re5::off::kPlayerInventory;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + static_cast<std::size_t>(i) * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1) continue;
        const bool match = cell >= 0 ? ReadOr<int>(slot + re5::off::kSlotCell, -1) == cell
                                     : ReadOr<int>(slot + re5::off::kSlotEquipped, 0) == state;
        if (match) return slot;
    }
    return 0;
}
std::uint32_t SlotItem(std::uintptr_t slot) { return slot ? ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0) & 0xFFFF : 0u; }

// The first gun `player` holds out in exchange (state 3; `gridOnly`: in cells 0..8, as the receiving PC's 0x00C65A10 looks).
std::uintptr_t HeldOutGun(std::uintptr_t player, bool gridOnly) {
    if (!player) return 0;
    const auto inv = player + re5::off::kPlayerInventory;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + static_cast<std::size_t>(i) * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1 || ReadOr<int>(slot + re5::off::kSlotEquipped, 0) != 3) continue;
        const int cell = ReadOr<int>(slot + re5::off::kSlotCell, -1);
        if (gridOnly && (cell < 0 || cell >= 9)) continue;
        if (give_guard::Gun(SlotItem(slot))) return slot;
    }
    return 0;
}

void LogGiveGuard(const char* path, std::uintptr_t giver, std::uintptr_t receiver, std::uint32_t given, std::uint32_t offered,
                  give_guard::Verdict verdict) {
    if (g_giveGuardLines.fetch_add(1, std::memory_order_relaxed) >= 24) return;
    RM_LOGI("give guard: %s give of %04X (exchange %04X) from %08X to %08X: %s", path, static_cast<unsigned>(given),
            static_cast<unsigned>(offered), static_cast<unsigned>(giver), static_cast<unsigned>(receiver),
            give_guard::VerdictText(verdict));
}

int __stdcall GiveItemDetour(std::uintptr_t giver, std::uintptr_t receiver, int cell) {
    if (giver && receiver && giver != receiver && GiveGuardOn()) {
        const std::uint32_t given = SlotItem(GridRecordSlot(giver, cell, 0));
        const std::uintptr_t heldOut = HeldOutGun(receiver, false);
        const auto verdict = give_guard::Judge(true, given, SlotItem(heldOut));
        if (verdict == give_guard::Verdict::GunGiven) {
            LogGiveGuard("local", giver, receiver, given, SlotItem(heldOut), verdict);
            return 2;  // the game's own refusal: nothing changes hands
        }
        if (verdict == give_guard::Verdict::GunOffered) {
            LogGiveGuard("local", giver, receiver, given, SlotItem(heldOut), verdict);
            SafeStore<int>(heldOut + re5::off::kSlotEquipped, 0);  // put back: no exchange, the give goes on alone
        }
    }
    return g_origGiveItem(giver, receiver, cell);
}

void __fastcall NetGiveItemDetour(std::uintptr_t self, void* edx) {
    const std::uintptr_t giver = self ? ReadOr<std::uintptr_t>(self + 4, 0) : 0;
    // Only this PC's own player gives (the other PC's copy returns at once in the game's code: control 2). A gun held out in
    // exchange is the receiving PC's to put back (NetReceiveItemDetour): this PC's copy of it only counts the room.
    if (giver && ReadOr<int>(giver + re5::off::kPlayerControl, -1) == 0 && GiveGuardOn()) {
        const std::uint32_t given = SlotItem(GridRecordSlot(giver, -1, 1));
        if (give_guard::Judge(true, given, 0) == give_guard::Verdict::GunGiven) {
            LogGiveGuard("online", giver, 0, given, 0, give_guard::Verdict::GunGiven);
            return;  // before the game takes the record out or sends message 8: nothing changes hands
        }
    }
    g_origNetGiveItem(self, edx);
}

// The receiving PC's side of an online give (message 8, co-op handler 0x00786880): its own record held out in exchange goes
// back to the giver here, so a gun held out is put back first and the item arrives without the exchange (stacked, in a free
// cell, or sent back to the giver when there is no room: the game's own message 8 back).
void __fastcall NetReceiveItemDetour(std::uintptr_t self, void* edx, std::uintptr_t receiver, std::uint32_t item, std::uint32_t count) {
    if (receiver && ReadOr<int>(receiver + re5::off::kPlayerControl, -1) == 0 && GiveGuardOn()) {
        if (const std::uintptr_t heldOut = HeldOutGun(receiver, true)) {
            LogGiveGuard("online received", 0, receiver, item & 0xFFFF, SlotItem(heldOut), give_guard::Verdict::GunOffered);
            SafeStore<int>(heldOut + re5::off::kSlotEquipped, 0);
        }
    }
    g_origNetReceiveItem(self, edx, receiver, item, count);
}

// Developer: a unit's attach (uCoord vtable +0x34, 0x00489860: parent +0x18, joint +0x1C) to the
// probed parent (the local player), logged when its joint or parent changes, with the caller (dev
// "attachprobe"; 2026-11-19, a gun drawn nowhere: its joint 2 instead of the hand's).
using AttachFn = void(__fastcall*)(std::uintptr_t self, void* edx, std::uintptr_t parent, std::uint32_t joint);
AttachFn g_origAttach = nullptr;
std::atomic<std::uintptr_t> g_attachProbe{0};
std::atomic<int> g_attachProbeLines{0};

void __fastcall AttachDetour(std::uintptr_t self, void* edx, std::uintptr_t parent, std::uint32_t joint) {
    const std::uintptr_t probe = g_attachProbe.load(std::memory_order_relaxed);
    if (probe != 0 && parent == probe && self != 0) {
        const auto oldParent = *reinterpret_cast<std::uintptr_t*>(self + 0x18);
        const auto oldJoint = *reinterpret_cast<std::uint32_t*>(self + 0x1C);
        if ((oldParent != parent || oldJoint != joint) && g_attachProbeLines.fetch_add(1) < 300) {
            RM_LOGI("attach probe: %08X (vtable %08X) to joint %u (was %u, parent %s) from %08X", static_cast<unsigned>(self),
                    static_cast<unsigned>(*reinterpret_cast<std::uintptr_t*>(self)), joint, oldJoint,
                    oldParent == parent ? "same" : "new", static_cast<unsigned>(reinterpret_cast<std::uintptr_t>(_ReturnAddress())));
        }
    }
    g_origAttach(self, edx, parent, joint);
}

// The boss Jill's armour (SetActionArmor): ChangeAction (the base every character's request goes through, 0x00B59030,
// thiscall (id, net flag, other party, priority, int), ret 0x14) refuses her hurt reactions while she is in an armoured
// attack. A refusal is the game's own answer to a request below the current action's priority, so callers live with it.
using ChangeActionFn = std::uint8_t(__fastcall*)(std::uintptr_t self, void* edx, int id, int net, std::uintptr_t other, int priority,
                                                int extra);
ChangeActionFn g_origChangeAction = nullptr;
std::atomic<std::uintptr_t> g_armoredUnit{0};
std::atomic<int> g_armorRefusals{0};
// The boss Jill who cannot be saved (SetNoRescue): every step of the story's rescue refused (boss_armor.h RescueStep).
std::atomic<std::uintptr_t> g_noRescueUnit{0};
std::atomic<int> g_rescueRefusals{0};
// An online arena's boss whose own death is refused (SetDeathRefused; online_bosses.h RefusedDeath, 2026-12-20: Uroboros
// Aheri's cEm42ActDead, whose end removes her under the results).
std::atomic<std::uintptr_t> g_deathRefusedUnit{0};
std::atomic<int> g_deathRefusals{0};
// A Nightmare's crew whose grabs never finish a player (SetCrewNoFinish; the Nightmare U-8 rework workshop, answered 2026-12-28:
// "a Licker's pounce can't finish you"). A Licker's pounce is cEm32ActAtkMount, its hold on the player lying under it
// cEm32ActMountHold and its end cEm32ActMountFinish (ids 0x26, 0x28, 0x29 of its table 0x00F77EC0), a scripted kill: that
// action's start (0x0089B820) sets the player's second death word (+0x2D98 |= 2) and asks for the death (0x0076D9F0) with no
// hit, so no damage hook sees it (the user's death of 2026-12-28 00:36:43.9 at 314 health). Asked for, it becomes the Licker's
// flinch cEm32ActDmgS (0x2C), the action the game frees a tongue's victim with (0x00888C90): its start sets the Licker's hurt
// flag (+0x1BB4 = 0x10000, 0x0089BDE0), on which the player's cEm32PlEvent_MountHold ends and asks the player's action 0x97
// (0x00889370): up again. verified-static.
std::atomic<bool> g_crewNoFinish{false};
std::atomic<int> g_crewFinishesTurned{0};

// The flinch a Licker's MountFinish at `id` of `self`'s table turns into (FinishTurnedTo), or -1 for any other action.
int FinishTurnedTo(std::uintptr_t self, int id) {
    const auto count = ReadOr<std::uint32_t>(self + re5::off::kCharActionCount, 0);
    const auto data = ReadOr<std::uintptr_t>(self + re5::off::kCharActionData, 0);
    if (static_cast<std::uint32_t>(id) >= count || count > 512 || !data) return -1;
    const auto action = ReadOr<std::uintptr_t>(data + static_cast<std::size_t>(id) * 4, 0);
    if (!action || engine::ClassName(action) != "cEm32ActMountFinish") return -1;
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto a = ReadOr<std::uintptr_t>(data + static_cast<std::size_t>(i) * 4, 0);
        if (a && engine::ClassName(a) == "cEm32ActDmgS") return static_cast<int>(i);
    }
    return -1;
}

// Nightmare Jill's clone (SetCloneRules, jill_pair.h; the Nightmare Jill workshop, 2026-12-18: Jill's flinch rule for her too):
// her reels (cEm83ActDmg...) refused unless an explosion or the mod's own flinch allows one (AllowCloneHurt, until a tick
// count), all of them in an armoured attack (SetCloneArmor), and a player's grab of her refused (no_rescue, as Jill's). The mod
// turns a refused reel into a roll (mod.cpp DriveJillClone).
std::atomic<std::uintptr_t> g_cloneUnit{0};
std::atomic<bool> g_cloneShrug{false};
std::atomic<bool> g_cloneNoGrab{false};
std::atomic<bool> g_cloneArmoured{false};
std::atomic<std::uint64_t> g_cloneHurtUntil{0};
std::atomic<int> g_cloneShrugRefusals{0};
std::atomic<int> g_cloneArmorRefusals{0};
std::atomic<int> g_cloneGrabRefusals{0};
// Her move held against her own brain (SetCloneHold, jillpair::HoldRefuses; Discord "Jill's Clone is uh... special",
// 2026-12-25: her brain's Walk ended every burst the mod raised, and its runs): the kind, until a tick count.
std::atomic<int> g_cloneHold{0};
std::atomic<std::uint64_t> g_cloneHoldUntil{0};
std::atomic<int> g_cloneHoldRefusals{0};

// Her prompts with them (2026-12-21, online, arena 8; the user: "Jill is weird and when you press to grab the character stays in
// place"): the grab's button put the player in their waiting pose (cOmEventPL_ActPre) before Jill was asked for her part, which
// the refusal above turned away, so they stood there until something hit them. A boss who cannot be saved offers no prompt.
// Solo and both PCs online: the guest's PC sets the rule on its copy too.
using PromptOfferedFn = std::uint8_t(__cdecl*)(std::uintptr_t enemy, std::uint32_t player);
PromptOfferedFn g_origJillGrabPrompt = nullptr;
PromptOfferedFn g_origJillCallPrompt = nullptr;
PromptOfferedFn g_origCloneGrabPrompt = nullptr;

bool PromptRefused(std::uintptr_t enemy) {
    if (enemy == 0) return false;
    const bool refused = enemy == g_noRescueUnit.load(std::memory_order_relaxed) ||
                         (g_cloneNoGrab.load(std::memory_order_relaxed) && enemy == g_cloneUnit.load(std::memory_order_relaxed));
    static std::array<std::atomic<std::uintptr_t>, 2> told{};  // Jill and her clone, side by side in the Nightmare's fight
    if (refused && told[enemy == g_noRescueUnit.load(std::memory_order_relaxed) ? 0 : 1].exchange(enemy) != enemy)
        RM_LOGI("boss: no grab prompt on %s %08X: this one cannot be saved", engine::ClassName(enemy).c_str(), static_cast<unsigned>(enemy));
    return refused;
}
std::uint8_t __cdecl JillGrabPromptDetour(std::uintptr_t enemy, std::uint32_t player) {
    return PromptRefused(enemy) ? 0 : g_origJillGrabPrompt(enemy, player);
}
std::uint8_t __cdecl JillCallPromptDetour(std::uintptr_t enemy, std::uint32_t player) {
    return PromptRefused(enemy) ? 0 : g_origJillCallPrompt(enemy, player);
}
std::uint8_t __cdecl CloneGrabPromptDetour(std::uintptr_t enemy, std::uint32_t player) {
    return PromptRefused(enemy) ? 0 : g_origCloneGrabPrompt(enemy, player);
}

std::uint8_t __fastcall ChangeActionDetour(std::uintptr_t self, void* edx, int id, int net, std::uintptr_t other, int priority, int extra) {
    if (t_reactionRefused && self != 0) {
        // A hit taken without a reaction: its reaction (0x84-0x9C, 0xAE; on the reacting player or the player of its index) left
        // out, the player's own action going on. Unless the call put him at the dying line after the damage (an instant kill's
        // SetHp(0), hit record +0x3C bits 0x4000000/0x10000000): his fall or death is the game's (the second read, 2026-12-29).
        if (const auto hp = engine::ReadHp(t_reactingPlayer); hp && hp->hp <= re5::off::kPlayerDownAtHp) {
            t_reactionRefused = false;
            RM_LOGI("hit reaction: a hit taken without a reaction left him at %d health: action %02X goes through", hp->hp, id);
            return g_origChangeAction(self, edx, id, net, other, priority, extra);
        }
        const int n = g_reactionRefusals.fetch_add(1, std::memory_order_relaxed);
        if (n < 40) {
            RM_LOGI("hit reaction: action %02X refused on %s (a hit taken without a reaction; its own action %s goes on)", id,
                    self == t_reactingPlayer ? "the hit player" : engine::ClassName(self).c_str(), engine::CurrentActionName(self).c_str());
        }
        return 0;
    }
    if (id >= 0 && self != 0 && g_crewNoFinish.load(std::memory_order_relaxed)) {
        if (const int flinch = FinishTurnedTo(self, id); flinch >= 0) {
            g_crewFinishesTurned.fetch_add(1, std::memory_order_relaxed);
            id = flinch;
        }
    }
    const std::uintptr_t armored = g_armoredUnit.load(std::memory_order_relaxed);
    const std::uintptr_t noRescue = g_noRescueUnit.load(std::memory_order_relaxed);
    const std::uintptr_t clone = g_cloneUnit.load(std::memory_order_relaxed);
    const std::uintptr_t deathRefused = g_deathRefusedUnit.load(std::memory_order_relaxed);
    if (id >= 0 && self != 0 && (self == armored || self == noRescue || self == clone || self == deathRefused)) {
        const auto count = ReadOr<std::uint32_t>(self + re5::off::kCharActionCount, 0);
        const auto data = ReadOr<std::uintptr_t>(self + re5::off::kCharActionData, 0);
        const auto action = static_cast<std::uint32_t>(id) < count && count <= 512 && data
                                ? ReadOr<std::uintptr_t>(data + static_cast<std::size_t>(id) * 4, 0)
                                : 0;
        const std::string name = action ? engine::ClassName(action) : std::string();
        if (self == deathRefused && rmre5::online_bosses::RefusedDeath(name)) {
            g_deathRefusals.fetch_add(1, std::memory_order_relaxed);
            return 0;
        }
        if (self == noRescue && bossarmor::RescueStep(name)) {
            g_rescueRefusals.fetch_add(1, std::memory_order_relaxed);
            return 0;
        }
        if (self == armored && bossarmor::HurtReaction(name)) {
            g_armorRefusals.fetch_add(1, std::memory_order_relaxed);
            return 0;
        }
        if (self == clone) {
            if (g_cloneNoGrab.load(std::memory_order_relaxed) && jillpair::GrabStep(name)) {
                g_cloneGrabRefusals.fetch_add(1, std::memory_order_relaxed);
                return 0;
            }
            if (jillpair::HurtReaction(name) && jillpair::Refused(engine::CurrentActionName(self), name)) {
                if (g_cloneArmoured.load(std::memory_order_relaxed)) {
                    g_cloneArmorRefusals.fetch_add(1, std::memory_order_relaxed);
                    return 0;
                }
                if (g_cloneShrug.load(std::memory_order_relaxed) && GetTickCount64() >= g_cloneHurtUntil.load(std::memory_order_relaxed)) {
                    g_cloneShrugRefusals.fetch_add(1, std::memory_order_relaxed);
                    return 0;
                }
            }
            const auto hold = static_cast<jillpair::Hold>(g_cloneHold.load(std::memory_order_relaxed));
            if (hold != jillpair::Hold::None && !engine::InModActionRequest() &&
                GetTickCount64() < g_cloneHoldUntil.load(std::memory_order_relaxed) && jillpair::HoldRefuses(hold, name)) {
                g_cloneHoldRefusals.fetch_add(1, std::memory_order_relaxed);
                return 0;
            }
        }
    }
    return g_origChangeAction(self, edx, id, net, other, priority, extra);
}

bool Hook(std::uintptr_t target, void* detour, void** original, const char* name) {
    auto* fn = reinterpret_cast<void*>(target);
    MH_STATUS status = CreateHookWaiting(fn, detour, original);
    if (status == MH_OK) {
        status = MH_QueueEnableHook(fn);
    }
    if (status != MH_OK) {
        RM_LOGE("hook %s at 0x%08X failed: %s", name, static_cast<unsigned>(target), MH_StatusToString(status));
        return false;
    }
    RM_LOGI("hook %s at 0x%08X queued", name, static_cast<unsigned>(target));
    return true;
}

}  // namespace

bool InstallCombatHooks() {
    const auto& caps = engine::Caps();
    if (!caps.enemyOnHit || !caps.characterSubHp || !caps.playerSubHp || !caps.hitAttacker || !caps.players) {
        RM_LOGE("combat hooks skipped: required signatures missing");
        return false;
    }
    bool ok = Hook(re5::addr::kFnEnemyOnHit, reinterpret_cast<void*>(&EnemyOnHitDetour),
                   reinterpret_cast<void**>(&g_origEnemyOnHit), "uEnemy::OnHit");
    ok = ok && Hook(re5::addr::kFnCharacterSubHp, reinterpret_cast<void*>(&CharacterSubHpDetour),
                    reinterpret_cast<void**>(&g_origCharacterSubHp), "uCharacter::SubHp");
    ok = ok && Hook(re5::addr::kFnPlayerSubHp, reinterpret_cast<void*>(&PlayerSubHpDetour),
                    reinterpret_cast<void**>(&g_origPlayerSubHp), "uPlayer::SubHp");
    if (ok && caps.playerAddHp) {
        Hook(re5::addr::kFnPlayerAddHp, reinterpret_cast<void*>(&PlayerAddHpDetour),
             reinterpret_cast<void**>(&g_origPlayerAddHp), "uPlayer::AddHp");
    }
    if (ok && caps.bossGunfire) {
        Hook(re5::addr::kFnEm82MayHurt, reinterpret_cast<void*>(&Em82MayHurtDetour), reinterpret_cast<void**>(&g_origEm82MayHurt),
             "uEm82 may-hurt (a run's boss takes gunfire)");
        if (engine::Caps().em82Tuning) {
            Hook(re5::addr::kFnEm82SetPose, reinterpret_cast<void*>(&Em82SetPoseDetour), reinterpret_cast<void**>(&g_origEm82SetPose),
                 "uEm82 form switch (a run's boss keeps his own body and hit shapes)");
        }
    }
    if (ok && caps.bossNoRefill) {
        Hook(re5::addr::kFnEm41Update, reinterpret_cast<void*>(&Em41UpdateDetour), reinterpret_cast<void**>(&g_origEm41Update),
             "uEm41 update (a run's boss keeps the damage it takes)");
    }
    if (ok && caps.actions) {
        Hook(re5::addr::kFnChangeAction, reinterpret_cast<void*>(&ChangeActionDetour), reinterpret_cast<void**>(&g_origChangeAction),
             "ChangeAction (the boss Jill's armoured attacks refuse her hurt reactions)");
        if (caps.playerHitReaction) {
            Hook(re5::addr::kFnPlayerHitReaction, reinterpret_cast<void*>(&PlayerHitReactionDetour),
                 reinterpret_cast<void**>(&g_origPlayerHitReaction), "the player's hit reaction (a hit taken without one: none)");
        }
    }
    if (ok && caps.jillPrompts) {
        Hook(re5::addr::kFnJillGrabPrompt, reinterpret_cast<void*>(&JillGrabPromptDetour), reinterpret_cast<void**>(&g_origJillGrabPrompt),
             "the boss Jill's grab prompt (none on one who cannot be saved)");
        Hook(re5::addr::kFnJillCallPrompt, reinterpret_cast<void*>(&JillCallPromptDetour), reinterpret_cast<void**>(&g_origJillCallPrompt),
             "the boss Jill's call prompt");
        Hook(re5::addr::kFnCloneGrabPrompt, reinterpret_cast<void*>(&CloneGrabPromptDetour), reinterpret_cast<void**>(&g_origCloneGrabPrompt),
             "Jill's clone's grab prompt");
    }
    if (ok && caps.partnerDeath) {
        Hook(re5::addr::kFnPlayerDeathEvent, reinterpret_cast<void*>(&DeathEventDetour), reinterpret_cast<void**>(&g_origDeathEvent),
             "player execution (a computer partner's does not end the run)");
    }
    if (ok && caps.gameOverCheck) {
        Hook(re5::addr::kFnGameOverCheck, reinterpret_cast<void*>(&GameOverCheckDetour), reinterpret_cast<void**>(&g_origGameOverCheck),
             "game-over check (a co-op run's game over waits for the last player standing)");
    }
    if (ok && caps.appRequest) {
        Hook(re5::addr::kFnAppRequest, reinterpret_cast<void*>(&AppRequestDetour), reinterpret_cast<void**>(&g_origAppRequest),
             "application request (a co-op run's game over waits for the last player standing)");
    }
    if (ok && caps.wpSlotUiVisible) {
        Hook(re5::addr::kFnWpSlotUiVisible, reinterpret_cast<void*>(&WpSlotUiVisibleDetour), reinterpret_cast<void**>(&g_origWpSlotUiVisible),
             "inventory grid visibility (a co-op fall keeps the other player's inventory)");
    }
    if (ok && caps.pickupPartner) {
        RM_LOGI("may-take-item check: its partner lookup %s (a co-op fall keeps the other player's pickups)",
                SetPickupPartnerPatch(true) ? "goes through the mod" : "left as it is (bytes not as expected)");
    }
    if (ok && caps.weskerTaunt) {
        RM_LOGI("wesker taunt: L3+R3 %s", SetWeskerTauntPatch(true) ? "is his taunt (the speed dash and its health cost are gone)"
                                                                    : "left to the game's speed dash (bytes not as expected)");
    } else if (ok) {
        RM_LOGW("wesker taunt: the dash's choice is not the known code; L3+R3 stays the game's speed dash");
    }
    if (ok && caps.playerGameOver) {
        Hook(re5::addr::kFnPlayerGameOver, reinterpret_cast<void*>(&PlayerGameOverDetour), reinterpret_cast<void**>(&g_origPlayerGameOver),
             "player's own game over (a co-op fall does not end the match for the other player)");
    }
    if (ok && caps.playerMayAct) {
        Hook(re5::addr::kFnPlayerMayAct, reinterpret_cast<void*>(&PlayerMayActDetour), reinterpret_cast<void**>(&g_origPlayerMayAct),
             "player may-act check (a co-op fall keeps the other player's inventory)");
    }
    if (ok && caps.cockpitRings) {
        // RE5 Photo Mode checks this function's first bytes before it hooks: with it loaded, the hook comes after (late_hooks.h).
        const MH_STATUS status = latehooks::Queue(re5::addr::kFnCockpitRingsCheck, reinterpret_cast<void*>(&CockpitRingsDetour),
                                                  reinterpret_cast<void**>(&g_origCockpitRings), "cockpit weapon rings check");
        if (status == MH_OK) {
            RM_LOGI("hook cockpit weapon rings check (a co-op fall keeps the other player's rings) at 0x%08X queued",
                    static_cast<unsigned>(re5::addr::kFnCockpitRingsCheck));
        } else {
            RM_LOGE("hook cockpit weapon rings check at 0x%08X failed: %s", static_cast<unsigned>(re5::addr::kFnCockpitRingsCheck),
                    MH_StatusToString(status));
        }
    }
    if (ok && caps.besidePictures) {
        // A unique beside its base gun: its own picture in the ring and the grid (late_hooks.h, as the rings check above).
        const struct {
            std::uintptr_t target;
            void* detour;
            void** original;
            const char* what;
        } hud[] = {{re5::addr::kFnCockpitRingPicture, reinterpret_cast<void*>(&RingPictureDetour), reinterpret_cast<void**>(&g_origRingPicture),
                    "cockpit ring picture"},
                   {re5::addr::kFnWpSlotCells, reinterpret_cast<void*>(&WpSlotCellsDetour), reinterpret_cast<void**>(&g_origWpSlotCells),
                    "inventory grid cells"}};
        for (const auto& h : hud) {
            const MH_STATUS status = latehooks::Queue(h.target, h.detour, h.original, h.what);
            if (status == MH_OK) {
                RM_LOGI("hook %s (a unique's own picture beside its base gun) at 0x%08X queued", h.what, static_cast<unsigned>(h.target));
            } else {
                RM_LOGE("hook %s at 0x%08X failed: %s", h.what, static_cast<unsigned>(h.target), MH_StatusToString(status));
            }
        }
    } else if (ok) {
        RM_LOGW("beside: the HUD's item picture code is not the one expected; a unique beside its base gun shows its base gun's picture");
    }
    if (ok && caps.playerDeathChecks) {
        Hook(re5::addr::kFnPlayerDeadOrFrozen, reinterpret_cast<void*>(&DeadOrFrozenDetour), reinterpret_cast<void**>(&g_origDeadOrFrozen),
             "player dead-or-frozen check (a co-op fall does not freeze the other player)");
        Hook(re5::addr::kFnPlayerInDeath, reinterpret_cast<void*>(&InDeathDetour), reinterpret_cast<void**>(&g_origInDeath),
             "player death-sequence check (a co-op fall does not freeze the other player)");
    }
    if (ok && caps.appRequestWord) {
        Hook(re5::addr::kFnAppRequestWord, reinterpret_cast<void*>(&AppRequestWordDetour), reinterpret_cast<void**>(&g_origAppRequestWord),
             "application request words (a co-op fall does not stop the other player's input)");
    }
    if (ok && caps.mercEndEvent) {
        Hook(re5::addr::kFnMercEndEvent, reinterpret_cast<void*>(&MercEndDetour), reinterpret_cast<void**>(&g_origMercEnd),
             "match end message (a co-op player's fall does not end the match for the other)");
    }
    if (ok && caps.em0bLetGo) {
        Hook(re5::addr::kFnEm0bDieCatchBombStart, reinterpret_cast<void*>(&Em0bDieCatchBombDetour), reinterpret_cast<void**>(&g_origEm0bDieCatchBomb),
             "Bui Kichwa death mid-leap (lets go only of a player it holds)");
    }
    if (ok && caps.bossBrain) {
        Hook(re5::addr::kFnEm40CanDive, reinterpret_cast<void*>(&Em40CanDiveDetour), reinterpret_cast<void**>(&g_origEm40CanDive),
             "uEm40 may-dive (a run has one player)");
    }
    if (ok && caps.flameStream) {
        Hook(re5::addr::kFnWp21Fire, reinterpret_cast<void*>(&Wp21FireDetour), reinterpret_cast<void**>(&g_origWp21Fire),
             "uWp21 fire (an element's look in place of the flame)");
    }
    if (ok && caps.flameCharge) {
        Hook(re5::addr::kFnWp21Charge, reinterpret_cast<void*>(&Wp21ChargeDetour), reinterpret_cast<void**>(&g_origWp21Charge),
             "uWp21 charge mode (never in a run: the story's pump)");
    }
    if (ok && caps.giveGuard) {
        Hook(re5::addr::kFnGiveItem, reinterpret_cast<void*>(&GiveItemDetour), reinterpret_cast<void**>(&g_origGiveItem),
             "give to the partner (a run's guns stay with their owner)");
        Hook(re5::addr::kFnNetGiveItem, reinterpret_cast<void*>(&NetGiveItemDetour), reinterpret_cast<void**>(&g_origNetGiveItem),
             "online give to the partner (a run's guns stay with their owner)");
        Hook(re5::addr::kFnNetReceiveItem, reinterpret_cast<void*>(&NetReceiveItemDetour),
             reinterpret_cast<void**>(&g_origNetReceiveItem), "online give received (a gun held out in exchange is put back)");
    }
    if (ok && caps.hitCheckProbe) {
        Hook(re5::addr::kFnEnemyHitCheck, reinterpret_cast<void*>(&HitCheckDetour), reinterpret_cast<void**>(&g_origHitCheck),
             "enemy hit check (developer probe)");
    }
    g_status.combat = ok;
    return ok;
}

void SetCoopDeathHold(bool on) {
    if (g_coopDeathHold.exchange(on) != on) RM_LOGI("co-op: a fallen player %s the match", on ? "no longer ends" : "ends");
}

void SetOnlineDeathPair(std::uintptr_t owner, int ownerSlot, std::uintptr_t peer, int peerSlot, bool host, bool travelArmed,
                        bool travelEnding) {
    g_onlineDeathOwnerSlot = ownerSlot;
    g_onlineDeathPeerSlot = peerSlot;
    g_onlineDeathPeer = peer;
    g_onlineTravelHost = host;
    g_onlineTravelArmed = owner && travelArmed;
    g_onlineReplayEnding = owner && travelArmed && travelEnding;
    g_onlineDeathSeen = GetTickCount64();
    g_onlineDeathOwner = owner;
}

OnlinePairNow ReadOnlinePairNow() {
    OnlinePairNow now;
    if (!g_onlineDeathOwner.load()) return now;
    const auto pair = ReadOnlineDeathPair(true);
    now.listed = pair.sides.valid;
    now.hidden = pair.Survivor() && pair.Fallen() != 0;
    return now;
}

void KeepOnlineDeathPair(bool travelArmed, bool travelEnding) {
    if (!g_onlineDeathOwner.load()) return;
    g_onlineTravelArmed = travelArmed;
    g_onlineReplayEnding = travelArmed && travelEnding;
    g_onlineDeathSeen = GetTickCount64();
}

std::uint32_t PartnerMatchEndsPassed() { return g_partnerEndsPassed.load(); }

void SetCoopMatchEndWanted(bool wanted) { g_coopEndWanted = wanted; }
void SetDeathEventPass(bool pass) { g_deathEventPass = pass; }
std::uintptr_t GameTask() {
    const auto root = ReadOr<std::uintptr_t>(re5::addr::kLinkUnitRoot, 0);
    const auto game = root ? ReadOr<std::uintptr_t>(root + re5::addr::kGameTaskOffset, 0) : 0;
    return game && engine::ClassName(game) == "aGame" ? game : 0;
}

int GamePlayerOff(int player) {
    const auto game = GameTask();
    const auto bytes = game && player >= 0 && player < 4 ? ReadOr<std::uintptr_t>(game + re5::addr::kGamePlayerOffBytes, 0) : 0;
    return bytes ? ReadOr<std::uint8_t>(bytes + static_cast<std::uintptr_t>(player), 0) : -1;
}

// The call (E8 rel32) at re5::addr::kPickupPartnerCall: to PickupPartner, or back to the game's own
// partner lookup. True when the call is as asked.
bool SetPickupPartnerPatch(bool on) {
    if (!engine::Caps().pickupPartner) return false;
    const std::uintptr_t site = re5::addr::kPickupPartnerCall;
    const auto bytesFor = [site](std::uintptr_t target, unsigned char out[5]) {
        const std::int32_t rel = static_cast<std::int32_t>(target - (site + 5));
        out[0] = 0xE8;
        std::memcpy(out + 1, &rel, sizeof(rel));
    };
    unsigned char game[5], mod[5];
    bytesFor(re5::addr::kFnPlayerPartner, game);
    bytesFor(reinterpret_cast<std::uintptr_t>(&PickupPartner), mod);
    const auto hex = [](const unsigned char b[5]) {
        char text[16];
        std::snprintf(text, sizeof(text), "%02X %02X %02X %02X %02X", b[0], b[1], b[2], b[3], b[4]);
        return std::string(text);
    };
    const unsigned char* want = on ? mod : game;
    if (BytesMatch(site, hex(want).c_str())) return true;
    return engine::WriteCode(site, hex(on ? game : mod).c_str(), want, 5);
}

// Wesker's L3+R3 (the Wesker and Uroboros Wesker workshop, 2026-12-28, the user: "I can't taunt with him, using R3 L3 I get his
// running that consumes health"; their pick: "taunt only", for all three Weskers): the game's choice of his speed dash starts
// the taunt instead, at any health (re5_layout.h kWeskerDashCall). Two writes: the dash's start call (E8 rel32) to the taunt's,
// and the health check's JLE (7E 24) to two NOPs; off puts both back.
bool SetWeskerTauntPatch(bool on) {
    if (!engine::Caps().weskerTaunt) return false;
    const auto callTo = [](std::uintptr_t target, unsigned char out[5]) {
        const std::int32_t rel = static_cast<std::int32_t>(target - (re5::addr::kWeskerDashCall + 5));
        out[0] = 0xE8;
        std::memcpy(out + 1, &rel, sizeof(rel));
    };
    unsigned char dash[5], taunt[5];
    callTo(re5::addr::kFnStartKneeBazookaFor, dash);
    callTo(re5::addr::kFnStartProvokeFor, taunt);
    const auto hex = [](const unsigned char* b, std::size_t n) {
        std::string text;
        char part[4];
        for (std::size_t i = 0; i < n; ++i) {
            std::snprintf(part, sizeof(part), i ? " %02X" : "%02X", b[i]);
            text += part;
        }
        return text;
    };
    static const unsigned char kJle[2] = {0x7E, 0x24}, kNops[2] = {0x90, 0x90};
    const unsigned char* wantCall = on ? taunt : dash;
    const unsigned char* wantJump = on ? kNops : kJle;
    const bool callOk = BytesMatch(re5::addr::kWeskerDashCall, hex(wantCall, 5).c_str()) ||
                        engine::WriteCode(re5::addr::kWeskerDashCall, hex(on ? dash : taunt, 5).c_str(), wantCall, 5);
    const bool jumpOk = callOk && (BytesMatch(re5::addr::kWeskerDashHpJump, hex(wantJump, 2).c_str()) ||
                                   engine::WriteCode(re5::addr::kWeskerDashHpJump, hex(on ? kJle : kNops, 2).c_str(), wantJump, 2));
    return callOk && jumpOk;
}

void SetCoopStanding(std::uintptr_t first, std::uintptr_t second) {
    g_standing[0] = first;
    g_standing[1] = second;
}

void SetBesidePictures(std::vector<BesidePicture> pictures) {
    std::lock_guard lock(g_besidePicturesMutex);
    if (pictures == g_besidePictures) return;
    g_besidePictures = std::move(pictures);
    g_anyBesidePicture = !g_besidePictures.empty();
}

void SetFlameStreamSound(bool on) { g_streamSound = on; }

void SetFlameStream(int seat, std::uintptr_t unit, const std::string& path, const std::string& companion, bool loops, float scale) {
    std::lock_guard lock(g_streamMutex);
    StreamLook* s = StreamOfSeat(seat);
    if (s == nullptr) return;
    const std::uintptr_t want = path.empty() ? 0 : unit;
    if (want == s->unit && path == s->path && companion == s->companion && loops == s->loops && scale == s->scale) return;
    StopStreamLookLocked(*s);
    s->unit = want;
    s->path = want != 0 ? path : std::string();
    s->companion = want != 0 ? companion : std::string();
    s->loops = loops;
    s->scale = scale;
    s->firedAt = 0;
    s->fireLogs = 0;
}

unsigned long FlameStreamFiredAt(int seat) {
    std::lock_guard lock(g_streamMutex);
    const StreamLook* s = StreamOfSeat(seat);
    return s != nullptr ? s->firedAt : 0;
}

std::uint32_t FlameStreamIdOf(int seat) {
    std::lock_guard lock(g_streamMutex);
    const StreamLook* s = StreamOfSeat(seat);
    if (s == nullptr || s->unit == 0 || ReadOr<std::uintptr_t>(s->unit, 0) != re5::addr::kVtableWp21) return 0;
    return ReadOr<std::uint32_t>(s->unit + re5::off::kWp21StreamEffect, 0);
}

void KeepFlameStreamLook(int seat, bool firing) {
    std::lock_guard lock(g_streamMutex);
    StreamLook* found = StreamOfSeat(seat);
    if (found == nullptr) return;
    StreamLook& s = *found;
    if (!firing || s.unit == 0 || s.path.empty()) {
        StopStreamLookLocked(s);
        return;
    }
    // A look that keeps going (a recoloured flame) is started by the pull's fire and left alone while
    // firing (2026-11-11: started again every 0.3 s, its opening burst flashed the whole screen; the
    // user: "can you make the particles way lesser? the whole screen flashes"). Only when there was
    // no fire (the look set while firing) is one started.
    if (s.loops) {
        if (s.effect == 0) RefreshStreamLookLocked(s, true);
        return;
    }
    if (GetTickCount() - s.firedAt < kStreamLookRestartMs) return;  // its fires start it again
    RefreshStreamLookLocked(s, false);
}

void SetPartnerUnit(std::uintptr_t unit, int which) {
    (which == 1 ? g_partnerUnit2 : g_partnerUnit) = unit;
    g_partnerDeathLogged = 0;
}

void SetPartnerStaysUp(bool on) { g_partnerStaysUp = on; }

void SetBossTakesGunfire(std::uintptr_t unit) {
    if (g_gunfireBoss.exchange(unit) != unit) {
        g_gunfireLogged = 0;
        g_em41Logged = 0;
    }
}

void SetBossAddUnits(const std::vector<std::uintptr_t>& units) {
    for (int i = 0; i < kBossAddSlots; ++i) {
        g_bossAdds[i].store(i < static_cast<int>(units.size()) ? units[static_cast<std::size_t>(i)] : 0, std::memory_order_relaxed);
    }
}

void SetRunMatchHooks(bool on) { g_runMatchHooks.store(on, std::memory_order_relaxed); }

void SetBossKeepsLastHealth(std::uintptr_t unit) { g_lastHealthBoss.store(unit, std::memory_order_relaxed); }

void SetGuardedUnit(std::uintptr_t unit) { g_guardedUnit.store(unit, std::memory_order_relaxed); }

void SetToughUnit(std::uintptr_t unit, float scale) {
    const bool on = unit != 0 && std::isfinite(scale) && scale > 0.0f && scale < 1.0f;
    g_toughScale.store(on ? scale : 1.0f, std::memory_order_relaxed);
    g_toughUnit.store(on ? unit : 0, std::memory_order_relaxed);
}

std::pair<int, int> TakeGuardedRefusals() {
    return {g_guardedRefused.exchange(0, std::memory_order_relaxed), g_guardedRefusedDamage.exchange(0, std::memory_order_relaxed)};
}

void SetBossBodyShare(float share) { g_bossBodyShare.store(std::clamp(share, 0.0f, 1.0f), std::memory_order_relaxed); }

void SetActionArmor(std::uintptr_t unit) { g_armoredUnit.store(unit, std::memory_order_relaxed); }

int TakeArmorRefusals() { return g_armorRefusals.exchange(0, std::memory_order_relaxed); }

void SetNoRescue(std::uintptr_t unit) { g_noRescueUnit.store(unit, std::memory_order_relaxed); }
void SetDeathRefused(std::uintptr_t unit) { g_deathRefusedUnit.store(unit, std::memory_order_relaxed); }
void SetCrewNoFinish(bool on) { g_crewNoFinish.store(on, std::memory_order_relaxed); }
int TakeCrewFinishesTurned() { return g_crewFinishesTurned.exchange(0, std::memory_order_relaxed); }

void SetCloneRules(std::uintptr_t unit, bool shrug, bool noGrab) {
    g_cloneShrug.store(shrug, std::memory_order_relaxed);
    g_cloneNoGrab.store(noGrab, std::memory_order_relaxed);
    if (unit == 0) {
        g_cloneArmoured.store(false, std::memory_order_relaxed);
        g_cloneHold.store(0, std::memory_order_relaxed);
    }
    g_cloneUnit.store(unit, std::memory_order_relaxed);
}

void SetCloneHold(int hold, unsigned ms) {
    g_cloneHoldUntil.store(hold != 0 ? GetTickCount64() + ms : 0, std::memory_order_relaxed);
    g_cloneHold.store(hold, std::memory_order_relaxed);
}

int TakeCloneHoldRefusals() { return g_cloneHoldRefusals.exchange(0, std::memory_order_relaxed); }

void SetCloneArmor(bool on) { g_cloneArmoured.store(on, std::memory_order_relaxed); }

void AllowCloneHurt(unsigned ms) { g_cloneHurtUntil.store(GetTickCount64() + ms, std::memory_order_relaxed); }

CloneRefusals TakeCloneRefusals() {
    CloneRefusals r;
    r.shrugged = g_cloneShrugRefusals.exchange(0, std::memory_order_relaxed);
    r.armoured = g_cloneArmorRefusals.exchange(0, std::memory_order_relaxed);
    r.grabs = g_cloneGrabRefusals.exchange(0, std::memory_order_relaxed);
    return r;
}

void SetJillPair(std::uintptr_t a, std::uintptr_t b) {
    g_pairA.store(a, std::memory_order_relaxed);
    g_pairB.store(b, std::memory_order_relaxed);
}

int TakePairHitsDropped() { return g_pairHitsDropped.exchange(0, std::memory_order_relaxed); }

int TakeRescueRefusals() { return g_rescueRefusals.exchange(0, std::memory_order_relaxed); }
int TakeDeathRefusals() { return g_deathRefusals.exchange(0, std::memory_order_relaxed); }

bool InstallAttachProbe() {
    if (!engine::Caps().twinGuns) return false;  // the unit_attach signature with the others
    return Hook(re5::addr::kFnUnitAttach, reinterpret_cast<void*>(&AttachDetour), reinterpret_cast<void**>(&g_origAttach),
                "unit attach (developer probe)");
}

bool SetAttachProbe(std::uintptr_t parent) {
    g_attachProbeLines = 0;
    g_attachProbe = g_origAttach != nullptr ? parent : 0;
    return g_origAttach != nullptr;
}

void SetHitProbe(std::uintptr_t unit) {
    g_hitProbeLines = 0;
    g_hitProbe = g_origHitCheck != nullptr ? unit : 0;
}

}  // namespace rmre5
