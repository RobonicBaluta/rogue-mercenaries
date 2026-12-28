// Enemy director: spawn gate and spawning. See director.h.

#include "director.h"
#include "hook_create.h"

#include <windows.h>
#include <intrin.h>

#include <MinHook.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <map>
#include <mutex>
#include <set>
#include <cstring>
#include <utility>
#include <limits>
#include <string>

#include "engine.h"
#include "log.h"
#include "majini_look.h"
#include "memory.h"
#include "re5_layout.h"
#include "resources.h"

namespace rmre5::director {

std::optional<std::uintptr_t> RegisteredDynamicEnemy(std::uint16_t id) {
    if (!engine::Caps().buildIdentity) return std::nullopt;
    std::uintptr_t manager = 0, records = 0;
    std::uint32_t count = 0;
    if (!SafeRead(re5::addr::kSEnemyInstance, manager) || !manager ||
        manager > std::numeric_limits<std::uintptr_t>::max() - 0x84 ||
        !SafeRead(manager + 0x80, records) || !SafeRead(manager + 0x84, count) ||
        count > 65536u || (records && records < 0x10000) || (count && !records)) return std::nullopt;

    constexpr std::uintptr_t stride = 12;
    constexpr std::uintptr_t unitOffset = 8;
    if (count) {
        const auto endOffset = static_cast<std::uintptr_t>(count - 1) * stride + unitOffset + sizeof(std::uintptr_t) - 1;
        if (records > std::numeric_limits<std::uintptr_t>::max() - endOffset) return std::nullopt;
    }
    std::uintptr_t unit = 0;
    const bool inRange = static_cast<std::uint32_t>(id) < count;
    const auto entry = inRange ? records + static_cast<std::uintptr_t>(id) * stride + unitOffset : 0;
    if (inRange && !SafeRead(entry, unit)) return std::nullopt;

    // A concurrent stage change may replace the manager or its table. Double
    // check the metadata and value; this is still only a point-in-time read.
    std::uintptr_t managerAfter = 0, recordsAfter = 0, unitAfter = 0;
    std::uint32_t countAfter = 0;
    if (!SafeRead(re5::addr::kSEnemyInstance, managerAfter) || managerAfter != manager ||
        !SafeRead(manager + 0x80, recordsAfter) || recordsAfter != records ||
        !SafeRead(manager + 0x84, countAfter) || countAfter != count ||
        (inRange && (!SafeRead(entry, unitAfter) || unitAfter != unit))) return std::nullopt;
    return unit;
}

namespace {

using SetSpawnFn = std::uintptr_t(__thiscall*)(std::uintptr_t self, int group, int id, int flag);
using CreateFn = std::uintptr_t(__thiscall*)(std::uintptr_t self, std::uintptr_t dti, int group, int mode, int flag);
using LookupFn = std::uintptr_t(__cdecl*)(const char* name, std::uintptr_t baseDti);
using NewFn = std::uintptr_t(__thiscall*)(std::uintptr_t dti);
using ApplyFn = int(__thiscall*)(std::uintptr_t info, std::uintptr_t unit);
using LinkFn = void(__thiscall*)(std::uintptr_t self, std::uintptr_t unit);

SetSpawnFn g_origSetSpawn = nullptr;
CreateFn g_origCreate = nullptr;
std::atomic<bool> g_installed{false};
std::atomic<bool> g_createHooked{false};  // sEnemy::Create's detour queued (a Kijuju look's copy is dressed there)
std::atomic<bool> g_blocked{false};
std::atomic<int> g_blockedAttempts{0};
std::atomic<int> g_createLogged{0};
std::atomic<bool> g_survey{false};
ApplyFn g_origApplyEm10 = nullptr;
using EnemyCreateReceiveFn = void(__thiscall*)(std::uintptr_t self, int sender, const std::uint8_t* packet);
EnemyCreateReceiveFn g_origEnemyCreateReceive = nullptr;
std::atomic<bool> g_enemyCreateReceiveHook{false};
std::atomic<unsigned> g_enemyCreateReceiveLogged{0};
thread_local bool t_ownSpawn = false;
// ---- Enemy brains and a fallen co-op player (coop_targets.h; 2026-12-25, the user: "Some enemies like executioners or
// dogs have a tendency to go for dead players, we already had this issue...") ----------------------------------------
// Every enemy's brain (uEmIntel*, 43 classes) updates through re5::addr::kFnEnemyBrainUpdate (21 as their vtable +0x18, 22
// through a jump to it), on the game's job threads. The view is the tick's (SetFallenView); a brain update copies it under
// a shared lock, and only while one is active. Inside the update the getter answers from this thread's copy.
using BrainUpdateFn = void(__fastcall*)(std::uintptr_t ai, void* edx);
using GetPlayerFn = std::uintptr_t(__fastcall*)(std::uintptr_t manager, void* edx, int index);
BrainUpdateFn g_origBrainUpdate = nullptr;
GetPlayerFn g_origGetPlayer = nullptr;
std::atomic<bool> g_brainHooked{false};
std::atomic<bool> g_getterHooked{false};
std::atomic<bool> g_fallenOn{false};
SRWLOCK g_fallenLock = SRWLOCK_INIT;
FallenView g_fallenView;                               // under g_fallenLock
thread_local const FallenView* t_brainView = nullptr;  // this thread is inside a brain's update
std::atomic<int> g_turnedBefore{0}, g_turnedAfter{0}, g_letGo{0}, g_answered{0}, g_held{0};
std::atomic<int> g_turnLogs{0}, g_heldLogs{0};         // lines since the view last changed
std::atomic<std::uintptr_t> g_heldLogged{0};           // the last holder logged (one line a hold, not one a frame)
constexpr int kTurnLogs = 24;
constexpr int kHeldLogs = 6;

// The brain's enemy: its unit (+0x18, set as the brain is made), else the copy its decisions fill (+0x280).
std::uintptr_t BrainUnit(std::uintptr_t ai) {
    const std::uintptr_t unit = ReadOr<std::uintptr_t>(ai + re5::off::kBrainUnit, 0);
    return unit ? unit : ReadOr<std::uintptr_t>(ai + re5::off::kEnemyAiUnit, 0);
}

// The fallen player (index in the view) the brain's enemy holds in its own side of his hold (coop_targets.h HoldsFallen), or
// -1: left to finish it (a dog's bite turned mid-kill on 24 Dec, `uEm30 (cEm30ActNeckBiteFinTH) left the fallen player 2`).
int HeldFallen(std::uintptr_t ai, std::uintptr_t unit, const FallenView& view, std::string* action) {
    if (!unit) return -1;
    int k = view.FallenIndex(ReadOr<std::uintptr_t>(unit + re5::off::kEnemyTarget, 0));
    if (k < 0) k = view.FallenIndex(ReadOr<std::uintptr_t>(ai + re5::off::kEnemyAiTarget, 0));
    if (k < 0 || view.held[static_cast<std::size_t>(k)].Empty()) return -1;
    std::string own = engine::CurrentActionName(unit);
    if (!HoldsFallen(own, view.held[static_cast<std::size_t>(k)].View())) return -1;
    if (action) *action = std::move(own);
    return k;
}

// HeldFallen, counted and logged (one line a hold, not one a frame).
bool HoldsTheFallen(std::uintptr_t ai, std::uintptr_t unit, const FallenView& view) {
    std::string action;
    const int k = HeldFallen(ai, unit, view, &action);
    if (k < 0) return false;
    g_held.fetch_add(1, std::memory_order_relaxed);
    if (g_heldLogged.exchange(unit) != unit && g_heldLogs.fetch_add(1) < kHeldLogs) {
        RM_LOGI("co-op: %s holds the fallen player %d (%s, he is in %s); its brain is left on him until it lets go",
                engine::ClassName(unit).c_str(), view.fallenNumber[static_cast<std::size_t>(k)], action.c_str(),
                std::string(view.held[static_cast<std::size_t>(k)].View()).c_str());
    }
    return true;
}

enum class Turn { Before, After, LetGo };

// The brain's target and its unit's, moved off a fallen player to the one standing.
void TurnFromFallen(std::uintptr_t ai, std::uintptr_t unit, const FallenView& view, Turn when) {
    int from = -1;
    if (const int k = view.FallenIndex(ReadOr<std::uintptr_t>(ai + re5::off::kEnemyAiTarget, 0));
        k >= 0 && SafeStore<std::uintptr_t>(ai + re5::off::kEnemyAiTarget, view.standing)) {
        from = k;
    }
    if (unit) {
        if (const int k = view.FallenIndex(ReadOr<std::uintptr_t>(unit + re5::off::kEnemyTarget, 0));
            k >= 0 && SafeStore<std::uintptr_t>(unit + re5::off::kEnemyTarget, view.standing)) {
            from = k;
        }
    }
    if (from < 0) return;
    (when == Turn::Before ? g_turnedBefore : when == Turn::After ? g_turnedAfter : g_letGo).fetch_add(1, std::memory_order_relaxed);
    if (g_turnLogs.fetch_add(1) < kTurnLogs) {
        const char* what = when == Turn::Before ? "'s brain was on" : when == Turn::After ? "'s brain picked" : " let go of";
        const char* how = when == Turn::Before ? "before its update" : when == Turn::After ? "its own update" : "after its hold";
        RM_LOGI("co-op: %s%s the fallen player %d; it goes for player %d (%s)", unit ? engine::ClassName(unit).c_str() : "an enemy", what,
                view.fallenNumber[static_cast<std::size_t>(from)], view.standingNumber, how);
    }
}

// The game's update with the getter answering from `view` on this thread. The thread's pointer is cleared however the
// update ends: bingo_units.cpp's MoveBrain calls the update inside its own __except, and a fault caught there would leave
// it pointing into this frame (no C++ objects here: a __try needs none to unwind).
void UpdateSeeing(std::uintptr_t ai, void* edx, const FallenView* view) {
    t_brainView = view;
    __try {
        g_origBrainUpdate(ai, edx);
    } __finally {
        t_brainView = nullptr;
    }
}

void __fastcall BrainUpdateDetour(std::uintptr_t ai, void* edx) {
    if (!g_fallenOn.load(std::memory_order_acquire) || t_brainView) {
        g_origBrainUpdate(ai, edx);
        return;
    }
    FallenView view;
    AcquireSRWLockShared(&g_fallenLock);
    view = g_fallenView;
    ReleaseSRWLockShared(&g_fallenLock);
    if (!view.Active()) {
        g_origBrainUpdate(ai, edx);
        return;
    }
    const std::uintptr_t unit = BrainUnit(ai);
    if (HoldsTheFallen(ai, unit, view)) {
        // Its hold's own update, untouched; once it has let go (a new action: its wait, its walk) it turns.
        g_origBrainUpdate(ai, edx);
        if (HeldFallen(ai, unit, view, nullptr) < 0) TurnFromFallen(ai, unit, view, Turn::LetGo);
        return;
    }
    TurnFromFallen(ai, unit, view, Turn::Before);
    UpdateSeeing(ai, edx, &view);
    TurnFromFallen(ai, unit, view, Turn::After);
}

std::uintptr_t __fastcall GetPlayerDetour(std::uintptr_t manager, void* edx, int index) {
    const std::uintptr_t player = g_origGetPlayer(manager, edx, index);
    if (const FallenView* view = t_brainView; view && player) {
        if (const std::uintptr_t instead = view->Instead(player)) {
            g_answered.fetch_add(1, std::memory_order_relaxed);
            return instead;
        }
    }
    return player;
}

// The game's set spawn: refused while the mod owns the arena.
std::uintptr_t __fastcall SetSpawnDetour(std::uintptr_t self, void*, int group, int id, int flag) {
    if (g_blocked.load()) {
        if (g_blockedAttempts.fetch_add(1) < 3) RM_LOGI("director: native spawn refused (set %d, id %d)", group, id);
        return 0;
    }
    const std::uintptr_t unit = g_origSetSpawn(self, group, id, flag);
    if (unit && g_survey.load()) {
        // Survey line (scripts/survey_spawns.py): class, weapon id, set record, position.
        RM_LOGI("director survey: %s arm %X num %d set %d id %d at %.1f %.1f %.1f", engine::ClassName(unit).c_str(),
                ReadOr<std::uint32_t>(unit + re5::off::kEnemyArmId, 0), ReadOr<std::int32_t>(unit + re5::off::kEnemyArmId + 4, 0), group,
                id, ReadOr<float>(unit + re5::off::kUnitPosition, 0.0f), ReadOr<float>(unit + re5::off::kUnitPosition + 4, 0.0f),
                ReadOr<float>(unit + re5::off::kUnitPosition + 8, 0.0f));
    }
    return unit;
}

void TakeLookOnCreate(std::uintptr_t dti, std::uintptr_t unit);  // a Kijuju look's copy online (below, with the looks)

// Debug probe: class, arguments and caller of every enemy creation.
std::uintptr_t __fastcall CreateDetour(std::uintptr_t self, void*, std::uintptr_t dti, int group, int mode, int flag) {
    const auto caller = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    const std::uintptr_t unit = g_origCreate(self, dti, group, mode, flag);
    TakeLookOnCreate(dti, unit);
    if (g_createLogged.fetch_add(1) < 60) {
        const auto name = ReadOr<std::uintptr_t>(dti + 4, 0);
        RM_LOGD("sEnemy::Create %s group %d mode %d flag %d -> %08X (caller %08X)", name ? ReadCString(name, 32).c_str() : "?",
                group, mode, flag & 0xFF, static_cast<unsigned>(unit), static_cast<unsigned>(caller));
    }
    return unit;
}

// Survey probe: the whole descriptor (+0x00..+0x11F: placement, cSetInfoEnemy behaviour fields,
// cSetInfoEm10 look and weapon) of every uEm10-family placement, the game's own and the mod's.
// scripts/survey_spawns.py turns the native ones into the roster's profiles.
int __fastcall ApplyEm10Detour(std::uintptr_t info, void*, std::uintptr_t unit) {
    if (g_survey.load()) {
        char text[900];
        int n = 0;
        for (std::size_t off = 0; off < 0x120 && n >= 0 && n < static_cast<int>(sizeof(text)) - 12; off += 4) {
            n += std::snprintf(text + n, sizeof(text) - n, "%s%08X", off % 0x40 == 0 ? " |" : " ", ReadOr<std::uint32_t>(info + off, 0));
        }
        RM_LOGI("director descriptor %s %s:%s", t_ownSpawn ? "mod" : "native", engine::ClassName(unit).c_str(), text);
    }
    return g_origApplyEm10(info, unit);
}

bool Queue(std::uintptr_t address, void* detour, void** original, const char* what) {
    auto* target = reinterpret_cast<void*>(address);
    MH_STATUS status = CreateHookWaiting(target, detour, original);
    if (status == MH_OK) status = MH_QueueEnableHook(target);
    if (status != MH_OK) {
        RM_LOGE("director: hook %s at 0x%08X failed: %s", what, static_cast<unsigned>(address), MH_StatusToString(status));
        return false;
    }
    return true;
}

// The Kijuju looks (majini_look.h): a uEm10 or uEm11 of its own, whose class table is the game's but for two entries: its
// resource list (the look's body with the fighter's motions, sounds and collision) and its start, which says in the log what it got.
// The table belongs to the units the mod places; the campaign's bystanders and every other Majini keep the game's.
constexpr std::uintptr_t kFnMajiniStart = 0x008660F0;          // thiscall; uEm10's and uEm11's, loads the resource list
constexpr std::uintptr_t kFnMajiniResourceCount = 0x008690D0;  // "mov eax, 1Bh; ret", every Majini's
constexpr std::size_t kMajiniResources = 0x1B;
constexpr std::size_t kVtableStart = 0x14;
constexpr std::size_t kVtableResources = 0xA0;
constexpr std::size_t kVtableResourceCount = 0xA4;
constexpr std::size_t kMajiniVtableWords = 0x26C / 4;
constexpr std::size_t kUnitMontage = 0x1930;
constexpr std::uintptr_t kDtiObjAdjust = 0x011E94B4;      // rObjAdj: what it pushes against walls and others with
constexpr std::uintptr_t kDtiSoundRequest = 0x0124A898;   // rSoundRequest
constexpr std::uintptr_t kDtiSoundMotionSe = 0x011E98A4;  // rSoundMotionSe: the sounds its motions play
static_assert(sizeof(UnitResource) == 8, "as the game's resource lists hold them");

struct LookTable {
    const char* look;
    const char* lookResources;  // the bytes of its list's getter, "mov eax, list; ret"
    std::uintptr_t lookGetter;
    std::uintptr_t fighterVtable;
    const char* fighterResources;
    std::uintptr_t fighterGetter;
    bool tried = false;
    bool ready = false;
    UnitResource list[kMajiniResources]{};
    std::uintptr_t vtable[kMajiniVtableWords]{};
};
LookTable g_lookTables[] = {
    {"uEm1d", "B8 B0 FE F6 00 C3", 0x00868FD0, 0x00F71930, "B8 C8 FD F6 00 C3", 0x00868520},
    {"uEm1e", "B8 70 00 F7 00 C3", 0x00869030, 0x00F72B78, "B8 90 FF F6 00 C3", 0x00869000},
};

template <int I>
const UnitResource* __fastcall LookResources(std::uintptr_t, void*) {
    return g_lookTables[I].list;
}

void NoteLookStarted(const LookTable& t, std::uintptr_t unit) {
    int motions = 0;
    for (int slot = 0; slot < re5::off::kMotionListSlots; ++slot) {
        motions += ReadOr<std::uintptr_t>(unit + re5::off::kMotionLists + static_cast<std::size_t>(slot) * 4, 0) != 0 ? 1 : 0;
    }
    const int montage = ReadOr<std::int32_t>(unit + kUnitMontage, -1);
    if (motions == 0) {
        RM_LOGW("director: %s look %d (%08X) started with no motion list: it will stand in a T-pose", t.look, montage,
                static_cast<unsigned>(unit));
        return;
    }
    RM_LOGI("director: %s look %d (%08X) fights as %s, with %d motion lists", t.look, montage, static_cast<unsigned>(unit),
            LookFighter(t.look), motions);
}

template <int I>
std::uintptr_t __fastcall LookStart(std::uintptr_t unit, void*) {
    const std::uintptr_t result = reinterpret_cast<std::uintptr_t(__thiscall*)(std::uintptr_t)>(kFnMajiniStart)(unit);
    NoteLookStarted(g_lookTables[I], unit);
    return result;
}

// The look's table, made once from the game's own; nullptr when the game's code is not the known one (the look is then placed
// as a plain Majini of its fighter's class).
// Made under a lock: the host's spawn and the guest's pulse ask on the game thread, the guest's receiver on its own.
std::mutex g_lookPrepare;
const LookTable* PreparedLook(const std::string& unitClass) {
    LookTable* t = nullptr;
    for (LookTable& each : g_lookTables) {
        if (unitClass == each.look) t = &each;
    }
    if (t == nullptr) {
        static bool said = false;
        if (!said) RM_LOGW("director: %s has no table of its own; it comes as a plain %s", unitClass.c_str(), FieldedClass(unitClass).c_str());
        said = true;
        return nullptr;
    }
    const std::lock_guard<std::mutex> lock(g_lookPrepare);
    if (t->tried) return t->ready ? t : nullptr;
    t->tried = true;
    const bool known = BytesMatch(kFnMajiniStart, "53 55 56 57 8B F1 E8") && BytesMatch(kFnMajiniResourceCount, "B8 1B 00 00 00 C3") &&
                       BytesMatch(t->lookGetter, t->lookResources) && BytesMatch(t->fighterGetter, t->fighterResources) &&
                       ReadOr<std::uintptr_t>(t->fighterVtable + kVtableStart, 0) == kFnMajiniStart &&
                       ReadOr<std::uintptr_t>(t->fighterVtable + kVtableResources, 0) == t->fighterGetter &&
                       ReadOr<std::uintptr_t>(t->fighterVtable + kVtableResourceCount, 0) == kFnMajiniResourceCount;
    UnitResource fighter[kMajiniResources]{};
    if (!known || !SafeCopy(t->list, ReadOr<std::uintptr_t>(t->lookGetter + 1, 0), sizeof(t->list)) ||
        !SafeCopy(fighter, ReadOr<std::uintptr_t>(t->fighterGetter + 1, 0), sizeof(fighter)) ||
        !SafeCopy(t->vtable, t->fighterVtable, sizeof(t->vtable))) {
        RM_LOGW("director: %s's resources are not the known ones; it comes as a plain %s", t->look, LookFighter(t->look));
        return nullptr;
    }
    const int taken = TakeFighterParts(t->list, kMajiniResources, fighter, kMajiniResources,
                                       {re5::addr::kDtiMotionList, kDtiSoundRequest, kDtiSoundMotionSe, kDtiObjAdjust});
    if (taken == 0) {
        RM_LOGW("director: %s's resource list does not line up with %s's; it comes as a plain one", t->look, LookFighter(t->look));
        return nullptr;
    }
    const bool men = t == &g_lookTables[0];
    t->vtable[kVtableResources / 4] = reinterpret_cast<std::uintptr_t>(men ? &LookResources<0> : &LookResources<1>);
    t->vtable[kVtableStart / 4] = reinterpret_cast<std::uintptr_t>(men ? &LookStart<0> : &LookStart<1>);
    t->ready = true;
    RM_LOGI("director: %s is fielded as %s in its own body (%d of its resources are the %s's: motions, sounds, collision)", t->look, LookFighter(t->look), taken,
            LookFighter(t->look));
    return t;
}

// ---- A Kijuju look across RE5's enemy message (majini_look.h "A look online"; desk next-things-for-online R) ------------------
// The partner's PC: the receiver's lookup asks a look's id (ResolveLook answers its fighter), sEnemy::Create's detour puts the
// look's table on the unit made for it right after the create (TakeLookOnCreate: before the receiver sets its fields, as the
// host's spawn does before its descriptor), and the receiver's detour says what came (NoteLookArrival). One message, one unit,
// all on the receiver's thread.
struct LookArrival {
    std::uint32_t id = 0;  // the message's class id (a look's); 0: none under way
    const char* look = nullptr;
    const char* make = nullptr;
    const char* why = "";
    const LookTable* table = nullptr;  // the look's table, when the unit made is to take it
    std::uintptr_t dti = 0;            // the class the lookup answered
    std::uint16_t netId = 0;
    int montage = -1;                  // the message's look number (byte 0x16)
    std::uintptr_t unit = 0;           // the unit sEnemy::Create made for it
    bool dressed = false;
};
thread_local LookArrival t_lookArrival;
std::atomic<unsigned> g_lookDressed{0}, g_lookPlain{0};  // lines said (each kind its own, so a plain one is always told)

// What this PC holds of a look (majini_look.h LookHeld). Its table goes on in sEnemy::Create's detour: without that detour,
// none to put on. Resources unread: its fighter counted in memory (as the host's spawn counts it; a stage's own class), its
// look not (no dressed copy on a guess).
LookHeld LookHeldHere(const char* look) {
    LookHeld h;
    const char* fighter = LookFighter(look != nullptr ? look : "");
    if (fighter == nullptr) return h;
    const bool known = resources::Available();
    h.tableReady = LookTableReady(look);
    h.lookLoaded = known && resources::ArchiveLoaded(look);
    h.fighterLoaded = !known || resources::ArchiveLoaded(fighter);
    return h;
}

std::uintptr_t ResolveLook(std::uint32_t id, const std::uint8_t* packet) {
    const char* look = LookOfNetClass(id);
    const LookTable* table = look != nullptr ? PreparedLook(look) : nullptr;
    const LookHeld held = LookHeldHere(look);
    const GuestLook plan = GuestLookPlan(id, held.tableReady, held.lookLoaded, held.fighterLoaded);
    LookArrival a;
    a.id = id;
    a.look = plan.look;
    a.make = plan.make;
    a.why = plan.why;
    a.dti = StockClass(plan.make);
    a.table = plan.dress && a.dti != 0 ? table : nullptr;
    if (packet != nullptr) {
        const auto address = reinterpret_cast<std::uintptr_t>(packet);
        (void)SafeRead(address + 4, a.netId);
        std::uint8_t montage = 0xFF;
        if (SafeRead(address + 0x16, montage)) a.montage = montage;
    }
    t_lookArrival = a;
    return a.dti;  // 0: the receiver makes nothing
}

void TakeLookOnCreate(std::uintptr_t dti, std::uintptr_t unit) {
    LookArrival& a = t_lookArrival;
    if (a.id == 0 || unit == 0 || a.unit != 0 || dti != a.dti) return;
    const bool takes = a.table != nullptr && TakesLook(dti, a.dti, unit, ReadOr<std::uintptr_t>(unit, 0), a.table->fighterVtable, a.unit);
    a.unit = unit;
    if (takes) a.dressed = SafeStore(unit, reinterpret_cast<std::uintptr_t>(a.table->vtable));
}

// `made`: the unit the message's network id holds now when sEnemy::Create's detour saw none (0: none, or the one held before).
void NoteLookArrival(const LookArrival& a, std::uintptr_t made) {
    if ((a.dressed ? g_lookDressed : g_lookPlain).fetch_add(1) >= 32) return;
    const char* look = a.look != nullptr ? a.look : "?";
    if (a.unit == 0 && made != 0) {
        RM_LOGW("online kijuju: guest: the host's enemy %u (%s, look %d) is unit %08X here as a plain %s: sEnemy::Create's detour did not see it",
                static_cast<unsigned>(a.netId), look, a.montage, static_cast<unsigned>(made), a.make != nullptr ? a.make : "?");
    } else if (a.unit == 0) {
        RM_LOGW("online kijuju: guest: the host's enemy %u (%s, look %d) made no unit here (class %s%s)", static_cast<unsigned>(a.netId), look,
                a.montage, a.make != nullptr ? a.make : "?", a.dti != 0 ? "" : ", not found");
    } else if (a.dressed) {
        RM_LOGI("online kijuju: guest: the host's enemy %u is unit %08X here: %s look %d in its own body, fighting as %s (as on the host's PC)",
                static_cast<unsigned>(a.netId), static_cast<unsigned>(a.unit), look, a.montage, a.make);
    } else {
        RM_LOGW("online kijuju: guest: the host's enemy %u (%s, look %d) is unit %08X here as a plain %s: %s", static_cast<unsigned>(a.netId), look,
                a.montage, static_cast<unsigned>(a.unit), a.make != nullptr ? a.make : "?",
                a.table != nullptr ? "its class table was not the game's when it was made" : a.why);
    }
}

// Descriptor writes prepared before SpawnNative (no C++ unwinding inside its __try).
struct DescriptorWrite {
    std::uint16_t offset = 0;
    char type = 'i';  // 'b' u8, 'i' u32, 'f' float
    std::uint32_t bits = 0;
};
struct SpawnPlan {
    const char* unitClass = nullptr;
    std::uintptr_t unitDti = 0;  // made instead of unitClass (SpawnSpec::unitDti)
    const char* infoClass = nullptr;
    std::uintptr_t gameVtable = 0;  // a Kijuju look: its fighter's class table, and the look's put in its place
    std::uintptr_t lookVtable = 0;
    float pos[3]{};
    bool hasFacing = false;
    float facing = 0.0f;
    bool enemyLayout = false;  // descriptor derives from cSetInfoEnemy
    bool em10Layout = false;   // descriptor derives from cSetInfoEm10
    bool dynamicNetworkPlacement = false;  // scoped diagnostic, not the run director
    int count = 0;
    DescriptorWrite writes[40];
};

// Event 6 is an experimental native enemy-creation announcement. These addresses and
// layouts are build-specific and must be checked on every diagnostic use. They are not
// part of normal offline spawning or proof that the guest can construct this enemy.
constexpr std::uintptr_t kEnemyAnnounceDispatcher = 0x00791130;
constexpr std::uintptr_t kEnemyAnnounceSender = 0x007880A0;
constexpr std::uintptr_t kEnemyAnnounceReceiver = 0x0078FD40;
constexpr std::uintptr_t kEnemyNetworkResolver = 0x007F28B0;
constexpr std::size_t kEnemyNetworkArm = 0x1BE4;
// The native spawn wrapper initializes uEm10 appearance before announcing it.
constexpr std::uintptr_t kEm10InitAppearance = 0x0085DAE0;
// Game-level network facade, not the separate Steam session manager's vtable.
constexpr std::uintptr_t kGameNetworkFacadeVtable = 0x00F5F8B8;

// ---- A mod's class across RE5's enemy message (desk project-bingo-online, online_bingo.h) ---------------------------------
// The sender (0x007880A0) builds its 0x40-byte message on the stack and sends it at 0x0078826B (CALL 0x007871B0: ECX the
// network object, the message and its size pushed; ESI the unit, as its reads before show). The receiver (0x0078FD40) composes
// a dynamic enemy's class id from it and makes the class the game's lookup answers at 0x0078FDE8 (CALL 0x006D0690, cdecl, the
// id pushed; ESI the message). Both calls go through ours: the host's own announcement (AnnounceDynamicEnemy, with a spawn's
// networkClass) writes the mod's id into its message, and the partner's lookup asks SetAnnouncedClasses' resolver first.
constexpr std::uintptr_t kEnemyAnnounceSend = 0x0078826B;        // E8 40 EF FF FF
constexpr std::uintptr_t kEnemyAnnounceSendTarget = 0x007871B0;  // the message's send
constexpr std::uintptr_t kEnemyAnnounceLookup = 0x0078FDE8;      // E8 A3 08 F4 FF
constexpr std::uintptr_t kClassById = 0x006D0690;                // re5::addr::kFnClassById
std::uintptr_t g_announceSendTarget = kEnemyAnnounceSendTarget;   // the naked thunk's way on
thread_local std::uint32_t t_announceClass = 0;                   // AnnounceDynamicEnemy's, while its dispatch runs
AnnouncedClasses g_announced;
std::atomic<bool> g_announceSendOurs{false}, g_announceLookupOurs{false};
std::atomic<unsigned> g_announceMarked{0};
struct MadeFrom {
    std::uint32_t id = 0;
    std::uint16_t netId = 0;
};
thread_local MadeFrom t_madeFrom;  // the resolver's answer for the message the receiver is making now

// The class id into a dynamic enemy's message (byte 9 0xFF; a placed enemy's set group is not ours). No C++ objects here.
bool WriteAnnouncedClass(std::uint8_t* packet, std::uint32_t id) {
    __try {
        if (packet[9] != 0xFF) return false;
        packet[0x14] = static_cast<std::uint8_t>(id >> 24);
        packet[0x0A] = static_cast<std::uint8_t>(id >> 8);
        packet[0x0B] = static_cast<std::uint8_t>(id >> 16);
        packet[0x15] = static_cast<std::uint8_t>(id);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void __cdecl MarkAnnouncement(std::uint8_t* packet, std::uintptr_t unit) {
    const std::uint32_t id = t_announceClass;
    if (id == 0 || packet == nullptr || !WriteAnnouncedClass(packet, id)) return;
    t_announceClass = 0;  // once: the dispatch sends one message
    if (const char* look = LookOfNetClass(id)) {
        static std::atomic<unsigned> looks{0};
        if (looks.fetch_add(1) < 40)
            RM_LOGI("online kijuju: host: unit %08X (%s look %d) goes to the partner's PC as class %08X", static_cast<unsigned>(unit), look,
                    ReadOr<std::int32_t>(unit + kUnitMontage, -1), static_cast<unsigned>(id));
        return;
    }
    if (g_announceMarked.fetch_add(1) < 24)
        RM_LOGI("online bingo: host: unit %08X goes to the partner's PC as class %08X", static_cast<unsigned>(unit), static_cast<unsigned>(id));
}

__declspec(naked) void AnnounceSendThunk() {
    __asm {
        pushad
        push esi
        push dword ptr [esp + 0x28]  // the message: past the return address (4), pushad (0x20) and esi (4)
        call MarkAnnouncement
        add esp, 8
        popad
        jmp dword ptr [g_announceSendTarget]
    }
}

std::uintptr_t CallClassById(std::uint32_t id) {
    __try {
        return reinterpret_cast<std::uintptr_t(__cdecl*)(std::uint32_t)>(kClassById)(id);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

std::uintptr_t __cdecl ResolveAnnounced(std::uint32_t id, const std::uint8_t* packet) {
    t_madeFrom = {};
    t_lookArrival = {};
    if (LookOfNetClass(id) != nullptr) return ResolveLook(id, packet);  // a Kijuju look: its fighter, dressed as it is made
    if (g_announced.resolve != nullptr) {
        if (const std::uintptr_t dti = g_announced.resolve(id); dti != 0) {
            std::uint16_t netId = 0;
            if (packet != nullptr) (void)SafeRead(reinterpret_cast<std::uintptr_t>(packet) + 4, netId);
            t_madeFrom = {id, netId};
            return dti;
        }
    }
    return CallClassById(id);
}

__declspec(naked) void AnnounceLookupThunk() {
    __asm {
        push esi                    // the message
        push dword ptr [esp + 8]    // the class id
        call ResolveAnnounced
        add esp, 8
        ret
    }
}

// A CALL rel32 at `site` to `from`, made to go to `to`.
bool RedirectCall(std::uintptr_t site, const char* expected, std::uintptr_t to) {
    unsigned char bytes[5] = {0xE8};
    const auto rel = static_cast<std::uint32_t>(to - (site + 5));
    std::memcpy(bytes + 1, &rel, sizeof(rel));
    return engine::WriteCode(site, expected, bytes, sizeof(bytes));
}

// Observe only dynamic event-6 packets. Native code still handles every packet.
void __fastcall EnemyCreateReceiveDetour(std::uintptr_t self, void*, int sender, const std::uint8_t* packet) {
    std::uint16_t id = 0;
    std::uint8_t group = 0, appearance = 0;
    const auto address = reinterpret_cast<std::uintptr_t>(packet);
    const bool readable = packet && SafeRead(address + 4, id) && SafeRead(address + 9, group) &&
                          SafeRead(address + 0x16, appearance);
    bool log = false;
    std::uintptr_t before = 0;
    const bool dynamic = readable && group == 0xFF;
    if (dynamic && g_enemyCreateReceiveLogged.fetch_add(1) < 16) log = true;
    if (dynamic) before = RegisteredDynamicEnemy(id).value_or(0);
    g_origEnemyCreateReceive(self, sender, packet);
    // A Kijuju look made from this message (ResolveLook, TakeLookOnCreate): what came.
    if (const LookArrival look = std::exchange(t_lookArrival, LookArrival{}); look.id != 0) {
        const std::uintptr_t now = look.unit == 0 && look.netId != 0 ? RegisteredDynamicEnemy(look.netId).value_or(0) : 0;
        NoteLookArrival(look, now != before ? now : 0);
    }
    // A mod's class made from this message (ResolveAnnounced): its unit by its network id, to whoever asked; only a unit this
    // message made (a repeated message, or one that made nothing while the slot held an older unit, is not a new one: the
    // second read, 2026-12-25).
    if (const MadeFrom made = std::exchange(t_madeFrom, MadeFrom{}); made.id != 0 && g_announced.made != nullptr) {
        const std::uintptr_t unit = made.netId != 0 ? RegisteredDynamicEnemy(made.netId).value_or(0) : 0;
        if (unit != 0 && made.netId == id && unit == before) {
            static std::atomic<unsigned> told{0};
            if (told.fetch_add(1) < 8)
                RM_LOGW("online bingo: guest: the host's enemy %u's message made no new unit here (still %08X): not taken again",
                        static_cast<unsigned>(id), static_cast<unsigned>(unit));
        } else {
            g_announced.made(unit, made.id, packet);
        }
    }
    if (log) {
        const auto after = RegisteredDynamicEnemy(id).value_or(0);
        RM_LOGI("online test: native event 6 dynamic receive sender=%d id=%u appearance=%u record_before=%08X record_after=%08X arm=%X",
                sender, static_cast<unsigned>(id), static_cast<unsigned>(appearance),
                static_cast<unsigned>(before), static_cast<unsigned>(after),
                after ? ReadOr<std::uint32_t>(after + kEnemyNetworkArm, 0) : 0u);
    }
}

// No C++ objects in the SEH frame: a game fault must not unwind into mod code.
bool InvokeEnemyAnnouncement(std::uintptr_t manager, std::uint32_t id) {
    __try {
        using DispatchFn = void(__thiscall*)(std::uintptr_t, int, int);
        reinterpret_cast<DispatchFn>(kEnemyAnnounceDispatcher)(manager, 6, static_cast<int>(id));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool InvokeEm10InitAppearance(std::uintptr_t unit) {
    __try {
        using InitFn = void(__thiscall*)(std::uintptr_t);
        reinterpret_cast<InitFn>(kEm10InitAppearance)(unit);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool PreflightDynamicAnnouncement(std::uintptr_t& manager, int& host) {
    auto refuse = [](const char* reason) {
        RM_LOGW("online test: dynamic enemy preflight refused: %s", reason);
        return false;
    };
    if (!engine::Caps().buildIdentity) return refuse("unsupported executable");
    if (!BytesMatch(kEnemyAnnounceDispatcher, "A1 A4 40 23 01 8B 90 2C 04 01 00 80 BA 6C 05 00 00 00"))
        return refuse("dispatcher signature mismatch");
    if (!BytesMatch(kEnemyAnnounceSender, "55 8B EC 83 E4 F0 8B 15 A4 40 23 01 8B 82 2C 04 01 00"))
        return refuse("sender signature mismatch");
    // The receiver prologue is checked before its passive observer is queued; its entry
    // bytes are patched by MinHook after that, so a later raw comparison is invalid.
    if (!g_enemyCreateReceiveHook.load() || !g_origEnemyCreateReceive)
        return refuse("receiver observer unavailable or signature mismatch");
    if (!BytesMatch(kEnemyNetworkResolver, "8B 44 24 04 3B 81 84 00 00 00 72 05 33 C0 C2 04 00"))
        return refuse("enemy network resolver signature mismatch");
    if (!BytesMatch(kEm10InitAppearance, "56 8B F1 D9 46 50 D9 9E D0 1B 00 00 D9 46 54 D9 9E D4 1B 00"))
        return refuse("uEm10 appearance initializer signature mismatch");

    const auto root = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
    const auto gw = root ? ReadOr<std::uintptr_t>(root + re5::off::kGameWork, 0) : 0;
    if (!gw || ReadOr<std::uint8_t>(gw + 0x56C, 0) == 0 ||
        ReadOr<std::int32_t>(gw + re5::off::kGameWorkMercMode, -1) != 1)
        return refuse("online Mercenaries game work unavailable");
    host = ReadOr<std::int32_t>(gw + 0x574, -1);
    const auto local = ReadOr<std::int32_t>(gw + 0x578, -1);
    if (host < 0 || host >= 4 || local != host) return refuse("local player is not the active host");

    manager = ReadOr<std::uintptr_t>(re5::addr::kNetworkManagerGlobal, 0);
    if (!manager || ReadOr<std::uintptr_t>(manager, 0) != kGameNetworkFacadeVtable)
        return refuse("active game network facade unavailable");
    const auto transport = ReadOr<std::uintptr_t>(manager + 0x38, 0);
    const auto vtable = transport ? ReadOr<std::uintptr_t>(transport, 0) : 0;
    const auto send = vtable ? ReadOr<std::uintptr_t>(vtable + 0x110, 0) : 0;
    // The native Steam facade constructs this transport at 0x00798F2F. Its send method
    // uses the session at +0x0C; a dispatcher return with no session is not a send.
    if (!transport || vtable != 0x010A5B88 || send != 0x00417030 ||
        ReadOr<std::uintptr_t>(transport + 0x0C, 0) == 0)
        return refuse("Steam transport or its active session unavailable");
    return true;
}

// Real bosses online (2026-12-09, the Online: What's Next workshop, q-bosses "first", N1 "own"): a class that keeps uEnemy's
// slot 0x1BC (re5::addr::kFnEnemyNoAppearanceInit, a bare RET: every boss, the Executioner and the Chainsaw Majini) has no
// look to make. Event 6 sends its +0x1930 as it stands (the base constructor's 0, FUN_00a83f80) and the guest's receiver
// (0x0078FD40) makes the class by its DTI id and sets that value back through the class-generic setter (FUN_0084dbf0).
bool PrepareDynamicPlainAppearance(std::uintptr_t unit) {
    if (!BytesMatch(re5::addr::kFnEnemyNoAppearanceInit, "C3 CC CC CC")) {
        RM_LOGW("online boss: announcement refused: uEnemy's empty look initializer is not the known code");
        return false;
    }
    std::int32_t look = 0;
    if (!SafeRead(unit + 0x1930, look)) {
        RM_LOGW("online boss: announcement refused: unit %08X look unreadable", static_cast<unsigned>(unit));
        return false;
    }
    if (look < 0 || look > 254) {  // the wire's byte; 255 is the unset sentinel
        RM_LOGW("online boss: announcement refused: unit %08X (%s) look %d is outside the wire's 0..254", static_cast<unsigned>(unit),
                engine::ClassName(unit).c_str(), look);
        return false;
    }
    RM_LOGI("online boss: unit %08X (%s) keeps uEnemy's empty look initializer; its look %d goes to the other PC as it is",
            static_cast<unsigned>(unit), engine::ClassName(unit).c_str(), look);
    return true;
}

bool InvokeModAppearance(std::uintptr_t fn, std::uintptr_t unit) {
    __try {
        reinterpret_cast<void(__thiscall*)(std::uintptr_t)>(fn)(unit);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// A mod's class (desk project-bingo-online) may hold its own look initializer in its table: called as the game's is, its look
// then checked against the wire's byte as the game's.
bool PrepareModAppearance(std::uintptr_t unit, std::uintptr_t fn) {
    std::int32_t before = -2, after = -2;
    (void)SafeRead(unit + 0x1930, before);
    if (!InvokeModAppearance(fn, unit)) {
        RM_LOGE("online bingo: the mod's look initializer %08X faulted for unit %08X", static_cast<unsigned>(fn), static_cast<unsigned>(unit));
        return false;
    }
    if (!SafeRead(unit + 0x1930, after) || after < 0 || after > 254) {
        RM_LOGW("online bingo: unit %08X's look after the mod's initializer %08X is %d (before %d), outside the wire's 0..254",
                static_cast<unsigned>(unit), static_cast<unsigned>(fn), after, before);
        return false;
    }
    static int told = 0;
    if (told++ < 6)
        RM_LOGI("online bingo: unit %08X (%s) took its look from the mod's initializer %08X: %d (before %d)", static_cast<unsigned>(unit),
                engine::ClassName(unit).c_str(), static_cast<unsigned>(fn), after, before);
    return true;
}

bool PrepareDynamicEm10Appearance(std::uintptr_t unit, std::uintptr_t modBegin = 0, std::uintptr_t modEnd = 0) {
    const auto table = ReadOr<std::uintptr_t>(unit, 0);
    const auto slot = table ? ReadOr<std::uintptr_t>(table + 0x1BC, 0) : 0;
    if (slot == re5::addr::kFnEnemyNoAppearanceInit) return PrepareDynamicPlainAppearance(unit);
    if (slot != kEm10InitAppearance && modBegin != 0 && slot >= modBegin && slot < modEnd) return PrepareModAppearance(unit, slot);
    if (slot != kEm10InitAppearance) {
        RM_LOGW("online test: appearance initialization refused: unit %08X vtable slot 1BC=%08X, expected %08X",
                static_cast<unsigned>(unit), static_cast<unsigned>(slot), static_cast<unsigned>(kEm10InitAppearance));
        return false;
    }
    std::int32_t before = 0;
    if (!SafeRead(unit + 0x1930, before)) {
        RM_LOGW("online test: appearance initialization refused: unit %08X appearance before state unreadable", static_cast<unsigned>(unit));
        return false;
    }
    if (!InvokeEm10InitAppearance(unit)) {
        RM_LOGE("online test: appearance initialization faulted for unit %08X (appearance before=%d)", static_cast<unsigned>(unit), before);
        return false;
    }
    std::int32_t after = 0;
    if (!SafeRead(unit + 0x1930, after)) {
        RM_LOGW("online test: appearance initialization refused: unit %08X appearance after state unreadable (before=%d)",
                static_cast<unsigned>(unit), before);
        return false;
    }
    RM_LOGI("online test: initialized uEm10 appearance unit %08X field +1930 before=%d after=%d",
            static_cast<unsigned>(unit), before, after);
    // Event 6 sends this value as a byte. 255 is the truncated unset sentinel, so
    // accepting it would give the guest an unusable appearance.
    if (after < 0 || after > 254) {
        RM_LOGW("online test: appearance initialization refused: unit %08X appearance out of valid wire range 0..254 (%d)",
                static_cast<unsigned>(unit), after);
        return false;
    }
    return true;
}

DynamicAnnouncementResult AnnounceDynamicEnemy(std::uintptr_t unit) {
    auto refuse = [](const char* reason) {
        RM_LOGW("online test: dynamic enemy announcement refused after spawn: %s", reason);
        return DynamicAnnouncementResult::Refused;
    };
    std::uintptr_t manager = 0;
    int host = -1;
    // Recheck as a match may have ended since preflight. A failure here occurs after the
    // local enemy was created, so it is reported rather than described as a safe refusal.
    if (!PreflightDynamicAnnouncement(manager, host)) return refuse("session changed after preflight");
    if (ReadOr<std::uint8_t>(unit + re5::off::kEnemySetGroup, 0) != 0xFF)
        return refuse("enemy is not marked as dynamically placed");
    std::uint32_t rawId = 0;
    if (!SafeRead(unit + 0xD80, rawId)) return refuse("enemy network id unreadable");
    // The native sender serializes the low 16 bits. Keep the full value in the trace;
    // upper bits have no verified meaning and are not passed as the record index.
    const std::uint32_t id = rawId & 0xFFFFu;
    if (id == 0) return refuse("enemy network id is zero");
    const auto registered = RegisteredDynamicEnemy(static_cast<std::uint16_t>(id));
    if (!registered) return refuse("enemy network record table is unavailable or changed");
    if (*registered != unit)
        return refuse("enemy network record does not point to the spawned unit");

    RM_LOGI("online test: dispatching experimental event 6 for unit %08X id=%u host=%d", static_cast<unsigned>(unit), id, host);
    if (!InvokeEnemyAnnouncement(manager, id)) {
        RM_LOGE("online test: experimental event 6 dispatch faulted for unit %08X id=%u", static_cast<unsigned>(unit), id);
        return DynamicAnnouncementResult::Fault;
    }
    RM_LOGI("online test: experimental event 6 dispatch returned for unit %08X id=%u; peer delivery unconfirmed", static_cast<unsigned>(unit), id);
    return DynamicAnnouncementResult::Sent;
}

// A new descriptor only has what its constructor sets; the rest is leftover heap memory
// (seen: mIsScrHitOff = 3, pointers in the placement fields). These ranges are zero in every
// descriptor the game itself loads for Mercenaries (survey 2026-11-01), so they are cleared.
struct ZeroRange {
    std::size_t first;
    std::size_t second;
};
constexpr ZeroRange kEnemyZero[] = {
    {0x0C, 0x20}, {0x2C, 0x40}, {0x4C, 0x50}, {0x54, 0x64}, {0x68, 0x7C}, {0x80, 0xB0}, {0xBC, 0xE0},
};
constexpr ZeroRange kEm10Zero[] = {{0xE0, 0x110}};

std::uintptr_t SpawnNative(const SpawnPlan& plan) {
    __try {
        const auto lookup = reinterpret_cast<LookupFn>(re5::addr::kFnClassLookup);
        const std::uintptr_t unitDti = plan.unitDti != 0 ? plan.unitDti : lookup(plan.unitClass, re5::addr::kDtiLookupUnitBase);
        const std::uintptr_t infoDti = lookup(plan.infoClass, re5::addr::kDtiSetInfoPawn);
        if (!unitDti || !infoDti) return 0;
        const auto newInstance = *reinterpret_cast<std::uintptr_t*>(*reinterpret_cast<std::uintptr_t*>(infoDti) + 4);
        const std::uintptr_t info = reinterpret_cast<NewFn>(newInstance)(infoDti);
        if (!info) return 0;
        if (plan.enemyLayout) {
            for (const auto& range : kEnemyZero) std::memset(reinterpret_cast<void*>(info + range.first), 0, range.second - range.first);
            // As in the game's Mercenaries descriptors: mIsForNet and mIsFindPL set, so the
            // enemy starts out knowing where the player is and comes for them.
            *reinterpret_cast<std::uint8_t*>(info + re5::off::kSetInfoIsForNet) = 1;
            *reinterpret_cast<std::uint8_t*>(info + re5::off::kSetInfoIsFindPl) = 1;
        }
        if (plan.em10Layout) {
            for (const auto& range : kEm10Zero) std::memset(reinterpret_cast<void*>(info + range.first), 0, range.second - range.first);
            // As in the game's own Majini descriptors: armed (179 of 187 surveyed), mask -1 (all 187).
            *reinterpret_cast<std::uint8_t*>(info + re5::off::kSetInfoEm10Armed) = 1;
            *reinterpret_cast<std::uint32_t*>(info + re5::off::kSetInfoEm10Mask) = 0xFFFFFFFFu;
        }
        *reinterpret_cast<float*>(info + re5::off::kSetInfoPosition) = plan.pos[0];
        *reinterpret_cast<float*>(info + re5::off::kSetInfoPosition + 4) = plan.pos[1];
        *reinterpret_cast<float*>(info + re5::off::kSetInfoPosition + 8) = plan.pos[2];
        if (plan.hasFacing) *reinterpret_cast<float*>(info + re5::off::kSetInfoAngleY) = plan.facing;
        for (int i = 0; i < plan.count; ++i) {
            const DescriptorWrite& w = plan.writes[i];
            if (w.type == 'b') {
                *reinterpret_cast<std::uint8_t*>(info + w.offset) = static_cast<std::uint8_t>(w.bits);
            } else {
                *reinterpret_cast<std::uint32_t*>(info + w.offset) = w.bits;
            }
        }
        const auto sEnemy = *reinterpret_cast<std::uintptr_t*>(re5::addr::kSEnemyInstance);
        const auto create = *reinterpret_cast<std::uintptr_t*>(*reinterpret_cast<std::uintptr_t*>(sEnemy) + re5::off::kSEnemyVtableCreate);
        const std::uintptr_t unit = reinterpret_cast<CreateFn>(create)(sEnemy, unitDti, re5::addr::kEnemyUnitGroup, 1, 1);
        if (!unit) return 0;
        // Before its start, which reads the resource list (the unit manager calls it once the unit is placed).
        if (plan.lookVtable && *reinterpret_cast<std::uintptr_t*>(unit) == plan.gameVtable) *reinterpret_cast<std::uintptr_t*>(unit) = plan.lookVtable;
        *reinterpret_cast<std::int32_t*>(unit + re5::off::kEnemySetGroup) = plan.dynamicNetworkPlacement ? -1 : 0;
        *reinterpret_cast<std::int32_t*>(unit + re5::off::kEnemySetId) = -1;
        const auto apply = *reinterpret_cast<std::uintptr_t*>(*reinterpret_cast<std::uintptr_t*>(info) + re5::off::kSetInfoVtableApply);
        t_ownSpawn = true;
        reinterpret_cast<ApplyFn>(apply)(info, unit);
        t_ownSpawn = false;
        const auto linker = *reinterpret_cast<std::uintptr_t*>(*reinterpret_cast<std::uintptr_t*>(re5::addr::kLinkUnitRoot) + re5::off::kLinkUnitManager);
        if (linker) reinterpret_cast<LinkFn>(re5::addr::kFnLinkUnits)(linker, unit);
        return unit;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        t_ownSpawn = false;
        return 0;
    }
}

// Profile fields (maps.json "profiles", from the survey) -> descriptor offsets. The cSetInfoEm10
// ones (FUN_00CC6C20) only apply to descriptors derived from it; the cSetInfoEnemy ones
// (FUN_00CCE070) to every enemy descriptor.
struct SpawnFieldDef {
    const char* name;
    std::uint16_t offset;
    char type;
    bool em10;
    const char* only = nullptr;  // a field of this descriptor class's own (none: by `em10`)
};
constexpr SpawnFieldDef kSpawnFields[] = {
    {"search_type", 0xB0, 'i', false}, {"search_forward", 0xB4, 'f', false}, {"search_circle", 0xB8, 'f', false},
    {"area_keep_type", 0xC0, 'i', false}, {"area_keep_dist", 0xC4, 'f', false},
    {"is_extra", 0xE0, 'b', true},       {"extra_no", 0xE4, 'i', true},       {"is_acting", 0xE8, 'b', true},
    {"armed", 0xE9, 'b', true},          {"arm_num", 0xEC, 'i', true},        {"arm", 0xF0, 'i', true},
    {"arm_set_joint", 0xF4, 'i', true},  {"attribute", 0xF8, 'i', true},      {"plaga", 0xFC, 'i', true},
    {"sub_bomb", 0x100, 'i', true},      {"attack", 0x104, 'i', true},        {"mask", 0x108, 'i', true},
    {"lefty", 0x10C, 'b', true},         {"neck_event", 0x10D, 'b', true},
    // cSetInfoEnemy's mModelType and mMontageNo (FUN_00CCE070, read in game 2026-11-18): the
    // look. A Majini's montage picks its head; uEm21 (the megaphone Majini, one model, em2100) has
    // montage 0 in every placement of the game's (s100, s114, s400) and spawned headless without.
    {"model_type", 0x74, 'i', false},    {"montage", 0x7C, 'i', false},
    // The Reaper's own (re5_layout.h kSetInfoEm34Startup): 2 its entrance in the game's Mercenaries, 1 the campaign's ambush.
    {"startup", static_cast<std::uint16_t>(re5::off::kSetInfoEm34Startup), 'i', false, "cSetInfoEm34"},
};
constexpr std::size_t kArmField = 10;  // "arm"
constexpr std::size_t kStartupField = 21;  // "startup"

struct ResolvedInfo {
    std::string infoClass;  // empty: cannot spawn
    bool enemyLayout = false;
    bool em10Layout = false;
};

bool DtiDerivesFrom(std::uintptr_t dti, const char* base) {
    for (int depth = 0; dti && depth < 24; ++depth) {
        if (engine::DtiName(dti) == base) return true;
        dti = ReadOr<std::uintptr_t>(dti + re5::off::kDtiParent, 0);
    }
    return false;
}

// The descriptor class that places `unitClass`: its own (uEm22 -> cSetInfoEm22); for the
// Majini variants that have none (uEm11..uEm14, uEm21.., derived from uEm10) the uEm10 one;
// otherwise the generic cSetInfoEnemy. Looked up once per class (game thread only).
const ResolvedInfo& ResolveInfo(const std::string& unitClass) {
    static std::map<std::string, ResolvedInfo> cache;
    if (const auto it = cache.find(unitClass); it != cache.end()) return it->second;
    const auto lookup = reinterpret_cast<LookupFn>(re5::addr::kFnClassLookup);
    ResolvedInfo r;
    const std::string own = "cSetInfo" + unitClass.substr(1);  // uEm10 -> cSetInfoEm10
    std::uintptr_t infoDti = lookup(own.c_str(), re5::addr::kDtiSetInfoPawn);
    if (infoDti) {
        r.infoClass = own;
    } else if (DtiDerivesFrom(lookup(unitClass.c_str(), re5::addr::kDtiLookupUnitBase), "uEm10")) {
        r.infoClass = "cSetInfoEm10";
        infoDti = lookup("cSetInfoEm10", re5::addr::kDtiSetInfoPawn);
    } else if ((infoDti = lookup("cSetInfoEnemy", re5::addr::kDtiSetInfoPawn)) != 0) {
        // Enemies with neither (uEm20, and uEm26 derived from it): the generic enemy descriptor.
        r.infoClass = "cSetInfoEnemy";
    }
    if (infoDti) {
        r.enemyLayout = DtiDerivesFrom(infoDti, "cSetInfoEnemy");
        r.em10Layout = DtiDerivesFrom(infoDti, "cSetInfoEm10");
    }
    RM_LOGI("director: %s is placed with %s (enemy fields %s, Majini fields %s)", unitClass.c_str(),
            r.infoClass.empty() ? "no descriptor, cannot spawn" : r.infoClass.c_str(), r.enemyLayout ? "yes" : "no",
            r.em10Layout ? "yes" : "no");
    return cache.emplace(unitClass, r).first->second;
}

}  // namespace

bool Install() {
    if (!engine::Caps().enemySpawn) {
        RM_LOGW("director: spawn signatures missing; native spawns cannot be controlled");
        return false;
    }
    const bool gate = Queue(re5::addr::kFnEnemySetSpawn, reinterpret_cast<void*>(&SetSpawnDetour),
                            reinterpret_cast<void**>(&g_origSetSpawn), "set spawn");
    g_createHooked = Queue(re5::addr::kFnEnemyCreate, reinterpret_cast<void*>(&CreateDetour), reinterpret_cast<void**>(&g_origCreate),
                           "sEnemy::Create");
    // The event observer is passive and bounded; check this exact prologue before the hook
    // patches it. Normal spawning stays available even if diagnostics cannot be installed.
    if (BytesMatch(kEnemyAnnounceReceiver, "55 8B EC 83 E4 F0 A1 A4 40 23 01 8B 88 2C 04 01 00 8B 55 08") &&
        Queue(kEnemyAnnounceReceiver, reinterpret_cast<void*>(&EnemyCreateReceiveDetour),
              reinterpret_cast<void**>(&g_origEnemyCreateReceive), "enemy event 6 observer")) {
        g_enemyCreateReceiveHook = true;
        RM_LOGI("online test: passive dynamic enemy event observer queued");
    } else {
        RM_LOGW("online test: dynamic enemy event observer unavailable");
    }
    // A mod's class across the enemy message (desk project-bingo-online): the host's mark, the partner's lookup.
    if (engine::Caps().buildIdentity) {
        g_announceSendOurs = RedirectCall(kEnemyAnnounceSend, "E8 40 EF FF FF", reinterpret_cast<std::uintptr_t>(&AnnounceSendThunk));
        g_announceLookupOurs = g_enemyCreateReceiveHook.load() &&
                               RedirectCall(kEnemyAnnounceLookup, "E8 A3 08 F4 FF", reinterpret_cast<std::uintptr_t>(&AnnounceLookupThunk));
    }
    if (g_announceSendOurs && g_announceLookupOurs) {
        RM_LOGI("online bingo: the enemy message's send (%08X) and class lookup (%08X) are ours: a mod's class crosses as its own",
                static_cast<unsigned>(kEnemyAnnounceSend), static_cast<unsigned>(kEnemyAnnounceLookup));
    } else {
        RM_LOGW("online bingo: the enemy message's send (%s) or class lookup (%s) is not the known code: Project Bingo's enemies stay offline",
                g_announceSendOurs ? "ours" : "not ours", g_announceLookupOurs ? "ours" : "not ours");
    }
    // The descriptor probe only where the vtable holds the expected function (no signature).
    if (ReadOr<std::uintptr_t>(re5::addr::kSetInfoEm10Vtable + re5::off::kSetInfoVtableApply, 0) == re5::addr::kFnSetInfoEm10Apply) {
        Queue(re5::addr::kFnSetInfoEm10Apply, reinterpret_cast<void*>(&ApplyEm10Detour), reinterpret_cast<void**>(&g_origApplyEm10),
              "cSetInfoEm10 apply");
    }
    // Every enemy brain's update and the player list's getter (their signatures checked: Caps().enemyBrains). Neither acts
    // until a co-op player is down (SetFallenView).
    if (engine::Caps().enemyBrains &&
        Queue(re5::addr::kFnEnemyBrainUpdate, reinterpret_cast<void*>(&BrainUpdateDetour), reinterpret_cast<void**>(&g_origBrainUpdate),
              "enemy brain update")) {
        g_brainHooked = true;
        g_getterHooked = Queue(re5::addr::kFnSPlayerGetPlayer, reinterpret_cast<void*>(&GetPlayerDetour),
                               reinterpret_cast<void**>(&g_origGetPlayer), "sPlayer::GetPlayer");
        RM_LOGI("director: every enemy brain's update hooked%s (a fallen co-op player: the brains see the one standing)",
                g_getterHooked ? ", and the player list's getter" : "; the player list's getter NOT (their own picks are turned after)");
    } else {
        RM_LOGW("director: the enemy brains' update is not the known code; enemies may go for a fallen co-op player");
    }
    g_installed = gate;
    if (gate) RM_LOGI("director: hooks on the set spawn and sEnemy::Create queued");
    return gate;
}

bool Available() { return g_installed.load(); }

void SetFallenView(const FallenView& view) {
    const bool on = view.Active() && g_brainHooked.load();
    AcquireSRWLockExclusive(&g_fallenLock);
    const bool changed = g_fallenView.standing != view.standing || g_fallenView.fallen != view.fallen;
    g_fallenView = view;
    ReleaseSRWLockExclusive(&g_fallenLock);
    if (changed) {  // a new fall (or a player back): its own lines
        g_turnLogs = 0;
        g_heldLogs = 0;
        g_heldLogged = 0;
    }
    g_fallenOn.store(on, std::memory_order_release);
}

bool FallenViewHooked() { return g_brainHooked.load(); }

FallenViewStats TakeFallenViewStats() {
    FallenViewStats s;
    s.turnedBefore = g_turnedBefore.exchange(0);
    s.turnedAfter = g_turnedAfter.exchange(0);
    s.letGo = g_letGo.exchange(0);
    s.answered = g_answered.exchange(0);
    s.held = g_held.exchange(0);
    return s;
}

void BlockNativeSpawns(bool blocked) {
    if (g_blocked.exchange(blocked) != blocked) RM_LOGI("director: native spawns %s", blocked ? "blocked" : "allowed");
}

bool NativeSpawnsBlocked() { return g_blocked.load(); }

int TakeBlockedAttempts() { return g_blockedAttempts.exchange(0); }

void SetSurvey(bool on) { g_survey = on; }

bool Kill(std::uintptr_t unit) {
    const auto hp = engine::ReadHp(unit);
    if (!hp || hp->hp <= 0) return false;
    using SubHpFn = void(__thiscall*)(std::uintptr_t self, std::int16_t amount);
    __try {
        reinterpret_cast<SubHpFn>(re5::addr::kFnCharacterSubHp)(unit, static_cast<std::int16_t>(hp->hp));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

bool Damage(std::uintptr_t unit, int amount) {
    const auto hp = engine::ReadHp(unit);
    if (!hp || hp->hp <= 0 || amount <= 0) return false;
    using SubHpFn = void(__thiscall*)(std::uintptr_t self, std::int16_t amount);
    const auto take = static_cast<std::int16_t>(amount < hp->hp ? amount : hp->hp);
    __try {
        reinterpret_cast<SubHpFn>(re5::addr::kFnCharacterSubHp)(unit, take);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

std::uintptr_t Spawn(const SpawnSpec& spec) {
    if (spec.dynamicAnnouncementResult) *spec.dynamicAnnouncementResult = DynamicAnnouncementResult::NotAttempted;
    if (!engine::Caps().enemySpawn || spec.unitClass.size() < 2 || spec.unitClass[0] != 'u') return 0;
    if (spec.dynamicNetworkPlacement) {
        std::uintptr_t manager = 0;
        int host = -1;
        if (!PreflightDynamicAnnouncement(manager, host)) {
            if (spec.dynamicAnnouncementResult) *spec.dynamicAnnouncementResult = DynamicAnnouncementResult::Refused;
            return 0;  // Refusal before creating a host-only enemy.
        }
    }
    // A Kijuju look comes as the Majini it is dressed as (majini_look.h): its own class stands in a T-pose.
    const char* fighter = LookFighter(spec.unitClass);
    const std::string unitClass = FieldedClass(spec.unitClass);
    if (fighter != nullptr && resources::Available() && !resources::ArchiveLoaded(fighter)) {
        RM_LOGW("director: %s needs %s's archive for its motions, not loaded on this stage; not spawned", spec.unitClass.c_str(), fighter);
        return 0;
    }
    const LookTable* look = fighter != nullptr ? PreparedLook(spec.unitClass) : nullptr;
    // Online its message carries the look's own id (majini_look.h "A look online"), the partner's PC dressing its copy; without
    // the mod's send and lookup here, the plain fighter on both PCs.
    std::uint32_t lookClass = 0;
    if (fighter != nullptr && spec.dynamicNetworkPlacement) {
        const HostLook online = HostLookPlan(spec.unitClass, look != nullptr, true, AnnouncedClassesReady(), spec.lookCrosses);
        if (look != nullptr && !online.dress) {
            static std::atomic<int> said{0};
            if (said.fetch_add(1) < 8)
                RM_LOGW("online kijuju: host: %s comes as a plain %s on both PCs: %s", spec.unitClass.c_str(), fighter, online.why);
            look = nullptr;
        }
        lookClass = online.netClass;
    }
    const ResolvedInfo& info = ResolveInfo(unitClass);
    if (info.infoClass.empty()) return 0;
    SpawnPlan plan;
    plan.unitClass = unitClass.c_str();
    plan.unitDti = spec.unitDti;
    if (look != nullptr) {
        plan.gameVtable = look->fighterVtable;
        plan.lookVtable = reinterpret_cast<std::uintptr_t>(look->vtable);
    }
    plan.infoClass = info.infoClass.c_str();
    std::memcpy(plan.pos, spec.pos, sizeof(plan.pos));
    plan.hasFacing = spec.facing.has_value();
    plan.facing = spec.facing.value_or(0.0f);
    plan.enemyLayout = info.enemyLayout;
    plan.em10Layout = info.em10Layout;
    plan.dynamicNetworkPlacement = spec.dynamicNetworkPlacement;
    auto add = [&](const SpawnFieldDef& def, double value) {
        if (plan.count >= static_cast<int>(std::size(plan.writes))) return;
        DescriptorWrite& w = plan.writes[plan.count++];
        w.offset = def.offset;
        w.type = def.type;
        if (def.type == 'f') {
            const float f = static_cast<float>(value);
            std::memcpy(&w.bits, &f, sizeof(f));
        } else {
            w.bits = static_cast<std::uint32_t>(static_cast<std::int64_t>(value));
        }
    };
    for (const auto& [name, value] : spec.fields) {
        const SpawnFieldDef* def = nullptr;
        for (const SpawnFieldDef& d : kSpawnFields) {
            if (name == d.name) def = &d;
        }
        if (!def) {
            static std::set<std::string> warned;
            if (warned.insert(name).second) RM_LOGW("director: unknown spawn field '%s' ignored", name.c_str());
            continue;
        }
        if (def->only != nullptr ? info.infoClass != def->only : (def->em10 && !info.em10Layout) || (!def->em10 && !info.enemyLayout)) {
            continue;
        }
        add(*def, value);
    }
    // A Reaper comes as every Mercenaries one does (Startup 2) unless its profile says otherwise: left at 0 it stayed hidden
    // until hit (a tester's run, 2026-12-04).
    if (info.infoClass == kSpawnFields[kStartupField].only &&
        std::none_of(spec.fields.begin(), spec.fields.end(), [](const auto& f) { return f.first == "startup"; })) {
        add(kSpawnFields[kStartupField], 2);
        static int said = 0;
        if (said++ < 3) RM_LOGI("director: %s placed with Startup 2 (its entrance in the game's Mercenaries; 0 kept it hidden)", spec.unitClass.c_str());
    }
    // The weapon field (+0xF0 mArmId) is verified for cSetInfoEm10 (and what derives from it).
    if (spec.weapon >= 0 && info.em10Layout) add(kSpawnFields[kArmField], spec.weapon);
    const auto unit = SpawnNative(plan);
    if (spec.dynamicNetworkPlacement && unit) {
        // Raw field captured for the network identity investigation; its meaning is unverified.
        const auto rawD80 = ReadOr<std::uint32_t>(unit + 0xD80, 0);
        RM_LOGI("director: experimental dynamic network spawn %08X group=%d set_id=%d raw_D80=%08X arm=%X",
                static_cast<unsigned>(unit), ReadOr<std::int32_t>(unit + re5::off::kEnemySetGroup, -2),
                ReadOr<std::int32_t>(unit + re5::off::kEnemySetId, -2), rawD80,
                ReadOr<std::uint32_t>(unit + kEnemyNetworkArm, 0));
        // The initializer resolves the randomly selected look before it is serialized.
        // If the call or value is invalid, keep the failure visible and never announce it.
        // A mod's class (spec.networkClass) crosses as its own id, its look initializer maybe the mod's (spec.modCode*).
        const bool prepared = PrepareDynamicEm10Appearance(unit, spec.modCodeBegin, spec.modCodeEnd);
        // A Kijuju look's own id (lookClass) when no mod's class is asked for.
        const std::uint32_t networkClass = spec.networkClass != 0 ? spec.networkClass : lookClass;
        t_announceClass = prepared && g_announceSendOurs ? networkClass : 0;
        const auto result = prepared ? AnnounceDynamicEnemy(unit) : DynamicAnnouncementResult::Refused;
        if (networkClass != 0 && t_announceClass != 0) {
            t_announceClass = 0;  // never sent (the dispatch refused before its message): no other enemy takes it
            RM_LOGW("online %s: host: unit %08X's message was not sent (announcement %d); class %08X not marked", lookClass != 0 ? "kijuju" : "bingo",
                    static_cast<unsigned>(unit), static_cast<int>(result), static_cast<unsigned>(networkClass));
        }
        if (spec.dynamicAnnouncementResult) *spec.dynamicAnnouncementResult = result;
    }
    return unit;
}

void SetAnnouncedClasses(const AnnouncedClasses& hooks) { g_announced = hooks; }

const char* LookOf(std::uintptr_t unit) {
    const auto table = unit != 0 ? ReadOr<std::uintptr_t>(unit, 0) : 0;
    if (table == 0) return nullptr;
    for (const LookTable& t : g_lookTables)
        if (t.ready && table == reinterpret_cast<std::uintptr_t>(t.vtable)) return t.look;
    return nullptr;
}
bool AnnouncedClassesReady() { return g_announceSendOurs.load() && g_announceLookupOurs.load(); }
bool LookTableReady(const char* look) { return look != nullptr && PreparedLook(look) != nullptr && g_createHooked.load(); }

std::uintptr_t StockClass(const char* unitClass) {
    if (unitClass == nullptr || !*unitClass) return 0;
    __try {
        return reinterpret_cast<LookupFn>(re5::addr::kFnClassLookup)(unitClass, re5::addr::kDtiLookupUnitBase);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

std::uintptr_t Spawn(const char* unitClass, const float pos[3], int weapon) {
    SpawnSpec spec;
    spec.unitClass = unitClass ? unitClass : "";
    std::memcpy(spec.pos, pos, sizeof(spec.pos));
    spec.weapon = weapon;
    return Spawn(spec);
}

}  // namespace rmre5::director
