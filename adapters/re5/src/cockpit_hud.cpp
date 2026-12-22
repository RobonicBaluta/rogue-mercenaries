#include "cockpit_hud.h"

#include <windows.h>

#include <MinHook.h>

#include <algorithm>
#include <atomic>
#include <bitset>
#include <cmath>
#include <mutex>

#include "engine.h"
#include "hook_create.h"
#include "log.h"
#include "memory.h"
#include "re5_layout.h"

namespace rmre5::cockpithud {
namespace {

namespace addr = re5::addr;

constexpr std::int32_t kFreshMs = 150;  // a ring read longer ago: the game shows none now
constexpr std::int32_t kHideMs = 500;   // the game's ring comes back this long after the mod's last word
constexpr std::size_t kSprites = static_cast<std::size_t>(addr::kCockpitSpriteCount);

using GivenItemFn = void(__thiscall*)(std::uintptr_t cockpit, std::uint32_t ring);
GivenItemFn g_orig = nullptr;

std::atomic<DWORD> g_hiddenAt{0};  // 0: never asked

struct Kept {
    std::uintptr_t cockpit = 0;
    View view;
    std::array<DWORD, 2> at{};
};
std::mutex g_mutex;
std::array<Kept, 2> g_views;  // split screen's two cockpits; one else

// Milliseconds since `then`; a moment another thread noted just after `now` was read is 0, not four billion.
std::int32_t Since(DWORD then, DWORD now) { return std::max<std::int32_t>(0, static_cast<std::int32_t>(now - then)); }

using SpriteList = std::array<std::uint32_t, kSprites>;

// The sprites' draw bytes: `lit` gets which are on; those on and not in `keep` are put out when `putOut`. In one guarded
// block: a sprite the game freed ends it.
bool WalkSprites(const std::uint32_t* sprites, const bool* keep, bool putOut, bool* lit) {
    __try {
        for (std::size_t i = 0; i < kSprites; ++i) {
            if (sprites[i] < 0x10000) continue;
            auto* draw = reinterpret_cast<volatile std::uint8_t*>(sprites[i] + addr::kSpriteDraw);
            if (*draw == 0) continue;
            if (putOut && !keep[i]) *draw = 0;
            else if (lit) lit[i] = true;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The dying time in all, from the game's own function (it reads the difficulty's table).
float DyingTime(std::uintptr_t unit) {
    using Fn = float(__fastcall*)(std::uintptr_t);
    __try {
        return reinterpret_cast<Fn>(addr::kFnPlayerDyingTime)(unit);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0.0f;
    }
}

// The heat of the gun in the player's hands, as the game's ring shows it (0x009ECF20).
void ReadHeat(std::uintptr_t player, Ring& r) {
    const std::uintptr_t grid = player + re5::off::kPlayerInventory + re5::off::kInventoryFirstSlot;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const std::uintptr_t slot = grid + static_cast<std::uintptr_t>(i) * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1 || ReadOr<std::int32_t>(slot + re5::off::kSlotEquipped, 0) != 1) continue;
        const auto unit = ReadOr<std::uintptr_t>(slot + re5::off::kSlotUnit, 0);
        if (!unit || ReadOr<std::uint8_t>(unit + addr::kWeaponHeatOn, 0) == 0) return;
        const float heat = ReadOr<float>(unit + addr::kWeaponHeat, 0.0f);
        if (!std::isfinite(heat)) return;
        r.heatOn = true;
        r.overheated = ReadOr<std::uint8_t>(unit + addr::kWeaponOverheated, 0) != 0;
        r.heat = std::clamp(static_cast<double>(heat), 0.0, 1.0);
        return;
    }
}

std::optional<Ring> ReadRing(std::uintptr_t cockpit, int ring) {
    const auto unit = ReadOr<std::uintptr_t>(cockpit + (ring == 0 ? addr::kCockpitPlayer : addr::kCockpitPartner), 0);
    if (!unit) return std::nullopt;
    const std::uintptr_t s = cockpit + addr::kCockpitRing + static_cast<std::uintptr_t>(ring) * addr::kCockpitRingStride;
    Ring r;
    r.unit = unit;
    r.hp = std::max(0, ReadOr<std::int32_t>(s + addr::kRingHealth, 0));
    r.max = ReadOr<std::int32_t>(s + addr::kRingMax, 0);
    r.lagging = ReadOr<std::int32_t>(s + addr::kRingLagging, r.hp);
    if (r.max <= 0) return std::nullopt;  // still loading
    r.mood = ReadOr<std::int32_t>(cockpit + addr::kCockpitRingMood + static_cast<std::uintptr_t>(ring) * 4, 0);
    if (r.hp <= re5::off::kPlayerDownAtHp) {
        const float left = ReadOr<float>(unit + re5::off::kPlayerLastPointTimer, 0.0f), total = DyingTime(unit);
        r.downSeconds = std::isfinite(left) ? std::max(0.0f, left) : 0.0;
        r.downTotal = std::isfinite(total) ? std::max(0.0f, total) : 0.0;
    }
    r.item = ReadOr<std::uint32_t>(s + addr::kCockpitRingStateItem, 0);
    r.kind = ReadOr<std::int32_t>(s + addr::kRingItemKind, 0);
    r.gun = ReadOr<std::uint8_t>(s + addr::kRingGun, 0) != 0;
    r.infinite = ReadOr<std::uint8_t>(s + addr::kRingInfinite, 0) == 1;
    r.empty = ReadOr<std::uint8_t>(s + addr::kRingEmpty, 0) == 1;
    r.loaded = std::clamp(ReadOr<std::int32_t>(s + addr::kRingLoaded, 0), 0, 999);
    r.capacity = std::clamp(ReadOr<std::int32_t>(s + addr::kRingCapacity, 0), 0, 999);
    r.reserve = std::clamp(ReadOr<std::int32_t>(s + addr::kRingReserve, 0), 0, 9999);
    if (ring == 0) ReadHeat(unit, r);
    return r;
}

void Note(std::uintptr_t cockpit, int ring) {
    const std::optional<Ring> read = ReadRing(cockpit, ring);
    const float alpha = ReadOr<float>(cockpit + addr::kCockpitAlpha, 1.0f);
    const auto player = ReadOr<std::uintptr_t>(cockpit + addr::kCockpitPlayer, 0);
    const DWORD now = GetTickCount();
    std::lock_guard lock(g_mutex);
    Kept* k = nullptr;
    for (Kept& v : g_views) {
        if (v.cockpit == cockpit) k = &v;
    }
    if (!k) k = g_views[0].at[0] <= g_views[1].at[0] ? &g_views[0] : &g_views[1];  // the one unseen longest (a stage's old one)
    if (k->cockpit != cockpit) *k = {cockpit, {}, {}};
    k->view.player = player;
    k->view.alpha = std::isfinite(alpha) ? std::clamp(static_cast<double>(alpha), 0.0, 1.0) : 1.0;
    k->view.rings[static_cast<std::size_t>(ring)] = read;
    k->at[static_cast<std::size_t>(ring)] = now;
}

// What stays lit while the game's rings do not: the clock's digits (its own hook's business) and what the first ring's
// popup lit. The draw (0x009F8CF0) runs both rings of a cockpit one after the other in one call, so on one thread; but the
// game moves its units on a pool of worker threads, and split screen's two cockpits are drawn at the same time on two of
// them (TarantulaFudge's 0.3.9k report, 2026-12-22: "the default health bars constantly flash" in split screen). One shared
// list let one cockpit's walk put out the other's sprites and keep its own lit for that frame: each thread has its own.
// Constant-initialized, so no TLS callback (autopilot.cpp's thread_local runs on the same worker threads).
struct KeepSet {
    std::uintptr_t cockpit = 0;
    std::array<bool, kSprites> on{};
};
thread_local KeepSet t_keep;
thread_local SpriteList t_sprites;  // the cockpit's sprite pointers as its draw started; not on the game's stack

// The developer's proof that two cockpits' draws overlap: the cockpit whose ring 0 went last, any thread.
std::atomic<std::uintptr_t> g_lastRing0{0};
std::atomic<bool> g_interleaveLogged{false};
std::atomic<int> g_cockpitsLogged{0};
std::array<std::atomic<std::uintptr_t>, 8> g_cockpitsSeen{};  // the first ones hidden this session, for their log line

void LogHidden(std::uintptr_t cockpit) {
    for (const auto& seen : g_cockpitsSeen) {
        if (seen.load(std::memory_order_relaxed) == cockpit) return;
    }
    const int n = g_cockpitsLogged.fetch_add(1);
    if (n >= static_cast<int>(g_cockpitsSeen.size())) return;
    g_cockpitsSeen[static_cast<std::size_t>(n)] = cockpit;
    RM_LOGI("hud: the game's health rings are off the screen; the mod draws its own (cockpit %08X, thread %lu)", static_cast<unsigned>(cockpit),
            GetCurrentThreadId());
}

void __fastcall GivenItemDetour(std::uintptr_t cockpit, void*, std::uint32_t ringArg) {
    const int ring = static_cast<int>(ringArg & 0xFF);
    if (ring > 1) return g_orig(cockpit, ringArg);
    Note(cockpit, ring);
    if (ring == 0) {
        g_lastRing0 = cockpit;
    } else if (const std::uintptr_t other = g_lastRing0.load(); other != cockpit && other != 0 && !g_interleaveLogged.exchange(true)) {
        RM_LOGI("hud: cockpit %08X's rings were drawn with cockpit %08X's in between (thread %lu): two cockpits draw at once; each thread "
                "keeps its own sprite list",
                static_cast<unsigned>(cockpit), static_cast<unsigned>(other), GetCurrentThreadId());
    }
    const DWORD asked = g_hiddenAt.load();
    SpriteList& sprites = t_sprites;
    KeepSet& keep = t_keep;
    if (asked == 0 || Since(asked, GetTickCount()) >= kHideMs ||
         !SafeCopy(sprites.data(), cockpit + addr::kCockpitSprites, sizeof(sprites))) {
        keep.cockpit = 0;
        return g_orig(cockpit, ringArg);
    }
    if (ring == 0 || keep.cockpit != cockpit) {
        keep.cockpit = cockpit;
        keep.on.fill(false);
        for (int i = addr::kCockpitClockFirst; i <= addr::kCockpitClockLast; ++i) keep.on[static_cast<std::size_t>(i)] = true;
    }
    WalkSprites(sprites.data(), keep.on.data(), true, nullptr);
    g_orig(cockpit, ringArg);
    if (ring == 0) WalkSprites(sprites.data(), keep.on.data(), false, keep.on.data());
    else SafeStore<std::uint8_t>(cockpit + addr::kCockpitFlash, 0);  // the ring's flash, drawn after this call
    LogHidden(cockpit);
}

std::atomic<bool> g_installed{false};

}  // namespace

std::optional<View> Now(std::uintptr_t player) {
    std::lock_guard lock(g_mutex);
    const DWORD now = GetTickCount();
    const Kept* best = nullptr;
    for (const Kept& k : g_views) {
        if (!k.cockpit || Since(k.at[0], now) >= kFreshMs || (player && k.view.player != player)) continue;
        if (!best || static_cast<std::int32_t>(k.at[0] - best->at[0]) > 0) best = &k;
    }
    if (!best) return std::nullopt;
    View v = best->view;
    if (Since(best->at[1], now) >= kFreshMs) v.rings[1].reset();
    if (!v.rings[0]) return std::nullopt;
    return v;
}

void KeepHidden() {
    const DWORD now = GetTickCount();
    g_hiddenAt = now ? now : 1;
}

bool Installed() { return g_installed.load(); }

bool Install() {
    if (!engine::Caps().ownRings) {
        RM_LOGW("hud: the cockpit's rings are not the known code; the game's own health ring stays");
        return false;
    }
    auto* target = reinterpret_cast<void*>(addr::kFnCockpitGivenItem);
    MH_STATUS status = CreateHookWaiting(target, reinterpret_cast<void*>(&GivenItemDetour), reinterpret_cast<void**>(&g_orig));
    if (status == MH_OK) status = MH_QueueEnableHook(target);
    if (status != MH_OK) {
        RM_LOGE("hook the cockpit's rings at 0x%08X failed: %s; the game's own health ring stays", static_cast<unsigned>(addr::kFnCockpitGivenItem),
                MH_StatusToString(status));
        return false;
    }
    g_installed = true;
    RM_LOGI("hook the cockpit's rings at 0x%08X queued (the mod's own health ring)", static_cast<unsigned>(addr::kFnCockpitGivenItem));
    return true;
}

}  // namespace rmre5::cockpithud
