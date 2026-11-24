// Roguelite mod for RE5: drives rm::RunController from engine hooks and draws
// the run UI. Arenas map onto Mercenaries matches: a match starting while the
// run waits for its next arena begins that arena; reaching the kill budget
// completes it and (optionally) ends the match through the game's own timer.

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <map>
#include <set>
#include <unordered_map>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "engine.h"
#include "effects_pack.h"
#include "file_redirect.h"
#include "area_cameras.h"
#include "stage_fixes.h"
#include "imgui.h"
#include "icons.h"
#include "hud_names.h"
#include "gun_looks.h"
#include "portraits.h"
#include "imgui_internal.h"
#include "log.h"
#include "memory.h"
#include "map_editor.h"
#include "music.h"
#include "menu_mouse.h"
#include "menu_probe.h"
#include "autopilot.h"
#include "native_menu.h"
#include "match_ui.h"
#include "itembox_guard.h"
#include "director.h"
#include "resources.h"
#include "world.h"
#include "host.h"
#include "mod.h"
#include "overlay.h"
#include "probe.h"
#include "re5_layout.h"
#include "version.h"
#include "plugin_host.h"

#include "rm/content.h"
#include "rm/diagnostics.h"
#include "rm/effects.h"
#include "rm/screen_fx.h"
#include "rm/gun_levels.h"
#include "rm/inventory_plan.h"
#include "rm/profile.h"
#include "rm/rosters.h"
#include "rm/run_controller.h"
#include "rm/unlock_all.h"
#include "rm/telemetry.h"
#include "rm/common.h"
#include "rm/zip.h"

namespace rmre5 {
namespace {

double Now() {
    static LARGE_INTEGER frequency = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return f;
    }();
    LARGE_INTEGER counter;
    QueryPerformanceCounter(&counter);
    return static_cast<double>(counter.QuadPart) / static_cast<double>(frequency.QuadPart);
}

// Short on-screen messages derived from core events.
class ToastSink final : public rm::IEventSink {
public:
    struct Toast {
        std::string text;
        double until = 0.0;
    };

    void OnEvent(const rm::Event& event) override {
        std::string text;
        auto field = [&](const char* key) -> std::string {
            const rm::FieldValue* v = event.Find(key);
            if (!v) return {};
            if (const auto* s = std::get_if<std::string>(v)) return *s;
            if (const auto* i = std::get_if<std::int64_t>(v)) return std::to_string(*i);
            if (const auto* d = std::get_if<double>(v)) {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%.2f", *d);
                return buf;
            }
            if (const auto* b = std::get_if<bool>(v)) return *b ? "yes" : "no";
            return {};
        };
        switch (event.type) {
            case rm::EventType::PerkAcquired:
                if (event.level != rm::EventLevel::Info) return;
                text = !field("perk").empty() ? "New perk: " + field("perk") : "New weapon: " + field("weapon");
                break;
            case rm::EventType::PerkTriggered:
                // Per-kill triggers would flood the screen; show the notable ones.
                if (field("trigger") == "kill") return;
                text = field("source") + " (" + field("trigger") + ")";
                break;
            case rm::EventType::ArenaStarted: text = "Arena " + std::to_string(event.arena) + " started"; break;
            case rm::EventType::ArenaCompleted: text = "Arena " + std::to_string(event.arena) + " cleared!"; break;
            case rm::EventType::Purchase:
                text = "Bought " + field("kind") + (field("perk").empty() ? "" : ": " + field("perk"));
                break;
            case rm::EventType::Error: text = "Error: " + field("message"); break;
            case rm::EventType::CharacterUnlocked: text = "Character unlocked: " + field("character"); break;
            default: return;
        }
        if (text.size() < 4) return;
        std::lock_guard lock(mutex_);
        toasts_.push_back({text, Now() + 4.0});
        while (toasts_.size() > 5) toasts_.pop_front();
    }

    std::deque<Toast> Active() {
        std::lock_guard lock(mutex_);
        const double now = Now();
        while (!toasts_.empty() && toasts_.front().until < now) toasts_.pop_front();
        return toasts_;
    }

    void Push(std::string text) {
        std::lock_guard lock(mutex_);
        toasts_.push_back({std::move(text), Now() + 5.0});
        while (toasts_.size() > 5) toasts_.pop_front();
    }

private:
    std::mutex mutex_;
    std::deque<Toast> toasts_;
};

struct MatchState {
    bool inMatch = false;
    int mode = -1;
    int stage = -1;
    float timer = 0.0f;
    std::string localClass;
    std::string localCharacter;  // core id, empty if unmapped
    int localHp = 0;
    int localMaxHp = 0;
    double zeroHpSince = -1.0;
    std::array<double, 2> seatZeroHpSince{-1.0, -1.0};  // M10: each human player's (sPlayer slot)
};

struct ModState {
    Paths paths;
    Settings settings;
    std::mutex mutex;  // serializes every RunController call (game and render paths)
    std::shared_ptr<const rm::Content> content;
    std::vector<std::string> contentErrors;
    std::unique_ptr<rm::JsonlSink> jsonl;
    ToastSink toasts;
    std::unique_ptr<rm::FanoutSink> fanout;
    std::unique_ptr<rm::ProfileStore> store;
    std::unique_ptr<rm::RunController> run;
    MatchState match;
    bool arenaEndRequested = false;  // timer forced to 0 after a clear
    bool devQuiet = false;           // developer: no director refills, native spawns blocked
    bool devBreakGrabs = false;      // developer: every Majini grab broken, as Iron Grip does (weapon tests)
    std::uint64_t chestsPlacedFor = 0;  // (match generation, arena) whose chests are placed
    double arenaBeganAt = -1.0;         // when the current arena began (director grace period)
    bool matchUiOpenRequested = false;  // native results screen to open once the tick's lock is released
    bool itemBoxRequested = false;      // M7.1: the game's Organize/Buy screen, from the SHOP's organize row
    struct Relock {
        std::array<float, 3> pos{};
        double at = 0.0;
    };
    std::vector<Relock> relockChests;   // M8 keys: chests opened without a key, placed again
    bool shopUiRequested = false;       // back to the SHOP screen when that screen closes
    bool organizeUiRequested = false;   // dev "organize" in co-op: the mod's grid screen (opened after the tick)
    bool elementPickRequested = false;  // the tester's special: its element screen (opened after the tick)
    bool elementPickOpen = false;       // that screen is the one open (it may stay open in the fight)
    std::string notice;       // short line shown instead of the status (chest contents)
    int organizePick = -1;    // ORGANIZE: grid cell picked up (-1 = none)
    double noticeUntil = 0.0;
    std::string noticeNext;   // shown once `notice` is over (an arena's guests after its name)
    // Weapon item ids whose models this match loaded (the character's own loadout): the only
    // weapons that can be created mid-match without hanging the game.
    std::set<std::uint32_t> loadedWeaponItems;
    int matchGeneration = 0;         // +1 on every match detected
    int currentStage = -1;           // stage the autopilot armed for the current match
    // Units the director spawned this match -> their run id ("dir_<ticket>"). A kill report
    // takes the id out, so a later unit in the same memory is not mistaken for it.
    std::unordered_map<std::uintptr_t, std::string> directorUnits;
    // The boss of a boss arena (M6) and the health the arena gives it.
    struct Boss {
        std::uintptr_t unit = 0;  // 0 before its spawn and once its death is reported
        int hp = 0;
        double spawnedAt = 0.0;
        bool dead = false;
        std::uintptr_t fallen = 0;  // the unit once dead, for its fall (DriveBossFall)
        double diedAt = 0.0;
    } boss;
    struct StageTransition {
        bool pending = false;
        int generation = 0;     // matchGeneration when the match end was requested
        double startedAt = 0.0;
        std::vector<std::pair<std::uint32_t, int>> carry;  // (item id, count) per slot record
        std::array<std::uint32_t, 9> cells{};             // item id per grid cell (ORGANIZE layout)
        std::array<int, 9> counts{};                      // and its count
        int hp = -1;            // player health at the transition (-1 = unknown)
    } transition;
    bool autoOpenedForPhase = false;
    rm::Phase lastPhase = rm::Phase::Idle;
    std::string lastStatus;
    std::uint64_t seedInput = 0;
    int selectedCharacter = 0;
    std::string selectedSkin;  // skin id for the selected character (empty = default)
    std::string selectedLength;  // the ladder length of the next run (empty = the first)
    int coopPlayers = 1;         // M10 local co-op: 1 solo, 2 split screen (the Play menu's PLAYERS)
    std::string p2Skin;          // M10: player 2's chosen skin id (empty: their character's first outfit that fits)
    int p2Character = -1;        // M10: player 2's chosen character (index in Characters(); -1: their outfit's)
    int menuPlayer = 0;          // M10: whose choices CHARACTERS, SKINS and PERKS show and change (0 or 1)
    std::string menuOtherSkin;   // M10: the other player's outfit while those screens run (clashes)
    int p2Costume = -1;          // M10: player 2's costume slot in the run's first match
    int p1Pad = -2;              // M10: player 1's XInput user (-1 the keyboard, -2 not known yet)
    int p2Pad = -1;              // M10: player 2's XInput user (-1 not known yet)
    bool coopLobbyNeeded = false;  // M10: a resumed co-op run's next match shows the lobby (player 2 joins again)
    int itemBoxSeat = 0;         // M10: whose ORGANIZE INVENTORY the game's screen holds
    // M10: a split-screen run's NEXT ROUTE vote (the user, 2026-11-21: "when doing "exit shop" it
    // should "vote" for the next if they don't want the same thing it takes a random one"): each
    // player's pick (-1 not yet), for the run and the arena it was cast after.
    struct RouteVote {
        std::string run_id;
        int arena = -1;
        std::array<int, 4> picks{-1, -1, -1, -1};
    } routeVote;
    rm::PerkCategory perkCategory = rm::PerkCategory::Style;  // slot opened from the PERKS screen
    std::string diagnosticsResult;
    // Set when any mod code threw; the game keeps running with vanilla rules.
    std::atomic<bool> disabled{false};
    std::string disabledReason;
    // Set when the player picks ROGUE MERCENARIES in the Play menu: the next
    // Mercenaries match starts a run with the character chosen in game.
    bool rogueModePending = false;
    // Developer UI demo (settings.uiDemo): scripted run on a sandbox profile.
    double demoStart = -1.0;
    int demoStep = 0;
};

ModState* g = nullptr;

void DisableMod(const char* where, const char* what) {
    if (!g->disabled.exchange(true)) {
        g->disabledReason = std::string(where) + ": " + what;
        RM_LOGE("mod disabled after exception in %s: %s", where, what);
    }
}

// No C++ exception may unwind into game frames (the game's handler exits the
// process). Every entry point from hooks or the overlay goes through here.
template <class R, class F>
R Guarded(const char* where, R fallback, F&& body) {
    if (g->disabled.load()) return fallback;
    try {
        return body();
    } catch (const std::exception& e) {
        DisableMod(where, e.what());
    } catch (...) {
        DisableMod(where, "unknown exception");
    }
    return fallback;
}

rm::Capabilities VerifiedCapabilities() {
    const auto& caps = engine::Caps();
    const auto& status = Status();
    rm::Capabilities out;
    if (status.combat && caps.enemyOnHit && caps.characterSubHp && caps.hitAttacker) {
        out.Add(rm::cap::kOutgoingDamage);
        out.Add(rm::cap::kKillEvents);
        out.Add(rm::cap::kEnemyHp);
    }
    if (status.combat && caps.playerSubHp && caps.players) {
        out.Add(rm::cap::kIncomingDamage);
        out.Add(rm::cap::kHeal);
    }
    // M8: a hit lands while the player's current action is a hand-to-hand move or the knife
    // (re5::off::kPlayerAction): melee.
    if (status.combat && caps.players) out.Add(rm::cap::kMeleeDetect);
    if (caps.inventory) {
        out.Add(rm::cap::kInventory);
        out.Add(rm::cap::kWeaponId);  // hits and kills carry the equipped weapon's base id
    }
    // Spawning and the native-spawn gate (E1/E2); deaths are seen by the damage hook and
    // by the death detector, so every director unit's death is reported.
    if (g->settings.director && caps.enemySpawn && director::Available() && status.combat) {
        out.Add(rm::cap::kDirector);
    }
    return out;
}

void SetStatus(std::string text) {
    RM_LOGI("ui: %s", text.c_str());
    g->lastStatus = std::move(text);
}

void Report(const rm::Status& status, const char* what) {
    if (status.ok()) {
        SetStatus(std::string(what) + ": ok");
    } else {
        SetStatus(std::string(what) + " failed: " + status.message);
    }
}

// --- game-thread logic --------------------------------------------------------------

void ObserveMatch(double now) {
    MatchState& m = g->match;
    const auto work = engine::ReadGameWork();
    const auto players = engine::ReadPlayers();
    m.mode = work ? work->mode : -1;
    m.stage = work ? work->stage : -1;
    m.timer = work ? work->mercTimer : 0.0f;
    const auto* local = players.localSlot >= 0 ? &players.players[players.localSlot] : nullptr;
    m.localClass = local ? local->className : std::string{};
    m.localCharacter = local ? engine::CharacterIdForClass(local->className) : std::string{};
    m.localHp = local ? local->hp.hp : 0;
    m.localMaxHp = local ? local->hp.max : 0;
    if (local && m.localHp <= 0 && m.localMaxHp > 0) {
        if (m.zeroHpSince < 0) m.zeroHpSince = now;
    } else {
        m.zeroHpSince = -1.0;
    }
    for (std::size_t slot = 0; slot < m.seatZeroHpSince.size(); ++slot) {
        const auto& p = players.players[slot];
        if (p.object && p.control == 0 && p.hp.hp <= 0 && p.hp.max > 0) {
            if (m.seatZeroHpSince[slot] < 0) m.seatZeroHpSince[slot] = now;
        } else {
            m.seatZeroHpSince[slot] = -1.0;
        }
    }
    const MercTimerView merc = ReadMercTimer();
    if (merc.recent) {
        m.timer = merc.countdown;
    }
    const bool wasInMatch = m.inMatch;
    // A running Mercenaries countdown (state 0) with a local player is a match.
    m.inMatch = local != nullptr && m.timer > 0.0f && std::isfinite(m.timer) && (!merc.recent || merc.state == 0);
    if (m.inMatch != wasInMatch) {
        RM_LOGI("match %s (mode=%d stage=%d timer=%.1f local=%s)", m.inMatch ? "detected" : "ended", m.mode,
                m.stage, m.timer, m.localClass.c_str());
        if (m.inMatch) {
            ++g->matchGeneration;
            ClearMercMatchEnd();  // never inherit an end request from a previous match
            g->arenaEndRequested = false;
        }
    }
}

// --- native mod menu content -------------------------------------------------

std::string Plain(const std::string& s);
// CONTINUE RUN (defined with the resume point's adapter state).
bool ContinueRun();
bool NativeItemBoxReady();
bool RunInItemBox();
// ---- ORGANIZE: the inventory grid ------------------------------------------------------
// The game's item grid has nine cells (record +0x18 = 0..8); the in-match inventory and the
// d-pad shortcuts read the cell, so swapping the cells of two records rearranges the grid.
constexpr int kGridCells = 9;
constexpr std::size_t kSlotCell = 0x18;

struct GridCell {
    std::uintptr_t record = 0;
    std::uint32_t id = 0;
    int count = 0;
};

// The grenade launcher is one item per round type loaded (0x0125 explosive, 0x0126, 0x0127,
// 0x0139..0x013B; the Organize table), and the game files the gun as a 0x010C record: the build's
// 0x0125 came back as "010C x12" in the stage change's snapshot (user playtest 2026-11-08, classic
// Jill). A run loads only 0x0125's model archive, not one for 0x010C, so the next stage could not
// make "010C" and left the gun in the storage. Records are compared by their record id and the gun
// is made again as 0x0125.
constexpr std::uint32_t kItemGrenadeLauncher = 0x010C;
constexpr std::uint32_t kItemLauncherExplosive = 0x0125;
bool IsLauncherRoundsItem(std::uint32_t id) { return (id >= 0x0125 && id <= 0x0127) || (id >= 0x0139 && id <= 0x013B); }
// The id an inventory record of this item carries.
std::uint32_t RecordItemId(std::uint32_t id) { return IsLauncherRoundsItem(id) ? kItemGrenadeLauncher : id; }
// The item to create for a record id.
std::uint32_t MakeItemId(std::uint32_t id) { return id == kItemGrenadeLauncher ? kItemLauncherExplosive : id; }
// A slot record's item, as RecordItemId.
std::uint32_t SlotItemId(std::uintptr_t slot) { return RecordItemId(ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0)); }

std::array<GridCell, kGridCells> ReadGrid() {
    std::array<GridCell, kGridCells> grid{};
    const auto player = engine::LocalPlayer();
    if (!engine::Caps().inventory || !player) return grid;
    const auto inv = player + re5::off::kPlayerInventory;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1) continue;
        const int cell = ReadOr<std::int32_t>(slot + kSlotCell, -1);
        if (cell < 0 || cell >= kGridCells) continue;
        grid[static_cast<std::size_t>(cell)] = GridCell{slot, SlotItemId(slot), ReadOr<std::int32_t>(slot + re5::off::kSlotCount, 0)};
    }
    return grid;
}

std::uintptr_t ItemRecord(std::uint32_t id) {
    const auto table = ReadOr<std::uintptr_t>(re5::addr::kItemTableRoot + ((id >> 8) & 0xFF) * 4, 0);
    return table ? table + (id & 0xFF) * 0x48 : 0;
}

// A gun's record: kind 3 (dword 12), or no stack maximum (dword 8 = -1) with a magazine (dword 2).
// The flamethrower (0x0121) is kind 0 with a "magazine" of 100 (its fuel): as an item it was made
// a stack of one, its fuel 1 and no grid cell (2026-11-07). The knife and bare hands are no guns.
bool IsWeaponRecord(std::uintptr_t record, std::uint32_t id) {
    if (!record || id == re5::addr::kItemUnarmed || id == re5::addr::kItemKnife) return false;
    if (ReadOr<std::int32_t>(record + 0x30, 0) == 3) return true;
    return (id >> 8) == 1 && ReadOr<std::int32_t>(record + 0x20, 0) == -1 && ReadOr<std::int32_t>(record + 8, 0) > 1;
}

int ItemStackMax(std::uint32_t id) {
    const auto record = ItemRecord(id);
    if (!record || IsWeaponRecord(record, id)) return 0;  // weapons do not stack
    return std::max(1, ReadOr<std::int32_t>(record + 0x20, 1));
}

// The skin build's stack sizes (M8, E13): the item records' maximum (dword 8) for the build's
// items while its run lasts; slots created from then on stack that far. Put back when the run ends.
std::map<std::uint32_t, std::int32_t> g_stackOriginal;

bool WriteRecordInt(std::uintptr_t address, std::int32_t value) {
    if (SafeStore(address, value)) return true;
    DWORD old = 0;  // the table may sit in read-only data
    if (!VirtualProtect(reinterpret_cast<void*>(address), sizeof(value), PAGE_READWRITE, &old)) return false;
    const bool ok = SafeStore(address, value);
    VirtualProtect(reinterpret_cast<void*>(address), sizeof(value), old, &old);
    RM_LOGI("item table: %08X written after lifting its page protection (%s)", static_cast<unsigned>(address), ok ? "ok" : "failed");
    return ok;
}

void ApplyBuildStacks() {
    const rm::SkinBuild& build = g->run->state().character.build;
    auto apply = [](std::uint32_t id, auto&& wanted) {
        const auto record = ItemRecord(id);
        if (!record || IsWeaponRecord(record, id)) return;
        const auto current = ReadOr<std::int32_t>(record + 0x20, 0);
        if (!g_stackOriginal.count(id)) g_stackOriginal[id] = current;
        const int max = wanted(g_stackOriginal[id]);
        if (current == max || max < 1) return;
        RM_LOGI("build: item %04X stacks to %d (was %d) -> %s", id, max, current, WriteRecordInt(record + 0x20, max) ? "ok" : "failed");
        // The arena's slots of it are made before this (the game's loadout): each keeps its own maximum, so
        // a larger stack reaches them too (the Perk Workshop, 2026-11-24, Ammo Belt: "check that it actually
        // does it"; before, only slots made later grew).
        if (const auto player = engine::LocalPlayer(); player && max > current) {
            const auto inv = player + re5::off::kPlayerInventory;
            for (int i = 0; i < re5::off::kInventorySlots; ++i) {
                const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
                if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1 || ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0) != id) continue;
                if (ReadOr<std::int32_t>(slot + re5::off::kSlotMax, 0) < max) SafeStore<std::int32_t>(slot + re5::off::kSlotMax, max);
            }
        }
    };
    for (const auto& [item, max] : build.stack_max) {
        apply(static_cast<std::uint32_t>(item), [max = max](int) { return max; });
    }
    // Heavy Metal: every ammo stack (category 2) this many times its own size.
    if (build.ammo_stack_mult > 1.0) {
        for (std::uint32_t id = 0x0201; id <= 0x0211; ++id) {
            apply(id, [&build](int original) { return static_cast<int>(std::lround(original * build.ammo_stack_mult)); });
        }
    }
    // One item's stack times a factor (a style perk's: Sharpshooter's rifle rounds).
    for (const auto& [item, mult] : build.stack_mult) {
        const bool ammo = item >= 0x0201 && item <= 0x0211;
        const double factor = mult * (ammo ? std::max(1.0, build.ammo_stack_mult) : 1.0);
        apply(static_cast<std::uint32_t>(item), [factor](int original) { return static_cast<int>(std::lround(original * factor)); });
    }
}

void RestoreBuildStacks() {
    for (const auto& [id, original] : g_stackOriginal) {
        if (const auto record = ItemRecord(id)) WriteRecordInt(record + 0x20, original);
        RM_LOGI("build: item %04X stacks to %d again", id, original);
    }
    g_stackOriginal.clear();
}

// A run's guns keep their upgrade levels (re5_layout.h kSlotUpgrades) for the whole run. The match
// recreates the inventory at every stage with its own levels (the character's Mercenaries loadout
// guns come upgraded, other guns stock) and the Organize/Buy screen changes them, so the levels
// are recorded before a stage change and when the screen closes, and written back after the
// inventory is rebuilt.
using WeaponLevels = std::array<std::uint32_t, 2>;
struct RunWeaponLevels {
    std::string runId;
    std::map<std::uint32_t, WeaponLevels> byItem;
    std::map<std::uint32_t, int> shopSteps;  // SHOP upgrades already counted in byItem's capacity and reload
};
RunWeaponLevels g_weaponLevels;

std::map<std::uint32_t, WeaponLevels>& RunLevels() {
    if (g_weaponLevels.runId != g->run->state().run_id) {
        g_weaponLevels.runId = g->run->state().run_id;
        g_weaponLevels.byItem.clear();
        g_weaponLevels.shopSteps.clear();
    }
    return g_weaponLevels.byItem;
}

WeaponLevels SlotLevels(std::uintptr_t slot) {
    return {ReadOr<std::uint32_t>(slot + re5::off::kSlotUpgrades, 0), ReadOr<std::uint32_t>(slot + re5::off::kSlotUpgrades + 4, 0)};
}

// The game's mark of a gun that never runs out (re5_layout.h kSlotInfiniteBit), the top bit of the
// levels' first word: a slot's own (KeepInfiniteGuns), never a level the run keeps, so no other gun
// of that kind (the other player's) gets it.
constexpr std::uint32_t kInfiniteLevelBit = static_cast<std::uint32_t>(re5::off::kSlotInfiniteBit) << 24;
WeaponLevels WithoutInfinite(WeaponLevels levels) {
    levels[0] &= ~kInfiniteLevelBit;
    return levels;
}

void RecordWeaponLevels() {
    if (!g->run->HasActiveRun()) return;
    for (const GridCell& c : ReadGrid()) {
        if (c.record && ItemStackMax(c.id) == 0) RunLevels()[c.id] = WithoutInfinite(SlotLevels(c.record));
    }
}

// The SHOP upgrades of a gun: its highest level in the run, less the level it starts at.
int ShopUpgradesOf(std::uint32_t id) {
    int steps = 0;
    for (const rm::WeaponInstance& w : g->run->state().weapons) {
        const rm::WeaponBaseDef* base = g->content->FindWeapon(w.base_id);
        if (base != nullptr && base->game_item >= 0 && RecordItemId(static_cast<std::uint32_t>(base->game_item)) == id) steps = std::max(steps, w.level - 1);
    }
    return steps;
}

// The run's fire speed levels (the user, 2026-11-23: "new upgrade lines (fire speed, piercing)"): the game gives
// each gun one time between shots (its LvFireSpeed row, the rest 1.0, which would be a shot every frame), so
// while a run lasts the regular guns' rows get kFireCurve's shorter ones at levels 1..5, put back when it ends.
// The guns with levels of their own (weapons.json per_level), the longbow and the semi-automatic snipers (900, not
// a time) are left out.
constexpr float kFireCurve[] = {0.92f, 0.85f, 0.78f, 0.72f, 0.66f};
constexpr std::uint32_t kFireCurveGuns[] = {0x02, 0x03, 0x04, 0x05, 0x09, 0x0B, 0x10, 0x11, 0x13, 0x16, 0x17, 0x19, 0x1A, 0x1B, 0x1D, 0x1E};
std::map<std::uint32_t, std::array<float, std::size(kFireCurve)>> g_fireOriginal;  // gun row -> its levels 1..5

bool WriteRecordFloat(std::uintptr_t address, float value) {
    if (SafeStore(address, value)) return true;
    DWORD old = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(address), sizeof(value), PAGE_READWRITE, &old)) return false;
    const bool ok = SafeStore(address, value);
    VirtualProtect(reinterpret_cast<void*>(address), sizeof(value), old, &old);
    return ok;
}

void ApplyFireCurves() {
    if (!engine::Caps().weaponLevels) return;
    for (const std::uint32_t lo : kFireCurveGuns) {
        if (g_fireOriginal.count(lo)) continue;
        const std::uintptr_t row = re5::addr::kWeaponFireLevels + lo * re5::addr::kWeaponLevelStride;
        const float base = ReadOr<float>(row, 0.0f);
        if (!(base >= 4.0f && base <= 200.0f)) continue;  // not a time between shots as the others' are
        std::array<float, std::size(kFireCurve)> original{};
        bool ok = true;
        for (std::size_t k = 0; k < std::size(kFireCurve); ++k) {
            original[k] = ReadOr<float>(row + (k + 1) * 4, 1.0f);
            ok = WriteRecordFloat(row + (k + 1) * 4, base * kFireCurve[k]) && ok;
        }
        g_fireOriginal[lo] = original;
        RM_LOGI("upgrades: gun %02X's fire speed levels 1..5 from %.0f to %.1f -> %s", lo, base, base * kFireCurve[std::size(kFireCurve) - 1], ok ? "ok" : "failed");
    }
}

void RestoreFireCurves() {
    for (const auto& [lo, original] : g_fireOriginal) {
        const std::uintptr_t row = re5::addr::kWeaponFireLevels + lo * re5::addr::kWeaponLevelStride;
        for (std::size_t k = 0; k < original.size(); ++k) WriteRecordFloat(row + (k + 1) * 4, original[k]);
    }
    if (!g_fireOriginal.empty()) RM_LOGI("upgrades: the guns' own fire speed levels again (%zu guns)", g_fireOriginal.size());
    g_fireOriginal.clear();
}

// The game's own level tables for this item, as the record names it (the grenade launcher's is 0x010C). Fire
// speed levels only where the run wrote them (the game's own 1.0s are no level).
rm::GunLevelTables GunTables(std::uint32_t rawItem) {
    rm::GunLevelTables tables;
    const std::uint32_t lo = rawItem & 0xFF;
    const std::size_t row = lo * re5::addr::kWeaponLevelStride;
    const bool curve = g_fireOriginal.count(lo) != 0;
    for (std::size_t level = 0; level < tables.capacity.size(); ++level) {
        tables.capacity[level] = ReadOr<std::int32_t>(re5::addr::kWeaponCapacityLevels + row + level * 4, 0);
        tables.reload[level] = ReadOr<float>(re5::addr::kWeaponReloadLevels + row + level * 4, 1.0f);
        tables.fire[level] = level == 0 || (curve && level <= std::size(kFireCurve)) ? ReadOr<float>(re5::addr::kWeaponFireLevels + row + level * 4, 0.0f) : 0.0f;
        tables.pierce[level] = ReadOr<float>(re5::addr::kWeaponPierceLevels + row + level * 4, 1.0f);
    }
    return tables;
}

// Each SHOP upgrade also moves the gun's own capacity and reload levels one step, as far as that
// gun has levels (the user, 2026-11-09). The game reads them live: rounds at the next reload.
void RaiseForShopUpgrades(const GridCell& c, WeaponLevels& levels, int steps) {
    const std::uint32_t raw = ReadOr<std::uint32_t>(c.record + re5::off::kSlotItemId, 0);
    if ((raw & 0xFF00) != 0x100 || raw >= 0x150) return;
    // The slot's level bytes (+0x20..): power, fire speed, reload, capacity | rate, critical, piercing, range.
    const rm::GunStatLevels before{static_cast<int>((levels[0] >> 24) & 0xFF), static_cast<int>((levels[0] >> 16) & 0xFF),
                                   static_cast<int>((levels[0] >> 8) & 0xFF), static_cast<int>((levels[1] >> 16) & 0xFF)};
    const rm::GunLevelTables tables = GunTables(raw);
    const rm::GunStatLevels after = rm::RaiseGunLevels(tables, before, steps);
    levels[0] = (levels[0] & 0x000000FFu) | (static_cast<std::uint32_t>(after.fire) << 8) | (static_cast<std::uint32_t>(after.reload) << 16) |
                (static_cast<std::uint32_t>(after.capacity) << 24);
    levels[1] = (levels[1] & 0xFF00FFFFu) | (static_cast<std::uint32_t>(after.pierce) << 16);
    const auto at = [](int level) { return static_cast<std::size_t>(std::clamp(level, 0, rm::kGunStatLevels - 1)); };
    RM_LOGI("upgrades: %04X +%d: capacity level %d -> %d (%d rounds), reload level %d -> %d (x%.2f), fire speed level %d -> %d (%.1f), "
            "piercing level %d -> %d (%.0f)", c.id, steps, before.capacity, after.capacity, tables.capacity[at(after.capacity)], before.reload,
            after.reload, tables.reload[at(after.reload)], before.fire, after.fire, tables.fire[at(after.fire)], before.pierce, after.pierce,
            tables.pierce[at(after.pierce)]);
}

int MagazineBonus(std::uint32_t recordId);  // its levels' rounds more (weapons.json per_level magazine), below

// A gun record's max (+0xC) is its full magazine at the capacity level it was made with (dev inv:
// the SIG 556 at level 5 max 65, the M92F at 10 max 50). The game's reload reads the level live, the
// inventory's reload stops at the max (the user, 2026-11-11: "when I reload normally it was 80, but
// when I inventory reload it went to 65"), so the max follows the level the run gave it.
// A gun the game gives no levels has its levels' bonus rounds on top (per_level magazine: the slot's
// max is raised, and DriveGunLevelPerks moves them in from the stock after the game's own reload).
void SyncGunMax(const GridCell& c) {
    const std::uint32_t raw = ReadOr<std::uint32_t>(c.record + re5::off::kSlotItemId, 0);
    if ((raw & 0xFF00) != 0x100 || raw >= 0x150 || ItemStackMax(c.id) != 0) return;
    if (raw == 0x0121) return;  // the flamethrower: its fuel's maximum is RefuelFlamethrower's (its levels)
    const int level = ReadOr<std::uint8_t>(c.record + re5::off::kSlotUpgrades + 3, 0);
    if (level >= rm::kGunStatLevels) return;
    const int capacity = GunTables(raw).capacity[static_cast<std::size_t>(level)];
    const int max = ReadOr<std::int32_t>(c.record + re5::off::kSlotMax, 0);
    const int bonus = capacity > 0 ? MagazineBonus(c.id) : 0;
    if (capacity <= 0 || max <= 1 || capacity + bonus == max) return;  // no table entry, or no magazine (stun rod, rocket launcher)
    SafeStore<std::int32_t>(c.record + re5::off::kSlotMax, capacity + bonus);
    RM_LOGI("upgrades: %04X magazine %d -> %d (capacity level %d, +%d by its levels)", c.id, max, capacity + bonus, level, bonus);
}

void ApplyWeaponLevels() {
    if (!g->run->HasActiveRun()) return;
    auto& levels = RunLevels();
    for (const GridCell& c : ReadGrid()) {
        if (!c.record) continue;
        auto it = levels.find(c.id);
        const bool gun = ItemStackMax(c.id) == 0;
        int& counted = g_weaponLevels.shopSteps[c.id];
        const int due = gun && engine::Caps().weaponLevels ? ShopUpgradesOf(c.id) : counted;
        if (due > counted) {
            WeaponLevels raised = it != levels.end() ? it->second : WithoutInfinite(SlotLevels(c.record));
            RaiseForShopUpgrades(c, raised, due - counted);
            counted = due;
            it = levels.insert_or_assign(c.id, raised).first;
        }
        if (it != levels.end()) {
            // The run's levels, with the slot's own infinite mark kept.
            const WeaponLevels slot = SlotLevels(c.record);
            WeaponLevels want = WithoutInfinite(it->second);
            want[0] |= slot[0] & kInfiniteLevelBit;
            if (slot != want) {
                SafeStore(c.record + re5::off::kSlotUpgrades, want[0]);
                SafeStore(c.record + re5::off::kSlotUpgrades + 4, want[1]);
                RM_LOGI("upgrades: %04X levels %08X %08X", c.id, want[0], want[1]);
            }
        }
        if (gun && engine::Caps().weaponLevels) SyncGunMax(c);
    }
}

// A SHOP upgrade shows on the gun right away, wherever it was bought from.
void DriveWeaponLevels(double now) {
    static double nextAt = 0.0;
    if (now < nextAt) return;
    nextAt = now + 0.5;
    ApplyWeaponLevels();
}

// Every character's knife: 0x0101, Excella's 0x010E, Wesker's 0x0123, the others' 0x0124.
bool IsKnifeItem(std::uint32_t id) { return id == re5::addr::kItemKnife || id == 0x010E || id == 0x0123 || id == 0x0124; }

// The last item that went to the run's storage, for the shop's and rewards' header line.
std::string g_stashNote;
double g_stashNoteAt = -1.0e9;
// Guns that went to the storage since the player last opened ORGANIZE: their note stays up until
// then (user playtest 2026-11-08: a rocket launcher taken with a full grid went to the storage, the
// note was gone 10 s later and the gun was upgraded there, out of reach).
std::vector<std::string> g_stashGuns;
std::string g_stashGunsRun;
std::vector<std::string>& StashGuns() {
    if (g_stashGunsRun != g->run->state().run_id) {
        g_stashGunsRun = g->run->state().run_id;
        g_stashGuns.clear();
    }
    return g_stashGuns;
}
std::string StashNote() {
    const auto& guns = StashGuns();
    if (!guns.empty()) {
        return "   " + guns.back() + (guns.size() > 1 ? " +" + std::to_string(guns.size() - 1) : std::string()) + " IN STORAGE";
    }
    return Now() - g_stashNoteAt < 10.0 ? "   " + g_stashNote : std::string();
}
// ORGANIZE opened: the guns' notes have done their job.
void StashGunsSeen() { StashGuns().clear(); }

// A gun handed out now would go to the storage: no grid cell is free (GiveItem).
bool GridFull() {
    if (!engine::Caps().inventory || !engine::LocalPlayer()) return false;
    for (const GridCell& c : ReadGrid()) {
        if (!c.record) return false;
    }
    return true;
}

// The weapon (weapons.json) an item or inventory record is: by record id, so the grenade
// launcher's 0x010C record is the "grenade_launcher" of game item 0x0125.
const rm::WeaponBaseDef* WeaponForItem(std::uint32_t id) {
    for (const rm::WeaponBaseDef& w : g->content->weapons()) {
        if (w.game_item >= 0 && RecordItemId(static_cast<std::uint32_t>(w.game_item)) == RecordItemId(id)) return &w;
    }
    return nullptr;
}

// Name of an inventory item for the game font: the run's weapons and catalog first.
std::string GridItemName(std::uint32_t id) {
    if (const rm::WeaponBaseDef* w = WeaponForItem(id)) return w->name;
    for (const rm::EquipmentDef& e : g->content->loadouts().equipment) {
        if (e.game_item == static_cast<std::int64_t>(id)) return e.name;
    }
    if (IsKnifeItem(id)) return "Knife";
    switch (id) {
        case 0x010A: return "Proximity Bomb";
        case 0x010C: return "Grenade Launcher";
        case 0x010D: return "Rocket Launcher";
        case 0x010F: return "Bow";
        case 0x0202: return "Machine Gun Ammo";
        case 0x0204: return "Rifle Ammo";
        case 0x0209: return "Magnum Ammo";
        default: break;
    }
    char buf[16];
    std::snprintf(buf, sizeof(buf), "Item %04X", id);
    return buf;
}

// The build's guns that never run out (the tester's Gatling and rocket launcher, the user
// 2026-11-22: "infinite rocket launcher and infinite machinegun"): each one in the player's grid gets
// the game's own infinite mark, full. Every tick in each player's turn: a gun made at a stage change
// or handed over comes without it, and the rocket launcher must have it before its one shot.
bool InfiniteForBuild(std::uint32_t id) {
    const rm::SkinBuild& build = g->run->state().character.build;
    if (build.infinite_ammo.Empty()) return false;  // an empty filter would allow every gun
    const rm::WeaponBaseDef* w = WeaponForItem(id);
    return w != nullptr && build.infinite_ammo.Allows(w->id, rm::WeaponCategoryName(w->category));
}

void KeepInfiniteGuns() {
    if (!engine::Caps().infiniteAmmo || !g->run->HasActiveRun() || g->run->state().character.build.infinite_ammo.Empty() || RunInItemBox()) return;
    for (const GridCell& c : ReadGrid()) {
        if (!c.record || !InfiniteForBuild(c.id)) continue;
        const std::uintptr_t at = c.record + re5::off::kSlotLevelCapacity;
        const std::uint8_t level = ReadOr<std::uint8_t>(at, 0);
        if (level & re5::off::kSlotInfiniteBit) continue;
        if (!SafeStore<std::uint8_t>(at, static_cast<std::uint8_t>(level | re5::off::kSlotInfiniteBit))) continue;
        const int max = ReadOr<std::int32_t>(c.record + re5::off::kSlotMax, 0);
        if (max > c.count) SafeStore<std::int32_t>(c.record + re5::off::kSlotCount, max);
        RM_LOGI("infinite ammo: %04X %s never runs out (capacity level %d, %d of %d rounds)", c.id, GridItemName(c.id).c_str(), level,
                std::max(c.count, max), max);
    }
}

// M5.2: the maps a run picks its arenas from. Mercenaries stages are their stage index
// (0..stage_count-1); campaign areas of maps.json their stage number, loaded by the host in
// place of Mercenaries stage 0 ("campaign_arenas": false leaves them out).
constexpr int kFirstCampaignStage = 100;

std::vector<int> RotationMaps() {
    std::vector<int> keys;
    for (int i = 0; i < std::max(1, g->settings.stageCount); ++i) keys.push_back(i);
    if (g->settings.campaignArenas && host::Available()) {
        for (const rm::MapDef& m : g->content->maps()) {
            if (m.stage >= kFirstCampaignStage && m.rotation) keys.push_back(m.stage);
        }
    }
    return keys;
}

int g_forcedNextMap = -1;  // developer "nextmap": the next pick
std::optional<std::vector<std::string>> g_devHiddenModels;  // developer "hidemodels": models not built

// The first arena's enemy threat level (economy enemy_threat; 0 without levels).
int FirstArenaLevel() {
    const rm::EconomyConfig& eco = g->content->economy();
    const rm::RouteDef* route = g->content->FindRoute(eco.run.starting_route);
    return eco.enemy_threat.Level(1, route != nullptr ? route->difficulty_tier : 1);
}

// A random map of the rotation other than `avoid`; never a boss arena (M6: those end a run's
// map). With `level` (> 0), only maps whose mildest normal enemy is at or under it, as the run
// map draws its own (rm::GenerateRunMap); the run map takes the menu's first map as given, and
// Experimental Facility (only uEm14 with level-3 arms) opened a run at level 1 with six of them
// (user playtest 2026-11-07, Excella).
int PickMap(int avoid, int level = 0) {
    if (g_forcedNextMap >= 0) return std::exchange(g_forcedNextMap, -1);
    std::vector<int> keys = RotationMaps();
    std::erase_if(keys, [](int key) {
        const rm::MapDef* m = g->content->FindMapByStage(key);
        return m != nullptr && m->boss.has_value();
    });
    if (level > 0) {
        const rm::ThreatTable& table = g->content->economy().enemy_threat.table;
        std::vector<int> fitting;
        for (const int key : keys) {
            const rm::MapDef* m = g->content->FindMapByStage(key);
            if (m == nullptr || table.Lowest(*m) <= level) fitting.push_back(key);
        }
        if (!fitting.empty()) keys = std::move(fitting);
    }
    if (keys.size() > 1) std::erase(keys, avoid);
    LARGE_INTEGER counter{};
    QueryPerformanceCounter(&counter);
    return keys[static_cast<std::size_t>(static_cast<std::uint64_t>(counter.QuadPart) % keys.size())];
}

int PlayerTwoCostume();

// M10: the split-screen lobby's fields for pads chosen without it (the user, 2026-11-21: "take out
// the "ready" part of the game when playing splitscreen and directly start the game, people think is
// confusing"): player 2 the last connected XInput pad, player 1 the first other one (none: the
// keyboard, with the other pad index, as the lobby itself gives it). +0x490/+0x494 and
// +0x654/+0x658 are the players' pad indexes and +0x620/+0x624 their lobby states (2: ready); the
// other four are what every lobby left (three lobbies, both pad pairs, 2026-11-21). False with no
// pad connected: the game's lobby shows, where player 2 joins with START.
bool AutoCoopLobby() {
    int two = -1;
    for (int user = 3; user >= 0 && two < 0; --user) {
        if (XInputConnected(user)) two = user;
    }
    if (two < 0) return false;
    int one = -1;
    for (int user = 0; user < 4 && one < 0; ++user) {
        if (user != two && XInputConnected(user)) one = user;
    }
    g->p2Pad = two;
    g->p1Pad = one;
    const auto oneIndex = static_cast<std::uint32_t>(one >= 0 ? one : (two == 0 ? 1 : 0));
    const auto twoIndex = static_cast<std::uint32_t>(two);
    autopilot::SetLobby({{0x490, oneIndex}, {0x494, twoIndex}, {0x610, 6}, {0x614, 2}, {0x618, 6}, {0x61C, 6},
                         {0x620, 2}, {0x624, 2}, {0x654, oneIndex}, {0x658, twoIndex}});
    RM_LOGI("co-op: no lobby: player 1 on %s, player 2 on XInput user %d",
            one >= 0 ? ("XInput user " + std::to_string(one)).c_str() : "the keyboard", two);
    return true;
}

// Arms the autopilot for the next match on map `key`: a Mercenaries stage directly, a campaign
// area through Mercenaries stage 0 with the host loading its stage number instead.
void ArmMap(int key, int costume) {
    const bool campaign = key >= kFirstCampaignStage;
    g->currentStage = key;
    host::SetStageOverride(campaign ? key : -1);
    autopilot::Plan plan{campaign ? 0 : key, costume, std::max(1, g->settings.stageCount)};
    // M10: a co-op run's matches are the game's split-screen ones, none with its lobby: the later
    // ones keep the first's fields, the first (or a resumed run's) has them chosen (AutoCoopLobby;
    // with no controller connected the lobby shows and player 2 joins there).
    const bool running = g->run->HasActiveRun();
    const bool coop = running ? g->run->SeatCount() > 1 : g->coopPlayers == 2;
    if (coop && engine::Caps().splitScreen) {
        plan.mode = 2;
        plan.costume2 = running ? g->p2Costume : PlayerTwoCostume();
        plan.skip_lobby = (running && !g->coopLobbyNeeded) || AutoCoopLobby();
    }
    autopilot::Arm(plan);
    music::NextArena(g->settings.musicRotation, Now());  // the next match's track
}

// The director map of the stage being played. maps.json keys Mercenaries maps by their stage
// index (0..7) and campaign areas by their stage number (100 and up), which the host loads in
// place of the chosen Mercenaries stage (M5).
int CurrentMapKey() { return host::StageOverride() >= 0 ? host::StageOverride() : g->currentStage; }
const rm::MapDef* CurrentMap() { return g->content->FindMapByStage(CurrentMapKey()); }

// The player's weapon cell (+0x2DD8) says which grid cell is in the hands: the game reads it to start
// the hands' motions on that cell's gun. The grid was rearranged without it, so after ORGANIZE or a
// stage change it could name a cell holding another gun. A special value (over 8) is left alone.
void SyncHandCell() {
    const auto player = engine::LocalPlayer();
    if (!engine::Caps().inventory || !player) return;
    const auto inv = player + re5::off::kPlayerInventory;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1 || ReadOr<std::int32_t>(slot + re5::off::kSlotEquipped, 0) != 1) continue;
        const int cell = ReadOr<std::int32_t>(slot + kSlotCell, -1);
        const int known = ReadOr<std::int32_t>(player + re5::off::kPlayerWeaponCell, -1);
        if (cell < 0 || cell >= kGridCells || known < 0 || known >= kGridCells || known == cell) return;
        SafeStore<std::int32_t>(player + re5::off::kPlayerWeaponCell, cell);
        RM_LOGI("inventory: the hands' cell %d -> %d (%04X)", known + 1, cell + 1, SlotItemId(slot));
        return;
    }
}

// Moves the item in cell `from` to cell `to`, swapping with whatever is there.
bool SwapGridCells(int from, int to) {
    if (from < 0 || from >= kGridCells || to < 0 || to >= kGridCells || from == to) return false;
    const auto grid = ReadGrid();
    const GridCell& a = grid[static_cast<std::size_t>(from)];
    const GridCell& b = grid[static_cast<std::size_t>(to)];
    if (!a.record) return false;
    SafeStore<std::int32_t>(a.record + kSlotCell, to);
    if (b.record) SafeStore<std::int32_t>(b.record + kSlotCell, from);
    RM_LOGI("organize: %04X cell %d -> %d%s", a.id, from + 1, to + 1, b.record ? " (swapped)" : "");
    SyncHandCell();
    return true;
}

// The element choice (MatchElement): where it goes once every waiting gun has its element (the
// screen it was opened over: nullopt goes back to it).
std::optional<nativemenu::ScreenId> g_elementNext;

std::string Capitalised(std::string s) {
    if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') s[0] = static_cast<char>(s[0] - 'a' + 'A');
    return s;
}

std::uint32_t ElementColour(rm::Element e) {
    switch (e) {
        case rm::Element::Incendiary: return 0xFFFF8C3Cu;
        case rm::Element::Shock: return 0xFFFFE65Au;
        case rm::Element::Cryo: return 0xFF8CD7FFu;
        case rm::Element::Explosive: return 0xFFFF5A50u;
        case rm::Element::Toxic: return 0xFF8CF064u;
    }
    return 0;
}

// Rarity colours (0 = common: the game's own colour).
std::uint32_t RarityColour(std::string_view rarity) {
    if (rarity == "uncommon") return 0xFF7CDC7Cu;
    if (rarity == "rare") return 0xFF5CA8FFu;
    if (rarity == "epic") return 0xFFC884FFu;
    if (rarity == "legendary") return 0xFFFFB040u;
    if (rarity == "exotic") return 0xFF4CF0E6u;
    return 0;
}

// ---- Supported third-party mods (2026-11-08) ---------------------------------------------------
// A mod skin (rm::SkinDef::mod) wears a mod the player got from its creator's page and unzipped
// into <game>\RogueMercenaries\mods (any folder below it): its archives, found there by name and
// size, are read in place of the game's own while that skin is chosen or played (file_redirect),
// so the game folder is never written and the costume it stands in for keeps its own look. A mod
// skin without its mod is listed in SKINS but not selectable; pressing it opens the mod's page.
std::map<std::string, std::vector<fileredirect::Redirect>> g_modSkinFiles;  // installed mod skin -> its redirects
std::map<std::string, int> g_modPortraits;  // installed mod skin -> its picture's portrait slot
std::string g_modRedirectSkin = "-";  // the skin whose redirects are set ("" none, "-" never set)
bool g_devRedirects = false;          // dev redirect set them by hand: left alone

std::filesystem::path ModsFolder() { return g->paths.modDir / L"mods"; }

// Mods as they come (the user, 2026-11-23: "People have issues with adding the mods, they don't know
// where, the game takes them to nexus mods even if they have it ... we need to streamline the process
// as much as we can"). A .zip, .7z or .rar put in the mods folder as it was downloaded is unpacked into
// a folder of its name by Windows' own tar (bsdtar/libarchive, in Windows 10 and 11), in a process of
// its own (never in the game's memory), once (a .rm-unpacked note in that folder). Its result shows on
// the MOD screen; the next scan finds the files. Where there is no tar (Proton on a Steam Deck has none,
// 2026-11-23) or it fails, a .zip is unpacked by the mod's own reader (rm::ExtractZip) in that thread.
struct Unpack {
    std::filesystem::path archive, dest;
    bool done = false, ok = false;
    DWORD code = 0;
};
std::mutex g_unpackMutex;
std::vector<Unpack> g_unpacks;  // this session's

bool IsModArchive(const std::filesystem::path& p) {
    const std::wstring ext = p.extension().wstring();
    return _wcsicmp(ext.c_str(), L".zip") == 0 || _wcsicmp(ext.c_str(), L".7z") == 0 || _wcsicmp(ext.c_str(), L".rar") == 0;
}

void RunUnpack(std::filesystem::path archive, std::filesystem::path dest) {
    wchar_t windows[MAX_PATH] = {};
    GetWindowsDirectoryW(windows, MAX_PATH);
    const std::filesystem::path tar = std::filesystem::path(windows) / L"System32" / L"tar.exe";
    std::wstring command = L"\"" + tar.wstring() + L"\" -xf \"" + archive.wstring() + L"\" -C \"" + dest.wstring() + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    DWORD code = 0xFFFFFFFFu;
    bool ok = false;
    const bool haveTar = GetFileAttributesW(tar.c_str()) != INVALID_FILE_ATTRIBUTES;
    const std::string name = rm::PathText(archive.filename());
    if (haveTar && CreateProcessW(tar.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, dest.c_str(), &si, &pi)) {
        const DWORD waited = WaitForSingleObject(pi.hProcess, 15 * 60 * 1000);
        if (waited == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        ok = waited == WAIT_OBJECT_0 && code == 0;
    } else {
        code = haveTar ? GetLastError() : ERROR_FILE_NOT_FOUND;
    }
    if (ok) {
        RM_LOGI("mods: %s unpacked (tar)", name.c_str());
    } else if (_wcsicmp(archive.extension().c_str(), L".zip") == 0) {
        // The mod's own reader: one entry in memory at a time, none over 512 MiB, and one archive at a time
        // (a 32-bit game: seven costume mods at once held several hundred MiB); out of memory fails it.
        static std::mutex ownUnzip;
        std::lock_guard one(ownUnzip);
        std::size_t files = 0;
        rm::Status status;
        try {
            status = rm::ExtractZip(archive, dest, 512ull * 1024 * 1024, &files);
        } catch (const std::exception& e) {
            status = rm::Status::Error(rm::ErrorCode::IoError, std::string("out of memory or a file error (") + e.what() + ")");
        }
        ok = status.ok();
        if (ok) {
            RM_LOGI("mods: %s unpacked by the mod (%zu files; tar %s, code %lu)", name.c_str(), files,
                    haveTar ? "failed" : "missing", static_cast<unsigned long>(code));
        } else {
            RM_LOGW("mods: could not unpack %s: %s (tar %s, code %lu)", name.c_str(), status.message.c_str(),
                    haveTar ? "failed" : "missing", static_cast<unsigned long>(code));
        }
    } else {
        RM_LOGW("mods: could not unpack %s (tar %s, code %lu)", name.c_str(), haveTar ? "failed" : "missing",
                static_cast<unsigned long>(code));
    }
    if (ok) {
        std::ofstream note(dest / L".rm-unpacked");
        note << rm::PathText(archive.filename()) << "\n";
    }
    std::lock_guard lock(g_unpackMutex);
    for (Unpack& u : g_unpacks) {
        if (u.archive == archive) {
            u.done = true;
            u.ok = ok;
            u.code = code;
        }
    }
}

// The archives at the mods folder's top not unpacked yet: each in a thread of its own (tar's process).
void StartUnpacks(const std::filesystem::path& root) {
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(root, ec)) {
        if (!entry.is_regular_file(ec) || !IsModArchive(entry.path())) continue;
        const std::filesystem::path dest = root / entry.path().stem();
        if (std::filesystem::exists(dest / L".rm-unpacked", ec)) continue;
        {
            std::lock_guard lock(g_unpackMutex);
            if (std::any_of(g_unpacks.begin(), g_unpacks.end(), [&](const Unpack& u) { return u.archive == entry.path(); })) continue;
            g_unpacks.push_back({entry.path(), dest});
        }
        std::filesystem::create_directories(dest, ec);
        RM_LOGI("mods: unpacking %s into %s", rm::PathText(entry.path().filename()).c_str(), rm::PathText(dest.filename()).c_str());
        std::thread(RunUnpack, entry.path(), dest).detach();
    }
}

// What the MOD screen says of the unpacking: "" when none is going on or has gone wrong.
std::string UnpackNote() {
    std::lock_guard lock(g_unpackMutex);
    for (const Unpack& u : g_unpacks) {
        if (!u.done) return "Unzipping " + rm::PathText(u.archive.filename()) + "...";
    }
    for (const Unpack& u : g_unpacks) {
        if (u.done && !u.ok) return "Could not unzip " + rm::PathText(u.archive.filename()) + ": unzip it in the mods folder.";
    }
    return {};
}

// A mod skin's state from the last scan: why it is not installed ("" when it is), and whether its files
// are the game's own (a mod manager put the mod into the game's folders).
std::map<std::string, std::string> g_modMissing;
std::map<std::string, bool> g_modInGame;
std::string g_modSetupSkin;  // the MOD screen's skin

// A mod skin whose mod the last scan did not find (locked or not: the user, 2026-11-23, "this mod thing
// should also happen when you don't have it unlocked": its mod can be got ready before it opens).
bool ModMissing(const std::string& skinId) {
    const auto it = g_modMissing.find(skinId);
    return it != g_modMissing.end() && !it->second.empty();
}
bool ModReady(const std::string& skinId) {
    const auto it = g_modMissing.find(skinId);
    return it != g_modMissing.end() && it->second.empty();
}

std::string LowerAscii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

const rm::SkinDef* FindModSkin(const std::string& id, const rm::CharacterDef** owner = nullptr) {
    for (const rm::CharacterDef& c : g->content->characters()) {
        for (const rm::SkinDef& s : c.skins) {
            if (s.id == id && s.mod) {
                if (owner) *owner = &c;
                return &s;
            }
        }
    }
    return nullptr;
}

// An MT Framework archive: "ARC\0" first.
bool IsArcFile(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    char magic[4] = {};
    in.read(magic, 4);
    return in.gcount() == 4 && magic[0] == 'A' && magic[1] == 'R' && magic[2] == 'C' && magic[3] == '\0';
}

// Every mod skin whose files are all in the mods folder (by name, any case, and the size listed; or,
// with none at that size, another version of it: see below).
void ScanModSkins() {
    std::map<std::string, std::vector<std::filesystem::path>> byName;  // lowercase file name -> paths
    std::error_code ec;
    const std::filesystem::path root = ModsFolder();
    if (std::filesystem::is_directory(root, ec)) StartUnpacks(root);
    if (std::filesystem::is_directory(root, ec)) {
        for (auto it = std::filesystem::recursive_directory_iterator(root, std::filesystem::directory_options::skip_permission_denied, ec);
             !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
            if (it->is_regular_file(ec)) byName[LowerAscii(rm::PathText(it->path().filename()))].push_back(it->path());
        }
    }
    // The files some mod skin takes at its listed size: never another skin's other version.
    std::set<std::filesystem::path> exact;
    for (const rm::CharacterDef& c : g->content->characters()) {
        for (const rm::SkinDef& s : c.skins) {
            if (!s.mod) continue;
            for (const rm::SkinModFile& f : s.mod->files) {
                const auto named = byName.find(LowerAscii(f.name));
                if (named == byName.end() || (f.size <= 0 && f.sizes.empty())) continue;
                for (const auto& p : named->second) {
                    std::error_code sizeError;
                    const auto size = std::filesystem::file_size(p, sizeError);
                    if (!sizeError && f.Accepts(static_cast<std::int64_t>(size))) exact.insert(p);
                }
            }
        }
    }
    std::map<std::string, std::vector<fileredirect::Redirect>> found;
    rm::StringSet installed;
    std::string line;
    int modIndex = 0;
    for (const rm::CharacterDef& c : g->content->characters()) {
        for (const rm::SkinDef& s : c.skins) {
            if (!s.mod) continue;
            const int portraitSlot = portraits::kModPortraitBase + modIndex++;  // one per mod skin, in content order
            std::vector<fileredirect::Redirect> redirects;
            std::string missing;
            bool inGame = false;
            bool otherVersion = false;
            for (const rm::SkinModFile& f : s.mod->files) {
                static const std::vector<std::filesystem::path> kNone;
                const auto named = byName.find(LowerAscii(f.name));
                const std::vector<std::filesystem::path>& candidates = named != byName.end() ? named->second : kNone;
                std::optional<std::filesystem::path> match;
                std::vector<std::filesystem::path> ordered = candidates;  // the first in path order: a mod's variants
                std::sort(ordered.begin(), ordered.end());
                for (const auto& p : ordered) {
                    std::error_code sizeError;
                    const auto size = std::filesystem::file_size(p, sizeError);
                    if (!sizeError && f.Accepts(static_cast<std::int64_t>(size))) {
                        match = p;
                        break;
                    }
                }
                if (!match && (f.size > 0 || !f.sizes.empty())) {
                    // The game's own file already is the mod's (a mod manager, or by hand, into nativePC_MT):
                    // nothing to read in its place.
                    std::error_code own;
                    const auto size = std::filesystem::file_size(g->paths.gameDir / L"nativePC_MT" / L"Image" / L"Archive" / f.name, own);
                    if (!own && f.Accepts(static_cast<std::int64_t>(size))) {
                        inGame = true;
                        continue;
                    }
                }
                if (!match) {
                    // Another version of the mod (an update, or a file changed: the user, 2026-11-23, "in case
                    // someone has a slightly updated mod so it still works"): a same-named archive in the mods
                    // folder that is an MT Framework archive and no mod skin takes at its listed size, the
                    // first in path order. The size only tells a mod's own variants apart and a mod skin's file
                    // from another's; an archive's header is the same as the game's own file's.
                    for (const auto& p : ordered) {
                        if (!exact.count(p) && IsArcFile(p)) {
                            match = p;
                            otherVersion = true;
                            break;
                        }
                    }
                }
                if (!match) {
                    missing += " " + f.name + (named != byName.end() ? " (not an archive, or another skin's)" : "");
                    continue;
                }
                const std::string tail = "Image\\Archive\\" + f.name;
                redirects.push_back({std::wstring(tail.begin(), tail.end()), match->wstring()});
            }
            // The mod's own folder: the one under mods that holds its (first) costume file.
            std::filesystem::path modRoot = root;
            if (!redirects.empty()) {
                const auto rel = std::filesystem::path(redirects.front().target).lexically_relative(root);
                if (!rel.empty() && std::distance(rel.begin(), rel.end()) > 1) modRoot = root / *rel.begin();
            }
            // Its folders of new files (a costume's voice lines): found by the end of their path.
            for (const std::string& folder : s.mod->folders) {
                if (!missing.empty()) break;
                std::string want = LowerAscii("nativePC_MT\\" + folder);
                std::replace(want.begin(), want.end(), '/', '\\');
                std::optional<std::filesystem::path> dir;
                std::error_code walk;
                for (auto it = std::filesystem::recursive_directory_iterator(modRoot, std::filesystem::directory_options::skip_permission_denied, walk);
                     !walk && it != std::filesystem::recursive_directory_iterator(); it.increment(walk)) {
                    if (!it->is_directory(walk)) continue;
                    std::string have = LowerAscii(rm::PathText(it->path()));
                    std::replace(have.begin(), have.end(), '/', '\\');
                    if (have.size() >= want.size() && have.compare(have.size() - want.size(), want.size(), want) == 0) {
                        dir = it->path();
                        break;
                    }
                }
                if (!dir) {
                    // The game's own folders hold it (the mod put into them).
                    std::error_code own;
                    if (std::filesystem::is_directory(g->paths.gameDir / L"nativePC_MT" / std::filesystem::path(folder), own)) continue;
                    missing += " the folder " + folder + " (the mod's main files)";
                    continue;
                }
                std::string tail = LowerAscii(folder);
                std::replace(tail.begin(), tail.end(), '/', '\\');
                tail += "\\";
                redirects.push_back({std::wstring(tail.begin(), tail.end()), dir->wstring()});
            }
            if (missing.empty()) {
                // Its picture: a file of that name (or path's end) in the mod's own folder.
                if (s.mod->portrait) {
                    std::string wantTail = LowerAscii(s.mod->portrait->file);
                    std::replace(wantTail.begin(), wantTail.end(), '/', '\\');
                    const std::string fileName = wantTail.substr(wantTail.find_last_of('\\') == std::string::npos ? 0 : wantTail.find_last_of('\\') + 1);
                    const auto pictures = byName.find(fileName);
                    bool pictured = false;
                    if (pictures != byName.end()) {
                        for (const auto& p : pictures->second) {
                            const auto inside = p.lexically_relative(modRoot);
                            if (inside.empty() || inside.native().rfind(L"..", 0) == 0) continue;
                            std::string have = LowerAscii(rm::PathText(p));
                            std::replace(have.begin(), have.end(), '/', '\\');
                            if (have.size() < wantTail.size() || have.compare(have.size() - wantTail.size(), wantTail.size(), wantTail) != 0) continue;
                            portraits::ModPortrait pic;
                            pic.file = p;
                            pic.entry = s.mod->portrait->entry;
                            if (s.mod->portrait->crop.size() == 4) {
                                for (int k = 0; k < 4; ++k) pic.crop[static_cast<std::size_t>(k)] = s.mod->portrait->crop[static_cast<std::size_t>(k)];
                            }
                            portraits::SetModPortrait(portraitSlot, std::move(pic));
                            g_modPortraits[s.id] = portraitSlot;
                            pictured = true;
                            break;
                        }
                    }
                    // Not in the mod's download (Ada's pictures are the user's renders, 2026-11-23: "people don't
                    // have the images you made so take care of that! those zips don't contain them"): the one
                    // shipped under that name in configs\portraits.
                    const std::filesystem::path shipped = g->paths.configDir / L"portraits" / std::filesystem::path(fileName);
                    std::error_code there;
                    if (!pictured && s.mod->portrait->entry.empty() && std::filesystem::is_regular_file(shipped, there)) {
                        portraits::ModPortrait pic;
                        pic.file = shipped;
                        if (s.mod->portrait->crop.size() == 4) {
                            for (int k = 0; k < 4; ++k) pic.crop[static_cast<std::size_t>(k)] = s.mod->portrait->crop[static_cast<std::size_t>(k)];
                        }
                        portraits::SetModPortrait(portraitSlot, std::move(pic));
                        g_modPortraits[s.id] = portraitSlot;
                    }
                }
                found[s.id] = std::move(redirects);
                installed.insert(s.id);
            }
            g_modMissing[s.id] = missing.empty() ? std::string() : missing.substr(1);
            g_modInGame[s.id] = missing.empty() && inGame;
            line += " " + s.id +
                    (missing.empty() ? (inGame ? " installed (in the game's own files)" : otherVersion ? " installed (another version: a size differs)" : " installed")
                                     : " missing" + missing) +
                    ";";
            if (missing.empty() && s.mod->files.size() == 1 && found.count(s.id) && !found[s.id].empty()) {
                const std::filesystem::path chosen(found[s.id].front().target);
                line.pop_back();
                line += " (" + rm::PathText(chosen.lexically_relative(root)) + ");";
            }
        }
    }
    const bool changed = found.size() != g_modSkinFiles.size() ||
                         !std::equal(found.begin(), found.end(), g_modSkinFiles.begin(),
                                     [](const auto& a, const auto& b) { return a.first == b.first; });
    g_modSkinFiles = std::move(found);
    g->run->SetInstalledModSkins(std::move(installed));
    if (changed || g_modRedirectSkin == "-") RM_LOGI("mods: %s:%s", rm::PathText(ModsFolder()).c_str(), line.empty() ? " no mod skins" : line.c_str());
    g_modRedirectSkin = "-";  // set again on the next tick
}

// ---- M10 local co-op: each player's turn -------------------------------------------------------
// The skin build's maximum health (M8, Barry): once per match, scaled from the maximum the match
// started with; health is then full (a stage change restores the carried health after this).
// The maximum the match started with, and what the build made of it (one per match).
struct BuildHealthState {
    int generation = -1;
    int baseMax = 0;
    int appliedMax = 0;
};
BuildHealthState g_buildHealth;

// What the adapter keeps of one player (the inventory and health a stage change carries, the
// build's health). The active seat's is in the live state (g->transition, g_buildHealth); the
// other seats' wait here, swapped in by SeatTurn as the core's seats are (rm::SeatScope).
struct AdapterSeat {
    std::vector<std::pair<std::uint32_t, int>> carry;
    std::array<std::uint32_t, 9> cells{};
    std::array<int, 9> counts{};
    int hp = -1;
    BuildHealthState buildHealth;
    int organizePick = -1;
};
std::array<AdapterSeat, 2> g_adapterSeats;
int g_adapterSeat = 0;

void SwapAdapterSeat(AdapterSeat& s) {
    using std::swap;
    swap(g->transition.carry, s.carry);
    swap(g->transition.cells, s.cells);
    swap(g->transition.counts, s.counts);
    swap(g->transition.hp, s.hp);
    swap(g_buildHealth, s.buildHealth);
    swap(g->organizePick, s.organizePick);
}

// Each player's specials, moves, weapon card and flamethrower state (LateSeat, defined with them).
void SwapLateSeat(int index);

void ActivateAdapterSeat(int seat) {
    if (seat == g_adapterSeat || seat < 0 || seat >= static_cast<int>(g_adapterSeats.size())) return;
    SwapAdapterSeat(g_adapterSeats[static_cast<std::size_t>(g_adapterSeat)]);
    SwapLateSeat(g_adapterSeat);
    SwapAdapterSeat(g_adapterSeats[static_cast<std::size_t>(seat)]);
    SwapLateSeat(seat);
    g_adapterSeat = seat;
}

// The XInput user of a seat's pad: player 1's (-1: the keyboard), player 2's.
int PadUserOfSeat(int seat) { return seat == 0 ? (g->p1Pad >= -1 ? g->p1Pad : 0) : g->p2Pad; }

// The overlay's widgets on a player's half of the split screen (1280x720 layout lines).
constexpr float kSplitHalfLines = 360.0f;
float g_drawShiftY = 0.0f;

// One player's turn: the run's seat (the core's player-facing calls act for it), the adapter's
// per-player state, and LocalPlayer() answering that player's unit (its sPlayer slot is its seat:
// a split-screen match's player 2 is slot 1). Seat 0 changes nothing. Hold g->mutex.
class SeatTurn {
public:
    explicit SeatTurn(int seat)
        : seat_(Clamp(seat)), previous_(g_adapterSeat), scope_(*g->run, seat_), acting_(seat_ > 0 ? engine::HumanPlayerInSlot(seat_) : 0) {
        ActivateAdapterSeat(seat_);
    }
    ~SeatTurn() { ActivateAdapterSeat(previous_); }
    SeatTurn(const SeatTurn&) = delete;
    SeatTurn& operator=(const SeatTurn&) = delete;
    [[nodiscard]] int seat() const { return seat_; }
    /// The seat of a human player's unit (0 for anything else and in solo).
    static int OfUnit(std::uintptr_t unit) {
        const int slot = engine::HumanPlayerSlot(unit);
        return Clamp(slot);
    }

private:
    static int Clamp(int seat) { return seat > 0 && seat < g->run->SeatCount() ? seat : 0; }
    int seat_ = 0;
    int previous_ = 0;
    rm::SeatScope scope_;
    engine::ActingPlayerScope acting_;
};

// `fn` once per player of the run, each in its turn (once in solo; a seat whose player is not in
// the match is skipped, so player 1's unit never stands in for them).
template <class Fn>
void ForEachSeatTurn(Fn&& fn) {
    const int count = std::max(1, g->run->SeatCount());
    for (int seat = 0; seat < count; ++seat) {
        if (seat > 0 && engine::HumanPlayerInSlot(seat) == 0) continue;
        SeatTurn turn(seat);
        fn();
    }
}

// M10: the route vote of this route selection (a new run or arena starts a new one).
ModState::RouteVote& RouteVotes(rm::RunController& run) {
    ModState::RouteVote& vote = g->routeVote;
    if (vote.run_id != run.state().run_id || vote.arena != run.state().arena_index) {
        vote = {};
        vote.run_id = run.state().run_id;
        vote.arena = run.state().arena_index;
    }
    return vote;
}

// The seat whose screen the between-arena menus show: the first player still to choose a reward,
// still in the shop or still to vote for the next route (player 1 otherwise).
int UiSeat(rm::RunController& run) {
    const int count = run.SeatCount();
    if (count < 2) return 0;
    const rm::Phase phase = run.phase();
    for (int seat = 0; seat < count; ++seat) {  // a gun refined to Epic: its player chooses the element
        rm::SeatScope scope(run, seat);
        if (!run.PendingElementChoices().empty()) return seat;
    }
    for (int seat = 0; seat < count; ++seat) {
        if (phase == rm::Phase::Shop) {
            const auto& status = run.state().seat_status;
            if (static_cast<std::size_t>(seat) < status.size() && !status[static_cast<std::size_t>(seat)].shop_done) return seat;
        } else if (phase == rm::Phase::RewardSelection) {
            rm::SeatScope scope(run, seat);
            if (!run.state().reward_chosen) return seat;
        }
    }
    if (phase == rm::Phase::RouteSelection && !run.state().route_chosen) {
        const ModState::RouteVote& vote = RouteVotes(run);
        for (int seat = 0; seat < count && seat < 4; ++seat) {
            if (vote.picks[static_cast<std::size_t>(seat)] < 0) return seat;
        }
    }
    return 0;
}

// M10: the players' route picks settled: the route they all chose, or one player's pick at random
// (a notice names each pick). -1 while a player has not voted.
int SettleRouteVote(rm::RunController& run) {
    const ModState::RouteVote& vote = RouteVotes(run);
    const int count = std::min(run.SeatCount(), 4);
    std::vector<int> picks;
    for (int seat = 0; seat < count; ++seat) {
        const int pick = vote.picks[static_cast<std::size_t>(seat)];
        if (pick < 0) return -1;
        picks.push_back(pick);
    }
    if (picks.empty()) return -1;
    const bool same = std::all_of(picks.begin(), picks.end(), [&](int p) { return p == picks.front(); });
    std::random_device device;
    const int chosen = same ? picks.front() : picks[device() % picks.size()];
    const auto offers = run.Snapshot(Now()).route_offers;
    auto title = [&](int i) {
        return i >= 0 && static_cast<std::size_t>(i) < offers.size() ? Plain(offers[static_cast<std::size_t>(i)].title) : std::string("?");
    };
    std::string line;
    for (int seat = 0; seat < count; ++seat) {
        line += (seat == 0 ? "Player " : ", player ") + std::to_string(seat + 1) + " chose " + title(picks[static_cast<std::size_t>(seat)]);
    }
    RM_LOGI("route: vote %s: choice %d", same ? "agreed" : "split, drawn at random", chosen + 1);
    g->toasts.Push(same ? "Both players chose " + title(chosen)
                        : line + ". Drawn at random: " + title(chosen));
    return chosen;
}

// A player who fell in the last arena starts this one with the co-op revive share of their health.
void ReviveSeat(int seat) {
    const auto unit = engine::HumanPlayerInSlot(seat);
    const auto hp = unit ? engine::ReadHp(unit) : std::nullopt;
    if (!hp || hp->max <= 0) return;
    const int wanted = std::max(1, static_cast<int>(std::lround(hp->max * g->content->economy().coop.revive_health)));
    if (wanted < hp->hp) engine::WriteHp(unit, wanted);
    RM_LOGI("co-op: player %d is back with %d/%d health", seat + 1, std::min(wanted, hp->hp), hp->max);
    g->notice = "PLAYER " + std::to_string(seat + 1) + " IS BACK";
    g->noticeUntil = Now() + 4.0;
}

// ---- M10 local co-op: player 2's choice ------------------------------------------------------
const rm::SkinAvailability* SelectedSkin(const rm::CharacterAvailability& c);
int PortraitOf(const std::string& skinId, int costume);

// Every outfit player 2 may wear: the selectable skins of the selectable characters.
struct PlayerTwoOption {
    const rm::CharacterAvailability* character = nullptr;
    const rm::SkinAvailability* skin = nullptr;
};
std::vector<PlayerTwoOption> PlayerTwoOptions(const std::vector<rm::CharacterAvailability>& characters) {
    std::vector<PlayerTwoOption> out;
    for (const auto& c : characters) {
        if (c.gate != rm::CharacterGate::Selectable) continue;
        for (const auto& s : c.skins) {
            if (s.gate == rm::CharacterGate::Selectable) out.push_back({&c, &s});
        }
    }
    return out;
}

// Player 1's skin id as the menu has it (empty: none).
std::string PlayerOneSkin(const std::vector<rm::CharacterAvailability>& characters) {
    if (g->selectedCharacter < 0 || g->selectedCharacter >= static_cast<int>(characters.size())) return {};
    const rm::SkinAvailability* s = SelectedSkin(characters[static_cast<std::size_t>(g->selectedCharacter)]);
    return s != nullptr ? s->id : std::string();
}

// Two different outfits of one game costume slot cannot be worn together when one is a mod's (the
// slot is one file; RunController::AddSeat refuses them too).
bool SkinsClash(const std::string& a, const std::string& b) {
    if (a.empty() || b.empty() || a == b) return false;
    const rm::SkinDef* sa = nullptr;
    const rm::SkinDef* sb = nullptr;
    for (const rm::CharacterDef& c : g->content->characters()) {
        for (const rm::SkinDef& s : c.skins) {
            if (s.id == a) sa = &s;
            if (s.id == b) sb = &s;
        }
    }
    return sa != nullptr && sb != nullptr && sa->costume_index == sb->costume_index && (sa->mod || sb->mod);
}

struct PlayerTwoPick {
    std::string character;
    std::string skin;
    std::string label;  // "Sheva  BSAA"
    int costume = -1;
    int portrait = -1;
};
// Player 2's outfit: the chosen one while it can be worn, else the first outfit in another costume
// slot than player 1's.
PlayerTwoPick PlayerTwoChoice(const std::vector<rm::CharacterAvailability>& characters) {
    const auto options = PlayerTwoOptions(characters);
    const std::string one = PlayerOneSkin(characters);
    const PlayerTwoOption* pick = nullptr;
    for (const auto& o : options) {
        if (o.skin->id == g->p2Skin && !SkinsClash(one, o.skin->id)) pick = &o;
    }
    const std::string chosen = g->p2Character >= 0 && g->p2Character < static_cast<int>(characters.size())
                                   ? characters[static_cast<std::size_t>(g->p2Character)].id
                                   : std::string();
    for (std::size_t i = 0; pick == nullptr && !chosen.empty() && i < options.size(); ++i) {
        if (options[i].character->id == chosen && !SkinsClash(one, options[i].skin->id)) pick = &options[i];
    }
    const std::string oneCharacter = g->selectedCharacter >= 0 && g->selectedCharacter < static_cast<int>(characters.size())
                                         ? characters[static_cast<std::size_t>(g->selectedCharacter)].id
                                         : std::string();
    for (int pass = 0; pass < 2; ++pass) {  // another character first, then any
        for (std::size_t i = 0; pick == nullptr && i < options.size(); ++i) {
            const auto& o = options[i];
            if (pass == 0 && o.character->id == oneCharacter) continue;
            bool sameSlot = false;
            for (const auto& c : characters) {
                for (const auto& s : c.skins) sameSlot = sameSlot || (s.id == one && s.costume_index == o.skin->costume_index);
            }
            if (!sameSlot) pick = &o;
        }
    }
    PlayerTwoPick out;
    if (pick == nullptr) return out;
    out.character = pick->character->id;
    out.skin = pick->skin->id;
    out.label = pick->character->name + (pick->character->skins.size() > 1 ? "  " + pick->skin->name : std::string());
    out.costume = static_cast<int>(pick->skin->costume_index);
    out.portrait = PortraitOf(pick->skin->id, out.costume);
    return out;
}

int PlayerTwoCostume() { return PlayerTwoChoice(g->run->Characters()).costume; }

// Player 2's choice made explicit for the menu: the character of their outfit, and a skin of that
// character that does not clash with player 1's (empty when none does).
void SyncPlayerTwo(const std::vector<rm::CharacterAvailability>& characters) {
    const auto open = [&](int i) {
        return i >= 0 && i < static_cast<int>(characters.size()) && characters[static_cast<std::size_t>(i)].gate == rm::CharacterGate::Selectable;
    };
    const std::string one = PlayerOneSkin(characters);
    // An outfit they can wear names their character.
    for (std::size_t i = 0; i < characters.size(); ++i) {
        if (!open(static_cast<int>(i))) continue;
        for (const auto& s : characters[i].skins) {
            if (s.id == g->p2Skin && s.gate == rm::CharacterGate::Selectable && !SkinsClash(one, s.id)) {
                g->p2Character = static_cast<int>(i);
                return;
            }
        }
    }
    // Else their character's first outfit that fits; without a character, what they would play.
    if (!open(g->p2Character)) {
        const PlayerTwoPick pick = PlayerTwoChoice(characters);
        g->p2Character = -1;
        for (std::size_t i = 0; i < characters.size(); ++i) {
            if (characters[i].id == pick.character) g->p2Character = static_cast<int>(i);
        }
        g->p2Skin = pick.skin;
        return;
    }
    const auto& c = characters[static_cast<std::size_t>(g->p2Character)];
    g->p2Skin.clear();
    for (const auto& s : c.skins) {
        if (g->p2Skin.empty() && s.gate == rm::CharacterGate::Selectable && !SkinsClash(one, s.id)) g->p2Skin = s.id;
    }
}

// M10: CHARACTERS, SKINS and PERKS show and change player 2's choice while g->menuPlayer is 1: for
// the call, their character and skin take player 1's place in the menu's selection (so the screens'
// code serves both). g->menuOtherSkin is the other player's outfit (a clash is red there).
class MenuPlayerScope {
public:
    explicit MenuPlayerScope(nativemenu::ScreenId id) {
        using S = nativemenu::ScreenId;
        g->menuOtherSkin.clear();
        if (g->coopPlayers != 2 || (id != S::Characters && id != S::Skins && id != S::Perks && id != S::PerkList)) return;
        const auto characters = g->run->Characters();
        if (g->menuPlayer != 1) {
            g->menuOtherSkin = PlayerTwoChoice(characters).skin;
            return;
        }
        g->menuOtherSkin = PlayerOneSkin(characters);
        SyncPlayerTwo(characters);
        Swap();
        swapped_ = true;
    }
    ~MenuPlayerScope() {
        if (swapped_) Swap();
    }
    MenuPlayerScope(const MenuPlayerScope&) = delete;
    MenuPlayerScope& operator=(const MenuPlayerScope&) = delete;

private:
    static void Swap() {
        std::swap(g->selectedCharacter, g->p2Character);
        std::swap(g->selectedSkin, g->p2Skin);
    }
    bool swapped_ = false;
};

struct PlayerRow {
    std::string label;  // "PLAYER 2   LEON"
    std::string who;    // "Leon S. Kennedy, Jacket."
    int portrait = -1;
    bool none = true;
};
int SelectedPortrait(rm::RunController& run);
std::string Upper(std::string s);
PlayerRow PlayerRowOf(rm::RunController& run, int player) {
    const auto characters = run.Characters();
    PlayerRow out;
    out.label = "PLAYER " + std::to_string(player + 1) + "   NONE";
    out.who = "No character is open for this player.";
    std::string id, name, skin;
    if (player == 0) {
        if (g->selectedCharacter < 0 || g->selectedCharacter >= static_cast<int>(characters.size())) return out;
        const auto& c = characters[static_cast<std::size_t>(g->selectedCharacter)];
        const rm::SkinAvailability* s = SelectedSkin(c);
        id = c.id;
        name = c.name;
        skin = s != nullptr && c.skins.size() > 1 ? s->name : std::string();
        out.portrait = SelectedPortrait(run);
    } else {
        const PlayerTwoPick p = PlayerTwoChoice(characters);
        if (p.skin.empty()) return out;
        for (const auto& c : characters) {
            if (c.id != p.character) continue;
            id = c.id;
            name = c.name;
            for (const auto& s : c.skins) {
                if (s.id == p.skin && c.skins.size() > 1) skin = s.name;
            }
        }
        out.portrait = p.portrait;
    }
    out.label = "PLAYER " + std::to_string(player + 1) + "   " + Upper(Plain(id));
    out.who = Plain(name) + (skin.empty() ? std::string() : ", " + Plain(skin)) + ".";
    out.none = false;
    return out;
}

// The skins worn now: each seat's in a run, else the menu's (player 2's too with PLAYERS 2).
std::vector<std::string> WornSkins() {
    rm::RunController& run = *g->run;
    std::vector<std::string> out;
    if (run.HasActiveRun()) {
        for (int seat = 0; seat < run.SeatCount(); ++seat) {
            rm::SeatScope scope(run, seat);
            out.push_back(run.state().skin_id);
        }
    } else {
        out.push_back(g->selectedSkin);
        if (g->coopPlayers == 2) {
            static std::string key, pick;
            const std::string now = g->p2Skin + "|" + g->selectedSkin + "|" + std::to_string(g->selectedCharacter) + "|" +
                                    std::to_string(g_modSkinFiles.size());
            if (now != key) {
                key = now;
                pick = PlayerTwoChoice(run.Characters()).skin;
            }
            out.push_back(pick);
        }
    }
    return out;
}

// The redirects of the skins chosen or played now (each tick; only a change touches them). Two
// players wear two skins; they never share a costume slot when one is a mod's (SkinsClash).
void UpdateModRedirects() {
    if (g_devRedirects) return;
    const std::filesystem::path effects = effectspack::Ready();  // the mod's own effects (effects_pack.h)
    std::string key;
    std::vector<fileredirect::Redirect> redirects;
    std::vector<std::string> wearing;
    for (const std::string& skin : WornSkins()) {
        const auto it = g_modSkinFiles.find(skin);
        if (it == g_modSkinFiles.end()) continue;
        key += (key.empty() ? "" : ",") + skin;
        redirects.insert(redirects.end(), it->second.begin(), it->second.end());
        wearing.push_back(skin);
    }
    key += effects.empty() ? "" : "|effects";
    // The arena's track in the Mercenaries theme's place (music.h).
    const auto musicRedirects = music::Redirects();
    redirects.insert(redirects.end(), musicRedirects.begin(), musicRedirects.end());
    key += "|music:" + music::RedirectKey();
    if (key == g_modRedirectSkin) return;
    g_modRedirectSkin = key;
    if (!effects.empty()) {
        const std::string tail = std::string("Image\\Archive\\") + rm::fx::kEffectsArchive + ".arc";
        redirects.push_back({fileredirect::NormaliseTail(std::wstring(tail.begin(), tail.end())), effects.wstring()});
    }
    fileredirect::SetRedirects(redirects);
    for (const std::string& skin : wearing) {
        RM_LOGI("mods: %s wears its mod (%zu files read from the mods folder)", skin.c_str(), g_modSkinFiles[skin].size());
    }
}

// A mod's page in the browser (only a Nexus Mods page, as the content allows).
void OpenModPage(const rm::SkinMod& mod) {
    if (mod.url.rfind("https://www.nexusmods.com/", 0) != 0) return;
    const std::wstring url(mod.url.begin(), mod.url.end());
    const auto result = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    RM_LOGI("mods: opening %s (%s)", mod.url.c_str(), result > 32 ? "ok" : "failed");
}

// The offers a reward or shop screen lists, logged when they change ("rewards: ...", "shop: ...").
void LogOffersOnce(const char* what, const std::vector<rm::OfferView>& offers) {
    static std::map<std::string, std::string> last;
    std::string line;
    for (const auto& o : offers) line += " | " + o.kind + " " + o.title + " (" + o.rarity + (o.price > 0 ? ", " + std::to_string(o.price) : "") + ")";
    if (last[what] == line) return;
    last[what] = line;
    RM_LOGI("%s offers:%s", what, line.c_str());
}

// Help line for a reward or shop offer in the game font (letters, digits, space, comma, period).
std::string OfferDetail(const rm::OfferView& o) {
    if (o.kind == "upgrade" && !o.detail.empty()) return Plain(o.detail) + "\nMore rounds, faster reload and fire, as levels allow.";
    if (!o.detail.empty()) return Plain(o.detail);
    if (o.kind == "heal") return "Restores half of your health.";
    if (o.kind == "upgrade") return "One more damage level for this weapon.";
    if (o.kind == "weapon") return "A new weapon for the run.";
    if (o.kind == "supplies") return "Supplies to spend in the shop.";
    if (o.kind == "reroll") return "Reroll the next reward offer once.";
    if (o.kind == "refine") return "Raises a gun one rarity.";
    return Plain(o.kind);
}

std::string CategoryTag(rm::PerkCategory c) {
    switch (c) {
        case rm::PerkCategory::Style: return "STYLE - ";
        case rm::PerkCategory::Supply: return "SUPPLY - ";
        case rm::PerkCategory::Support: return "SUPPORT - ";
        default: return "";
    }
}

constexpr std::array<rm::PerkCategory, 3> kSlotCategories = {rm::PerkCategory::Style, rm::PerkCategory::Supply,
                                                             rm::PerkCategory::Support};

std::string SelectedCharacterId(rm::RunController& run) {
    const auto characters = run.Characters();
    if (g->selectedCharacter < 0 || g->selectedCharacter >= static_cast<int>(characters.size())) return {};
    return characters[static_cast<std::size_t>(g->selectedCharacter)].id;
}

// Perks of one category the selected character may use (its own and the generic ones), the
// character's own ones first, then by name.
std::vector<const rm::PerkDef*> MenuPerks(rm::RunController& run, rm::PerkCategory category) {
    std::vector<const rm::PerkDef*> out;
    const rm::CharacterDef* character = run.content().FindCharacter(SelectedCharacterId(run));
    for (const auto& perk : run.content().perks()) {
        if (!perk.enabled || !run.capabilities().HasAll(perk.requires_capabilities)) continue;
        if (perk.category != category) continue;
        if (character != nullptr && !rm::CharacterMayUsePerk(perk, *character)) continue;
        out.push_back(&perk);
    }
    std::stable_sort(out.begin(), out.end(), [](const rm::PerkDef* a, const rm::PerkDef* b) {
        if (a->characters.empty() != b->characters.empty()) return !a->characters.empty();
        return a->name < b->name;
    });
    return out;
}

std::string Upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

std::string Plural(std::int64_t n, const char* unit) {
    return std::to_string(n) + " " + unit + (n == 1 ? "" : "s");
}

// The game's menu font has no '%', '+', ':' or '/' glyphs; spell them out.
std::string Plain(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        const bool digitNext = i + 1 < s.size() && std::isdigit(static_cast<unsigned char>(s[i + 1]));
        // A sign starts a number; inside a name ("AK-74", "PSG-1") the hyphen stays (the font has it).
        const bool wordBefore = i > 0 && std::isalnum(static_cast<unsigned char>(s[i - 1]));
        if (c == '%') out += " percent";
        else if (c == '+' && digitNext) out += "plus ";
        else if (c == '-' && digitNext && !wordBefore) out += "minus ";
        else if (c == ':' || c == ';') out += ",";  // the font has no colon or semicolon
        else if (c == '/') out += " or ";
        else if (c == '\'') continue;
        else out += c;
    }
    return out;
}

// The skin the next run wears: the chosen one if it is unlocked, else the
// character's default.
const rm::SkinAvailability* SelectedSkin(const rm::CharacterAvailability& c) {
    const rm::SkinAvailability* fallback = nullptr;
    for (const auto& s : c.skins) {
        if (s.gate != rm::CharacterGate::Selectable) continue;
        if (s.id == g->selectedSkin) return &s;
        if (fallback == nullptr) fallback = &s;
    }
    return fallback;
}

// Skin id for a run with this character (empty = the default skin).
std::string SkinForRun(const std::vector<rm::CharacterAvailability>& characters, const std::string& characterId) {
    if (g->selectedCharacter < 0 || g->selectedCharacter >= static_cast<int>(characters.size())) return {};
    const auto& c = characters[g->selectedCharacter];
    if (c.id != characterId) return {};
    const rm::SkinAvailability* skin = SelectedSkin(c);
    return skin ? skin->id : std::string();
}

// A mod character (Leon) wears another character's costumes (Chris's): the match's player class
// then names that one. The character whose own skins include a costume slot.
std::string CostumeOwner(std::int64_t costume) {
    for (const rm::CharacterDef& c : g->content->characters()) {
        for (const rm::SkinDef& s : c.skins) {
            if (!s.mod && s.costume_index == costume) return c.id;
        }
    }
    return {};
}

// True when a run of `characterId` in skin `skinId` is what the match's player class shows: its own
// class, or a mod skin worn in that class's costume.
// A tester's character (characters.json tester_only) wears another's costume as it is (the tester:
// Heavy Metal Chris's).
bool PlaysAs(const std::string& classCharacter, const std::string& characterId, const std::string& skinId) {
    if (classCharacter.empty() || classCharacter == characterId) return true;
    const rm::CharacterDef* def = g->content->FindCharacter(characterId);
    const rm::SkinDef* skin = def != nullptr ? rm::FindSkin(*def, skinId) : nullptr;
    return skin != nullptr && (skin->mod || def->tester_only) && CostumeOwner(skin->costume_index) == classCharacter;
}

// The character a run started in this match plays: the selected one when its chosen skin is a mod
// skin worn in the match's class (Leon in Chris's costume), else the class's own.
std::string MatchRunCharacter(const std::string& classCharacter) {
    const auto characters = g->run->Characters();
    if (g->selectedCharacter >= 0 && g->selectedCharacter < static_cast<int>(characters.size())) {
        const auto& c = characters[static_cast<std::size_t>(g->selectedCharacter)];
        if (c.id != classCharacter) {
            const rm::SkinAvailability* skin = SelectedSkin(c);
            if (skin != nullptr && PlaysAs(classCharacter, c.id, skin->id)) return c.id;
        }
    }
    return classCharacter;
}

// The costume slot a character would wear: its chosen skin if it is the selected character,
// else its default.
int CostumeOf(const std::vector<rm::CharacterAvailability>& characters, std::size_t index) {
    const auto& c = characters[index];
    const rm::SkinAvailability* skin = static_cast<int>(index) == g->selectedCharacter ? SelectedSkin(c) : nullptr;
    return static_cast<int>(skin && skin->costume_index >= 0 ? skin->costume_index : c.costume_index);
}

// The picture for a skin: its mod's own when it is an installed mod skin, else its costume's bust.
int PortraitOf(const std::string& skinId, int costume) {
    const auto pic = g_modPortraits.find(skinId);
    return pic != g_modPortraits.end() ? pic->second : costume;
}

// The selected character's picture (its chosen skin's: a mod skin's own; -1 = none selected).
int SelectedPortrait(rm::RunController& run) {
    const auto characters = run.Characters();
    if (g->selectedCharacter < 0 || g->selectedCharacter >= static_cast<int>(characters.size())) return -1;
    const auto index = static_cast<std::size_t>(g->selectedCharacter);
    const rm::SkinAvailability* skin = SelectedSkin(characters[index]);
    const int costume = CostumeOf(characters, index);
    return skin != nullptr ? PortraitOf(skin->id, costume) : costume;
}

// The selected character's costume slot (-1 = none selected).
int SelectedCostume(rm::RunController& run) {
    const auto characters = run.Characters();
    if (g->selectedCharacter < 0 || g->selectedCharacter >= static_cast<int>(characters.size())) return -1;
    return CostumeOf(characters, static_cast<std::size_t>(g->selectedCharacter));
}

// The skin the next run wears, as content (its build), and its name; null without a selection.
const rm::SkinDef* SelectedSkinDef(rm::RunController& run, std::string* name = nullptr) {
    const auto characters = run.Characters();
    if (g->selectedCharacter < 0 || g->selectedCharacter >= static_cast<int>(characters.size())) return nullptr;
    const auto& c = characters[static_cast<std::size_t>(g->selectedCharacter)];
    const rm::SkinAvailability* skin = SelectedSkin(c);
    const rm::CharacterDef* def = run.content().FindCharacter(c.id);
    if (skin == nullptr || def == nullptr) return nullptr;
    if (name != nullptr) *name = skin->name;
    return rm::FindSkin(*def, skin->id);
}

// A character or skin by id: the character's name (with the skin's for a skin) and its costume
// slot. False when the id is unknown.
bool FindLook(const std::vector<rm::CharacterAvailability>& characters, const std::string& id, std::string& name,
              int& costume) {
    for (const auto& c : characters) {
        if (c.id == id) {
            name = c.name;
            costume = static_cast<int>(c.costume_index);
            return true;
        }
        for (const auto& s : c.skins) {
            if (s.id != id) continue;
            name = c.name + " " + s.name;
            costume = static_cast<int>(s.costume_index >= 0 ? s.costume_index : c.costume_index);
            return true;
        }
    }
    return false;
}

const char* WeaponIcon(rm::WeaponCategory c) {
    switch (c) {
        case rm::WeaponCategory::Shotgun: return "shotgun";
        case rm::WeaponCategory::Smg:
        case rm::WeaponCategory::MachineGun: return "smg";
        case rm::WeaponCategory::Rifle: return "rifle";
        case rm::WeaponCategory::Magnum: return "magnum";
        case rm::WeaponCategory::Bow: return "bow";
        case rm::WeaponCategory::Launcher: return "explosion";
        case rm::WeaponCategory::Melee: return "shockwave";
        case rm::WeaponCategory::Flamethrower: return "fire";
        default: return "handgun";
    }
}

// "12 min 5 sec", or "40 sec" under a minute.
std::string DurationText(double seconds) {
    const int total = std::max(0, static_cast<int>(seconds + 0.5));
    return total >= 60 ? std::to_string(total / 60) + " min " + std::to_string(total % 60) + " sec"
                       : std::to_string(total) + " sec";
}

// RUN RESULTS (M7.3): the last finished run, opened by itself when the game is back at the Play
// menu and from CREDITS.
// The ladder's boss of map `key` in a sentence (maps.json): "the Uroboros", "Wesker".
std::string LadderBossName(int key) {
    const rm::MapDef* m = key >= 0 ? g->content->FindMapByStage(key) : nullptr;
    return m && m->boss ? Plain(m->boss->Phrase()) : std::string("a boss");
}

// "4", "4 and 8", "4, 8 and 12": the boss arenas of ladder lengths.
std::string ArenaList(const std::vector<const rm::EconomyConfig::Ladder::Length*>& tiers) {
    std::string out;
    for (std::size_t k = 0; k < tiers.size(); ++k) {
        if (k > 0) out += k + 1 == tiers.size() ? " and " : ", ";
        out += std::to_string(tiers[k]->arenas);
    }
    return out;
}

std::string Ordinal(int n) {
    const int tens = n % 100, ones = n % 10;
    const char* suffix = tens >= 11 && tens <= 13 ? "th" : ones == 1 ? "st" : ones == 2 ? "nd" : ones == 3 ? "rd" : "th";
    return std::to_string(n) + suffix;
}

// "Beat the alternates on arenas 4 and 8 for a 13th arena": how a run earns the finale.
std::string FinaleHowTo(const rm::EconomyConfig::Ladder& ladder) {
    std::vector<const rm::EconomyConfig::Ladder::Length*> needs;
    for (const std::string& id : ladder.finale.needs_hard) {
        if (const auto* l = ladder.Find(id)) needs.push_back(l);
    }
    const auto* after = ladder.Find(ladder.finale.after);
    const std::string arena = Ordinal((after ? after->arenas : 0) + 1) + " arena";
    if (needs.empty()) return "Then a " + arena;
    return std::string(needs.size() > 1 ? "Beat the alternates on arenas " : "Beat the alternate on arena ") + ArenaList(needs) +
           " for a " + arena;
}

// RUN LENGTH (the ladder): every length, the open ones to choose; a locked one says which boss
// opens it.
// "Beat the hard boss of a 4 arena run to open it.", "Beat an 8 arena run to open it.": what opens a
// locked run length (its unlocked_by key).
std::string LadderOpenHelp(const std::string& key) {
    const rm::EconomyConfig::Ladder& ladder = g->content->economy().ladder;
    if (key == "finale") return "Win the arena after the last boss to open it.";
    const auto colon = key.find(':');
    const auto* by = colon == std::string::npos ? nullptr : ladder.Find(key.substr(0, colon));
    if (by == nullptr) return "Locked.";
    const std::string n = std::to_string(by->arenas);
    const std::string a = n.front() == '8' || n == "11" || n == "18" ? "an " : "a ";
    return key.substr(colon + 1) == "hard" ? "Beat the hard boss of " + a + n + " arena run to open it."
                                           : "Beat " + a + n + " arena run to open it.";
}

nativemenu::Screen RunLengthScreen(rm::RunController& run) {
    nativemenu::Screen screen;
    screen.header = "RUN LENGTH";
    const rm::EconomyConfig::Ladder& ladder = g->content->economy().ladder;
    for (const auto& v : run.LadderLengths()) {
        const auto* def = ladder.Find(v.id);
        nativemenu::Item item;
        item.label = v.endless ? Upper(Plain(v.name)) : std::to_string(v.arenas) + " ARENAS   " + Upper(Plain(v.name));
        item.icon = "flag";
        if (v.endless) {
            // Endless (the user, 2026-11-19): no last arena; the bosses of the lengths open, in turn.
            item.locked = !v.open;
            // Two lines of at most 44 (the box shows two; a longer line wraps and pushes the second out).
            item.help = v.open ? "No last arena, it ends when you fall.\nA boss every " + std::to_string(v.boss_every) +
                                     " arenas, stronger each round."
                               : LadderOpenHelp(v.unlocked_by);
        } else if (!v.open || def == nullptr) {
            item.locked = true;
            item.help = def != nullptr ? LadderOpenHelp(def->unlocked_by) : "Locked.";
        } else {
            // "Ends on the Uroboros", "... or U-8"; a longer run fights the shorter
            // lengths' bosses on the way: "Bosses on arenas 4 and 8, the last Uroboros Mkono,
            // Uroboros Aheri or Jill."
            std::vector<int> ends{def->easy_boss};
            if (v.hard_open) ends.insert(ends.end(), def->hard_bosses.begin(), def->hard_bosses.end());
            const auto tiers = ladder.BossTiers(def->id);
            if (tiers.size() > 1) {
                item.help = "Bosses on arenas " + ArenaList(tiers) + ", the last ";
            } else {
                item.help = "Ends on ";
            }
            for (std::size_t k = 0; k < ends.size(); ++k) {
                if (k > 0) item.help += k + 1 == ends.size() ? " or " : ", ";
                item.help += LadderBossName(ends[k]);
            }
            item.help += ".";
            if (v.finale_possible) item.help += "\n" + FinaleHowTo(ladder) + ".";
            else if (!v.hard_open && !def->hard_bosses.empty()) item.help += "\nBeat it to face a harder boss next time.";
        }
        screen.items.push_back(std::move(item));
    }
    return screen;
}

// START RUN: the first arena's map armed for the selected character (the game's flow then starts
// its match and the run with it, HandleNativeMenu).
void ArmFirstArena(rm::RunController& run) {
    if (!g->settings.directStart || !autopilot::Available() || autopilot::Armed()) return;
    const auto characters = run.Characters();
    std::int64_t costume = 0;
    if (g->selectedCharacter >= 0 && g->selectedCharacter < static_cast<int>(characters.size())) {
        const auto& c = characters[g->selectedCharacter];
        const rm::SkinAvailability* skin = SelectedSkin(c);
        costume = std::max<std::int64_t>(skin && skin->costume_index >= 0 ? skin->costume_index : c.costume_index, 0);
    }
    ArmMap(PickMap(-1, FirstArenaLevel()), static_cast<int>(costume));
}

nativemenu::Screen RunResultsScreen(rm::RunController& run) {
    nativemenu::Screen screen;
    const auto& last = run.last_summary();
    if (!last) {
        screen.header = "RUN RESULTS";
        screen.empty_help = "No run has ended since the game started.";
        return screen;
    }
    const rm::RunSummary& s = *last;
    const auto characters = run.Characters();
    std::string character, look;
    int costume = -1;
    FindLook(characters, s.character_id, character, costume);
    if (!s.skin_id.empty()) FindLook(characters, s.skin_id, look, costume);
    screen.header = std::string(s.completed ? "RUN COMPLETE" : "RUN OVER") + (character.empty() ? "" : "   " + Upper(character));
    screen.portrait = s.skin_id.empty() ? costume : PortraitOf(s.skin_id, costume);
    auto add = [&](std::string label, std::string help, const char* icon) {
        nativemenu::Item item;
        item.label = std::move(label);
        item.help = std::move(help);
        item.icon = icon;
        screen.items.push_back(std::move(item));
        return &screen.items.back();
    };
    const int reached = s.arenas_cleared + 1;  // the arena a failed run ended in
    if (s.completed) {
        const bool boss = !s.arenas.empty() && s.arenas.back().boss;
        add("ALL " + std::to_string(s.arenas_cleared) + " ARENAS CLEARED",
            boss && !s.arenas.back().arena_name.empty() ? "The boss of " + Plain(s.arenas.back().arena_name) + " is dead."
                                                        : "Every arena of the run cleared.",
            "trophy");
    } else {
        add(s.endless ? Upper(Plural(s.arenas_cleared, "arena")) + " CLEARED"
                      : std::to_string(s.arenas_cleared) + " OF " + std::to_string(s.arena_count) + " ARENAS CLEARED",
            std::string(s.end_reason == "died" ? "Killed" : "Ended") + " in arena " + std::to_string(reached) +
                (s.final_arena.empty() ? "." : ", " + Plain(s.final_arena) + "."),
            "last_stand");
    }
    // What the run's boss wins opened on the ladder: right under the first row, seen without scrolling.
    for (const rm::LadderUnlock& u : s.ladder_unlocks) {
        const std::string boss = LadderBossName(u.boss);  // in a sentence: "the Uroboros", "U-8"
        const rm::MapDef* map = g->content->FindMapByStage(u.boss);
        const std::string name = map && map->boss ? Upper(Plain(map->boss->name)) : std::string("A BOSS");
        const std::string arenas = std::to_string(u.arenas);
        switch (u.kind) {
            case rm::LadderUnlock::Kind::HardBoss:
                add("NEW BOSS   " + name, "Arena " + arenas + " of a run can now be " + boss + ".\nChoose it in the NEXT ROUTE before it.",
                    "explosion");
                break;
            case rm::LadderUnlock::Kind::Length: {
                if (g->content->economy().ladder.endless.Is(u.length_id)) {
                    add("ENDLESS OPEN", "Arenas until you fall, a boss every " +
                                            std::to_string(g->content->economy().ladder.endless.boss_every) +
                                            ".\nPick ENDLESS when START RUN asks how long.",
                        "flag");
                    break;
                }
                const auto tiers = g->content->economy().ladder.BossTiers(u.length_id);
                add(arenas + " ARENAS OPEN",
                    (tiers.size() > 1 ? arenas + " arenas, bosses on " + ArenaList(tiers) + ", the last " + boss
                                      : arenas + " arenas, ending on " + boss) +
                        ".\nSTART RUN now asks how long the run is.",
                    "flag");
                break;
            }
            case rm::LadderUnlock::Kind::Finale: {
                // "Beat the alternates on arenas 4 and 8 of a 12-arena run / for a 13th arena, against Wesker."
                const rm::EconomyConfig::Ladder& ladder = g->content->economy().ladder;
                std::vector<const rm::EconomyConfig::Ladder::Length*> needs;
                for (const std::string& id : ladder.finale.needs_hard) {
                    if (const auto* l = ladder.Find(id)) needs.push_back(l);
                }
                const std::string beat = needs.empty() ? "Beat its boss"
                                         : needs.size() > 1 ? "Beat the alternates on arenas " + ArenaList(needs)
                                                            : "Beat the alternate on arena " + ArenaList(needs);
                add("ONE MORE ARENA",
                    beat + " of a " + arenas + "-arena run\nfor a " + Ordinal(u.arenas + 1) + " arena, against " + boss + ".", "explosion");
                break;
            }
            case rm::LadderUnlock::Kind::Exotic:
                add("EXOTIC GUNS", "A legendary gun can now be refined once more, to exotic:\ntwo elements and two legendary effects.",
                    "trophy");
                break;
        }
    }
    add(Upper(Plural(s.total_kills, "kill")), "Enemies killed in this run.", "crosshair");
    add("TIME " + Upper(DurationText(s.time_seconds)), "Time spent fighting in the run's arenas.", "clock");
    add(std::to_string(s.supplies_earned) + " SUPPLIES EARNED", std::to_string(s.supplies_spent) + " spent in the shop.",
        "supplies");
    const std::string balance = "\nBalance " + Plural(run.profile().credits.balance(), "credit") + ".";
    add(Upper(Plural(s.credits_banked, "credit")) + " BANKED",
        (s.completed                ? std::string("Earned in the run, with the bonus for finishing it.")
         : s.credits_pending > 0 ? "A death keeps part of the " + Plural(s.credits_pending, "credit") + " earned."
                                 : std::string("This run earned no credits.")) +
            balance,
        "credits");
    if (!s.already_banked && s.arenas_cleared > s.previous_best_arena) {
        add("NEW BEST RUN", s.previous_best_arena > 0 ? "Your record was " + Plural(s.previous_best_arena, "arena") + "."
                                                      : "Your first record.",
            "medal");
    }
    for (const std::string& id : s.unlocked) {
        std::string name;
        int unlockedCostume = -1;
        if (!FindLook(characters, id, name, unlockedCostume)) continue;
        nativemenu::Item* item = add("UNLOCKED   " + Upper(name), "This run met its challenge.\nChoose it in CHARACTERS.", "person");
        item->portrait = unlockedCostume;
    }
    for (const rm::ArenaResult& a : s.arenas) {
        add("ARENA " + std::to_string(a.arena) + (a.arena_name.empty() ? "" : "   " + Upper(Plain(a.arena_name))),
            std::string(a.boss ? "Boss arena. " : "") + "Rating " + std::string(rm::RatingName(a.rating)) + ", " +
                DurationText(a.time_seconds) + ", " + Plural(a.kills, "kill") + (a.no_damage ? ", no damage taken." : "."),
            a.boss ? "explosion" : "flag");
    }
    if (!s.completed && reached <= s.arena_count) {
        nativemenu::Item* item = add("ARENA " + std::to_string(reached) + (s.final_arena.empty() ? "" : "   " + Upper(Plain(s.final_arena))),
                                     s.end_reason == "died" ? "You fell here." : "The run ended here.", "last_stand");
        item->locked = true;
    }
    return screen;
}

// ---- The mod's ORGANIZE screen (the grid; with two players the run's storage and selling too) ----
// Its rows: the nine cells, the storage's records, then with an item picked TO THE STORAGE (a cell's)
// and SELL. The storage is the run's (both players'). Defined with the storage, below.
struct OrganizeRow {
    enum Kind { Cell, Stash, ToStorage, Sell } kind = Cell;
    int index = 0;
};
constexpr int kStashPick = 100;  // g->organizePick for a storage record: kStashPick + its index
std::vector<std::pair<std::uint32_t, int>> StashRecords();
std::vector<OrganizeRow> OrganizeRows(int pick, int stashCount);
bool TakeFromStash(int index, std::string& why);
bool PutCellInStash(int cell, std::string& why);
std::int64_t SellCell(int cell);
std::int64_t SellStash(int index);

// The mod menu's first screen, row by row (Build and Decide walk the same list).
// The map editor's list: the Mercenaries stages, then the campaign areas, as maps.json has them.
std::vector<const rm::MapDef*> EditorMaps() {
    std::vector<const rm::MapDef*> out;
    for (const rm::MapDef& m : g->content->maps()) out.push_back(&m);
    std::stable_sort(out.begin(), out.end(), [](const rm::MapDef* a, const rm::MapDef* b) { return (a->stage >= 100) < (b->stage >= 100); });
    return out;
}

enum class MainRow { Continue, Start, Players, PlayerOne, PlayerTwo, Characters, Perks, MapEditor, Credits };
std::vector<MainRow> MainRows(rm::RunController& run) {
    std::vector<MainRow> rows;
    if (run.CanResumeRun()) rows.push_back(MainRow::Continue);
    rows.push_back(MainRow::Start);
    const bool two = engine::Caps().splitScreen && g->coopPlayers == 2;
    if (engine::Caps().splitScreen) rows.push_back(MainRow::Players);
    if (two) {
        rows.push_back(MainRow::PlayerOne);
        rows.push_back(MainRow::PlayerTwo);
    } else {
        rows.push_back(MainRow::Characters);
    }
    rows.push_back(MainRow::Perks);
    if (g->settings.mapEditor) rows.push_back(MainRow::MapEditor);
    rows.push_back(MainRow::Credits);
    return rows;
}

// Screens of the native menu, built from the run controller. Called on the
// game's menu thread, so everything happens under the mod mutex.
// The tester's element screen (special element_pick; the user, 2026-11-22: "let me select what
// element my gun has from the special menu"): none, the five elements, their five evolutions.
struct TestElementOption {
    std::optional<rm::Element> element;
    bool evolved = false;
    std::string label, help;
};
std::vector<TestElementOption> TestElementOptions();
// The run's gun in the local player's hands (else the run's flamethrower, else its first gun).
const rm::WeaponInstance* TestElementGun();
// The tester's gun screen (2026-11-22, the user: "something to select what weapon I have so I can test
// everything"): every game weapon of the content; the pick goes into the grid and the hands on the
// next tick (DriveTesterPick), and the others go (DriveOnlyBuildWeapons keeps the pick alone).
std::vector<const rm::WeaponBaseDef*> TestWeaponOptions();
void RequestTesterWeapon(const std::string& base);
bool WeaponModelLoaded(std::uint32_t id);

class MenuModel final : public nativemenu::Model {
public:
    nativemenu::Screen Build(nativemenu::ScreenId id) override {
        std::lock_guard lock(g->mutex);
        return Guarded("menu build", nativemenu::Screen{}, [&] { return BuildTurn(id); });
    }

    nativemenu::Decision Decide(nativemenu::ScreenId id, int index) override {
        std::lock_guard lock(g->mutex);
        return Guarded("menu decide", nativemenu::Decision{}, [&] { return DecideTurn(id, index); });
    }

    // M10: split-screen screens of each player's own (the user, 2026-11-21: "both players should have
    // their own menu in split scren"): both players in the match, the run's two seats.
    int SplitSeats() override {
        std::lock_guard lock(g->mutex);
        rm::RunController& run = *g->run;
        const bool two = run.HasActiveRun() && run.SeatCount() > 1 && g->match.inMatch && engine::HumanPlayerInSlot(1) != 0;
        return two ? 2 : 1;
    }

    nativemenu::ScreenId SeatScreen(int seat, nativemenu::ScreenId current) override {
        std::lock_guard lock(g->mutex);
        return Guarded("menu seat screen", current, [&] { return SeatScreenLocked(seat, current); });
    }

    nativemenu::Screen BuildFor(nativemenu::ScreenId id, int seat) override {
        std::lock_guard lock(g->mutex);
        return Guarded("menu build", nativemenu::Screen{}, [&] { return BuildTurn(id, seat); });
    }

    nativemenu::Decision DecideFor(nativemenu::ScreenId id, int index, int seat) override {
        std::lock_guard lock(g->mutex);
        return Guarded("menu decide", nativemenu::Decision{}, [&] { return DecideTurn(id, index, seat); });
    }

private:
    using Item = nativemenu::Item;
    using Outcome = nativemenu::Outcome;
    using ScreenId = nativemenu::ScreenId;

    bool splitDecide_ = false;  // M10: deciding on a player's own screens (match_ui follows the run itself)

    std::string CreditsLine() const { return Plural(g->run->profile().credits.balance(), "credit"); }

    // M10: where a player's own screens stand, by the run: their element to choose, the arena's
    // results, their reward, their shop, their vote, the run's end; a wait for the other once theirs is
    // done.
    ScreenId SeatScreenLocked(int seat, ScreenId current) {
        rm::RunController& run = *g->run;
        if (!run.HasActiveRun() || seat < 0 || seat >= run.SeatCount()) return current;
        SeatTurn turn(seat);
        if (!run.PendingElementChoices().empty()) return ScreenId::MatchElement;
        switch (run.phase()) {
            case rm::Phase::ArenaResults: return ScreenId::MatchResults;
            case rm::Phase::RewardSelection: return run.state().reward_chosen ? ScreenId::MatchWait : ScreenId::MatchRewards;
            case rm::Phase::Shop: {
                const auto& status = run.state().seat_status;
                const bool done = static_cast<std::size_t>(seat) < status.size() && status[static_cast<std::size_t>(seat)].shop_done;
                return done ? ScreenId::MatchWait : ScreenId::MatchShop;
            }
            case rm::Phase::RouteSelection:
                if (run.state().route_chosen) return current;
                return RouteVotes(run).picks[static_cast<std::size_t>(std::min(seat, 3))] >= 0 ? ScreenId::MatchWait : ScreenId::MatchRoute;
            case rm::Phase::RunComplete: return ScreenId::MatchRunOver;
            default: return current;
        }
    }

    // M10: the between-arena screens show and act for the player whose turn it is (UiSeat), or for
    // `seat` on split-screen screens of their own.
    nativemenu::Screen BuildTurn(ScreenId id, int seatOfScreen = -1) {
        const int seat = seatOfScreen >= 0 ? seatOfScreen : UiSeat(*g->run);
        SeatTurn turn(seat);
        MenuPlayerScope menuPlayer(id);
        nativemenu::Screen screen = BuildLocked(id);
        if (g->coopPlayers == 2 && (id == ScreenId::Characters || id == ScreenId::Skins || id == ScreenId::Perks || id == ScreenId::PerkList)) {
            screen.header = "PLAYER " + std::to_string(g->menuPlayer + 1) + "   " + screen.header;
        }
        if (turn.seat() > 0 && (id == ScreenId::MatchRewards || id == ScreenId::MatchShop || id == ScreenId::MatchOrganize ||
                                id == ScreenId::MatchElement || id == ScreenId::MatchRoute)) {
            screen.header = "PLAYER " + std::to_string(turn.seat() + 1) + "   " + screen.header;
        }
        return screen;
    }

    nativemenu::Decision DecideTurn(ScreenId id, int index, int seatOfScreen = -1) {
        SeatTurn turn(seatOfScreen >= 0 ? seatOfScreen : UiSeat(*g->run));
        MenuPlayerScope menuPlayer(id);
        splitDecide_ = seatOfScreen >= 0;
        const nativemenu::Decision d = DecideLocked(id, index);
        splitDecide_ = false;
        if (g->menuPlayer == 1 && id == ScreenId::Skins && d.outcome == Outcome::Refresh) {
            RM_LOGI("menu: player 2 wears %s", g->selectedSkin.c_str());  // still swapped: player 2's
        }
        return d;
    }

    nativemenu::Screen BuildLocked(ScreenId id) {
        rm::RunController& run = *g->run;
        const rm::Profile& profile = run.profile();
        nativemenu::Screen screen;
        switch (id) {
            case ScreenId::Main: {
                screen.header = "ROGUE MERCENARIES   " + Upper(CreditsLine());
                screen.portrait = SelectedPortrait(run);
                const bool two = g->coopPlayers == 2;
                for (const MainRow row : MainRows(run)) {
                    switch (row) {
                        case MainRow::Continue: {
                            const rm::ActiveRunCheckpoint& cp = *run.interrupted_run();
                            const rm::CharacterDef* who = g->content->FindCharacter(cp.character_id);
                            // M10: a two-player run names player 2's character too (its resume point's seats).
                            std::string second;
                            const nlohmann::json resume = nlohmann::json::parse(cp.resume, nullptr, false);
                            if (const auto seats = resume.is_object() ? resume.find("seats") : resume.end();
                                resume.is_object() && seats != resume.end() && seats->is_array() && !seats->empty() && seats->front().is_object()) {
                                const std::string p2Id = seats->front().value("character_id", std::string());
                                if (const rm::CharacterDef* p2 = g->content->FindCharacter(p2Id)) second = Plain(p2->name);
                            }
                            screen.items.push_back(Item{"CONTINUE RUN",
                                                        (who ? Plain(who->name) : std::string("Your run")) +
                                                            (second.empty() ? std::string() : " and " + second) + ", " +
                                                            Plural(cp.arenas_cleared, "arena") + " cleared.\n" +
                                                            (second.empty() ? "The arena you left starts again." : "After the lobby the arena you left starts again."),
                                                        false, 0, "flag"});
                            break;
                        }
                        case MainRow::Start:
                            screen.items.push_back(Item{"START RUN",
                                                        run.CanResumeRun() ? "A new run. The one you can continue\nis banked as interrupted."
                                                        : two ? "Two players, the screen split in two. Player 2 plays\non the last controller connected."
                                                              : "Solo Mercenaries on any stage. Pick your character,\nthe run starts with the match.",
                                                        false, 0, "crosshair"});
                            break;
                        case MainRow::Players:
                            screen.items.push_back(Item{two ? "PLAYERS   2, SPLIT SCREEN" : "PLAYERS   1",
                                                        "Press to switch between one player and two\n(split screen, a controller for player 2).",
                                                        false, 0, "person"});
                            break;
                        case MainRow::PlayerOne:
                        case MainRow::PlayerTwo: {
                            const PlayerRow p = PlayerRowOf(run, row == MainRow::PlayerTwo ? 1 : 0);
                            Item item{p.label, p.who + "\nPlays on the " + (row == MainRow::PlayerTwo ? "bottom" : "top") +
                                                   " half. Press to choose.",
                                      p.none, 0, "person"};
                            item.portrait = p.portrait;
                            screen.items.push_back(std::move(item));
                            break;
                        }
                        case MainRow::Characters:
                            screen.items.push_back(Item{"CHARACTERS", "Choose who you play. Locked characters show\nhow to unlock them.",
                                                        false, 0, "person"});
                            break;
                        case MainRow::Perks:
                            screen.items.push_back(Item{"PERKS", "Permanent perks. Locked ones are bought with credits.", false, 0, "medal"});
                            break;
                        case MainRow::MapEditor:
                            screen.items.push_back(Item{"MAP EDITOR", "Start a run on any map, then F8 in the arena:\nadd or take out spawn points where you stand.",
                                                        false, 0, "flag"});
                            break;
                        case MainRow::Credits:
                            screen.items.push_back(Item{"CREDITS", "Your credits, lifetime records and weapon unlocks.", false, 0, "credits"});
                            break;
                    }
                }
                break;
            }
            case ScreenId::MapEditor: {
                // Every map of the mod (the rotation's, the bosses' and those kept out of it).
                screen.header = "MAP EDITOR   CHOOSE A MAP";
                for (const rm::MapDef* m : EditorMaps()) {
                    const auto edit = run.map_edits().find(m->stage);
                    const bool edited = edit != run.map_edits().end() && !edit->second.empty();
                    Item item;
                    item.label = Upper(m->name) + (m->boss ? "   BOSS" : "") + (edited ? "   EDITED" : "");
                    item.icon = "flag";
                    item.help = "Stage " + std::to_string(m->stage) + ", " + std::to_string(run.ArenaMap(m->stage)->points.size()) +
                                " spawn points" +
                                (edited ? " (yours " + std::to_string(edit->second.added.size()) + ", taken out " +
                                              std::to_string(edit->second.removed.size()) + ")"
                                        : std::string()) +
                                ".\nA run starts here; F8 in the arena opens the editor.";
                    screen.items.push_back(std::move(item));
                }
                break;
            }
            case ScreenId::WhichPlayer: {
                screen.header = "PERKS   " + Upper(CreditsLine());
                for (int player = 0; player < 2; ++player) {
                    const PlayerRow p = PlayerRowOf(run, player);
                    Item item{p.label, p.who + "\nPress to see the perks of player " + std::to_string(player + 1) + ".", p.none, 0, "medal"};
                    item.portrait = p.portrait;
                    screen.items.push_back(std::move(item));
                }
                break;
            }
            case ScreenId::RunResults:
                screen = RunResultsScreen(run);
                break;
            case ScreenId::RunLength:
                screen = RunLengthScreen(run);
                break;
            case ScreenId::Characters: {
                screen.header = "CHARACTERS";
                const auto characters = run.Characters();
                for (std::size_t i = 0; i < characters.size(); ++i) {
                    const auto& c = characters[i];
                    Item item;
                    item.label = Upper(c.name);
                    item.portrait = CostumeOf(characters, i);
                    // A mod character (Leon): its mod's picture; without its mod, where to get it.
                    const rm::CharacterDef* def = run.content().FindCharacter(c.id);
                    const rm::SkinDef* firstMod = nullptr;
                    if (def != nullptr) {
                        for (const rm::SkinDef& s : def->skins) {
                            if (s.mod && firstMod == nullptr) firstMod = &s;
                        }
                    }
                    if (firstMod != nullptr) {
                        const rm::SkinAvailability* worn = static_cast<int>(i) == g->selectedCharacter ? SelectedSkin(c) : nullptr;
                        for (const auto& s : c.skins) {
                            if (worn == nullptr && s.gate == rm::CharacterGate::Selectable) worn = &s;
                        }
                        // Locked (no skin to wear yet): its first skin whose mod is found, so the player sees the mod is
                        // recognized (the user, 2026-11-23: "make so the images load when the mods are loaded? so people
                        // can be sure? ... someone has this issue with ADA too"; a locked Ada showed Sheva's costume).
                        for (const auto& s : c.skins) {
                            if (worn == nullptr && ModReady(s.id) && g_modPortraits.count(s.id)) worn = &s;
                        }
                        const auto pic = worn != nullptr && ModReady(worn->id) ? g_modPortraits.find(worn->id) : g_modPortraits.end();
                        if (pic != g_modPortraits.end()) item.portrait = pic->second;
                    }
                    if (c.gate == rm::CharacterGate::NotInstalled && firstMod != nullptr) {
                        item.locked = true;
                        item.label += "   MOD";
                        const rm::SkinMod& mod = *firstMod->mod;
                        item.help = (mod.author.empty() ? std::string("A free mod on Nexus Mods.") : "A free mod by " + Plain(mod.author) + ".") +
                                    "\nPress to set it up: its page, where it goes, a check.";
                    } else if (c.gate == rm::CharacterGate::Selectable) {
                        const bool selected = static_cast<int>(i) == g->selectedCharacter;
                        if (selected) item.label += "   SELECTED";
                        item.help = selected ? "Your character for the next run." : "Press to select this character.";
                    } else if (c.gate == rm::CharacterGate::Locked) {
                        item.locked = true;
                        item.help = c.unlock_text.empty() ? "Locked." : c.unlock_text + ".";
                        std::string modSkin;  // its first mod skin whose mod is missing
                        if (def != nullptr) {
                            for (const rm::SkinDef& sd : def->skins) {
                                if (sd.mod && ModMissing(sd.id) && modSkin.empty()) modSkin = sd.id;
                            }
                        }
                        bool ready = false;  // its mod skins' mods all found
                        if (def != nullptr) {
                            for (const rm::SkinDef& sd : def->skins) {
                                if (sd.mod) ready = ModReady(sd.id) || ready;
                            }
                        }
                        const std::string mod = !modSkin.empty() && c.unlock_cost_credits <= 0 ? " Press to get its mod ready."
                                                : modSkin.empty() && ready                   ? " Its mod is ready."
                                                                                             : "";
                        if (c.challenge.target > 0) {
                            item.help += "\n" + std::to_string(c.challenge.current) + " of " +
                                         std::to_string(c.challenge.target) + " done." + mod;
                        } else if (c.unlock_cost_credits > 0) {
                            item.help += "\nUnlock for " + Plural(c.unlock_cost_credits, "credit") + "." + mod;
                        } else if (!mod.empty()) {
                            item.help += "\n" + mod.substr(1);
                        }
                    } else {
                        item.locked = true;
                        item.help = "Not available in this version.";
                    }
                    screen.items.push_back(std::move(item));
                }
                break;
            }
            case ScreenId::Perks: {
                // One slot per category; each row opens that category's list.
                screen.header = "PERKS   " + Upper(CreditsLine());
                screen.portrait = SelectedPortrait(run);
                const std::string character = SelectedCharacterId(run);
                for (rm::PerkCategory c : kSlotCategories) {
                    Item item;
                    const rm::PerkDef* equipped = character.empty() ? nullptr : run.EquippedPerk(character, c);
                    item.label = CategoryTag(c) + (equipped ? Upper(Plain(equipped->name)) : std::string("NONE"));
                    if (equipped) item.icon = equipped->icon;
                    item.help = equipped ? Plain(equipped->description) + "\nPress to change it."
                                         : "Nothing chosen for this slot.\nPress to choose.";
                    screen.items.push_back(std::move(item));
                }
                // M8: the skin's build is the fourth slot; the row opens SKINS.
                std::string skinName;
                if (const rm::SkinDef* skin = SelectedSkinDef(run, &skinName)) {
                    Item item;
                    const rm::SkinBuild& build = skin->build;
                    item.label = "SKIN - " + Upper(Plain(build.name.empty() ? skinName : build.name));
                    item.icon = build.icon;
                    item.help = build.summary.empty() ? Upper(skinName) + " has no build.\nPress to change skins."
                                                      : Plain(build.summary) + "\nPress to change skins.";
                    screen.items.push_back(std::move(item));
                }
                break;
            }
            case ScreenId::PerkList: {
                const std::string character = SelectedCharacterId(run);
                screen.header = Upper(std::string(rm::PerkCategoryName(g->perkCategory))) + "   " + Upper(CreditsLine());
                screen.empty_help = "No perk of this kind for this character yet.";
                screen.portrait = SelectedPortrait(run);
                const rm::PerkDef* equipped = character.empty() ? nullptr : run.EquippedPerk(character, g->perkCategory);
                for (const rm::PerkDef* perk : MenuPerks(run, g->perkCategory)) {
                    Item item;
                    item.label = Upper(Plain(perk->name));
                    const bool locked = perk->unlock_cost_credits > 0 && !profile.unlocked_perks.count(perk->id);
                    const bool selected = equipped != nullptr && equipped->id == perk->id;
                    if (selected) item.label += "   SELECTED";
                    // The price on the row itself: the help holds two lines, and a long description
                    // pushed it out (the user, 2026-11-09).
                    if (locked) item.label += "   " + Upper(Plural(perk->unlock_cost_credits, "credit"));
                    item.locked = locked;
                    item.color = RarityColour(rm::RarityName(perk->rarity));
                    item.icon = perk->icon;
                    item.help = Plain(perk->description);
                    if (locked) item.help += "\nUnlock for " + Plural(perk->unlock_cost_credits, "credit") + ".";
                    else if (selected) item.help += "\nYour pick for this slot. Press to remove it.";
                    else item.help += "\nPress to pick it for this slot.";
                    screen.items.push_back(std::move(item));
                }
                break;
            }
            case ScreenId::MatchResults: {
                const rm::RunSnapshot s = run.Snapshot(Now());
                screen.header = "ARENA " + std::to_string(s.arena) + " CLEARED";
                Item item;
                item.label = "CONTINUE";
                if (s.last_result) {
                    const auto& r = *s.last_result;
                    item.help = "Rating " + std::string(rm::RatingName(r.rating)) + ", " +
                                std::to_string(static_cast<int>(r.time_seconds)) + " seconds, " + Plural(r.kills, "kill") +
                                (r.no_damage ? ", no damage taken." : ".") + "\nSupplies " + std::to_string(r.supplies_awarded) +
                                ", credits " + std::to_string(r.credits_accrued) + ".";
                } else {
                    item.help = "Press to see your rewards.";
                }
                screen.items.push_back(std::move(item));
                break;
            }
            case ScreenId::MatchElement: {
                // A gun refined to Epic: two elements and a random one (the user, 2026-11-11).
                const auto pending = run.PendingElementChoices();
                screen.empty_help = "Nothing to choose. Press to continue.";
                if (pending.empty()) {
                    screen.header = "ELEMENT";
                    break;
                }
                const rm::ElementChoice& c = pending.front();
                const rm::WeaponBaseDef* gun = g->content->FindWeapon(c.base_id);
                screen.header = "CHOOSE AN ELEMENT   " + Upper(Plain(gun != nullptr ? gun->name : c.base_id));
                for (const rm::Element e : c.offer) {
                    const rm::ElementDef* d = g->content->FindElement(e);
                    const rm::ElementDef* ev = g->content->FindElement(e, true);
                    if (d == nullptr) continue;
                    Item item;
                    const bool evolves = ev != nullptr && ev != d;
                    if (c.evolved && evolves) {
                        item.label = Upper(Plain(ev->name));
                        item.help = Upper(Plain(d->name)) + " evolved. " + Plain(ev->description) + ".";
                    } else {
                        item.label = Upper(Plain(d->name)) + (evolves ? "   " + Upper(Plain(ev->name)) + " AT LEGENDARY" : std::string());
                        item.help = Capitalised(Plain(d->description)) + ".";
                    }
                    item.color = ElementColour(e);
                    screen.items.push_back(std::move(item));
                }
                Item random;
                random.label = "RANDOM ELEMENT";
                random.help = "Any of the five, each as likely: the rare ones too.\nWhat it draws is final.";
                screen.items.push_back(std::move(random));
                break;
            }
            case ScreenId::MatchRewards: {
                const rm::RunSnapshot s = run.Snapshot(Now());
                screen.header = "CHOOSE A REWARD" + StashNote();
                screen.empty_help = "Nothing to choose. Press to continue.";
                LogOffersOnce("rewards", s.reward_offers);
                const bool gridFull = GridFull();
                for (const auto& o : s.reward_offers) {
                    Item item;
                    item.label = Upper(Plain(o.title));
                    item.help = OfferDetail(o);
                    item.color = RarityColour(o.rarity);
                    if (o.kind == "weapon" && gridFull) {
                        // No grid cell: the gun goes to the storage (KeepInRunStash).
                        item.label += "   TO STORAGE";
                        item.help += "\nYour grid is full: it goes to the storage (ORGANIZE).";
                    }
                    screen.items.push_back(std::move(item));
                }
                if (s.reroll_tokens > 0) {
                    Item item;
                    item.label = "REROLL";
                    item.help = "Draw three other rewards. " + Plural(s.reroll_tokens, "token") + " left.";
                    screen.items.push_back(std::move(item));
                }
                break;
            }
            case ScreenId::MatchShop: {
                const rm::RunSnapshot s = run.Snapshot(Now());
                screen.header = "SHOP   " + std::to_string(s.supplies) + " SUPPLIES" + StashNote();
                LogOffersOnce("shop", s.shop_offers);
                const bool gridFull = GridFull();
                for (const auto& o : s.shop_offers) {
                    Item item;
                    item.label = Upper(Plain(o.title)) + (o.purchased ? "   BOUGHT" : "");
                    item.help = OfferDetail(o) + "\nPrice " + std::to_string(o.price) + " supplies.";
                    item.color = RarityColour(o.rarity);
                    if (o.kind == "weapon" && !o.purchased && gridFull) {
                        item.label += "   TO STORAGE";
                        item.help += " Grid full: it goes to the storage.";
                    }
                    if (!o.purchased && o.price > s.supplies) item.locked = true;
                    if (o.restricted) {  // M8: the skin's build cannot use this gun
                        item.locked = true;
                        item.help = OfferDetail(o) + "\n" + Plain(run.state().character.name) + " cannot use this weapon.";
                    }
                    screen.items.push_back(std::move(item));
                }
                if (s.restock_price >= 0) {
                    // NEW STOCK: every offer drawn again (a weapon upgrade among them); the skin
                    // build's free ones first, then for supplies, dearer each time.
                    Item reroll;
                    if (s.restock_price == 0) {
                        reroll.label = "NEW STOCK   FREE";
                        reroll.help = "Replaces the offers above, a weapon upgrade among them.\n" +
                                      Plural(s.free_shop_rerolls, "free restock") + " left at this shop.";
                    } else {
                        reroll.label = "NEW STOCK   " + std::to_string(s.restock_price) + " SUPPLIES";
                        reroll.help = "Replaces the offers above, a weapon upgrade among them.\nDearer each time at this shop.";
                        reroll.locked = s.restock_price > s.supplies;
                    }
                    reroll.icon = "supplies";
                    screen.items.push_back(std::move(reroll));
                }
                Item organize;
                organize.label = "ORGANIZE INVENTORY";
                const bool native = NativeItemBoxReady() && run.SeatCount() < 2;  // co-op: the mod's grid (MatchOrganize)
                organize.help = native ? "Arrange, combine and sell items in the game screen.\nA sale pays half the SHOP price. Buy and upgrade here."
                                       : "Swap the cells of your item grid, use the run's storage,\nor sell an item for half its SHOP price.";
                if (const auto& guns = StashGuns(); !guns.empty()) {
                    organize.label += "   " + guns.back() + (guns.size() > 1 ? " +" + std::to_string(guns.size() - 1) : std::string()) +
                                      " IN STORAGE";
                    organize.color = 0xFFFFD27Fu;
                    organize.help = "Your storage holds a gun your grid had no room for.\nSwap it into the grid here.";
                }
                screen.items.push_back(std::move(organize));
                Item leave;
                leave.label = "LEAVE SHOP";
                leave.help = "On to the next route.";
                screen.items.push_back(std::move(leave));
                break;
            }
            case ScreenId::MatchOrganize: {
                const auto grid = ReadGrid();
                const auto stash = StashRecords();
                const int pick = g->organizePick;
                const bool picked = pick >= 0 && pick < kGridCells && grid[static_cast<std::size_t>(pick)].record;
                const bool pickedStash = pick >= kStashPick && pick - kStashPick < static_cast<int>(stash.size());
                const std::uint32_t pickedId = picked ? grid[static_cast<std::size_t>(pick)].id
                                                      : pickedStash ? stash[static_cast<std::size_t>(pick - kStashPick)].first : 0;
                const int pickedCount = picked ? grid[static_cast<std::size_t>(pick)].count
                                               : pickedStash ? stash[static_cast<std::size_t>(pick - kStashPick)].second : 0;
                screen.header = picked        ? "MOVE " + Upper(Plain(GridItemName(pickedId))) + " TO"
                                : pickedStash ? "TAKE " + Upper(Plain(GridItemName(pickedId))) + " OUT"
                                              : "ORGANIZE   PICK AN ITEM";
                // M10: on the split screen the nine cells are drawn as the grid they are, three to a
                // row (the user, 2026-11-21: "at least make it a bit more readable than the list").
                const bool asGrid = run.SeatCount() > 1;
                if (asGrid) screen.grid = kGridCells;
                for (const OrganizeRow& row : OrganizeRows(pick, static_cast<int>(stash.size()))) {
                    Item item;
                    if (row.kind == OrganizeRow::Cell) {
                        const GridCell& c = grid[static_cast<std::size_t>(row.index)];
                        item.label = (asGrid ? std::string() : std::to_string(row.index + 1) + "   ") +
                                     (c.record ? Upper(Plain(GridItemName(c.id))) + (c.count > 1 ? "  " + std::to_string(c.count) : "")
                                               : std::string(asGrid ? "-" : "EMPTY"));
                        if (picked && row.index == pick) {
                            if (!asGrid) item.label += "   PICKED";
                            item.color = 0xFFFFD27Fu;
                            item.help = "Press again to put it back.";
                        } else if (picked) {
                            item.help = c.record ? "Press to swap the two items." : "Press to move it here.";
                        } else if (pickedStash) {
                            item.help = "Press to take it out of the storage\ninto your grid.";
                        } else {
                            item.help = c.record ? "Press to pick it up." : "An empty cell.";
                        }
                    } else if (row.kind == OrganizeRow::Stash) {
                        const auto& [stashId, stashCount] = stash[static_cast<std::size_t>(row.index)];
                        item.label = "STORAGE   " + Upper(Plain(GridItemName(stashId))) + (stashCount > 1 ? "  " + std::to_string(stashCount) : "");
                        if (pickedStash && kStashPick + row.index == pick) {
                            item.label += "   PICKED";
                            item.color = 0xFFFFD27Fu;
                            item.help = "Press again to leave it there.";
                        } else if (picked) {
                            item.help = "Press to put the picked item in the storage.";
                        } else {
                            item.help = "In the run's storage (both players').\nPress to pick it.";
                        }
                    } else if (row.kind == OrganizeRow::ToStorage) {
                        item.label = "TO THE STORAGE";
                        item.help = "The run's storage keeps it for a later shop\n(both players can take it out).";
                    } else {
                        const std::int64_t value = g->run->SaleValue(MakeItemId(RecordItemId(pickedId)), std::max(0, pickedCount));
                        item.label = "SELL   " + std::to_string(value) + (value == 1 ? " SUPPLY" : " SUPPLIES");
                        item.help = "Half its shop price, paid in supplies.\nA sold gun leaves the run.";
                    }
                    screen.items.push_back(std::move(item));
                }
                break;
            }
            case ScreenId::ModSetup: {
                // A mod skin or character without its mod (2026-11-23, "streamline the process as much as we can").
                ScanModSkins();
                const rm::CharacterDef* owner = nullptr;
                const rm::SkinDef* skin = FindModSkin(g_modSetupSkin, &owner);
                if (skin == nullptr) break;
                const std::string title = owner != nullptr && owner->skins.size() > 0 && skin->mod->name.find(owner->name) == std::string::npos
                                              ? owner->name + " " + skin->name
                                              : skin->name;
                screen.header = "MOD   " + Upper(Plain(title));
                const auto missing = g_modMissing.find(skin->id);
                const bool ready = missing != g_modMissing.end() && missing->second.empty();
                const std::string unpack = UnpackNote();
                // Locked yet (the skin or its character): the mod is got ready for when it opens.
                std::string lockedText;
                bool locked = false;
                for (const rm::CharacterAvailability& ca : run.Characters()) {
                    for (const rm::SkinAvailability& sa : ca.skins) {
                        if (sa.id != skin->id) continue;
                        if (sa.gate == rm::CharacterGate::Locked) {
                            locked = true;
                            lockedText = sa.unlock_text;
                        } else if (ca.gate == rm::CharacterGate::Locked) {
                            locked = true;
                            lockedText = ca.unlock_text;
                        }
                    }
                }
                if (locked) screen.header += "   LOCKED";
                std::string status = ready && locked ? "Found: it is ready for when you unlock it."
                                     : ready ? "Found: it is ready to wear."
                                     : !unpack.empty() ? unpack
                                     : missing != g_modMissing.end() ? "Not found yet: " + missing->second + "."
                                                                     : "Not found yet.";
                if (ready && g_modInGame[skin->id]) status = "Found in the game's own files: it is ready.";
                if (locked && !ready && !lockedText.empty()) status += " Locked: " + lockedText + ".";
                Item page;
                page.label = "OPEN ITS PAGE";
                page.help = Plain(skin->mod->name) + (skin->mod->author.empty() ? "" : ", by " + Plain(skin->mod->author)) +
                            ". Download it (Manual download).\n" + Plain(status);
                screen.items.push_back(std::move(page));
                Item folder;
                folder.label = "OPEN THE MODS FOLDER";
                folder.help = "Put the download in there as it is: a ZIP is unzipped\nfor you. Installed in the game already: it is found too.";
                screen.items.push_back(std::move(folder));
                Item check;
                check.label = ready ? "BACK" : "CHECK AGAIN";
                check.help = Plain(status);
                screen.items.push_back(std::move(check));
                break;
            }
            case ScreenId::MatchTester: {
                const rm::WeaponInstance* gun = TestElementGun();
                const rm::WeaponBaseDef* def = gun != nullptr ? g->content->FindWeapon(gun->base_id) : nullptr;
                screen.header = "TESTER";
                Item weapon;
                weapon.label = "WEAPON   " + Upper(Plain(def != nullptr ? def->name : std::string("NONE")));
                weapon.help = "The gun in your hands. The run keeps that one alone,\nwith some of its ammo.";
                screen.items.push_back(std::move(weapon));
                Item level;
                level.label = "LEVEL   " + (gun != nullptr ? std::to_string(gun->level) : std::string("NONE"));
                level.help = "Its level, as if upgraded that far in the shop.";
                level.locked = gun == nullptr;
                screen.items.push_back(std::move(level));
                Item element;
                std::string name = "NONE";
                if (gun != nullptr && !gun->elements.empty()) {
                    if (const rm::ElementDef* d = g->content->FindElement(gun->elements.front(), gun->element_evolved)) name = Upper(Plain(d->name));
                    element.color = ElementColour(gun->elements.front());
                }
                element.label = "ELEMENT   " + name;
                element.help = "The element its hits carry.";
                element.locked = gun == nullptr;
                screen.items.push_back(std::move(element));
                break;
            }
            case ScreenId::MatchTestWeapon: {
                const rm::WeaponInstance* gun = TestElementGun();
                screen.header = "TEST WEAPON";
                for (const rm::WeaponBaseDef* w : TestWeaponOptions()) {
                    Item item;
                    item.label = Upper(Plain(w->name)) + (gun != nullptr && gun->base_id == w->id ? "   NOW" : "");
                    item.locked = !WeaponModelLoaded(static_cast<std::uint32_t>(w->game_item));
                    item.help = Capitalised(std::string(rm::WeaponCategoryName(w->category))) + "." +
                                (w->per_level.Any() ? " Its levels add more than damage." : "") +
                                (item.locked ? "\nNot loaded in this match." : "");
                    screen.items.push_back(std::move(item));
                }
                break;
            }
            case ScreenId::MatchTestLevel: {
                const rm::WeaponInstance* gun = TestElementGun();
                const rm::WeaponBaseDef* def = gun != nullptr ? g->content->FindWeapon(gun->base_id) : nullptr;
                screen.header = "TEST LEVEL   " + Upper(Plain(def != nullptr ? def->name : std::string("NO GUN")));
                screen.empty_help = "No gun of the run in hand.";
                if (gun == nullptr || def == nullptr) break;
                const int max = std::max(1, g->content->economy().upgrades.max_level);
                for (int level = 1; level <= max; ++level) {
                    Item item;
                    item.label = "LEVEL " + std::to_string(level) + (gun->level == level ? "   NOW" : "");
                    const std::string more = rm::DescribeLevelPerks(def->per_level, level - 1);
                    item.help = Plain("Damage +" + std::to_string(static_cast<int>(std::lround(rm::LevelDamageBonus(g->content->economy(), level) * 100.0))) +
                                      "%." + (more.empty() ? std::string() : " " + Capitalised(more) + "."));
                    screen.items.push_back(std::move(item));
                }
                break;
            }
            case ScreenId::MatchTestElement: {
                const rm::WeaponInstance* gun = TestElementGun();
                const rm::WeaponBaseDef* def = gun != nullptr ? g->content->FindWeapon(gun->base_id) : nullptr;
                screen.header = "TEST ELEMENT   " + Upper(Plain(def != nullptr ? def->name : std::string("NO GUN")));
                screen.empty_help = "No gun of the run in hand.";
                if (gun == nullptr) break;
                for (const TestElementOption& o : TestElementOptions()) {
                    const bool now = o.element ? !gun->elements.empty() && gun->elements.front() == *o.element && gun->element_evolved == o.evolved
                                               : gun->elements.empty();
                    Item item;
                    item.label = o.label + (now ? "   NOW" : "");
                    item.help = o.help;
                    if (o.element) item.color = ElementColour(*o.element);
                    screen.items.push_back(std::move(item));
                }
                break;
            }
            case ScreenId::MatchWait: {
                // M10: this player is done; the other still chooses.
                const int other = run.ActiveSeat() == 0 ? 2 : 1;
                screen.header = "WAITING FOR PLAYER " + std::to_string(other);
                const std::string who = "Player " + std::to_string(other);
                switch (run.phase()) {
                    case rm::Phase::RewardSelection: screen.empty_help = who + " is choosing a reward."; break;
                    case rm::Phase::Shop: screen.empty_help = who + " is still in the shop."; break;
                    case rm::Phase::RouteSelection: {
                        const int pick = RouteVotes(run).picks[static_cast<std::size_t>(std::min(run.ActiveSeat(), 3))];
                        const auto offers = run.Snapshot(Now()).route_offers;
                        screen.empty_help = (pick >= 0 && static_cast<std::size_t>(pick) < offers.size()
                                                 ? "You voted for " + Plain(offers[static_cast<std::size_t>(pick)].title) + ".\n"
                                                 : std::string()) +
                                            who + " is voting for the next route.";
                        break;
                    }
                    default: screen.empty_help = who + " is still choosing."; break;
                }
                break;
            }
            case ScreenId::MatchRunOver: {
                const rm::RunSnapshot s = run.Snapshot(Now());
                screen.header = "RUN COMPLETE";
                Item item;
                item.label = "FINISH";
                item.help = "All " + std::to_string(s.arena_count) + " arenas cleared.\n" +
                            Plural(s.credits_pending, "credit") + " banked when you leave.";
                screen.items.push_back(std::move(item));
                break;
            }
            case ScreenId::MatchRoute: {
                const rm::RunSnapshot s = run.Snapshot(Now());
                screen.header = "NEXT ROUTE";
                screen.empty_help = "No route to choose.";
                // M10: in split screen each player votes in turn; a pick already made is marked.
                const bool voting = run.SeatCount() > 1;
                if (voting) screen.header = "NEXT ROUTE   VOTE";
                // The run map's next arenas (M5.3): the arena and its tier, warmer for harder
                // tiers; the help names the route, its rewards and where it leads.
                int row = 0;
                for (const auto& o : s.route_offers) {
                    Item item;
                    item.label = Upper(Plain(o.title)) + (o.boss ? std::string("   BOSS")
                                                                 : o.tier > 0 ? "   TIER " + std::to_string(o.tier) : "");
                    if (voting) {
                        const ModState::RouteVote& vote = RouteVotes(run);
                        for (int seat = 0; seat < std::min(run.SeatCount(), 4); ++seat) {
                            if (seat != run.ActiveSeat() && vote.picks[static_cast<std::size_t>(seat)] == row) {
                                item.label += "   P" + std::to_string(seat + 1);
                            }
                        }
                    }
                    ++row;
                    if (o.tier == 2) item.color = 0xFFFFD27Fu;
                    if (o.tier >= 3 || o.boss) item.color = 0xFFFF7A5Cu;
                    item.help = Plain(o.detail);
                    screen.items.push_back(std::move(item));
                }
                break;
            }
            case ScreenId::Skins: {
                ScanModSkins();  // a mod unzipped while the game runs shows at once
                const auto characters = run.Characters();
                if (g->selectedCharacter < 0 || g->selectedCharacter >= static_cast<int>(characters.size())) break;
                const auto& c = characters[g->selectedCharacter];
                const rm::SkinAvailability* current = SelectedSkin(c);
                screen.header = "SKINS   " + Upper(c.name);
                const rm::CharacterDef* def = run.content().FindCharacter(c.id);
                for (const auto& s : c.skins) {
                    Item item;
                    item.label = Upper(s.name);
                    item.portrait = static_cast<int>(s.costume_index);
                    // M8: a skin with a build says what it does; the others what their trait does.
                    const rm::SkinDef* skinDef = def != nullptr ? rm::FindSkin(*def, s.id) : nullptr;
                    if (skinDef != nullptr && !skinDef->build.name.empty()) {
                        // A mod skin says MOD instead: its build is the outfit's it stands in for (in its help).
                        if (!skinDef->mod) item.label += " - " + Upper(Plain(skinDef->build.name));
                        item.icon = skinDef->build.icon;
                    }
                    std::string summary = skinDef != nullptr ? skinDef->build.summary : std::string();
                    if (summary.empty() && skinDef != nullptr && !skinDef->starting_passive.empty()) {
                        if (const rm::PerkDef* trait = run.content().FindPerk(skinDef->starting_passive)) summary = trait->description;
                    }
                    if (skinDef != nullptr && skinDef->mod) {
                        item.label += "   MOD";
                        // Its mod's own picture once its mod is found, locked or not (the user on the Deck, 2026-11-23: "sheva
                        // doesn't show its mod picture, shows fairy tale is that because its not recognized?": it was locked).
                        const auto pic = g_modPortraits.find(s.id);
                        if (ModReady(s.id) && pic != g_modPortraits.end()) item.portrait = pic->second;
                    }
                    if (s.gate == rm::CharacterGate::NotInstalled && skinDef != nullptr && skinDef->mod) {
                        // Not installed: where to get it (the menu's two help lines of 54).
                        item.locked = true;
                        const rm::SkinMod& mod = *skinDef->mod;
                        item.help = (mod.author.empty() ? std::string("A free mod on Nexus Mods.") : "A free mod by " + Plain(mod.author) + ".") +
                                    "\nPress to set it up: its page, where it goes, a check.";
                    } else if (s.gate == rm::CharacterGate::Selectable && SkinsClash(g->menuOtherSkin, s.id)) {
                        // M10: two outfits of one costume slot cannot be worn together when one is a mod's.
                        item.locked = true;
                        item.help = "Player " + std::string(g->menuPlayer == 1 ? "1" : "2") +
                                    " wears this costume slot already.\nA mod outfit replaces the slot, one file of the game.";
                    } else if (s.gate == rm::CharacterGate::Selectable) {
                        const bool selected = current != nullptr && current->id == s.id;
                        if (selected) item.label += "   SELECTED";
                        item.help = !summary.empty() ? Plain(summary)
                                    : selected       ? "Your skin for the next run."
                                                     : "Press to wear this skin.";
                    } else {
                        item.locked = true;
                        item.help = s.unlock_text.empty() ? "Locked." : s.unlock_text + ".";
                        const std::string progress =
                            s.challenge.target > 0 ? std::to_string(s.challenge.current) + " of " + std::to_string(s.challenge.target) + " done." : "";
                        const bool modSkin = skinDef != nullptr && skinDef->mod;
                        const std::string mod = !modSkin            ? ""
                                                : ModMissing(s.id)   ? "Press to get its mod ready."
                                                : ModReady(s.id)     ? "Its mod is ready."
                                                                     : "";
                        if (!progress.empty() || !mod.empty()) item.help += "\n" + progress + (progress.empty() || mod.empty() ? "" : " ") + mod;
                    }
                    screen.items.push_back(std::move(item));
                }
                break;
            }
            case ScreenId::Credits: {
                const auto& stats = profile.stats;
                screen.header = "CREDITS";
                screen.items = {
                    {Upper(CreditsLine()), "Earned by finishing runs. Spent on perks,\nweapons and characters.", false, 0,
                     "credits"},
                    {Upper(Plural(stats.credits_earned, "credit")) + " EARNED", "All credits earned by your runs so far.",
                     false, 0, "credits"},
                    {Upper(Plural(stats.runs_completed, "run")) + " COMPLETED", Plural(stats.runs_failed, "run") + " ended early.",
                     false, 0, "trophy"},
                    {Upper(Plural(stats.total_kills, "kill")), "Enemies killed in all runs.", false, 0, "crosshair"},
                    {"BEST RUN " + Upper(Plural(stats.best_arena, "arena")), "Most arenas cleared in one run.", false, 0, "flag"},
                    {Upper(Plural(stats.s_rank_arenas, "S rating")),
                     Plural(stats.no_damage_arenas, "arena") + " cleared without taking damage.", false, 0, "medal"},
                };
                if (const auto& last = run.last_summary()) {
                    screen.items.push_back({std::string("LAST RUN   ") + (last->completed ? "COMPLETE" : "OVER"),
                                            "The results of your last run. Press to see them.", false, 0, "clock"});
                }
                for (const auto& weapon : run.content().weapons()) {
                    if (!weapon.enabled || weapon.unlock_cost_credits <= 0) continue;
                    Item item;
                    const bool owned = profile.unlocked_weapons.count(weapon.id) > 0;
                    item.label = Upper(weapon.name) + (owned ? "   UNLOCKED" : "");
                    item.icon = WeaponIcon(weapon.category);
                    item.locked = !owned;
                    item.help = owned ? "This weapon can appear in your runs."
                                      : "Weapon. Unlock for " + Plural(weapon.unlock_cost_credits, "credit") + ".";
                    screen.items.push_back(std::move(item));
                }
                break;
            }
        }
        return screen;
    }

    nativemenu::Decision DecideLocked(ScreenId id, int index) {
        rm::RunController& run = *g->run;
        nativemenu::Decision d;
        auto purchase = [&](rm::UnlockKind kind, const std::string& unlockId, std::int64_t cost) {
            if (run.profile().credits.balance() < cost) {
                d.outcome = Outcome::Denied;
                return;
            }
            const auto receipt = run.PurchaseUnlock(kind, unlockId);
            Report(receipt.ok() ? rm::Status::Success() : receipt.status(), ("menu unlock " + unlockId).c_str());
            d.outcome = receipt.ok() ? Outcome::Refresh : Outcome::Denied;
        };
        switch (id) {
            case ScreenId::Main: {
                // CONTINUE RUN comes first while a run can go on; the other rows follow it (MainRows).
                const auto rows = MainRows(run);
                if (index < 0 || index >= static_cast<int>(rows.size())) break;
                const MainRow row = rows[static_cast<std::size_t>(index)];
                if (row == MainRow::Continue) {
                    if (!ContinueRun()) {
                        d.outcome = Outcome::Denied;
                        break;
                    }
                    d.outcome = Outcome::StartRun;
                    break;
                }
                if (row == MainRow::Players) {
                    g->coopPlayers = g->coopPlayers == 2 ? 1 : 2;
                    g->menuPlayer = 0;
                    RM_LOGI("menu: players %d", g->coopPlayers);
                    d.outcome = Outcome::Refresh;
                    break;
                }
                if (row == MainRow::PlayerOne || row == MainRow::PlayerTwo || row == MainRow::Characters) {
                    // M10: each player chooses on the same CHARACTERS and SKINS screens (MenuPlayerScope).
                    g->menuPlayer = row == MainRow::PlayerTwo ? 1 : 0;
                    d.outcome = Outcome::Push;
                    d.next = ScreenId::Characters;
                    break;
                }
                if (row == MainRow::Perks) {
                    g->menuPlayer = 0;
                    d.outcome = Outcome::Push;
                    d.next = g->coopPlayers == 2 && engine::Caps().splitScreen ? ScreenId::WhichPlayer : ScreenId::Perks;
                    break;
                }
                if (row == MainRow::Start && g->coopPlayers == 2 && PlayerTwoChoice(run.Characters()).skin.empty()) {
                    d.outcome = Outcome::Denied;  // no outfit player 2 can wear
                    break;
                }
                if (row == MainRow::MapEditor) {
                    d.outcome = Outcome::Push;
                    d.next = ScreenId::MapEditor;
                    break;
                }
                if (row == MainRow::Start) {
                    // The ladder: with more than one length open, RUN LENGTH picks it.
                    const auto lengths = run.LadderLengths();
                    const auto open = std::count_if(lengths.begin(), lengths.end(), [](const auto& l) { return l.open; });
                    if (open > 1) {
                        d.outcome = Outcome::Push;
                        d.next = ScreenId::RunLength;
                        break;
                    }
                    const auto first = std::find_if(lengths.begin(), lengths.end(), [](const auto& l) { return l.open; });
                    g->selectedLength = first == lengths.end() ? std::string() : first->id;
                    ArmFirstArena(run);
                    d.outcome = Outcome::StartRun;
                } else {
                    d.outcome = Outcome::Push;
                    d.next = ScreenId::Credits;
                }
                break;
            }
            case ScreenId::MapEditor: {
                // A run whose first arena is the chosen map (its shortest open length).
                const auto maps = EditorMaps();
                if (index < 0 || index >= static_cast<int>(maps.size())) break;
                const auto lengths = run.LadderLengths();
                const auto first = std::find_if(lengths.begin(), lengths.end(), [](const auto& l) { return l.open && !l.endless; });
                g->selectedLength = first == lengths.end() ? std::string() : first->id;
                g_forcedNextMap = maps[static_cast<std::size_t>(index)]->stage;
                mapeditor::EditorRunStarting();
                RM_LOGI("map editor: a run on map %d (%s)", g_forcedNextMap, maps[static_cast<std::size_t>(index)]->name.c_str());
                ArmFirstArena(run);
                d.outcome = Outcome::StartRun;
                break;
            }
            case ScreenId::WhichPlayer: {
                if (index < 0 || index > 1) break;
                g->menuPlayer = index;
                d.outcome = Outcome::Push;
                d.next = ScreenId::Perks;
                break;
            }
            case ScreenId::RunLength: {
                const auto lengths = run.LadderLengths();
                if (index < 0 || index >= static_cast<int>(lengths.size())) break;
                if (!lengths[static_cast<std::size_t>(index)].open) {
                    d.outcome = Outcome::Denied;
                    break;
                }
                g->selectedLength = lengths[static_cast<std::size_t>(index)].id;
                ArmFirstArena(run);
                d.outcome = Outcome::StartRun;
                break;
            }
            case ScreenId::Characters: {
                const auto characters = run.Characters();
                if (index < 0 || index >= static_cast<int>(characters.size())) break;
                const auto& c = characters[index];
                if (c.gate == rm::CharacterGate::NotInstalled) {
                    // A mod character without its mod: the MOD screen of its first mod skin.
                    if (const rm::CharacterDef* def = run.content().FindCharacter(c.id)) {
                        for (const rm::SkinDef& s : def->skins) {
                            if (s.mod) {
                                g_modSetupSkin = s.id;
                                break;
                            }
                        }
                    }
                    d.outcome = g_modSetupSkin.empty() ? Outcome::Denied : Outcome::Push;
                    d.next = ScreenId::ModSetup;
                    break;
                }
                if (c.gate == rm::CharacterGate::Selectable) {
                    if (g->selectedCharacter != index) g->selectedSkin.clear();
                    g->selectedCharacter = index;
                    d.outcome = Outcome::Push;
                    d.next = ScreenId::Skins;
                } else if (c.gate == rm::CharacterGate::Locked && c.unlock_cost_credits > 0) {
                    purchase(rm::UnlockKind::Character, c.id, c.unlock_cost_credits);
                } else if (c.gate == rm::CharacterGate::Locked) {
                    // Locked, with a mod skin whose mod is missing: its MOD screen, to get it ready meanwhile.
                    g_modSetupSkin.clear();
                    if (const rm::CharacterDef* def = run.content().FindCharacter(c.id)) {
                        for (const rm::SkinDef& sd : def->skins) {
                            if (sd.mod && ModMissing(sd.id) && g_modSetupSkin.empty()) g_modSetupSkin = sd.id;
                        }
                    }
                    d.outcome = g_modSetupSkin.empty() ? Outcome::Denied : Outcome::Push;
                    d.next = ScreenId::ModSetup;
                } else {
                    d.outcome = Outcome::Denied;
                }
                break;
            }
            case ScreenId::Perks: {
                if (index == static_cast<int>(kSlotCategories.size())) {
                    d.outcome = Outcome::Push;
                    d.next = ScreenId::Skins;
                    break;
                }
                if (index < 0 || index >= static_cast<int>(kSlotCategories.size())) break;
                g->perkCategory = kSlotCategories[static_cast<std::size_t>(index)];
                d.outcome = Outcome::Push;
                d.next = ScreenId::PerkList;
                break;
            }
            case ScreenId::PerkList: {
                const std::string character = SelectedCharacterId(run);
                const auto perks = MenuPerks(run, g->perkCategory);
                if (character.empty() || index < 0 || index >= static_cast<int>(perks.size())) break;
                const rm::PerkDef& perk = *perks[static_cast<std::size_t>(index)];
                if (perk.unlock_cost_credits > 0 && !run.profile().unlocked_perks.count(perk.id)) {
                    purchase(rm::UnlockKind::Perk, perk.id, perk.unlock_cost_credits);
                    break;
                }
                const rm::PerkDef* equipped = run.EquippedPerk(character, g->perkCategory);
                const rm::Status status = equipped != nullptr && equipped->id == perk.id
                                              ? run.UnequipPerk(character, g->perkCategory)
                                              : run.EquipPerk(character, perk.id);
                RM_LOGI("menu %s %s for %s -> %s", equipped != nullptr && equipped->id == perk.id ? "unequip" : "equip",
                        perk.id.c_str(), character.c_str(), status.ok() ? "ok" : status.message.c_str());
                d.outcome = status.ok() ? Outcome::Refresh : Outcome::Denied;
                break;
            }
            case ScreenId::MatchResults: {
                if (index < 0) break;  // cancel does nothing here
                const rm::Status s = run.ContinueToRewards();
                Report(s, "continue");
                if (!s.ok()) { d.outcome = Outcome::Denied; break; }
                d.outcome = Outcome::Push;
                d.next = run.phase() == rm::Phase::RewardSelection ? ScreenId::MatchRewards : ScreenId::MatchRunOver;
                if (!run.PendingElementChoices().empty()) {  // a chest refined a gun to Epic in the arena
                    g_elementNext = d.next;
                    d.next = ScreenId::MatchElement;
                }
                break;
            }
            case ScreenId::MatchElement: {
                const auto pending = run.PendingElementChoices();
                if (!pending.empty()) {
                    if (index < 0) {  // it has to be chosen
                        d.outcome = Outcome::Denied;
                        break;
                    }
                    const rm::ElementChoice& c = pending.front();
                    const int option = index < static_cast<int>(c.offer.size()) ? index : -1;
                    const rm::Status st = run.ChooseElement(c.instance_id, option);
                    Report(st, "choose element");
                    if (!st.ok()) {
                        d.outcome = Outcome::Denied;
                        break;
                    }
                    std::string chosen;
                    for (const auto& w : run.state().weapons) {
                        if (w.instance_id == c.instance_id && !w.elements.empty()) chosen = std::string(rm::ElementName(w.elements.front()));
                    }
                    RM_LOGI("element: %s gets %s (%s%s)", c.base_id.c_str(), chosen.c_str(), option < 0 ? "random" : "chosen",
                            c.evolved ? ", evolved" : "");
                    if (const rm::ElementDef* el = rm::ParseElement(chosen) ? g->content->FindElement(*rm::ParseElement(chosen), c.evolved) : nullptr) {
                        g->toasts.Push(el->name + (option < 0 ? " (random)" : ""));
                    }
                    if (!run.PendingElementChoices().empty()) {
                        d.outcome = Outcome::Refresh;
                        break;
                    }
                }
                if (g_elementNext && !splitDecide_) {
                    d.outcome = Outcome::Push;
                    d.next = *g_elementNext;
                } else {
                    d.outcome = Outcome::Back;  // M10: on a player's own screens, where the run has them next
                }
                g_elementNext.reset();
                break;
            }
            case ScreenId::MatchRewards: {
                if (index < 0) break;
                const rm::RunSnapshot s = run.Snapshot(Now());
                const int offers = static_cast<int>(s.reward_offers.size());
                if (index < offers) {
                    const rm::Status st = run.ChooseReward(static_cast<std::size_t>(index));
                    Report(st, "choose reward");
                    if (!st.ok()) { d.outcome = Outcome::Denied; break; }
                    const rm::OfferView& o = s.reward_offers[static_cast<std::size_t>(index)];
                    RM_LOGI("reward chosen: %s %s (%s): %s", o.kind.c_str(), o.title.c_str(), o.rarity.c_str(), o.detail.c_str());
                    if (run.phase() == rm::Phase::RewardSelection && run.PendingElementChoices().empty()) {
                        d.outcome = Outcome::Refresh;  // M10: the other player's turn
                        break;
                    }
                    d.outcome = Outcome::Push;
                    d.next = run.phase() == rm::Phase::Shop             ? ScreenId::MatchShop
                             : run.phase() == rm::Phase::RewardSelection ? ScreenId::MatchRewards
                                                                         : ScreenId::MatchRunOver;
                    if (!run.PendingElementChoices().empty()) {  // refined to Epic: its element first
                        g_elementNext = d.next;
                        d.next = ScreenId::MatchElement;
                    }
                } else if (index == offers && s.reroll_tokens > 0) {
                    const rm::Status st = run.RerollReward();
                    Report(st, "reroll");
                    d.outcome = st.ok() ? Outcome::Refresh : Outcome::Denied;
                } else if (offers == 0) {
                    d.outcome = Outcome::Close;
                }
                break;
            }
            case ScreenId::MatchShop: {
                const rm::RunSnapshot s = run.Snapshot(Now());
                const int offers = static_cast<int>(s.shop_offers.size());
                if (index >= 0 && index < offers) {
                    const rm::Status st = run.Purchase(static_cast<std::size_t>(index));
                    Report(st, "purchase");
                    if (!st.ok()) g->toasts.Push(st.message);
                    if (st.ok()) {
                        const rm::OfferView& o = s.shop_offers[static_cast<std::size_t>(index)];
                        RM_LOGI("shop: bought %s %s (%s) for %lld", o.kind.c_str(), o.title.c_str(), o.rarity.c_str(),
                                static_cast<long long>(o.price));
                    }
                    d.outcome = st.ok() ? Outcome::Refresh : Outcome::Denied;
                    if (st.ok() && !run.PendingElementChoices().empty()) {  // refined to Epic: its element, then back here
                        g_elementNext.reset();
                        d.outcome = Outcome::Push;
                        d.next = ScreenId::MatchElement;
                    }
                    break;
                }
                const int rerollRow = s.restock_price >= 0 ? 1 : 0;
                if (rerollRow && index == offers) {  // NEW STOCK
                    const rm::Status st = run.RerollShop();
                    Report(st, "reroll shop");
                    if (st.ok()) RM_LOGI("shop: new stock (%lld supplies)", static_cast<long long>(s.restock_price));
                    d.outcome = st.ok() ? Outcome::Refresh : Outcome::Denied;
                    break;
                }
                if (index == offers + rerollRow) {  // ORGANIZE INVENTORY
                    // The game's own Organize/Buy screen when it can open here (M7.1); the mod's
                    // grid screen otherwise (it lists the storage too). The storage's guns are seen there.
                    StashGunsSeen();
                    if (NativeItemBoxReady() && run.SeatCount() < 2) {
                        g->itemBoxRequested = true;
                        g->itemBoxSeat = g->run->ActiveSeat();  // M10: this player's grid in the screen
                        d.outcome = Outcome::Close;
                        break;
                    }
                    g->organizePick = -1;
                    d.outcome = Outcome::Push;
                    d.next = ScreenId::MatchOrganize;
                    break;
                }
                // "Leave shop" row or cancel.
                const rm::Status st = run.LeaveShop();
                Report(st, "leave shop");
                if (!st.ok()) { d.outcome = Outcome::Denied; break; }
                if (run.phase() == rm::Phase::Shop) {
                    d.outcome = Outcome::Refresh;  // M10: the other player's shop
                    break;
                }
                d.outcome = Outcome::Push;
                d.next = ScreenId::MatchRoute;
                break;
            }
            case ScreenId::MatchOrganize: {
                const auto grid = ReadGrid();
                const auto stash = StashRecords();
                int& pick = g->organizePick;
                if (index < 0) {  // cancel: drop the picked item, or back to the shop
                    if (pick >= 0) {
                        pick = -1;
                        d.outcome = Outcome::Refresh;
                    } else {
                        d.outcome = Outcome::Back;
                    }
                    break;
                }
                const auto rows = OrganizeRows(pick, static_cast<int>(stash.size()));
                if (index >= static_cast<int>(rows.size())) break;
                const OrganizeRow row = rows[static_cast<std::size_t>(index)];
                const bool pickedCell = pick >= 0 && pick < kGridCells;
                const bool pickedStash = pick >= kStashPick;
                std::string why;
                d.outcome = Outcome::Refresh;
                if (row.kind == OrganizeRow::Cell) {
                    if (pickedStash) {
                        if (!TakeFromStash(pick - kStashPick, why)) {
                            d.outcome = Outcome::Denied;
                            if (!why.empty()) g->toasts.Push(why);
                        }
                        pick = -1;
                    } else if (!pickedCell) {
                        if (!grid[static_cast<std::size_t>(row.index)].record) {
                            d.outcome = Outcome::Denied;
                            break;
                        }
                        pick = row.index;
                    } else if (pick == row.index) {
                        pick = -1;
                    } else {
                        SwapGridCells(pick, row.index);
                        pick = -1;
                    }
                } else if (row.kind == OrganizeRow::Stash) {
                    if (pickedCell) {
                        if (!PutCellInStash(pick, why)) d.outcome = Outcome::Denied;
                        if (!why.empty()) g->toasts.Push(why);
                        pick = -1;
                    } else {
                        pick = kStashPick + row.index == pick ? -1 : kStashPick + row.index;
                    }
                } else if (row.kind == OrganizeRow::ToStorage) {
                    if (!PutCellInStash(pick, why)) d.outcome = Outcome::Denied;
                    if (!why.empty()) g->toasts.Push(why);
                    pick = -1;
                } else {
                    const std::int64_t paid = pickedCell ? SellCell(pick) : SellStash(pick - kStashPick);
                    if (paid <= 0) d.outcome = Outcome::Denied;
                    else g->toasts.Push("Sold for " + std::to_string(paid) + (paid == 1 ? " supply" : " supplies"));
                    pick = -1;
                }
                break;
            }
            case ScreenId::MatchRoute: {
                if (index < 0) break;
                int pick = index;
                if (run.SeatCount() > 1) {
                    // M10: this player's vote; the next player's turn until everyone voted.
                    ModState::RouteVote& vote = RouteVotes(run);
                    const int seat = std::clamp(run.ActiveSeat(), 0, 3);
                    vote.picks[static_cast<std::size_t>(seat)] = index;
                    RM_LOGI("route: player %d votes for choice %d", seat + 1, index + 1);
                    pick = SettleRouteVote(run);
                    if (pick < 0) {
                        d.outcome = Outcome::Refresh;
                        break;
                    }
                }
                const rm::Status st = run.ChooseRoute(static_cast<std::size_t>(pick));
                Report(st, "choose route");
                if (st.ok()) {
                    RM_LOGI("route: choice %d of %zu, %s on stage %d (layer %d node %d)", pick + 1,
                            run.RouteChoices().size(), run.state().route_id.c_str(), run.PlannedMapKey(),
                            run.state().map_layer, run.state().map_node);
                } else {
                    g->routeVote.picks.fill(-1);  // a refused route: everyone votes again
                }
                d.outcome = st.ok() ? Outcome::Close : Outcome::Denied;
                break;
            }
            case ScreenId::MatchRunOver: {
                if (index < 0) break;
                d.outcome = Outcome::Close;  // the tick then banks the run and lets the match end
                break;
            }
            case ScreenId::ModSetup: {
                const rm::SkinDef* skin = FindModSkin(g_modSetupSkin);
                if (index < 0 || skin == nullptr) {
                    d.outcome = Outcome::Back;
                    break;
                }
                if (index == 0) {
                    OpenModPage(*skin->mod);
                    d.outcome = Outcome::Refresh;
                } else if (index == 1) {
                    std::error_code ec;
                    std::filesystem::create_directories(ModsFolder(), ec);
                    const std::wstring folder = ModsFolder().wstring();
                    ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    RM_LOGI("mods: the mods folder opened for %s", skin->id.c_str());
                    d.outcome = Outcome::Refresh;
                } else {
                    ScanModSkins();
                    const auto missing = g_modMissing.find(skin->id);
                    const bool ready = missing != g_modMissing.end() && missing->second.empty();
                    if (ready) {
                        g->toasts.Push(Plain(skin->name) + ": its mod is ready");
                        d.outcome = Outcome::Back;
                    } else {
                        d.outcome = Outcome::Refresh;
                    }
                }
                break;
            }
            case ScreenId::MatchTester: {
                if (index < 0) {
                    d.outcome = Outcome::Back;
                    break;
                }
                if (index > 0 && TestElementGun() == nullptr) {
                    d.outcome = Outcome::Denied;
                    break;
                }
                d.outcome = Outcome::Push;
                d.next = index == 0 ? ScreenId::MatchTestWeapon : index == 1 ? ScreenId::MatchTestLevel : ScreenId::MatchTestElement;
                break;
            }
            case ScreenId::MatchTestWeapon: {
                const auto options = TestWeaponOptions();
                if (index < 0 || index >= static_cast<int>(options.size())) {
                    d.outcome = Outcome::Back;
                    break;
                }
                const rm::WeaponBaseDef* w = options[static_cast<std::size_t>(index)];
                if (!WeaponModelLoaded(static_cast<std::uint32_t>(w->game_item))) {
                    d.outcome = Outcome::Denied;
                    break;
                }
                const rm::Status st = run.TesterSetWeapon(w->id);
                Report(st, "tester weapon");
                if (!st.ok()) {
                    d.outcome = Outcome::Denied;
                    break;
                }
                RequestTesterWeapon(w->id);
                RM_LOGI("tester: the gun is now %s", w->id.c_str());
                g->toasts.Push(Plain(w->name));
                d.outcome = Outcome::Back;
                break;
            }
            case ScreenId::MatchTestLevel: {
                const rm::WeaponInstance* gun = TestElementGun();
                if (index < 0 || gun == nullptr) {
                    d.outcome = Outcome::Back;
                    break;
                }
                const std::string gunId = gun->base_id;
                const rm::Status st = run.DevSetWeaponLevel(gunId, index + 1);
                Report(st, "tester level");
                if (!st.ok()) {
                    d.outcome = Outcome::Denied;
                    break;
                }
                RM_LOGI("tester: %s at level %d", gunId.c_str(), index + 1);
                g->toasts.Push("Level " + std::to_string(index + 1));
                d.outcome = Outcome::Back;
                break;
            }
            case ScreenId::MatchTestElement: {
                const rm::WeaponInstance* gun = TestElementGun();
                const auto options = TestElementOptions();
                if (index < 0 || gun == nullptr || index >= static_cast<int>(options.size())) {
                    d.outcome = Outcome::Back;
                    break;
                }
                const TestElementOption& o = options[static_cast<std::size_t>(index)];
                const std::string gunId = gun->base_id;
                const rm::Status st = run.TesterSetElement(gunId, o.element, o.evolved);
                Report(st, "tester element");
                if (!st.ok()) {
                    d.outcome = Outcome::Denied;
                    break;
                }
                RM_LOGI("tester: %s gets %s", gunId.c_str(), o.label.c_str());
                g->toasts.Push(Capitalised(Plain(o.label)));
                d.outcome = Outcome::Back;
                break;
            }
            case ScreenId::MatchWait:
                break;  // M10: nothing to choose while the other player chooses
            case ScreenId::RunResults:
                d.outcome = Outcome::Back;
                break;
            case ScreenId::Skins: {
                const auto characters = run.Characters();
                if (g->selectedCharacter < 0 || g->selectedCharacter >= static_cast<int>(characters.size())) break;
                const auto& skins = characters[g->selectedCharacter].skins;
                if (index < 0 || index >= static_cast<int>(skins.size())) break;
                if (skins[index].gate == rm::CharacterGate::Selectable && SkinsClash(g->menuOtherSkin, skins[index].id)) {
                    d.outcome = Outcome::Denied;  // the other player's outfit takes its costume slot
                } else if (skins[index].gate == rm::CharacterGate::Selectable) {
                    g->selectedSkin = skins[index].id;
                    d.outcome = Outcome::Refresh;
                } else if (skins[index].gate == rm::CharacterGate::NotInstalled ||
                           (skins[index].gate == rm::CharacterGate::Locked && ModMissing(skins[index].id))) {
                    // A mod skin without its mod, locked or not: the MOD screen (its page, the mods folder, a check).
                    g_modSetupSkin = skins[index].id;
                    d.outcome = Outcome::Push;
                    d.next = ScreenId::ModSetup;
                } else {
                    d.outcome = Outcome::Denied;
                }
                break;
            }
            case ScreenId::Credits: {
                int row = 6;  // rows before the weapon list
                if (run.last_summary()) {
                    if (index == row) {
                        d.outcome = Outcome::Push;
                        d.next = ScreenId::RunResults;
                        break;
                    }
                    ++row;
                }
                for (const auto& weapon : run.content().weapons()) {
                    if (!weapon.enabled || weapon.unlock_cost_credits <= 0) continue;
                    if (row++ != index) continue;
                    if (!run.profile().unlocked_weapons.count(weapon.id)) {
                        purchase(rm::UnlockKind::Weapon, weapon.id, weapon.unlock_cost_credits);
                    }
                    break;
                }
                break;
            }
        }
        return d;
    }
};

MenuModel g_menuModel;

// Native menu flow: the run starts with the match, using the character the
// player picked in the game's own character select.
// The run's map (M5.3), one line per layer: "stage route" per node, "->" its links.
void LogRunMap() {
    const auto& layers = g->run->state().run_map.layers;
    for (std::size_t l = 0; l < layers.size(); ++l) {
        std::string line;
        for (std::size_t n = 0; n < layers[l].size(); ++n) {
            const rm::RunMapNode& node = layers[l][n];
            line += (n > 0 ? " | " : "") + std::to_string(node.map_key) + " " + node.route_id;
            for (const std::string& guest : node.guests) line += " +" + guest;
            if (!node.next.empty()) {
                line += " ->";
                for (const int next : node.next) line += " " + std::to_string(next);
            }
        }
        RM_LOGI("run map: arena %zu: %s", l + 1, line.c_str());
    }
}

// M10: the pads, when the lobby did not tell (WatchLobbyPads): player 2 the last connected XInput
// pad, player 1 the first other one (none: the keyboard). Then the lobby's fields with both players
// in: the later arenas skip the lobby with them.
void RecordCoopLobby() {
    if (g->p2Pad < 0) {
        for (int user = 3; user >= 0 && g->p2Pad < 0; --user) {
            if (XInputConnected(user)) g->p2Pad = user;
        }
    }
    if (g->p1Pad < -1) {
        g->p1Pad = -1;
        for (int user = 0; user < 4 && g->p1Pad < 0; ++user) {
            if (user != g->p2Pad && XInputConnected(user)) g->p1Pad = user;
        }
    }
    RM_LOGI("co-op: pads: player 1 %s, player 2 %s", g->p1Pad >= 0 ? ("XInput user " + std::to_string(g->p1Pad)).c_str() : "keyboard",
            g->p2Pad >= 0 ? ("XInput user " + std::to_string(g->p2Pad)).c_str() : "unknown");
    const auto gw = ReadOr<std::uintptr_t>(ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0) + re5::off::kGameWork, 0);
    std::vector<std::pair<int, std::uint32_t>> fields;
    for (const int off : {0x490, 0x494, 0x610, 0x614, 0x618, 0x61C, 0x620, 0x624, 0x654, 0x658}) {
        fields.emplace_back(off, gw ? ReadOr<std::uint32_t>(gw + static_cast<std::size_t>(off), 0) : 0);
    }
    autopilot::SetLobby(fields);
}

// M10: the split-screen match's second player joins the run. Their character is the match's
// slot-1 class (a mod character in its costume when player 2 chose one), the skin player 2 chose
// when the lobby kept its costume, else that class's own outfit in the costume the lobby left.
void JoinPlayerTwo(rm::RunController& run) {
    const auto players = engine::ReadPlayers();
    const engine::PlayerInfo* two = nullptr;
    for (const auto& p : players.players) {
        if (p.object && p.slot == 1 && p.control == 0) two = &p;
    }
    if (two == nullptr) {
        RM_LOGW("co-op: no second player in this match (players %d); the run is solo", players.count);
        g->toasts.Push("Rogue Mercenaries: player 2 did not join; the run is solo");
        return;
    }
    const auto gw = ReadOr<std::uintptr_t>(ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0) + re5::off::kGameWork, 0);
    const int costume = gw ? ReadOr<std::int32_t>(gw + re5::off::kGameWorkCharacter + 4, -1) : -1;
    const std::string classCharacter = engine::CharacterIdForClass(two->className);
    const PlayerTwoPick choice = PlayerTwoChoice(run.Characters());
    std::string character = classCharacter;
    std::string skin;
    if (!choice.skin.empty() && choice.costume == costume && PlaysAs(classCharacter, choice.character, choice.skin)) {
        character = choice.character;
        skin = choice.skin;
    } else if (const rm::CharacterDef* def = g->content->FindCharacter(classCharacter)) {
        for (const rm::SkinDef& s : def->skins) {
            if (!s.mod && s.costume_index == costume && skin.empty()) skin = s.id;
        }
    }
    const rm::Status status = run.AddSeat(character, skin);
    Report(status, ("co-op: player 2 joins as " + character + " (" + (skin.empty() ? std::string("default") : skin) + ")").c_str());
    if (!status.ok()) {
        g->toasts.Push("Rogue Mercenaries: player 2 could not join: " + status.message);
        return;
    }
    g->p2Costume = costume;
    RecordCoopLobby();
    g->toasts.Push("Rogue Mercenaries: player 2 joined the run");
}

void HandleNativeMenu(double now) {
    nativemenu::SetModel(&g_menuModel);
    matchui::SetModel(&g_menuModel);
    if (nativemenu::TakeChosen()) {
        g->rogueModePending = true;
        const bool two = (g->coopPlayers == 2 || g->coopLobbyNeeded) && engine::Caps().splitScreen;
        bool pad = false;
        for (int user = 0; user < 4 && !pad; ++user) pad = XInputConnected(user);
        g->toasts.Push(!two ? "Rogue Mercenaries: choose Solo, a stage and Chris or Sheva"
                       : pad ? "Rogue Mercenaries: two players. Player 2 plays on the last controller connected"
                             : "Rogue Mercenaries: two players, no controller found. Player 2 presses START to join, then both ready");
    }
    if (!g->rogueModePending) return;
    rm::RunController& run = *g->run;
    if (nativemenu::MenuAtInput() && run.phase() == rm::Phase::Idle && run.state().arena_index == 0) {
        g->rogueModePending = false;  // backed out to the Play menu
        autopilot::Disarm("back at the Play menu");
        host::SetStageOverride(-1);
        return;
    }
    if (nativemenu::MenuAtInput() && g->coopLobbyNeeded && run.HasActiveRun()) {
        g->rogueModePending = false;
        g->coopLobbyNeeded = false;
        g->transition = {};
        autopilot::Disarm("back at the Play menu");
        host::SetStageOverride(-1);
        Report(run.SuspendRun(now), "suspend run (its lobby was left)");
        RM_LOGI("co-op: the resumed run's lobby was left; the run waits on CONTINUE RUN");
        return;
    }
    if (!g->match.inMatch) return;
    g->rogueModePending = false;
    if (run.HasActiveRun()) return;  // continue the run already in progress
    if (g->match.localCharacter.empty()) {
        g->toasts.Push("Rogue Mercenaries: this character is not supported");
        return;
    }
    LARGE_INTEGER counter;
    QueryPerformanceCounter(&counter);
    const auto seed = static_cast<std::uint64_t>(counter.QuadPart) ^ 0x9E3779B97F4A7C15ull;
    run.SetArenaPool(RotationMaps(), CurrentMapKey());  // the run map starts where the match is
    const std::string runCharacter = MatchRunCharacter(g->match.localCharacter);  // Leon in Chris's costume
    const rm::Status status = run.StartRun(runCharacter, seed, SkinForRun(run.Characters(), runCharacter), g->selectedLength);
    Report(status, ("start run (" + runCharacter + ")").c_str());
    if (!status.ok()) {
        g->toasts.Push("Rogue Mercenaries: " + status.message);
        return;
    }
    if (g->coopPlayers == 2 && engine::Caps().splitScreen) JoinPlayerTwo(run);
    if (g->content->economy().ladder.enabled) {
        std::string beaten;
        for (const std::string& key : run.profile().stats.bosses_beaten) beaten += (beaten.empty() ? "" : ", ") + key;
        RM_LOGI("ladder: %s run, %d arenas; bosses beaten: %s", run.state().length_id.c_str(), run.state().arena_count,
                beaten.empty() ? "none" : beaten.c_str());
    }
    LogRunMap();
    for (const auto& perk : g->settings.devGrantPerks) {
        Report(run.DevGrantPerk(perk), ("dev grant " + perk).c_str());
    }
    (void)now;
}

// Puts `count` of game item `id` into the local player's inventory through the
// game's own helpers (verified: AddToStacks tops up a stack, Create makes a
// new slot the way PickUpItem does). Returns false when nothing could be placed.
// Base id (weapons.json) of the weapon in the player's hands: the inventory record flagged as
// equipped, mapped through the weapons' game_item ids. Empty when unknown.
std::optional<std::string> EquippedWeaponBaseId() {
    const auto player = engine::LocalPlayer();
    if (!engine::Caps().inventory || !player) return std::nullopt;
    const auto inv = player + re5::off::kPlayerInventory;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1) continue;
        if (ReadOr<std::int32_t>(slot + re5::off::kSlotEquipped, 0) != 1) continue;
        const auto id = SlotItemId(slot);
        if ((id >> 8) != 1) continue;
        if (const rm::WeaponBaseDef* w = WeaponForItem(id)) return w->id;
        return std::nullopt;
    }
    return std::nullopt;
}

// Enemies seen alive this arena, for deaths that never pass the damage hook (a plaga burnt by
// a flash grenade, a fall): health going to zero, or vanishing after being alive a while.
struct EnemyTrack {
    int hp = 0;
    int max = 0;
    double firstSeen = 0.0;
    double lastSeen = 0.0;
};
std::unordered_map<std::uintptr_t, EnemyTrack> g_enemyTracks;
// A boss's adds alive this match (MapBoss phases): their own falls and holds (with the boss code).
std::set<std::uintptr_t> g_bossAddUnits;
bool QuietAdd(std::uintptr_t unit);  // a boss's add that is a boss itself (its end is the mod's)
bool BossGoesDown(std::uintptr_t unit, double now);
void QueueAddFall(std::uintptr_t unit, double now);

// The director's units that died this match (DriveZeroHealth looks after these only, never a
// boss's parts or the stage's own units); one seen alive again is another unit at that address.
std::set<std::uintptr_t> g_directorDead;

// The run's id of a dying enemy: the director's own id for its units (reported once), the
// unit address and max health for anything else.
std::string EnemyKillId(std::uintptr_t enemy, int maxHp) {
    if (const auto it = g->directorUnits.find(enemy); it != g->directorUnits.end()) {
        std::string id = std::move(it->second);
        g->directorUnits.erase(it);
        g_directorDead.insert(enemy);
        if (enemy == g->boss.unit) {
            g->boss.unit = 0;
            g->boss.dead = true;
            g->boss.fallen = enemy;
            g->boss.diedAt = Now();
        }
        return id;
    }
    char id[32];
    std::snprintf(id, sizeof(id), "em_%08X_%d", static_cast<unsigned>(enemy), maxHp);
    return id;
}

// Enemies a build special hurt (M8: Twin Fury, Backup), the mod's elements burnt, or the player
// hit, and when: a death within kSpecialKillCredit is the player's (a Majini the flamethrower set
// burning dies of the game's own fire, outside any hit, about 4 s later).
std::map<std::uintptr_t, double> g_specialVictims;
// The rarity remake's element statuses (defined with DriveElements).
bool FrozenNow(std::uintptr_t enemy, double now);
void QueueProcs(std::uintptr_t enemy, const std::vector<rm::WeaponProc>& procs);
void PlagueOnDeath(std::uintptr_t enemy, int maxHp, double now);
constexpr double kSpecialKillCredit = 6.0;
void BuildKillNotice(const rm::KillOutcome& outcome, double now);

std::uintptr_t EquippedGunSlot();             // below
bool LevelLog(const std::string& what);      // below
// A build's kill refill (Scavenger, the user 2026-11-24: "killing enemies refills current weapon (not completely) on
// chance"): `fraction` of the gun in hand's magazine back, at most to full.
void RefillHeldGun(double fraction) {
    if (fraction <= 0.0) return;
    const std::uintptr_t slot = EquippedGunSlot();
    const int max = slot ? ReadOr<std::int32_t>(slot + re5::off::kSlotMax, 0) : 0;
    const int count = slot ? ReadOr<std::int32_t>(slot + re5::off::kSlotCount, 0) : 0;
    if (!slot || max <= 1 || count >= max) return;
    const int add = std::max(1, static_cast<int>(std::ceil(max * fraction)));
    const int now = std::min(max, count + add);
    if (SafeStore<std::int32_t>(slot + re5::off::kSlotCount, now) && LevelLog("kill_refill")) {
        RM_LOGI("build: a kill refills %04X %d -> %d of %d", ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0), count, now, max);
    }
}

void ReportEnemyDeath(std::uintptr_t enemy, int maxHp, double now, const char* how) {
    rm::KillEvent kill;
    kill.now = now;
    const auto victim = g_specialVictims.find(enemy);
    kill.by_player = victim != g_specialVictims.end() && now - victim->second < kSpecialKillCredit;
    if (kill.by_player) {
        kill.was_melee = false;
        kill.enemy_class = engine::ClassName(enemy);
        kill.target_hp_max = maxHp;
        kill.target_frozen = FrozenNow(enemy, now);  // a frozen one shatters (rm::ProcKind::Shatter)
    }
    kill.target_is_boss = enemy == g->boss.unit;
    if (g_bossAddUnits.erase(enemy) > 0) QueueAddFall(enemy, now);  // an add that is a boss falls as one
    kill.enemy_id = EnemyKillId(enemy, maxHp);
    PlagueOnDeath(enemy, maxHp, now);
    const rm::KillOutcome out = g->run->OnEnemyKilled(kill);
    if (!out.procs.empty()) QueueProcs(enemy, out.procs);
    RefillHeldGun(out.refill_fraction);
    if (out.counted) {
        RM_LOGI("enemy %08X died (%s): counted, %d remain%s", static_cast<unsigned>(enemy), how, out.remaining,
                kill.by_player ? " (by the special)" : "");
    }
    if (kill.by_player) BuildKillNotice(out, now);
}

void DetectEnemyDeaths(double now) {
    if (!g->match.inMatch || g->run->phase() != rm::Phase::ArenaActive) {
        g_enemyTracks.clear();
        return;
    }
    const auto states = engine::ReadEnemyStates();
    for (const engine::EnemyState& e : states) {
        auto it = g_enemyTracks.find(e.object);
        if (it == g_enemyTracks.end()) {
            if (e.hp > 0) g_enemyTracks[e.object] = EnemyTrack{e.hp, e.max, now, now};
            continue;
        }
        EnemyTrack& t = it->second;
        // A boss with a phase left goes down instead of dying (MapBoss phases): no death to report. The
        // boss counts dead at 1 health: Wesker's own damage stops there (a rocket took him from 8500 to 1
        // and he fought on, 2026-11-22; his death is the story's).
        const int floor = e.object == g->boss.unit || QuietAdd(e.object) ? 1 : 0;
        if (t.hp > floor && e.hp <= floor && !BossGoesDown(e.object, now)) {
            ReportEnemyDeath(e.object, t.max, now, floor > 0 ? "health reached 1 (a boss)" : "health reached zero");
        }
        t.hp = e.hp;
        t.lastSeen = now;
    }
    for (auto it = g_enemyTracks.begin(); it != g_enemyTracks.end();) {
        if (it->second.lastSeen < now) {
            if (it->second.hp > 0 && now - it->second.firstSeen > 1.0) {
                ReportEnemyDeath(it->first, it->second.max, now, "removed from the enemy list");
            }
            it = g_enemyTracks.erase(it);
        } else {
            ++it;
        }
    }
}

// A weapon's model is loaded in this match: the character's own loadout put it there, or its
// class archive is in the loader's lists (M3 preloads every gun of the content in a run).
// The grenade launcher's record id stands for the item it is made from (MakeItemId).
bool WeaponModelLoaded(std::uint32_t id) {
    if (g->loadedWeaponItems.count(id) || g->loadedWeaponItems.count(RecordItemId(id))) return true;
    const std::uint32_t make = MakeItemId(id);
    return resources::Available() && (make >> 8) == 1 && resources::WeaponLoaded(static_cast<std::uint16_t>(make));
}

// The weapons rewards, the shop and chests may hand out: those whose model is loaded.
void RefreshPlaceableWeapons() {
    rm::StringSet placeable;
    std::string names;
    for (const rm::WeaponBaseDef& w : g->content->weapons()) {
        if (w.game_item >= 0 && WeaponModelLoaded(static_cast<std::uint32_t>(w.game_item))) {
            placeable.insert(w.id);
            names += " " + w.id;
        }
    }
    RM_LOGI("inventory: %zu weapons placeable in the run:%s", placeable.size(), names.c_str());
    g->run->SetPlaceableWeapons(std::move(placeable));
}

void ForgetBackGun(std::uintptr_t record, const char* why);  // the inventory's stale back gun, below

// Returns the units placed (stacked or in new slots); 0 when nothing fit or no player.
void ClearSlot(std::uintptr_t slot);  // below, with the loadout's strip

// The starting guns a supply perk's gun of their kind replaced (rm::RunController::StartingGunReplacedBy).
struct StartGunSwap {
    std::string runId;
    int seat = 0;
    std::uint32_t oldItem = 0;  // the gun the costume held
    std::string newBase;        // the perk's (weapons.json id)
    double since = 0.0;
    bool handed = false;        // the hands took the new one
};
std::vector<StartGunSwap> g_startGunSwaps;

int GiveItem(const char* source, std::int64_t gameItem, int count) {
    const auto player = engine::LocalPlayer();
    if (!engine::Caps().inventory || !player || gameItem < 0 || count <= 0) return 0;
    const auto inventory = player + re5::off::kPlayerInventory;
    // A grenade launcher record (0x010C) is made from its explosive-rounds item (MakeItemId).
    const int id = static_cast<int>(MakeItemId(static_cast<std::uint32_t>(gameItem)));
    const std::uint32_t recordId = RecordItemId(static_cast<std::uint32_t>(id));
    std::uintptr_t stack = 0;
    for (int i = 0; i < re5::off::kInventorySlots && !stack; ++i) {
        const auto slot = inventory + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) == 1 && SlotItemId(slot) == recordId) stack = slot;
    }
    using AddFn = int(__thiscall*)(std::uintptr_t inventory, int item, int count);
    using CreateFn = std::uintptr_t(__thiscall*)(std::uintptr_t inventory, int item, int count, int a, int b, int c,
                                                 int flags, int a1, int a2, int a3, int a4, int a5, int a6, int a7,
                                                 int a8, int a9, std::uintptr_t player, int position, int zero);
    const auto addToStacks = reinterpret_cast<AddFn>(re5::addr::kFnInventoryAddToStacks);
    const auto create = reinterpret_cast<CreateFn>(re5::addr::kFnInventoryCreate);
    // Weapons (IsWeaponRecord: kind 3, or the flamethrower) do not stack: one record, loaded with
    // a full magazine (the record's count is the ammo in the gun, the flamethrower's fuel).
    const auto table = ReadOr<std::uintptr_t>(re5::addr::kItemTableRoot + ((id >> 8) & 0xFF) * 4, 0);
    const auto record = table ? table + (id & 0xFF) * 0x48 : 0;
    if (IsWeaponRecord(record, static_cast<std::uint32_t>(id))) {
        if (stack) {
            // Already held (e.g. a build's starting gun the costume carries too): never a second one.
            RM_LOGI("%s: weapon %04X is already held, not created again", source, id);
            return 1;
        }
        if (!WeaponModelLoaded(static_cast<std::uint32_t>(id))) {
            // Its model is not loaded in this match; creating it hangs the game.
            RM_LOGW("%s: weapon %04X is not loaded for this character, not created", source, id);
            return 0;
        }
        // A gun needs a grid cell to be picked: the game files some (the flamethrower) in a cell of
        // their own outside the grid (0xA; seen 2026-11-07: never selectable, its fuel untouched).
        int freeCell = -1;
        {
            const auto grid = ReadGrid();
            for (int c = 0; c < kGridCells && freeCell < 0; ++c) {
                if (!grid[static_cast<std::size_t>(c)].record) freeCell = c;
            }
        }
        if (freeCell < 0) {
            RM_LOGI("%s: weapon %04X not created: no free cell in the grid", source, id);
            return 0;
        }
        const int magazine = std::max(1, ReadOr<std::int32_t>(record + 8, 1));
        const auto made = create(inventory, id, magazine, -1, -1, -1, 0xD, 0, 0, 0, 0, 0, 0, 0, 0, 0, player, 0, 0);
        RM_LOGI("%s: weapon %04X created with %d rounds -> %s", source, id, magazine, made ? "ok" : "no slot");
        // A new record cannot be the back gun yet: a cache pointing at it is a discarded record's.
        ForgetBackGun(made, "a new gun took a discarded record");
        if (made) {
            const int cell = ReadOr<std::int32_t>(made + kSlotCell, -1);
            if (cell < 0 || cell >= kGridCells) {
                SafeStore<std::int32_t>(made + kSlotCell, freeCell);
                RM_LOGI("%s: weapon %04X came in cell %d, outside the grid; moved to cell %d", source, id, cell, freeCell + 1);
            }
        }
        return made ? 1 : 0;
    }
    // Top up existing stacks first; whatever does not fit goes into new slots (one unit each,
    // then topped up to the slot's own maximum), so a full grenade stack or a spray (max 1 per
    // slot) still receives the item while the 24-slot case has room.
    int left = stack ? addToStacks(inventory, id, count) : count;
    const int stacked = count - left;
    int createdSlots = 0;
    for (int attempt = 0; left > 0 && attempt < 8; ++attempt) {
        const auto made = create(inventory, id, 1, -1, -1, -1, 0xD, 0, 0, 0, 0, 0, 0, 0, 0, 0, player, 0, 0);
        if (!made) break;
        // A charm (a treasure, category 4; rm::CharmDef) is carried only in a cell of the grid: one the game
        // filed outside it takes a free cell, else it goes back (the grid is full).
        if ((id >> 8) == 4) {
            const int cell = ReadOr<std::int32_t>(made + kSlotCell, -1);
            if (cell < 0 || cell >= kGridCells) {
                int freeCell = -1;
                const auto grid = ReadGrid();
                for (int c = 0; c < kGridCells && freeCell < 0; ++c) {
                    if (!grid[static_cast<std::size_t>(c)].record) freeCell = c;
                }
                if (freeCell < 0) {
                    ClearSlot(made);
                    RM_LOGW("%s: charm %04X not placed: no free cell in the grid", source, id);
                    break;
                }
                SafeStore<std::int32_t>(made + kSlotCell, freeCell);
                RM_LOGI("%s: charm %04X came in cell %d, outside the grid; moved to cell %d", source, id, cell, freeCell + 1);
            }
        }
        ++createdSlots;
        --left;
        if (left > 0) left = addToStacks(inventory, id, left);
    }
    RM_LOGI("%s: item %04X x%d -> %d stacked, %d new slot(s), %d did not fit", source, id, count, stacked,
            createdSlots, left);
    return count - left;
}

// Ammo item for a weapon category (dev itemnames: 0x0201 handgun, 0x0202 machine gun and SMG,
// 0x0203 shells, 0x0204 rifle, 0x0209 magnum).
std::uint32_t AmmoItemFor(rm::WeaponCategory category) {
    switch (category) {
        case rm::WeaponCategory::Shotgun: return 0x0203;
        case rm::WeaponCategory::Smg:
        case rm::WeaponCategory::MachineGun: return 0x0202;
        case rm::WeaponCategory::Rifle: return 0x0204;
        case rm::WeaponCategory::Magnum: return 0x0209;
        case rm::WeaponCategory::Launcher: return 0x0206;  // the grenade launcher's explosive rounds
        case rm::WeaponCategory::Bow:  // no ammo item (the game's item table: WP0F BOW +0x1C 0x0200)
        case rm::WeaponCategory::Melee:
        case rm::WeaponCategory::Flamethrower: return 0;  // none
        default: return re5::addr::kItemHandgunAmmo;
    }
}

std::uint32_t PartnerAmmoSwap(std::uint32_t id);  // with the partner, below

// The ammo for the gun in the player's hands (Sheva's Scavenger: drops become it); 0 for one
// without (knife, stun rod, flamethrower, the rocket launcher's single rocket). The grenade
// launcher is one item per round type loaded (0x0125.., the Organize table), its rounds 0x0206..
// The rounds gun item `id` takes; 0 for one without (knife, stun rod, flamethrower, the rocket launcher's single
// rocket). The grenade launcher is one item per round type loaded (0x0125.., the Organize table), its rounds 0x0206..
std::uint32_t AmmoItemForGun(std::uint32_t id) {
    static const std::pair<std::uint32_t, std::uint32_t> kLauncherRounds[] = {
        {0x0125, 0x0206}, {0x0126, 0x0207}, {0x0127, 0x0208}, {0x0139, 0x020E}, {0x013A, 0x020F}, {0x013B, 0x0210}};
    for (const auto& [launcher, rounds] : kLauncherRounds) {
        if (id == launcher) return rounds;
    }
    // The launcher's own record (RecordItemId): the rounds it is made with.
    if (id == kItemGrenadeLauncher) return 0x0206;
    if (id == 0x010D) return 0;  // the rocket launcher: one rocket, never reloaded
    if (const rm::WeaponBaseDef* w = WeaponForItem(id)) return AmmoItemFor(w->category);
    return 0;
}

std::uint32_t HeldAmmoItem() {
    const auto player = engine::LocalPlayer();
    if (!engine::Caps().inventory || !player) return 0;
    const auto inv = player + re5::off::kPlayerInventory;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1 || ReadOr<std::int32_t>(slot + re5::off::kSlotEquipped, 0) != 1) continue;
        return AmmoItemForGun(ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0));
    }
    return 0;
}

// Clears an inventory record the way the game discards an item: the record's weapon object
// (the holstered model) is deleted too. Falls back to wiping the record without the routine.
bool ClearSlotNative(std::uintptr_t slot) {
    using ClearFn = void(__thiscall*)(std::uintptr_t record, int deleteObject);
    __try {
        reinterpret_cast<ClearFn>(re5::addr::kFnInventorySlotClear)(slot, 1);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The inventory's back gun (kInventoryBackGun) is a cached record that the game never forgets: a
// record the mod discards stays cached, and the next item made in it was taken for the gun on the
// back. A gun made there was attached to the back joint every frame, so the hands held nothing
// (2026-11-19, a player's "ada's px4 was bugged": the first gun the mod made in a match took the
// record of the costume's long gun the loadout cut had discarded; build/runs/20261119-100849-invisible-gun).
// Any player whose cache holds `record` forgets it; the game then picks its back gun again.
void ForgetBackGun(std::uintptr_t record, const char* why) {
    if (record == 0) return;
    const engine::PlayersSnapshot players = engine::ReadPlayers();
    for (int i = 0; i < players.count && i < static_cast<int>(players.players.size()); ++i) {
        const std::uintptr_t player = players.players[static_cast<std::size_t>(i)].object;
        if (!player) continue;
        const std::uintptr_t cache = player + re5::off::kPlayerInventory + re5::off::kInventoryBackGun;
        if (ReadOr<std::uintptr_t>(cache, 0) != record) continue;
        SafeStore<std::uintptr_t>(cache, 0);
        RM_LOGI("inventory: player %08X's back gun forgotten (%s, record %08X)", static_cast<unsigned>(player), why,
                static_cast<unsigned>(record));
    }
}

void ClearSlot(std::uintptr_t slot) {
    ForgetBackGun(slot, "the record was discarded");
    if (engine::Caps().slotClear && ClearSlotNative(slot)) return;
    SafeStore<std::int32_t>(slot + re5::off::kSlotCount, 0);
    SafeStore<std::uint8_t>(slot + re5::off::kSlotValid, 0);
}

bool TakeOutOfHand(std::uintptr_t player, std::uintptr_t slot, int cell);

// Every run starts with the pistol only: the character's own Mercenaries loadout is cut down
// to the pistol, its ammo and the knife (records invalidated, which frees their grid slots).
void StripToPistol() {
    const auto player = engine::LocalPlayer();
    if (!engine::Caps().inventory || !player) return;
    const auto inv = player + re5::off::kPlayerInventory;
    // The gun in the player's hands stays whatever it is (removing the equipped weapon's
    // record hangs the game: S.T.A.R.S. Chris and his Samurai Edge); every other weapon,
    // ammo (except the pistol's rounds), grenade and spray goes. A knife in hand is no gun:
    // S.T.A.R.S. Wesker starts with his (0x0123) and kept only it, his Samurai Edge removed (user
    // playtest 2026-11-07).
    std::uint32_t equipped = 0;  // the gun in hand, if one is
    std::uint32_t held = 0;      // whatever is in hand
    std::uintptr_t equippedSlot = 0;
    std::uint32_t handgun = 0;   // the loadout's handgun out of hand, if it has one
    int handgunCell = -1;
    const auto isHandgun = [](std::uint32_t id) {
        const rm::WeaponBaseDef* w = WeaponForItem(id);
        return w != nullptr && w->category == rm::WeaponCategory::Handgun;
    };
    std::string loaded;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1) continue;
        const auto id = ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0);
        if (ReadOr<std::int32_t>(slot + re5::off::kSlotEquipped, 0) == 1) {
            held = id;
            if ((id >> 8) == 1 && id != re5::addr::kItemUnarmed && !IsKnifeItem(id)) {
                equipped = id;
                equippedSlot = slot;
            }
        } else if (handgun == 0 && (id >> 8) == 1 && isHandgun(id)) {
            handgun = id;
            handgunCell = ReadOr<std::int32_t>(slot + kSlotCell, -1);
        }
        // Every weapon the game put here has its model loaded for this stage.
        if ((id >> 8) == 1 && id != re5::addr::kItemUnarmed && id != re5::addr::kItemKnife &&
            ReadOr<std::int32_t>(slot + re5::off::kSlotMax, 0) > 0 && (id < 0x0106 || id > 0x0108)) {
            g->loadedWeaponItems.insert(id);
            char buf[8];
            std::snprintf(buf, sizeof(buf), " %04X", id);
            loaded += buf;
        }
    }
    RM_LOGI("inventory: weapons loaded for this character:%s", loaded.c_str());
    RefreshPlaceableWeapons();
    std::int64_t pistol = re5::addr::kItemM92F;
    std::uint32_t ammo = re5::addr::kItemHandgunAmmo;
    if (const rm::WeaponBaseDef* w = g->content->FindWeapon(g->run->state().loadout.weapon_id)) {
        if (w->game_item >= 0) {
            pistol = w->game_item;
            ammo = AmmoItemFor(w->category);
        }
    }
    // A build that starts with a handgun in the hands (Hound Wolf Sheva: her costume is Fairy Tale's,
    // which holds its M3; the user, 2026-11-11: "she also starts with an M3, make her start with a
    // pistol"): the hands take the loadout's own handgun, through the game's own change of weapon,
    // and the other gun goes with the rest of the loadout.
    if (equipped != 0 && !isHandgun(equipped) && g->run->state().character.build.pistol_in_hand) {
        // A costume whose loadout has no handgun at all (Ada's: an AK-74 in her hands; the user,
        // 2026-11-21: "is weird to have several machineguns"): the run's own pistol is made first
        // and the hands take it, so the rest of the loadout goes as everywhere else.
        if (handgun == 0 && isHandgun(static_cast<std::uint32_t>(pistol))) {
            const auto table = ReadOr<std::uintptr_t>(re5::addr::kItemTableRoot + ((pistol >> 8) & 0xFF) * 4, 0);
            const int magazine = table ? std::max(1, ReadOr<std::int32_t>(table + (pistol & 0xFF) * 0x48 + 8, 1)) : 1;
            if (GiveItem("pistol", pistol, magazine) > 0) {
                for (int i = 0; i < re5::off::kInventorySlots; ++i) {
                    const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
                    if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) == 1 &&
                        ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0) == static_cast<std::uint32_t>(pistol)) {
                        handgun = static_cast<std::uint32_t>(pistol);
                        handgunCell = ReadOr<std::int32_t>(slot + kSlotCell, -1);
                        break;
                    }
                }
            }
        }
        if (handgun != 0 && handgunCell >= 0 && handgunCell < kGridCells && TakeOutOfHand(player, equippedSlot, handgunCell)) {
            RM_LOGI("inventory: the hands took the handgun %04X (cell %d), not %04X: the build starts with a pistol", handgun,
                    handgunCell + 1, equipped);
            equipped = handgun;
            held = handgun;
        } else {
            RM_LOGW("inventory: the build starts with a pistol, but %04X stays in the hands (%s)", equipped,
                    handgun == 0 ? "no handgun in this costume's loadout" : "the change of weapon did not take");
        }
    }
    if (equipped != 0) {
        pistol = equipped;  // the hands win over the roll
        if (const rm::WeaponBaseDef* w = WeaponForItem(equipped)) {
            ammo = AmmoItemFor(w->category);
            const rm::Status swapped = g->run->SwapStartingWeapon(w->id);
            if (!swapped.ok()) RM_LOGW("inventory: starting weapon swap to %s failed: %s", w->id.c_str(), swapped.message.c_str());
            // A supply perk's gun of its kind takes its place (the core's SettleStartingGuns): the hands take
            // it once it is in, and this one goes (SettleStartingGunSwaps).
            if (const std::string& by = g->run->StartingGunReplacedBy(); !by.empty()) {
                g_startGunSwaps.push_back({g->run->state().run_id, g_adapterSeat, equipped, by, Now(), false});
                RM_LOGI("inventory: %s takes the place of %04X (a supply perk's gun of its kind)", by.c_str(), equipped);
            }
        }
    }
    int removed = 0;
    bool havePistol = false;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1) continue;
        const auto id = ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0);
        const bool isEquipped = ReadOr<std::int32_t>(slot + re5::off::kSlotEquipped, 0) == 1;
        if (id == static_cast<std::uint32_t>(pistol)) havePistol = true;
        const bool keep = isEquipped || id == re5::addr::kItemUnarmed || IsKnifeItem(id) || id == ammo ||
                          id == static_cast<std::uint32_t>(pistol);
        if (keep) continue;
        ClearSlot(slot);
        ++removed;
    }
    if (!havePistol && equipped == 0) {
        // No gun in hand and no pistol: give the rolled one (magazine from the item record).
        const auto table = ReadOr<std::uintptr_t>(re5::addr::kItemTableRoot + ((pistol >> 8) & 0xFF) * 4, 0);
        const int magazine = table ? std::max(1, ReadOr<std::int32_t>(table + (pistol & 0xFF) * 0x48 + 8, 1)) : 1;
        GiveItem("pistol", pistol, magazine);
    }
    RM_LOGI("inventory: stripped to the pistol %04X (in hand %04X%s, %d record(s) removed%s)", static_cast<unsigned>(pistol), held,
            held != 0 && equipped == 0 ? ", no gun" : "", removed, havePistol || equipped ? "" : ", pistol created");
}

// The rolled loadout's equipment, at the first arena. Items without a game id stay run-only.
void ApplyLoadoutToInventory() {
    if (!engine::Caps().inventory || !engine::LocalPlayer()) {
        RM_LOGW("loadout: inventory not available; items stay run-only");
        return;
    }
    StripToPistol();
    for (const rm::LoadoutItem& item : g->run->state().loadout.items) {
        if (item.game_item >= 0) GiveItem(("loadout " + item.id).c_str(), item.game_item, item.count);
    }
}

// Items perks earned since the last tick.
constexpr double kStageChangeTimeoutSeconds = 75.0;
constexpr double kInventorySettleSeconds = 1.5;

std::uintptr_t GameWorkPtr() {
    return ReadOr<std::uintptr_t>(ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0) + re5::off::kGameWork, 0);
}

// Every used slot record as (item id, count), in slot order.
std::vector<std::pair<std::uint32_t, int>> ReadInventory() {
    std::vector<std::pair<std::uint32_t, int>> out;
    const auto player = engine::LocalPlayer();
    if (!engine::Caps().inventory || !player) return out;
    const auto inv = player + re5::off::kPlayerInventory;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1) continue;
        out.emplace_back(SlotItemId(slot), ReadOr<std::int32_t>(slot + re5::off::kSlotCount, 0));
    }
    return out;
}

bool IsWeaponItem(std::uint32_t id) { return IsWeaponRecord(ItemRecord(id), id); }

// The flamethrower's fuel (its record's count, up to its magazine of 100) comes back by itself in
// a run: Mercenaries has no gas pumps to refill it at (the user, 2026-11-07). After it has not
// been fired for kRefuelDelay, kRefuelPerSecond a second.
constexpr std::uint32_t kItemFlamethrower = 0x0121;
// Halved 2026-11-11 (the user: "flamethrower need to be nerfed (the tank regeneration)"): 1.5 s and
// 5 a second (empty to full in 20 s) before. The wait back to 1.5 s the same day (the user: "make
// flamethrower wait timer shorter, its too long"); the rate stays halved.
constexpr double kRefuelDelay = 1.5;
constexpr double kRefuelPerSecond = 2.5;  // empty to full in 40 s

// The flamethrower's level (the run's flamethrower, 1 without one) and what its levels add besides
// damage (weapons.json "per_level"; the user, 2026-11-22: "level ups get more fuel and faster refil and
// longer reach"): its fuel's maximum, its refill a second, its flame's reach, each by the levels above 1.
int FlamethrowerLevel() {
    int level = 1;
    for (const rm::WeaponInstance& w : g->run->state().weapons) {
        if (w.base_id == "flamethrower") level = std::max(level, w.level);
    }
    return level;
}
rm::WeaponLevelPerks FlamethrowerPerks() {
    const rm::WeaponBaseDef* w = g->content->FindWeapon("flamethrower");
    return w != nullptr ? w->per_level : rm::WeaponLevelPerks{};
}
double FlameLevelFactor(double pctPerLevel) { return 1.0 + pctPerLevel / 100.0 * (FlamethrowerLevel() - 1); }

// The flamethrower (uWp21) binds its tank and hose to the player's back every frame, whatever is
// in hand (its update, 0x00BA4FF0; user playtest 2026-11-08: "it shows the model on the character at
// all times, even when it has some other weapon on"). Out of hand its model is scaled down to
// nothing, in hand back to its own size: uCoord's scale (re5::off::kUnitScale), written only where
// it reads as the unit's own (the same on all three axes, kOwnScaleMin..kOwnScaleMax) or as the mod
// left it, and again if the game sets it back. Its own size is the character's: 1 on Chris, 0.85 on
// Sheva (adapter.log 2026-11-11, every unit on Sheva; the mod took only 1 then and left hers in
// sight, the user: "flamethrower still has it on hand when not having it equpied").
constexpr float kHiddenScale = 0.001f;
constexpr float kOwnScaleMin = 0.25f;
constexpr float kOwnScaleMax = 4.0f;

std::uintptr_t EquippedGunSlot();

std::uintptr_t g_flameUnit = 0;  // the local player's flamethrower unit (uWp21), once found
// Its scan and scale (per player: SeatTurn swaps them).
struct FlameHideState {
    double lastScan = -10.0;
    bool refused = false;
    float own = 0.0f;    // its scale in hand, as the game set it (0: not seen yet)
    int lastState = -1;  // logged: 0 shown, 1 hidden
    int rewrites = 0;
};
FlameHideState g_flameHide;
// Its refuel (per player).
struct RefuelState {
    int lastCount = -1;
    double lastFiredAt = 0.0, lastTickAt = 0.0, owed = 0.0;
};
RefuelState g_refuel;

void HideHolsteredFlamethrower(double now) {
    std::uintptr_t& unit = g_flameUnit;
    double& lastScan = g_flameHide.lastScan;
    bool& refused = g_flameHide.refused;
    float& own = g_flameHide.own;
    int& lastState = g_flameHide.lastState;
    int& rewrites = g_flameHide.rewrites;
    const auto player = engine::LocalPlayer();
    if (!player || !g->match.inMatch) {
        unit = 0;
        refused = false;
        own = 0.0f;
        lastState = -1;
        rewrites = 0;
        return;
    }
    // Its unit, among the player's pointers (looked for once a second: it comes with the first equip).
    if (now - lastScan >= 1.0) {
        lastScan = now;
        for (std::size_t off = 0; off < 0x4000; off += 4) {
            const auto p = ReadOr<std::uintptr_t>(player + off, 0);
            if (p < 0x00400000 || p > 0x7FFF0000 || (p & 3)) continue;
            if (ReadOr<std::uintptr_t>(p, 0) == re5::addr::kVtableWp21) {
                if (p != unit) {
                    RM_LOGI("flamethrower: its unit %08X (player +%zX)", static_cast<unsigned>(p), off);
                    refused = false;
                    own = 0.0f;
                    lastState = -1;
                    rewrites = 0;
                }
                unit = p;
                break;
            }
        }
    }
    if (unit == 0 || refused) return;
    if (ReadOr<std::uintptr_t>(unit, 0) != re5::addr::kVtableWp21) {
        unit = 0;  // gone
        lastState = -1;
        return;
    }
    const std::uintptr_t slot = EquippedGunSlot();
    const bool hide = !(slot && ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0) == kItemFlamethrower);
    float scale[3];
    for (int k = 0; k < 3; ++k) scale[k] = ReadOr<float>(unit + re5::off::kUnitScale + k * 4, -1.0f);
    const bool uniform = std::fabs(scale[0] - scale[1]) < 0.0005f && std::fabs(scale[0] - scale[2]) < 0.0005f;
    const bool hidden = uniform && std::fabs(scale[0] - kHiddenScale) < 0.0005f;
    if (!uniform || (!hidden && (scale[0] < kOwnScaleMin || scale[0] > kOwnScaleMax))) {
        refused = true;  // not a scale this layout expects: left as it is
        RM_LOGW("flamethrower: its unit %08X reads %.4f %.4f %.4f at +0x50, not its scale; its model is left as it is",
                static_cast<unsigned>(unit), scale[0], scale[1], scale[2]);
        return;
    }
    if (!hidden && std::fabs(scale[0] - own) >= 0.0005f) {
        RM_LOGI("flamethrower: its own scale %.3f", scale[0]);
        own = scale[0];  // the game's (the character's), first seen or set again
    }
    if (hidden == hide) {
        lastState = hide ? 1 : 0;  // as wanted (the game sets its own scale again itself when it is equipped)
        return;
    }
    if (!hide && own <= 0.0f) {
        refused = true;  // hidden, not by the mod: left as it is
        RM_LOGW("flamethrower: its unit %08X was hidden before its own scale was seen; its model is left as it is",
                static_cast<unsigned>(unit));
        return;
    }
    const float want = hide ? kHiddenScale : own;
    for (int k = 0; k < 3; ++k) SafeStore<float>(unit + re5::off::kUnitScale + k * 4, want);
    if (lastState == (hide ? 1 : 0)) {
        if (++rewrites == 30) RM_LOGW("flamethrower: the game keeps setting its scale back; written again each frame");
        return;
    }
    lastState = hide ? 1 : 0;
    RM_LOGI("flamethrower: %s", hide ? "out of hand, its model hidden" : "in hand, its model shown");
}

// The build's stack sizes on the slots themselves: a slot keeps the maximum it was made with (Safari Chris's
// bombs stood in cells of 4 and 5 with the item table at 10; the user on the Deck, 2026-11-23: "it doesn't
// stack mines up to 10 like advertised"), so each of the player's slots of a stack_max item is raised to it.
void SyncBuildStackSlots() {
    if (!g->match.inMatch || !g->run->HasActiveRun()) return;
    const rm::SkinBuild& build = g->run->state().character.build;
    if (build.stack_max.empty()) return;
    const auto player = engine::LocalPlayer();
    if (!player) return;
    const auto inv = player + re5::off::kPlayerInventory;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1) continue;
        const auto id = ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0);
        for (const auto& [item, max] : build.stack_max) {
            if (static_cast<std::uint32_t>(item) != id) continue;
            const int have = ReadOr<std::int32_t>(slot + re5::off::kSlotMax, 0);
            if (have <= 0 || have >= max) continue;
            SafeStore<std::int32_t>(slot + re5::off::kSlotMax, max);
            RM_LOGI("build: a slot of %04X stacks to %d (it held %d at most)", id, max, have);
        }
    }
}

void RefuelFlamethrower(double now) {
    int& lastCount = g_refuel.lastCount;
    double& lastFiredAt = g_refuel.lastFiredAt;
    double& lastTickAt = g_refuel.lastTickAt;
    double& owed = g_refuel.owed;
    const auto player = engine::LocalPlayer();
    if (!player || !g->match.inMatch || !g->run->HasActiveRun() || g->run->phase() != rm::Phase::ArenaActive) {
        lastCount = -1;
        return;
    }
    if (now - lastTickAt < 0.5) return;
    const double dt = std::min(1.0, now - lastTickAt);
    lastTickAt = now;
    const auto inv = player + re5::off::kPlayerInventory;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1) continue;
        if (ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0) != kItemFlamethrower) continue;
        const int count = ReadOr<std::int32_t>(slot + re5::off::kSlotCount, 0);
        const auto record = ItemRecord(kItemFlamethrower);
        // Its levels' fuel (per_level fuel_pct): the maximum the slot holds, and fills to.
        const int full = std::max(1, static_cast<int>(std::lround((record ? ReadOr<std::int32_t>(record + 8, 100) : 100) *
                                                                  FlameLevelFactor(FlamethrowerPerks().fuel_pct))));
        if (ReadOr<std::int32_t>(slot + re5::off::kSlotMax, 0) != full) {
            SafeStore<std::int32_t>(slot + re5::off::kSlotMax, full);
            RM_LOGI("flamethrower: level %d, fuel up to %d", FlamethrowerLevel(), full);
        }
        if (lastCount >= 0 && count < lastCount) {
            lastFiredAt = now;
            owed = 0.0;
        }
        lastCount = count;
        if (count >= full || now - lastFiredAt < kRefuelDelay) return;
        owed += kRefuelPerSecond * g->run->state().character.build.fuel_regen_mult * FlameLevelFactor(FlamethrowerPerks().refill_pct) * dt;
        const int add = std::min(full - count, static_cast<int>(owed));
        if (add <= 0) return;
        owed -= add;
        SafeStore<std::int32_t>(slot + re5::off::kSlotCount, count + add);
        lastCount = count + add;
        if (count + add >= full) RM_LOGI("flamethrower: fuel back to %d", full);
        return;
    }
    lastCount = -1;
}

// The rounds in a held gun (its record's count).
void SetWeaponRounds(std::uint32_t id, int rounds) {
    const auto player = engine::LocalPlayer();
    if (!player) return;
    const auto inv = player + re5::off::kPlayerInventory;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1) continue;
        if (SlotItemId(slot) != RecordItemId(id)) continue;
        const int before = ReadOr<std::int32_t>(slot + re5::off::kSlotCount, 0);
        if (before != rounds) {
            SafeStore<std::int32_t>(slot + re5::off::kSlotCount, rounds);
            RM_LOGI("carried: weapon %04X rounds %d -> %d", id, before, rounds);
        }
        return;
    }
}

// Before the match ends for the next stage: remember every item and count.
void SnapshotInventory() {
    g->transition.carry = ReadInventory();
    const auto grid = ReadGrid();
    for (std::size_t c = 0; c < grid.size(); ++c) {
        g->transition.cells[c] = grid[c].record ? grid[c].id : 0;
        g->transition.counts[c] = grid[c].record ? grid[c].count : 0;
    }
    RecordWeaponLevels();
    std::string text;
    for (const auto& [id, count] : g->transition.carry) {
        char buf[24];
        std::snprintf(buf, sizeof(buf), "%s%04X x%d", text.empty() ? "" : ", ", id, count);
        text += buf;
    }
    RM_LOGI("stage change: inventory snapshot (%zu records): %s", g->transition.carry.size(), text.c_str());
}

int KeepInRunStash(std::uint32_t id, int count, const char* why);
// The adapter's part of a run's resume point (defined with the run's storage).
std::string AdapterResumeState();
bool RestoreAdapterResumeState(const std::string& text);

static_assert(rm::kGridCellCount == kGridCells, "the layout planner's grid is the game's");
constexpr int kCellKnife = 9, kCellOutside = 0xA, kCellUnarmed = 0xB;

bool CallEquipCell(std::uintptr_t player, int cell) {
    __try {
        reinterpret_cast<void(__thiscall*)(std::uintptr_t, int, int)>(re5::addr::kFnPlayerEquipCell)(player, cell, 1);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The hands let go of `slot`, through the game's own change of weapon, to `cell`. True when they did.
bool TakeOutOfHand(std::uintptr_t player, std::uintptr_t slot, int cell) {
    if (!engine::Caps().equipCell) return false;
    SafeStore<std::int32_t>(player + re5::off::kPlayerWeaponCell, cell);
    if (!CallEquipCell(player, cell)) return false;
    return ReadOr<std::int32_t>(slot + re5::off::kSlotEquipped, 0) != 1;
}

// A new stack record of one (GiveItem would top up a stack that is there: a split wants its own).
std::uintptr_t MakeStackRecord(std::uintptr_t player, std::uint32_t id) {
    using CreateFn = std::uintptr_t(__thiscall*)(std::uintptr_t inventory, int item, int count, int a, int b, int c,
                                                 int flags, int a1, int a2, int a3, int a4, int a5, int a6, int a7,
                                                 int a8, int a9, std::uintptr_t player, int position, int zero);
    const std::uintptr_t made = reinterpret_cast<CreateFn>(re5::addr::kFnInventoryCreate)(
        player + re5::off::kPlayerInventory, static_cast<int>(MakeItemId(id)), 1, -1, -1, -1, 0xD, 0, 0, 0, 0, 0, 0, 0, 0, 0, player, 0, 0);
    ForgetBackGun(made, "a new stack took a discarded record");
    return made;
}

std::uintptr_t FindRecord(std::uintptr_t player, std::uint32_t id) {
    const auto inv = player + re5::off::kPlayerInventory;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) == 1 && SlotItemId(slot) == RecordItemId(id)) return slot;
    }
    return 0;
}

// The inventory becomes the snapshot's layout, cell by cell (rm::PlanGrid, tests/test_inventory_plan.cpp):
// after the Organize screen, and in a new match, where the game has recreated the character's own
// loadout. Item totals could not say which record a change was about: a sold or stored gun that was
// in the hands stayed in its cell beside what took that cell (clearing a held record hangs the game),
// and a split stack stayed one (the user, 2026-11-09: "weird stuff when you sell or even when you put
// stuff back"). What is sold or stored leaves the hands first, through the game's own weapon change.
// What cannot be made (a gun whose model is not loaded here) waits in the run's storage (ORGANIZE).
void ApplyCarriedInventory() {
    const auto player = engine::LocalPlayer();
    if (!engine::Caps().inventory || !player) return;
    RefreshPlaceableWeapons();
    rm::GridLayout layout{};
    bool anyCell = false;
    for (std::size_t c = 0; c < layout.size(); ++c) {
        const std::uint32_t id = g->transition.cells[c];
        if (id == 0) continue;
        layout[c] = rm::WantedCell{id, g->transition.counts[c], IsWeaponItem(id)};
        anyCell = true;
    }
    if (!anyCell) {
        // A resume point from before the layouts were saved: the items in order, the rest to the storage.
        std::size_t next = 0;
        for (const auto& [id, count] : g->transition.carry) {
            if (id == 0 || id == re5::addr::kItemUnarmed || IsKnifeItem(id)) continue;
            if (next < layout.size()) layout[next++] = rm::WantedCell{id, count, IsWeaponItem(id)};
            else KeepInRunStash(id, std::max(0, count), "did not fit after the stage change");
        }
    }

    std::vector<rm::GridRecord> records;
    std::vector<std::uintptr_t> slots;
    const auto inv = player + re5::off::kPlayerInventory;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1) continue;
        records.push_back(rm::GridRecord{static_cast<int>(slots.size()), SlotItemId(slot), ReadOr<std::int32_t>(slot + kSlotCell, -1),
                                         ReadOr<std::int32_t>(slot + re5::off::kSlotCount, 0),
                                         ReadOr<std::int32_t>(slot + re5::off::kSlotEquipped, 0) == 1});
        slots.push_back(slot);
    }
    const rm::GridPlan plan = rm::PlanGrid(records, layout);
    const auto goes = [&plan](int handle) {
        return std::find(plan.clear.begin(), plan.clear.end(), handle) != plan.clear.end() ||
               std::find(plan.out_of_hand.begin(), plan.out_of_hand.end(), handle) != plan.out_of_hand.end();
    };
    for (const int handle : plan.out_of_hand) {
        // Another gun that stays, else the knife, else bare hands.
        int hands = -1;
        for (const rm::GridRecord& r : records) {
            if (hands >= 0) break;
            if (r.handle != handle && !goes(r.handle) && r.cell >= 0 && r.cell < kGridCells && IsWeaponItem(r.item) && !IsKnifeItem(r.item)) hands = r.cell;
        }
        if (hands < 0) {
            hands = kCellUnarmed;
            for (const rm::GridRecord& r : records) {
                if (r.cell == kCellKnife) hands = kCellKnife;
            }
        }
        const std::uintptr_t slot = slots[static_cast<std::size_t>(handle)];
        const std::uint32_t id = SlotItemId(slot);
        if (TakeOutOfHand(player, slot, hands)) {
            ClearSlot(slot);
            RM_LOGI("carried: %04X left the hands for cell %d and is gone", id, hands + 1);
        } else {
            // Never cleared while held. Out of the grid so the layout is exact; it goes with this match.
            SafeStore<std::int32_t>(slot + kSlotCell, kCellOutside);
            RM_LOGW("carried: %04X is still in the hands; out of the grid until they let go of it", id);
        }
    }
    for (const int handle : plan.clear) {
        const std::uintptr_t slot = slots[static_cast<std::size_t>(handle)];
        RM_LOGI("carried: %04X x%d gone", SlotItemId(slot), ReadOr<std::int32_t>(slot + re5::off::kSlotCount, 0));
        ClearSlot(slot);
    }
    for (const auto& [handle, cell] : plan.move) SafeStore<std::int32_t>(slots[static_cast<std::size_t>(handle)] + kSlotCell, cell);
    for (const auto& [handle, count] : plan.set_count) SafeStore<std::int32_t>(slots[static_cast<std::size_t>(handle)] + re5::off::kSlotCount, count);
    int made = 0;
    for (const auto& [cell, what] : plan.create) {
        std::uintptr_t record = 0;
        if (what.weapon) {
            if (GiveItem("carried", what.item, 1) > 0) record = FindRecord(player, what.item);
        } else {
            record = MakeStackRecord(player, what.item);
        }
        if (!record) {
            KeepInRunStash(what.item, std::max(0, what.count), "could not be made in its cell");
            continue;
        }
        SafeStore<std::int32_t>(record + kSlotCell, cell);
        SafeStore<std::int32_t>(record + re5::off::kSlotCount, what.count);
        ++made;
    }
    for (const rm::WantedCell& extra : plan.surplus) KeepInRunStash(extra.item, std::max(0, extra.count), "is a second of a gun");
    RM_LOGI("inventory: layout applied: %zu gone, %zu left the hands, %zu moved, %zu recounted, %d made of %zu, %zu to the storage", plan.clear.size(),
            plan.out_of_hand.size(), plan.move.size(), plan.set_count.size(), made, plan.create.size(), plan.surplus.size());
    g->transition.carry.clear();
    g->transition.cells = {};
    g->transition.counts = {};
    SyncHandCell();
    ApplyWeaponLevels();
    // Two records in a cell are what this replaced: said if it ever comes back.
    std::array<int, kGridCells> inCell{};
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1) continue;
        const int cell = ReadOr<std::int32_t>(slot + kSlotCell, -1);
        if (cell >= 0 && cell < kGridCells && ++inCell[static_cast<std::size_t>(cell)] == 2) RM_LOGW("inventory: cell %d holds two records", cell + 1);
    }
}

// Health carries over a stage change (a new match starts at full health).
void RestoreCarriedHp() {
    const int wanted = g->transition.hp;
    g->transition.hp = -1;
    const auto local = engine::LocalPlayer();
    const auto hp = local ? engine::ReadHp(local) : std::nullopt;
    if (wanted <= 0 || !hp || wanted >= hp->hp) return;
    engine::WriteHp(local, wanted);
    RM_LOGI("carried: health %d -> %d/%d", hp->hp, wanted, hp->max);
}


// Route chosen: end this match through the game's own time-up, accept its results screen
// behind the fader and let the title-flow script restart the match on another stage.
void StartStageTransition(double now) {
    ForEachSeatTurn([] {
        SnapshotInventory();
        g->transition.hp = -1;
        if (const auto local = engine::LocalPlayer()) {
            if (const auto hp = engine::ReadHp(local)) g->transition.hp = hp->hp;
        }
    });
    // The point the run goes on from after a crash or a quit (2026-11-07): the run between arenas
    // and what the next arena starts with.
    Report(g->run->SaveResumePoint(AdapterResumeState()), "resume point");
    const auto gw = GameWorkPtr();
    const int costume = gw ? std::max(0, ReadOr<std::int32_t>(gw + re5::off::kGameWorkCharacter, 0)) : 0;
    // The chosen run map node's arena (M5.3); a random one without (or with dev "nextmap").
    const int planned = g->run->PlannedMapKey();
    const int stage = g_forcedNextMap >= 0 || planned < 0 ? PickMap(g->currentStage) : planned;
    g->transition.pending = true;
    g->transition.generation = g->matchGeneration;
    g->transition.startedAt = now;
    RM_LOGI("stage change: stage %d -> %d (costume slot %d, %s), ending the match", g->currentStage, stage, costume,
            stage == planned ? "run map" : "random pick");
    ArmMap(stage, costume);
    g->arenaEndRequested = true;
    RequestMercMatchEnd();
}

// Into the grid, and what does not fit into the run's storage (ORGANIZE), to be taken out at a
// later shop on any stage: the shop refunded a Flash Grenade, a gun and Magnum Ammo with no room
// for them and a reward herb was paid out as supplies (user playtests 2026-11-05 and 11-07; the
// user's wish: what does not fit waits in the storage). A gun goes in with a full magazine.
// Returns how many the player has now, in the grid or the storage.
int GiveOrStash(const char* source, std::int64_t id, int count) {
    if (id <= 0 || count <= 0) return 0;
    const int placed = GiveItem(source, id, count);
    if (placed >= count) return placed;
    const auto item = static_cast<std::uint32_t>(id);
    if (IsWeaponItem(item)) {
        if (placed > 0) return placed;
        const auto record = ItemRecord(item);
        const int magazine = record ? std::max(1, ReadOr<std::int32_t>(record + 8, 1)) : 1;
        return KeepInRunStash(item, magazine, "did not fit") > 0 ? 1 : 0;
    }
    return placed + KeepInRunStash(item, count - placed, "did not fit");
}

// The hands take the gun of `cell` the way the weapon ring has them: the game's own weapon_change
// action (cPlAction_pl_act_weapon_change; its start 0x00C8CC50 reads the hands' cell +0x2DD8, runs the
// hands' motions for that gun and keeps the cell for its swap 0x00C72D60, mid-animation). The swap
// alone (TakeOutOfHand) leaves the old gun's stance: the tester's flamethrower was held and "fired"
// as a pistol (the user, 2026-11-22: "flamethrower it taken like its a pistol ... chris 'shoots' with it").
bool ChangeWeaponTo(std::uintptr_t player, int cell) {
    if (!player || cell < 0 || cell >= kGridCells) return false;
    const auto ids = engine::ActionIdsOf(player, "cPlAction_pl_act_weapon_change");
    if (ids.empty()) return false;
    SafeStore<std::int32_t>(player + re5::off::kPlayerWeaponCell, cell);
    return engine::StartAction(player, ids.front(), "cPlAction_pl_act_weapon_change");
}

// A build that starts with its own weapons only (SkinBuild::only_build_weapons; the tester, 2026-11-22:
// "make my tester character have only the flamethrower"): at every arena's start, once its first weapon
// is in the grid, the hands take it (ChangeWeaponTo, again every 1.5 s until they hold it), and once
// they do every other gun and the pistol's rounds go (a held record is never cleared: it hangs the
// game). Given up after 20 s.
struct OnlyBuildWeapons {
    int generation = -1;
    bool done = false;
    double since = 0.0;
    double askedAt = -1.0e9;
    int asks = 0;
};
OnlyBuildWeapons g_onlyBuild;
bool TakeOutOfHand(std::uintptr_t player, std::uintptr_t slot, int cell);
void ClearSlot(std::uintptr_t slot);
bool IsWeaponItem(std::uint32_t id);
bool IsKnifeItem(std::uint32_t id);

// The tester's pick (TestWeaponOptions): its run, its gun, and whether it still has to go into the grid.
struct TesterPick {
    std::string runId, base;
    bool pending = false;
};
TesterPick g_testerPick;

void RequestTesterWeapon(const std::string& base) { g_testerPick = {g->run->state().run_id, base, true}; }

std::vector<const rm::WeaponBaseDef*> TestWeaponOptions() {
    std::vector<const rm::WeaponBaseDef*> out;
    for (const rm::WeaponBaseDef& w : g->content->weapons()) {
        if (w.enabled && w.game_item >= 0) out.push_back(&w);
    }
    return out;
}

// The rounds that come with a tester's gun (none for the rocket launcher, the flamethrower, the stun rod,
// the longbow: none takes an ammo item).
std::uint32_t TesterAmmoFor(const rm::WeaponBaseDef& w) {
    if (w.category == rm::WeaponCategory::Bow || w.id == "rocket_launcher") return 0;
    return AmmoItemFor(w.category);
}
bool IsAmmoItem(std::uint32_t id) { return id >= re5::addr::kItemHandgunAmmo && id <= 0x0210; }

// The tester's gun the hands take and keep alone: its pick this run, else after a resume the run's one
// gun, else none (the build's own weapons).
const rm::WeaponBaseDef* TesterKeptWeapon() {
    const rm::RunState& state = g->run->state();
    if (!state.character.tester_only) return nullptr;
    if (g_testerPick.runId == state.run_id && !g_testerPick.base.empty()) return g->content->FindWeapon(g_testerPick.base);
    if (state.weapons.size() == 1) return g->content->FindWeapon(state.weapons.front().base_id);
    return nullptr;
}

void DriveTesterPick(double now) {
    rm::RunController& run = *g->run;
    if (!g_testerPick.pending || g_testerPick.runId != run.state().run_id) return;
    if (!g->match.inMatch || run.phase() != rm::Phase::ArenaActive || !engine::LocalPlayer() || !engine::Caps().inventory) return;
    g_testerPick.pending = false;
    const rm::WeaponBaseDef* w = g->content->FindWeapon(g_testerPick.base);
    if (w == nullptr || w->game_item < 0) return;
    const int gun = GiveItem("tester", w->game_item, 1);
    int rounds = 0;
    if (const std::uint32_t ammo = TesterAmmoFor(*w)) rounds = GiveItem("tester ammo", ammo, std::max(1, ItemStackMax(ammo)) * 2);
    // The hands take it and the rest goes (DriveOnlyBuildWeapons, from the start).
    g_onlyBuild = {};
    g_onlyBuild.generation = g->matchGeneration;
    g_onlyBuild.since = now;
    RM_LOGI("tester: %s into the grid (%s), %d rounds", w->id.c_str(), gun > 0 ? "given" : "not given", rounds);
    if (gun <= 0) g->toasts.Push(Plain(w->name) + ": no room in the grid");
}

void DriveOnlyBuildWeapons(double now) {
    rm::RunController& run = *g->run;
    if (!g->match.inMatch || !run.HasActiveRun() || run.phase() != rm::Phase::ArenaActive || run.SeatCount() > 1) return;
    const rm::SkinBuild& build = run.state().character.build;
    if (!build.only_build_weapons || !engine::Caps().inventory) return;
    if (g_onlyBuild.generation != g->matchGeneration) {
        g_onlyBuild = {};
        g_onlyBuild.generation = g->matchGeneration;
        g_onlyBuild.since = now;
    }
    if (g_onlyBuild.done) return;
    if (now - g_onlyBuild.since > 20.0) {
        g_onlyBuild.done = true;
        RM_LOGW("inventory: the build's own weapons only: gave up after 20 s (its first one never came into the grid, or the hands kept "
                "theirs; %d weapon change(s) asked)", g_onlyBuild.asks);
        return;
    }
    std::vector<std::uint32_t> keep;
    std::vector<std::string> ids = build.more_starting_weapons;
    if (!build.starting_weapon.empty()) ids.insert(ids.begin(), build.starting_weapon);
    const rm::WeaponBaseDef* picked = TesterKeptWeapon();
    if (picked != nullptr) ids = {picked->id};  // the tester's gun, alone
    for (const std::string& id : ids) {
        if (const rm::WeaponBaseDef* w = g->content->FindWeapon(id); w != nullptr && w->game_item >= 0) {
            keep.push_back(RecordItemId(static_cast<std::uint32_t>(w->game_item)));
        }
    }
    const auto player = engine::LocalPlayer();
    if (keep.empty() || !player) return;
    const auto inv = player + re5::off::kPlayerInventory;
    std::uintptr_t first = 0, held = 0;
    int firstCell = -1;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1) continue;
        if (first == 0 && SlotItemId(slot) == keep.front()) {
            first = slot;
            firstCell = ReadOr<std::int32_t>(slot + kSlotCell, -1);
        }
        if (ReadOr<std::int32_t>(slot + re5::off::kSlotEquipped, 0) == 1) held = slot;
    }
    if (first == 0 || firstCell < 0 || firstCell >= kGridCells) return;  // not in the grid yet
    if (held != first) {
        if (now - g_onlyBuild.askedAt < 1.5) return;  // the change plays (its swap comes mid-animation)
        g_onlyBuild.askedAt = now;
        ++g_onlyBuild.asks;
        const bool started = ChangeWeaponTo(player, firstCell);
        if (g_onlyBuild.asks <= 4) {
            RM_LOGI("inventory: the hands change to the build's %04X (cell %d) from %04X: the game's weapon change %s", keep.front(),
                    firstCell + 1, held ? SlotItemId(held) : 0u, started ? "started" : "refused (again in 1.5 s)");
        }
        return;  // its record goes once the hands hold the build's gun
    }
    std::uint32_t ammo = 0;
    if (const rm::WeaponBaseDef* p = g->content->FindWeapon(run.state().loadout.weapon_id)) ammo = AmmoItemFor(p->category);
    // The tester's gun keeps its own rounds, every other kind goes.
    const std::uint32_t keepAmmo = picked != nullptr ? TesterAmmoFor(*picked) : 0;
    int removed = 0;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1 || ReadOr<std::int32_t>(slot + re5::off::kSlotEquipped, 0) == 1) continue;
        const std::uint32_t id = SlotItemId(slot);
        if (std::find(keep.begin(), keep.end(), id) != keep.end() || id == re5::addr::kItemUnarmed || IsKnifeItem(id)) continue;
        const bool otherAmmo = picked != nullptr ? IsAmmoItem(id) && id != keepAmmo : id == ammo;
        if (!IsWeaponItem(id) && !otherAmmo) continue;
        ClearSlot(slot);
        ++removed;
    }
    g_onlyBuild.done = true;
    RM_LOGI("inventory: the build's own weapons only: %d record(s) removed, %04X in hand", removed, keep.front());
}

void ApplyItemGrants() {
    for (const rm::ItemGrant& grant : g->run->ConsumeItemGrants()) {
        const bool fromPerk = grant.source != "reward" && grant.source != "shop";
        const std::string label = (fromPerk ? "perk " : "") + grant.source;
        if (GiveOrStash(label.c_str(), grant.game_item, grant.count) == 0) {
            g->toasts.Push(label + ": inventory and storage full");
        }
    }
}

// Rewards and shop purchases place their item at once, in the grid or the run's storage; the
// core fails the purchase (and refunds it) only when neither has room.
bool RunStashHolds(std::uint32_t recordId);  // with the run's storage, below
bool RunInItemBox();

class InventoryBridge final : public rm::InventoryPort {
public:
    int Give(std::int64_t gameItem, int count, std::string_view source) override {
        if (!g->match.inMatch) return 0;
        return GiveOrStash(std::string(source).c_str(), gameItem, count);
    }
    // In the grid (any record) or the run's storage. Unknown while no player is in a match or the
    // run sits in the Organize screen (the save data holds it then).
    std::optional<bool> Holds(std::int64_t gameItem) override {
        if (gameItem < 0 || !g->match.inMatch || !engine::Caps().inventory || !engine::LocalPlayer() || RunInItemBox()) return std::nullopt;
        const std::uint32_t record = RecordItemId(static_cast<std::uint32_t>(gameItem));
        for (const auto& [id, count] : ReadInventory()) {
            if (id == record) return true;
        }
        return RunStashHolds(record);
    }
};
InventoryBridge g_inventoryBridge;

// A one-use gun the run owns (the rocket launcher: weapons.json "restocks") is back at the start of
// every arena, in the grid or the run's storage (the user, 2026-11-10: "you get one per stage once
// you buy it"). Selling it in ORGANIZE gives it up (TakeRunFromSave).
void RestockWeapons() {
    for (const std::int64_t item : g->run->RestockWeaponItems()) {
        if (g_inventoryBridge.Holds(item).value_or(true)) continue;
        const int placed = GiveOrStash("restock", item, 1);
        const std::string name = GridItemName(static_cast<std::uint32_t>(item));
        RM_LOGI("restock: %04X %s", static_cast<unsigned>(item), placed > 0 ? "back for this arena" : "no room in the grid or the storage");
        g->toasts.Push(name + (placed > 0 ? " is back for this arena" : ": no room for it this arena"));
    }
}

constexpr float kStartTolerance = 1000.0f;  // engine units (10 m) from the map's start
constexpr float kStartLevel = 40.0f;        // or another level there (s204: the boat under the ledge)
constexpr float kEditedStartTolerance = 150.0f;  // a start set in the map editor: where it was set

// The skin build's maximum health (M8: Barry, Midnight Wesker) times the health a run gained
// (Excella). Applied at an arena's start (health then full; a stage change restores the carried
// health after this) and whenever the gains change: a rise also adds to the current health.
void ApplyBuildHealth() {
    const auto& state = g->run->state();
    const double mult = state.character.build.max_health_mult * (1.0 + state.stats.max_health);
    const auto local = engine::LocalPlayer();
    const auto hp = local ? engine::ReadHp(local) : std::nullopt;
    // Every tick during an arena: never a player still loading (no maximum) or a dead one.
    if (!hp || hp->max <= 0 || hp->hp <= 0) return;
    BuildHealthState& b = g_buildHealth;
    if (b.generation != g->matchGeneration) b = {g->matchGeneration, hp->max, hp->max};
    const int target = std::clamp(static_cast<int>(std::lround(b.baseMax * mult)), 1, 32767);
    if (target == b.appliedMax) return;
    if (b.appliedMax == b.baseMax && hp->max == b.baseMax) {
        if (!engine::SetHealth(local, target)) return;  // the match's first change: full health
    } else {
        const int rise = std::max(0, target - b.appliedMax);
        SafeStore<std::int16_t>(local + re5::off::kMaxHp, static_cast<std::int16_t>(target));
        SafeStore<std::int16_t>(local + re5::off::kHp, static_cast<std::int16_t>(std::min(target, hp->hp + rise)));
    }
    RM_LOGI("build: maximum health %d -> %d (x%.2f)", b.appliedMax, target, mult);
    b.appliedMax = target;
}

// A kill's build effects in the HUD's top line (keys, Excella's stats).
void BuildKillNotice(const rm::KillOutcome& outcome, double now) {
    const rm::RunState& state = g->run->state();
    if (outcome.key_dropped) {
        g->notice = "KEY FOUND   " + Upper(Plural(state.keys, "key"));
        g->noticeUntil = now + 3.0;
        RM_LOGI("keys: a key dropped, %d held", state.keys);
    }
    if (!outcome.stat_gained.empty()) {
        static const std::map<std::string, std::string> names = {
            {"damage", "DAMAGE"}, {"defense", "DEFENSE"}, {"max_health", "HEALTH"}, {"crit", "CRITICALS"},
            {"move_speed", "SPEED"}, {"heal", "HEALING"}, {"supplies", "SUPPLIES"}};
        const auto it = names.find(outcome.stat_gained);
        const std::string stat = it != names.end() ? it->second : Upper(outcome.stat_gained);
        g->notice = Upper(Plain(state.character.build.name)) + "   " + stat + " UP " +
                    std::to_string(static_cast<int>(std::lround(outcome.stat_amount * 100.0))) + " PERCENT";
        g->noticeUntil = now + 3.0;
        RM_LOGI("build: melee kill, %s +%.2f (%d gains)", outcome.stat_gained.c_str(), outcome.stat_amount, state.stats.gains);
    }
}

// A player to a start unless they stand near it already (within `tolerance`, on its level). True
// when there is nothing more to do; false while the game has not placed them yet.
bool MoveUnitToStart(std::uintptr_t unit, const std::array<double, 3>& start, float tolerance, const char* when, const char* who) {
    if (!unit) return false;
    const float to[3] = {static_cast<float>(start[0]), static_cast<float>(start[1]), static_cast<float>(start[2])};
    const float dx = ReadOr<float>(unit + re5::off::kUnitPosition, 0.0f) - to[0];
    const float dy = ReadOr<float>(unit + re5::off::kUnitPosition + 4, 0.0f) - to[1];
    const float dz = ReadOr<float>(unit + re5::off::kUnitPosition + 8, 0.0f) - to[2];
    const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (distance <= tolerance && std::fabs(dy) <= kStartLevel) return true;
    const int copies = engine::WarpUnit(unit, to);
    if (copies == 0) {
        // Not placed by the game yet (or not safely movable): tried again on the next tick.
        static int waitedGeneration[2] = {-1, -1};
        int& waited = waitedGeneration[std::strcmp(who, "player") == 0 ? 0 : 1];
        if (waited != g->matchGeneration) {
            waited = g->matchGeneration;
            RM_LOGI("%s: the %s is not placed yet (%.0f %.0f %.0f); moving to the start later", when, who, to[0] + dx, to[1] + dy,
                    to[2] + dz);
        }
        return false;
    }
    RM_LOGI("%s: %s %.1f m from the start (%.1f m %s); moved there (%d copies)", when, who, distance / 100.0f, std::fabs(dy) / 100.0f,
            dy < 0.0f ? "below" : "above", copies);
    return true;
}

// M6.2: a campaign area starts the player at one of its entrances at random; the map's start is
// where its points, chests and boss are, so the player goes there. Tried on the match's first
// tick (under the loading fade, so it does not show as a teleport) and again when the arena
// begins. True when there is nothing more to do. M10: in a co-op run player 2 goes to their own
// start (the map editor's, the user, 2026-11-21: "set the player spawn point for both players"),
// else to player 1's. A start the editor set is kept to within 1.5 m (the map's own: 10 m).
bool MoveToMapStart(const char* when) {
    const rm::MapDef* map = CurrentMap();
    if (map == nullptr) return true;
    std::optional<std::array<double, 3>> start = map->start, start2 = map->start2;
    bool edited = false, edited2 = false;
    // The map editor's starts for the map, when it set them.
    if (const auto edit = g->run->map_edits().find(CurrentMapKey()); edit != g->run->map_edits().end()) {
        if (edit->second.start) start = edit->second.start, edited = true;
        if (edit->second.start2) start2 = edit->second.start2, edited2 = true;
    }
    bool done = true;
    if (start) done = MoveUnitToStart(engine::LocalPlayer(), *start, edited ? kEditedStartTolerance : kStartTolerance, when, "player");
    if (g->run->SeatCount() > 1) {
        const std::optional<std::array<double, 3>>& two = start2 ? start2 : start;
        const bool exact = start2 ? edited2 : edited;
        if (two) done = MoveUnitToStart(engine::HumanPlayerInSlot(1), *two, exact ? kEditedStartTolerance : kStartTolerance, when, "player 2") && done;
    }
    return done;
}
int g_startMovedGeneration = -1;

// An arena began: the director's grace starts, and the HUD names the map and the route (or the
// boss) for a few seconds (M5.3).
int g_arenaGeneration = -1;        // the match the arena began in (-1: none watched)
double g_arenaMatchGoneSince = -1.0;

void StopBossWatch();  // below, with the developer watch

void ArenaBegan(double now) {
    g->arenaBeganAt = now;
    g_arenaGeneration = g->matchGeneration;
    g_arenaMatchGoneSince = -1.0;
    g->boss = {};
    StopBossWatch();
    ApplyBuildHealth();
    ApplyBuildStacks();
    ApplyFireCurves();
    {
        const rm::SkinBuild& build = g->run->state().character.build;
        world::DropRules drops;
        drops.all = static_cast<int>(build.drops_as);
        if (build.drops_as_held_ammo) drops.heldAmmo = &HeldAmmoItem;
        drops.ownAmmo = &PartnerAmmoSwap;  // acts only while the mod's partner is out (Josh's backup)
        for (const auto& [from, to] : build.pickup_as) {
            drops.swaps.emplace_back(static_cast<std::uint16_t>(from), static_cast<std::uint16_t>(to));
        }
        for (const auto& [from, to] : build.items_as) {  // Safari Chris: a grenade picked up is a bomb
            drops.swaps.emplace_back(static_cast<std::uint16_t>(from), static_cast<std::uint16_t>(to));
        }
        world::SetDropRules(drops);
    }
    const rm::RunSnapshot s = g->run->Snapshot(now);
    const rm::MapDef* map = CurrentMap();
    MoveToMapStart("arena start");
    std::string line = map != nullptr ? Upper(Plain(map->name)) : std::string();
    if (map != nullptr && map->boss) line += "   BOSS " + Upper(Plain(map->boss->name));
    else if (!s.route_name.empty()) line += (line.empty() ? "" : "   ") + Upper(Plain(s.route_name));
    // The run-planned guests the director fields here (M3.3): named after the arena.
    std::vector<std::string> guests;
    std::string guestLog;
    if (const rm::Director* d = g->run->director()) {
        for (const rm::MapEnemy& e : d->map().roster) {
            if (e.home < 0) continue;
            guests.push_back(e.unit_class);
            guestLog += (guestLog.empty() ? ", guests " : ", ") + e.unit_class + " from " + std::to_string(e.home);
        }
    }
    const std::string from = rm::GuestHomes(*g->content, guests);
    g->noticeNext = from.empty() ? std::string() : "WITH ENEMIES FROM " + Upper(Plain(from));
    // A build whose guns take a random element each arena (Field Trials) names it next.
    if (!s.arena_element.empty()) {
        const rm::SkinBuild& build = g->run->state().character.build;
        const std::string trial = Upper(Plain(build.name)) + "   " + Upper(Plain(s.arena_element)) + " GUNS";
        g->noticeNext = g->noticeNext.empty() ? trial : trial + "   " + g->noticeNext;
        RM_LOGI("arena %d: the build's element is %s", s.arena, s.arena_element.c_str());
    }
    if (line.empty()) return;
    g->notice = line;
    g->noticeUntil = now + 5.0;
    RM_LOGI("arena %d: %s (stage %d, enemy threat %d%s)", s.arena, line.c_str(), CurrentMapKey(), g->run->ArenaThreatLevel(),
            guestLog.c_str());
}

// An arena's match the mod did not end: left (the pause menu's quit) or started over (its
// retry). The run is abandoned and settled like any other end. Before, it stayed active and the
// next START RUN went on with the same arena on another stage, with its enemies and chests from
// the first (user playtest 2026-11-05: Chris's arena 3 on stages 505, 105 and 407, the last time
// as Jill, whose death then ended Chris's run). A death, a cleared arena or a finished run leave
// the arena phase before their match ends, and stage changes happen between arenas.
constexpr double kArenaMatchGoneSeconds = 1.0;
constexpr double kSaveGuardAfterMatch = 30.0;  // seconds the save stays held after a run's match

void WatchArenaMatch(double now) {
    rm::RunController& run = *g->run;
    if (run.phase() != rm::Phase::ArenaActive) g_arenaGeneration = -1;  // set again by ArenaBegan
    if (g_arenaGeneration < 0) {
        g_arenaMatchGoneSince = -1.0;
        return;
    }
    if (!g->match.inMatch) {
        if (g_arenaMatchGoneSince < 0.0) g_arenaMatchGoneSince = now;
    } else {
        g_arenaMatchGoneSince = -1.0;
    }
    const bool restarted = g->match.inMatch && g->matchGeneration != g_arenaGeneration;
    const bool left = g_arenaMatchGoneSince >= 0.0 && now - g_arenaMatchGoneSince > kArenaMatchGoneSeconds;
    if (!restarted && !left) return;
    g_arenaGeneration = -1;
    // Suspended when it has a point to go on from (CONTINUE RUN plays this arena again), else
    // abandoned (its first arena: nothing to go back to).
    const int arena = run.state().arena_index;
    const rm::Status suspended = run.SuspendRun(now);
    if (suspended.ok()) {
        RM_LOGI("run: arena %d's match %s without the mod (the pause menu's %s?); the run is suspended (CONTINUE RUN)", arena,
                restarted ? "started over" : "was left", restarted ? "retry" : "quit");
        g->transition = {};
        g->matchUiOpenRequested = false;
        g_enemyTracks.clear();
        autopilot::Disarm("run suspended");
        RestoreBuildStacks();
        RestoreFireCurves();
        world::SetDropRules({});
        autopilot::ReturnToTitle(true);
        nativemenu::OpenOnPlayMenu(nativemenu::ScreenId::Main);  // CONTINUE RUN at its top
        host::SetStageOverride(-1);
        g->toasts.Push("Run suspended: CONTINUE RUN goes on from arena " + std::to_string(arena));
        return;
    }
    RM_LOGI("run: arena %d's match %s without the mod (the pause menu's %s?); the run is abandoned (%s)", arena,
            restarted ? "started over" : "was left", restarted ? "retry" : "quit", suspended.message.c_str());
    Report(run.AbandonRun(now), "abandon run (its match was left)");
    g->toasts.Push("Run abandoned: its match was quit or restarted");
}

bool ClearBossEventFlags(std::uintptr_t unit, const char* why);  // with the boss's fall, below

// The stage change asked the game's time-up and the game has not taken it: its match object still runs (the mod
// counts the match as ended once the countdown is 0, so TryBeginArena no longer looks).
void WatchStageChange(double now) {
    if (!g->transition.pending || !g->run->HasActiveRun()) return;
    // The game's time-up not taken: the match object still running (the user, 2026-11-23, after Uroboros
    // Wesker: "the next stage never comes"; it ran on for 20 s). From 6 s on, every 5 s, three times: what
    // holds it in the log, the dead boss's event flags cleared, the time-up asked again. Only while the old match
    // object still runs (state 0): after the game's own time-up (state 1) a request would end the next match.
    static int nudged = 0;
    static int nudgeGeneration = -1;
    if (nudgeGeneration != g->transition.generation) {
        nudgeGeneration = g->transition.generation;
        nudged = 0;
    }
    const MercTimerView timer = ReadMercTimer();
    if (g->matchGeneration == g->transition.generation && timer.recent && timer.state == 0 && nudged < 3 &&
        now - g->transition.startedAt >= 6.0 + 5.0 * nudged) {
        ++nudged;
        const auto app = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
        RM_LOGW("stage change: the match still runs %.0f s after its end was asked (countdown %.1f, state %d; flags %08X %08X, "
                "screens %08X; boss %s %s); asking again (%d of 3)",
                now - g->transition.startedAt, timer.countdown, timer.state,
                app ? ReadOr<std::uint32_t>(app + re5::off::kAppEventFlags, 0) : 0u, app ? ReadOr<std::uint32_t>(app + re5::off::kAppFlags, 0) : 0u,
                app ? ReadOr<std::uint32_t>(app + re5::off::kAppScreenFlags, 0) : 0u,
                g->boss.fallen ? engine::ClassName(g->boss.fallen).c_str() : "-",
                g->boss.fallen ? engine::CurrentActionName(g->boss.fallen).c_str() : "", nudged);
        ClearBossEventFlags(g->boss.fallen, "the stage change waited");
        RequestMercMatchEnd();
    }
}

void TryBeginArena(double now) {
    rm::RunController& run = *g->run;
    if (!run.HasActiveRun() || !g->match.inMatch) return;
    const rm::Phase phase = run.phase();
    const bool waitingFirst = phase == rm::Phase::Idle && run.state().arena_index == 0;
    const bool waitingNext = phase == rm::Phase::RouteSelection && run.state().route_chosen;
    if (!waitingFirst && !waitingNext) return;
    if (!PlaysAs(g->match.localCharacter, run.state().character_id, run.state().skin_id)) {
        static double lastWarn = -100.0;
        if (now - lastWarn > 10.0) {
            lastWarn = now;
            g->toasts.Push("Playing " + g->match.localCharacter + " but the run is for " +
                           run.state().character_id + "; arena not started");
        }
        return;
    }
    // The inventory is complete only once the match object runs (the game adds the
    // character's own loadout after the player appears), so item writes wait for it.
    // The game fills the character's own loadout shortly after its match object starts
    // running, so inventory writes wait a moment longer than the first countdown update.
    static int runningGeneration = -1;
    static double runningSince = 0.0;
    const bool countdownSeen = ReadMercTimer().recent;
    if (countdownSeen && runningGeneration != g->matchGeneration) {
        runningGeneration = g->matchGeneration;
        runningSince = now;
    }
    const bool matchRunning = countdownSeen && now - runningSince >= kInventorySettleSeconds;
    if (waitingNext && g->transition.pending) {
        if (now - g->transition.startedAt > kStageChangeTimeoutSeconds && g->matchGeneration == g->transition.generation) {
            RM_LOGW("stage change: no new match after %.0f s; continuing in the current match",
                    now - g->transition.startedAt);
            g->toasts.Push("Stage change failed; the run continues here");
            g->transition.pending = false;
        } else {
            // Waiting for the match on the next stage.
            if (g->matchGeneration == g->transition.generation || !matchRunning) return;
            if (g->coopLobbyNeeded) {
                // A resumed co-op run's first match: player 2 joined again in its lobby.
                g->coopLobbyNeeded = false;
                const engine::PlayerInfo* two = nullptr;
                const auto players = engine::ReadPlayers();
                for (const auto& p : players.players) {
                    if (p.object && p.slot == 1 && p.control == 0) two = &p;
                }
                if (two != nullptr) {
                    RecordCoopLobby();
                    rm::SeatScope seat(run, 1);
                    const std::string classCharacter = engine::CharacterIdForClass(two->className);
                    if (!PlaysAs(classCharacter, run.state().character_id, run.state().skin_id)) {
                        RM_LOGW("co-op: player 2 plays %s but their seat is %s", classCharacter.c_str(), run.state().character_id.c_str());
                    }
                } else {
                    RM_LOGW("co-op: the resumed run's match has no second player (players %d)", players.count);
                    g->toasts.Push("Rogue Mercenaries: player 2 is not in this match");
                }
            }
            const rm::Status status = run.BeginArena(now);
            Report(status, "begin arena");
            g->arenaEndRequested = false;
            if (status.ok()) {
                ArenaBegan(now);
                ForEachSeatTurn([] {
                    ApplyBuildHealth();  // (player 1's: done by ArenaBegan) before the carried health
                    ApplyCarriedInventory();
                    RestockWeapons();
                    RestoreCarriedHp();
                });
                for (const int seat : run.ConsumeRevivedSeats()) ReviveSeat(seat);
                g->transition.pending = false;
                RM_LOGI("stage change: arena %d started on stage %d", run.state().arena_index, g->currentStage);
            }
            return;
        }
    }
    if (waitingNext && g->settings.stagePerArena && autopilot::CanChangeStage() && engine::Caps().inventory) {
        StartStageTransition(now);
        return;
    }
    if (waitingFirst && !matchRunning) return;
    const rm::Status status = run.BeginArena(now);
    Report(status, "begin arena");
    g->arenaEndRequested = false;
    if (status.ok()) ArenaBegan(now);
    if (status.ok() && waitingFirst) ForEachSeatTurn([] { ApplyLoadoutToInventory(); });
}

// The arena start's hold (the user, 2026-11-11: "when you start a stage and change weapon fast, it
// maintains that in the inventory ... so people can't do that or see how the inventory changes"):
// from a run's match start until its inventory is laid out (ApplyLoadoutToInventory at the first
// arena, ApplyCarriedInventory after a stage change or CONTINUE RUN, both in TryBeginArena), the game
// sees no key or button (hooks_input; the sticks and the mouse's movement still reach it), so no gun
// of the game's own loadout is switched to and the inventory is not opened before the run's is in.
// At most kInventoryHoldSeconds a match, should the layout never come (a run for another character,
// a stage change that failed), counted from the end of the match's start (the game's main state 6,
// MercStartRunning: its intro took the whole 10 s in alpha.17, the layout came 1.5..3 s after the
// hold, and the user, 2026-11-11: "inventory is still accesible before the change happens...").
// Not while the intro's shots play (MercIntroShotsPlaying: the run's skip did not end them; the game
// locks the controls then): a press skips them, the game's own way (2026-11-11, the user: "announcer
// sitll plays and you can't skip it yet").
constexpr double kInventoryHoldSeconds = 10.0;
std::atomic<bool> g_holdButtons{false};

// TryBeginArena's wait: a run's match whose inventory is not laid out yet.
bool InventoryPending() {
    rm::RunController& run = *g->run;
    if (!run.HasActiveRun() || !g->match.inMatch) return false;
    const rm::Phase phase = run.phase();
    if (phase == rm::Phase::Idle && run.state().arena_index == 0) return true;
    return phase == rm::Phase::RouteSelection && run.state().route_chosen && g->transition.pending &&
           g->matchGeneration != g->transition.generation;
}

void UpdateInventoryHold(double now) {
    static int generation = -1;
    static double since = 0.0;
    static bool expired = false;
    bool hold = InventoryPending();
    const bool intro = MercIntroShotsPlaying();
    if (hold && generation != g->matchGeneration) {
        generation = g->matchGeneration;
        since = now;
        expired = false;
    }
    if (MercStartRunning()) since = now;
    if (hold && !expired && now - since > kInventoryHoldSeconds) {
        RM_LOGW("inventory: no layout %.0f s into the match; keys and buttons go back to the game", kInventoryHoldSeconds);
        expired = true;
    }
    hold = hold && !expired && !intro;
    if (hold != g_holdButtons.load()) {
        g_holdButtons = hold;
        RM_LOGI("inventory: keys and buttons %s (match %d, %.1f s in)",
                hold ? "held until the layout" : intro ? "with the game (the intro's shots play; a press skips them)"
                                                       : "back to the game",
                g->matchGeneration, now - since);
    }
}

// Every 2 s of a director arena: live enemies the director did not spawn are logged once each
// (a stage's own special enemies may come by another path than the blocked set spawn), and
// in developer mode the director units' mean distance to the player (do they come?).
void TraceDirectorArena(double now, const std::optional<std::array<double, 3>>& player) {
    static double next = 0.0;
    static std::set<std::uintptr_t> reported;
    if (now < next) return;
    next = now + 2.0;
    double distance = 0.0;
    int counted = 0;
    for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
        if (e.hp <= 0) continue;
        const float x = ReadOr<float>(e.object + re5::off::kUnitPosition, 0.0f);
        const float y = ReadOr<float>(e.object + re5::off::kUnitPosition + 4, 0.0f);
        const float z = ReadOr<float>(e.object + re5::off::kUnitPosition + 8, 0.0f);
        if (g->directorUnits.count(e.object) == 0) {
            if (reported.insert(e.object).second) {
                RM_LOGW("director: untracked enemy %08X %s hp %d/%d at %.0f %.0f %.0f (not spawned by the director)",
                        static_cast<unsigned>(e.object), engine::ClassName(e.object).c_str(), e.hp, e.max, x, y, z);
            }
            continue;
        }
        if (player) {
            distance += std::sqrt(std::pow(x - (*player)[0], 2) + std::pow(z - (*player)[2], 2));
            ++counted;
        }
    }
    if (g->settings.developerMode && counted > 0) {
        RM_LOGI("director: %d units, mean distance to the player %.0f", counted, distance / counted);
    }
}

// Bosses that fight from where they are and move themselves (U-8 of the capsule
// dome: its Shift takes it around the dome); the mod never moves them.
// Uroboros Aheri (uEm42) is a mass that rises beside the tanker's deck from its story spot (its
// map's boss "spawn", s511 set Uro3_Battle) and never walks: moved, it hung in the air or sank into
// the deck (2026-11-08: the user, "it spawned incorrectly ... you were hitting it from below").
bool BossHoldsGround(const std::string& cls) { return cls == "uEm43" || cls == "uEm42"; }

// Enemies that cannot reach the player (behind a door the story opens, on a ledge, a boss at a
// door) are moved: one far from the player that has not moved 1.5 m in 12 s (8 s for a boss), and
// the last few when nothing has died for a while and they are far. The director gives each one
// another point within the player's reach and drops the point it was stuck at (user playtest
// 2026-11-03: Spencer's mansion, the Uroboros at a door). The very last enemy comes to the player
// sooner, to the nearest point, when nothing has hurt it for a while (the user, 2026-11-09: "sometime
// is very hard to find him"). Bosses never by these two rules, only when they stand stuck.
struct StuckTrack {
    float anchor[3] = {};
    double anchorAt = 0.0;
    double lastRescue = -1.0e9;
    bool seenNoted = false;   // "in the player's sight" logged since anchorAt
    bool warped = false;      // moved, and not yet seen leaving the point it was moved to
    float warpedFrom[3] = {};
    int failedWarps = 0;      // moves it came straight back from
    int lonePulls = 0;        // pulls towards the player as the very last enemy
    int lastHp = -1;
    double hurtAt = 0.0;      // the last time its health went down
};

bool PlayerFacing(std::uintptr_t player, float& fx, float& fz);

// Whether the player may be looking at `pos`. The camera looks over his shoulder the way he
// faces, so a point counts when it is in front of a spot behind him (or close to him whichever
// way he looks) and no wall stands between his eyes and it. Unknown facing or no collision
// query counts as seen.
constexpr float kSeenNear = 600.0f;     // this close, only a wall hides it
constexpr float kCameraBack = 300.0f;   // the camera's spot behind the player
constexpr float kSeenCone = 0.42f;      // cos 65 degrees from the camera's spot
constexpr float kEyeHeight = 160.0f;
constexpr float kBodyHeight = 120.0f;
bool PlayerMaySee(std::uintptr_t local, const std::array<double, 3>& player, const float pos[3]) {
    const float px = static_cast<float>(player[0]), py = static_cast<float>(player[1]), pz = static_cast<float>(player[2]);
    const float dx = pos[0] - px, dz = pos[2] - pz;
    if (std::sqrt(dx * dx + dz * dz) > kSeenNear) {
        float fx = 0.0f, fz = 0.0f;
        if (!local || !PlayerFacing(local, fx, fz)) return true;
        const float vx = pos[0] - (px - fx * kCameraBack), vz = pos[2] - (pz - fz * kCameraBack);
        const float len = std::sqrt(vx * vx + vz * vz);
        if (len > 1.0f && (vx * fx + vz * fz) / len < kSeenCone) return false;  // beside or behind the view
    }
    const float eye[3] = {px, py + kEyeHeight, pz};
    const float body[3] = {pos[0], pos[1] + kBodyHeight, pos[2]};
    const auto hit = engine::CastSegment(eye, body);
    return !hit || !hit->Blocked();
}

// M10 and a player's report (2026-11-18: enemies "teleport all over the map ... any time the
// enemy wasn't right in front of me"): the facing guess above misses where the camera looks (the
// right stick turns it, not the player), and in co-op it only knew one player. Now a point is seen
// when it is near any standing player with no wall between, or inside any game camera's view
// (each split-screen half has one) with nothing between that camera and it.
struct Watchers {
    std::vector<std::array<double, 3>> players;  // standing human players
    std::vector<std::uintptr_t> units;           // the same players' units (the facing fallback)
    std::vector<engine::CameraView> views;
};
constexpr float kViewMargin = 1.15f;  // a little wider than the camera's own view

Watchers ReadWatchers() {
    Watchers w;
    const int seats = std::max(1, g->run->SeatCount());
    for (int seat = 0; seat < seats; ++seat) {
        const auto unit = seats > 1 ? engine::HumanPlayerInSlot(seat) : engine::LocalPlayer();
        if (!unit) continue;
        const auto hp = engine::ReadHp(unit);
        if (seats > 1 && (!hp || hp->hp <= 0)) continue;  // a fallen player sees nothing
        w.players.push_back({ReadOr<float>(unit + re5::off::kUnitPosition, 0.0f), ReadOr<float>(unit + re5::off::kUnitPosition + 4, 0.0f),
                             ReadOr<float>(unit + re5::off::kUnitPosition + 8, 0.0f)});
        w.units.push_back(unit);
    }
    w.views = engine::ReadCameraViews();
    return w;
}

bool InCameraView(const engine::CameraView& v, const float point[3]) {
    float f[3] = {v.target[0] - v.eye[0], v.target[1] - v.eye[1], v.target[2] - v.eye[2]};
    const float fl = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (fl < 1.0e-3f) return true;  // no direction: count it as seen
    for (float& c : f) c /= fl;
    float u[3] = {v.up[0], v.up[1], v.up[2]};
    float r[3] = {f[1] * u[2] - f[2] * u[1], f[2] * u[0] - f[0] * u[2], f[0] * u[1] - f[1] * u[0]};
    const float rl = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
    if (rl < 1.0e-3f) return true;
    for (float& c : r) c /= rl;
    u[0] = r[1] * f[2] - r[2] * f[1];
    u[1] = r[2] * f[0] - r[0] * f[2];
    u[2] = r[0] * f[1] - r[1] * f[0];
    const float to[3] = {point[0] - v.eye[0], point[1] - v.eye[1], point[2] - v.eye[2]};
    const float z = to[0] * f[0] + to[1] * f[1] + to[2] * f[2];
    if (z <= 0.0f) return false;  // behind the camera
    const float tanV = std::tan(v.fov * 0.5f * 3.14159265f / 180.0f) * kViewMargin;
    const float tanH = tanV * v.aspect;
    const float x = to[0] * r[0] + to[1] * r[1] + to[2] * r[2];
    const float y = to[0] * u[0] + to[1] * u[1] + to[2] * u[2];
    return std::fabs(x) <= z * tanH && std::fabs(y) <= z * tanV;
}

bool AnyoneMaySee(const Watchers& w, const float pos[3]) {
    const float body[3] = {pos[0], pos[1] + kBodyHeight, pos[2]};
    const auto clear = [&](const float from[3]) {
        const auto hit = engine::CastSegment(from, body);
        return !hit || !hit->Blocked();
    };
    for (const auto& p : w.players) {
        const float dx = pos[0] - static_cast<float>(p[0]), dz = pos[2] - static_cast<float>(p[2]);
        const float eye[3] = {static_cast<float>(p[0]), static_cast<float>(p[1]) + kEyeHeight, static_cast<float>(p[2])};
        if (std::sqrt(dx * dx + dz * dz) <= kSeenNear && clear(eye)) return true;
    }
    if (w.views.empty()) {
        // No camera to read: each player's facing, as before.
        for (std::size_t i = 0; i < w.players.size(); ++i) {
            if (PlayerMaySee(w.units[i], w.players[i], pos)) return true;
        }
        return false;
    }
    for (const auto& v : w.views) {
        if (InCameraView(v, body) && clear(v.eye)) return true;
    }
    return false;
}

// The nearest standing player to `pos` (horizontally): its index in w.players, and the distance.
std::pair<std::size_t, float> NearestWatcher(const Watchers& w, const float pos[3]) {
    std::pair<std::size_t, float> best{0, std::numeric_limits<float>::max()};
    for (std::size_t i = 0; i < w.players.size(); ++i) {
        const float d = static_cast<float>(std::hypot(pos[0] - w.players[i][0], pos[2] - w.players[i][2]));
        if (d < best.second) best = {i, d};
    }
    return best;
}

// Nothing in a straight line between `p` and the player (a boss's way to him: the Uroboros
// came from behind a door, user playtest 2026-11-04). No collision query counts as open.
bool OpenToPlayer(const std::array<double, 3>& player, const std::array<double, 3>& p) {
    const float from[3] = {static_cast<float>(p[0]), static_cast<float>(p[1]) + kBodyHeight, static_cast<float>(p[2])};
    const float to[3] = {static_cast<float>(player[0]), static_cast<float>(player[1]) + kBodyHeight, static_cast<float>(player[2])};
    const auto hit = engine::CastSegment(from, to);
    return !hit || !hit->Blocked();
}
std::unordered_map<std::uintptr_t, StuckTrack> g_stuckTracks;
// Spots where an enemy stood stuck this match. On the Port (stage 204, floors at about 1, 3.6,
// 4.3 and 7 m) the same few dead ends caught one enemy after another, some of them right at a
// director point, and some 94 moves in two arenas did not end it (user playtest 2026-11-07): no
// enemy is moved to, nor preferably spawned at, a point near one.
std::vector<std::array<double, 3>> g_trapSpots;
constexpr double kTrapRadius = 400.0;  // 4 m
constexpr double kSameFloor = 250.0;   // 2.5 m: the player's floor
constexpr std::size_t kMaxTrapSpots = 64;

bool NearTrap(const std::array<double, 3>& p) {
    for (const auto& t : g_trapSpots) {
        const double dx = p[0] - t[0], dy = p[1] - t[1], dz = p[2] - t[2];
        if (dx * dx + dy * dy + dz * dz < kTrapRadius * kTrapRadius) return true;
    }
    return false;
}

void NoteTrap(const float pos[3], const std::string& cls) {
    const std::array<double, 3> at = {pos[0], pos[1], pos[2]};
    if (NearTrap(at) || g_trapSpots.size() >= kMaxTrapSpots) return;
    g_trapSpots.push_back(at);
    RM_LOGI("director: %s stuck at %.0f %.0f %.0f; no enemy goes within 4 m of it this match (%zu such spots)", cls.c_str(), pos[0],
            pos[1], pos[2], g_trapSpots.size());
}
double g_stuckCheckAt = 0.0;
int g_stuckRemaining = -1;
double g_stuckRemainingSince = 0.0;
constexpr double kStuckCheckEvery = 0.5;
// A Majini that has not seen the player stands where it is (its search circle can be 5 m), so
// "unmoved 12 s, 9 m away" moved idle enemies about all the time: "is it normal for enemies to
// teleport all over the map? ... pretty much any time the enemy wasn't right in front of me" (a
// player's report, 2026-11-18). Now an enemy stands unmoved 30 s, and only while the fight is
// quiet (nothing died for a while), before it is moved; one move at a time, some seconds apart.
constexpr double kStuckSeconds = 30.0;
constexpr double kQuietBeforeMoves = 20.0;     // no kill for this long before a stuck one is moved
constexpr double kMoveSpacing = 6.0;           // seconds between two moves (bosses aside)
constexpr double kBossStuckSeconds = 8.0;
constexpr double kBossLogEvery = 5.0;
constexpr float kStuckMove = 150.0f;           // moved less than this ...
constexpr float kStuckFar = 900.0f;            // ... while farther than this from the player
constexpr int kLastEnemies = 3;
constexpr double kLastEnemiesQuiet = 25.0;     // no kill for this long ...
constexpr float kLastEnemiesFar = 1500.0f;     // ... and this far: pulled in
constexpr int kFailedWarpsToFinish = 2;        // one of the last back where it was after this many moves: finished
// The very last enemy came "too close" and moved "too much" (the user, 2026-11-18: the Mines'
// crawler, often on a wall above the player's floor): it waits longer, is pulled only from
// farther, never to a point nearer than kLonePullMin, and its wait starts over after a pull.
constexpr double kLoneFarSeconds = 20.0;       // the very last enemy, unhurt this long and ...
constexpr float kLoneFar = 1500.0f;            // ... this far away (or 8 m away on another floor), is pulled in
constexpr float kLoneOtherFloorFar = 800.0f;
constexpr double kLoneQuietSeconds = 40.0;     // ... or unhurt this long and not near
constexpr float kLoneNear = 1000.0f;
constexpr float kLonePullMin = 1200.0f;        // a pull's point is at least this far from the player
constexpr double kLonePullEvery = 30.0;        // seconds between two pulls of the last enemy
constexpr int kMaxLonePulls = 2;               // then, still far and unhurt, it is finished
double g_lastMoveAt = -1.0e9;

void RescueStuckEnemies(double now, const std::optional<std::array<double, 3>>& player) {
    rm::RunController& run = *g->run;
    if (!player || now < g_stuckCheckAt) return;
    g_stuckCheckAt = now + kStuckCheckEvery;
    const int remaining = run.RemainingEnemies();
    if (remaining != g_stuckRemaining) {
        g_stuckRemaining = remaining;
        g_stuckRemainingSince = now;
    }
    const bool lastFew = remaining <= kLastEnemies && now - g_stuckRemainingSince > kLastEnemiesQuiet;
    for (auto it = g_stuckTracks.begin(); it != g_stuckTracks.end();) {
        it = g->directorUnits.count(it->first) ? std::next(it) : g_stuckTracks.erase(it);
    }
    // Every standing player and camera (co-op: both): an enemy fighting player 2 is not "far",
    // and one either player may see stays where it is.
    Watchers watchers = ReadWatchers();
    if (watchers.players.empty()) watchers.players.push_back(*player);
    for (const auto& [unit, id] : g->directorUnits) {
        const auto hp = engine::ReadHp(unit);
        if (!hp || hp->hp <= 0) continue;
        float pos[3];
        for (int k = 0; k < 3; ++k) pos[k] = ReadOr<float>(unit + re5::off::kUnitPosition + k * 4, 0.0f);
        auto [it, fresh] = g_stuckTracks.try_emplace(unit);
        StuckTrack& t = it->second;
        if (fresh || (t.lastHp >= 0 && hp->hp < t.lastHp)) t.hurtAt = now;
        t.lastHp = hp->hp;
        const float moved = std::sqrt(std::pow(pos[0] - t.anchor[0], 2.0f) + std::pow(pos[1] - t.anchor[1], 2.0f) +
                                      std::pow(pos[2] - t.anchor[2], 2.0f));
        const auto [nearestIndex, away] = NearestWatcher(watchers, pos);
        const std::array<double, 3>& nearest = watchers.players[nearestIndex];
        if (t.warped && moved > kStuckMove) {
            // It left the point it was moved to: straight back where it was, the move did not
            // take. A Licker (uEm32) in a campaign area went back to the same spot after every
            // move (8 position copies written, 10 for a Majini), the last enemy 51 m away, and
            // the arena never ended (user playtest 2026-11-05, stage 310).
            t.warped = false;
            const float back = std::sqrt(std::pow(pos[0] - t.warpedFrom[0], 2.0f) + std::pow(pos[1] - t.warpedFrom[1], 2.0f) +
                                         std::pow(pos[2] - t.warpedFrom[2], 2.0f));
            if (back < kStuckMove) {
                ++t.failedWarps;
                RM_LOGI("director: %s is back at %.0f %.0f %.0f after its move (%d)", engine::ClassName(unit).c_str(), pos[0], pos[1],
                        pos[2], t.failedWarps);
            }
        }
        if (t.failedWarps >= kFailedWarpsToFinish && remaining <= kLastEnemies && unit != g->boss.unit && now - t.lastRescue >= 5.0) {
            // One of the last that cannot be moved and has not come to the player: finished, so
            // the arena can end (counted like any death, DetectEnemyDeaths). Never a boss.
            const bool done = director::Damage(unit, hp->hp);
            RM_LOGI("director: %s cannot be moved (back at %.0f %.0f %.0f after %d moves), %.0f m from the player, %d left; %s",
                    engine::ClassName(unit).c_str(), pos[0], pos[1], pos[2], t.failedWarps, away / 100.0f, remaining,
                    done ? "finished so the arena can end" : "its damage was refused");
            t.failedWarps = done ? 0 : t.failedWarps;
            t.lastRescue = now;
            continue;
        }
        const bool boss = unit == g->boss.unit;
        if (boss) {
            static double loggedAt = -1.0e9;
            if (now - loggedAt >= kBossLogEvery) {
                loggedAt = now;
                RM_LOGI("director: boss %s at %.0f %.0f %.0f, %.1f m from the player (%.1f m above), %s", engine::ClassName(unit).c_str(),
                        pos[0], pos[1], pos[2], away / 100.0f, (pos[1] - static_cast<float>(nearest[1])) / 100.0f,
                        engine::CurrentActionName(unit).c_str());
            }
            // U-8 holds its dome and moves around it itself (cEm43ActShift); moved
            // every 8 s it did not close in, it seemed to teleport all around (user playtest
            // 2026-11-04). It is never moved. Other bosses only when they stand stuck, like any
            // enemy.
            if (BossHoldsGround(engine::ClassName(unit))) continue;
            // The Uroboros' own trip under the floor to reach the player (Dive, UnderGround, Float) is
            // no being stuck: it stands parked until it comes up.
            const std::string doing = engine::CurrentActionName(unit);
            if (doing == "cEm40ActDive" || doing == "cEm40ActUnderGround" || doing == "cEm40ActFloat") {
                for (int k = 0; k < 3; ++k) t.anchor[k] = pos[k];
                t.anchorAt = now;
                continue;
            }
        }
        const bool lone = remaining == 1 && !boss;
        if (fresh || moved > kStuckMove) {
            for (int k = 0; k < 3; ++k) t.anchor[k] = pos[k];
            t.anchorAt = now;
            t.seenNoted = false;
            if (!lastFew && !lone) continue;
        }
        const bool quiet = now - g_stuckRemainingSince > kQuietBeforeMoves;
        // The very last enemy only by its own rule below (towards the player): moved as "stuck" to
        // any point in reach it was taken 36 m away, from 12 m (2026-11-18).
        const bool stuck = !lone && away > kStuckFar && (boss ? now - t.anchorAt > kBossStuckSeconds : quiet && now - t.anchorAt > kStuckSeconds);
        const bool straggler = !lone && lastFew && !boss && away > kLastEnemiesFar;
        const double unhurt = now - std::max(t.hurtAt, g_stuckRemainingSince);
        const bool otherFloor = std::fabs(pos[1] - static_cast<float>(nearest[1])) > static_cast<float>(kSameFloor);
        const bool lost = lone && ((unhurt > kLoneFarSeconds && (away > kLoneFar || (otherFloor && away > kLoneOtherFloorFar))) ||
                                   (unhurt > kLoneQuietSeconds && away > kLoneNear));
        if ((!stuck && !straggler && !lost) || now - t.lastRescue < (lost ? kLonePullEvery : 15.0)) continue;
        if (lost && t.lonePulls >= kMaxLonePulls) {
            // A Majini that never saw the player walks back to its own spot after a pull (34 m in
            // 30 s on the Village, 2026-11-18), and pulled again and again it seemed to teleport
            // all the time. After two pulls the last enemy is finished so the arena can end
            // (counted like any death, DetectEnemyDeaths), as one that cannot be moved is.
            const bool done = director::Damage(unit, hp->hp);
            RM_LOGI("director: %s, the last one, %.0f m from the player and unhurt %.0f s after %d pulls; %s", engine::ClassName(unit).c_str(),
                    away / 100.0f, unhurt, t.lonePulls, done ? "finished so the arena can end" : "its damage was refused");
            t.lastRescue = now;
            continue;
        }
        if (!boss && now - g_lastMoveAt < kMoveSpacing) continue;  // one at a time
        // Never before the players' eyes: one they may be looking at stays where it is, and the
        // others go only to a point out of their sight (user playtest 2026-11-04: enemies vanished
        // in view and appeared elsewhere).
        if (AnyoneMaySee(watchers, pos)) {
            if (!t.seenNoted) {
                t.seenNoted = true;
                RM_LOGI("director: %s still %.0f s at %.0f %.0f %.0f, %.0f m from the player, in his sight; left there",
                        engine::ClassName(unit).c_str(), now - t.anchorAt, pos[0], pos[1], pos[2], away / 100.0f);
            }
            continue;
        }
        if (stuck) NoteTrap(pos, engine::ClassName(unit));
        // Out of his sight, never near a spot one stood stuck at, and his own floor first (as a
        // boss's spawn): from another floor it often found no way down to him.
        // Failing those, anywhere out of his sight, as before.
        // The point is chosen near the player nearest to it (co-op: the one it was after).
        const std::optional<std::array<double, 3>> target = nearest;
        const float awayNow = away;
        auto accept = [&](bool sameFloor, bool avoidTraps) {
            return [&, sameFloor, avoidTraps](const std::array<double, 3>& p) {
                const float at[3] = {static_cast<float>(p[0]), static_cast<float>(p[1]), static_cast<float>(p[2])};
                if (AnyoneMaySee(watchers, at) || (avoidTraps && NearTrap(p))) return false;
                if (boss && !OpenToPlayer(nearest, p)) return false;
                // A pull brings the last one nearer (one went from 15 m to 30 m, every nearer point
                // being in sight), and never nearer than kLonePullMin.
                if (lost) {
                    const float d = NearestWatcher(watchers, at).second;
                    if (d < kLonePullMin || d > awayNow - kStuckMove) return false;
                }
                return !sameFloor || std::fabs(p[1] - nearest[1]) <= kSameFloor;
            };
        };
        auto to = run.DirectorRelocate(id, target, accept(true, true), lost);
        if (!to) to = run.DirectorRelocate(id, target, accept(false, true), lost);
        if (!to) to = run.DirectorRelocate(id, target, accept(false, false), lost);
        if (!to) {
            if (lost) {
                // No nearer point out of sight: counts as a pull, so it cannot wait forever.
                ++t.lonePulls;
                t.lastRescue = now;
                RM_LOGI("director: %s, the last one, %.0f m from the player: no nearer point out of sight (%d)",
                        engine::ClassName(unit).c_str(), away / 100.0f, t.lonePulls);
                continue;
            }
            t.lastRescue = now - 10.0;  // no point out of sight now: again in 5 s
            continue;
        }
        const float dest[3] = {static_cast<float>((*to)[0]), static_cast<float>((*to)[1]), static_cast<float>((*to)[2])};
        const int copies = engine::WarpUnit(unit, dest);
        RM_LOGI("director: %s %s %.0f s at %.0f %.0f %.0f, %.0f m from the player; moved to %.0f %.0f %.0f (%d copies)",
                engine::ClassName(unit).c_str(), stuck ? "stuck" : lost ? "the last one, not being hurt" : "one of the last, quiet", now - t.anchorAt,
                pos[0], pos[1], pos[2], away / 100.0f, dest[0], dest[1], dest[2], copies);
        for (int k = 0; k < 3; ++k) {
            t.warpedFrom[k] = pos[k];
            t.anchor[k] = dest[k];
        }
        t.warped = copies > 0;
        t.anchorAt = now;
        t.lastRescue = now;
        if (lost) {
            t.hurtAt = now;  // its wait for another pull starts over
            ++t.lonePulls;
        }
        if (!boss) g_lastMoveAt = now;
    }
}

// The Uroboros (uEm40) has a brain of its own (uEmIntel40: its near and far grabs, front and back
// slams, roar, run, a path to the player, damage reactions and regeneration). Its constructor starts
// it in the story's waiting mode (+0x20C0), where it only walks and never attacks, and the brain
// leaves that mode when story flag 9 is set, which no run does: it walked straight on and stood
// (user playtests 4 and 5), and the two moves the mod ordered in its place were all it ever did (user
// playtest 2026-11-08: "he only uses grab and he spams that all the time"). A run's Uroboros is
// released the way the brain releases it: waiting mode off, and its roar asked for. The story's
// health for its arms and head comes with it, since they take damage from then on
// (research/re5-engine-map.md "The Uroboros' brain").
constexpr std::int16_t kEm40ArmLife = 420;   // s103_em00 ARM_L_LIFE, ARM_R_LIFE 220, + the 200 of its apply
constexpr std::int16_t kEm40HeadLife = 375;  // HEAD_LIFE 175 + 200

constexpr double kBossFallSeconds = 3.0;  // a dead boss's fall before the arena's screens (DriveArena)

// A dead boss's fall. The mod counts a boss dead when its health reaches zero, but some never die
// there: Wesker (uEm81) fights on at 0 of 8500 (his death is scripted in the campaign), and the
// others only start their death from the hit that kills them, not from health taken some other way
// (Popokarimu walked on at zero after SubHp; build/runs/20261108-011728-bossarena-uEm44-s108). So a
// boss that has not begun a death of its own shortly after (an action named Die/Dead) is given
// its own: Wesker his Shrink, the weakened stagger the campaign's injection follows (6 s;
// build/runs/20261107-233900-boss-uEm81-s506), the others their death. The Uroboros dies by itself.
struct ScriptedFall {
    const char* cls;
    const char* action;
    double after;  // seconds after its death: a killing hit's own death starts at once
};
constexpr ScriptedFall kScriptedFalls[] = {
    {"uEm81", "cEm80ActShrink", 0.0},    {"uEm80", "cEm80ActShrink", 0.0},    {"uEm44", "cEm44ActDie", 0.3},
    {"uEm84", "cEm84ActDieNormal", 0.3}, {"uEm83", "cEm83ActDieNormal", 0.3},
    // Uroboros Wesker fights on at zero health too (his end is the story's): his last pinned fall.
    {"uEm82", "cEm82DmgLastPinionDie", 0.0},
    // Uroboros Mkono (uEm41) has the Uroboros' deaths; its own health is 32767 (its end in the story
    // is the flamethrower room's), so one is given if it has not begun its own.
    {"uEm41", "cEm40ActDead", 0.3},
};
std::uintptr_t g_fallDone = 0;

bool FallingByItself(const std::string& action) {
    return action.find("Die") != std::string::npos || action.find("Dead") != std::string::npos;
}

// A boss's scripted kills, turned into a plain attack in a run as they begin (before the player
// is caught). Wesker's knife-hand (cEm80ActAtkSyutoStart, then AtkSyuto with the player in
// SyutoEsc_PL, then AtkSyutoDie) kills at full health past the run's health, its perks and the
// developer invulnerability, with the story's death fade (2026-11-08, scripts/test_black_screen.sh:
// two of four arenas, build/runs/20261108-150643-blackscreen r3, r4). His other grabs (the knee,
// the choke) take the camera for their close-up and give it back.
struct ScriptedKill {
    const char* cls;
    const char* start;   // the move's first action
    const char* instead; // the attack started in its place
    double hurt = 0.0;   // the share of the nearest player's maximum health it takes instead (never the last 1)
};
constexpr ScriptedKill kScriptedKills[] = {
    {"uEm81", "cEm80ActAtkSyutoStart", "cEm80ActAtkKick"},
    {"uEm80", "cEm80ActAtkSyutoStart", "cEm80ActAtkKick"},
    // Its later parts, should one begin on its own (2026-11-22: at zero health, after his fall, he went
    // straight into AtkSyutoDie and the player took the story's death in a won arena).
    {"uEm81", "cEm80ActAtkSyuto", "cEm80ActAtkKick"},
    {"uEm80", "cEm80ActAtkSyuto", "cEm80ActAtkKick"},
    {"uEm81", "cEm80ActAtkSyutoDie", "cEm80ActAtkKick"},
    {"uEm80", "cEm80ActAtkSyutoDie", "cEm80ActAtkKick"},
    // The user, 2026-11-22 (Midnight Wesker): "he uses the rocket launching but has no animation so he
    // just tps there so take that out". AtkMissile is the hangar story's (8 s, then he stood 24 m away
    // on another level); his gun instead. RokeUke, his stand after a rocket hits him, held him 6 s at 1
    // health ("he does his stand down animation and stays 1 hp for a long time"); a stagger instead.
    {"uEm81", "cEm80ActAtkMissile", "cEm80ActAtkGunReadyBgn"},
    {"uEm80", "cEm80ActAtkMissile", "cEm80ActAtkGunReadyBgn"},
    {"uEm81", "cEm80ActRokeUke", "cEm80ActDmgS"},
    {"uEm80", "cEm80ActRokeUke", "cEm80ActDmgS"},
    // Uroboros Wesker's drill grab (his second form, boss tuning): it ends in DrillDie, by its name the
    // story's kill (not seen: the grab never ran before 2026-11-22); his release and a heavy hit instead.
    {"uEm82", "cEm82AtkDrillDie", "cEm82AtkDrillRelease", 0.35},
};

// A boss's hold that ends in a kill. The Uroboros' near grab and Uroboros Mkono's share one hold
// (cEm40ActNearCatchOk, cEm41ActNearCatchOk: update 0x008ABF90): it loops, then plays its kill and
// sets the player's health to 0, past the run's health and the developer invulnerability (2026-11-08,
// build/runs/20261108-174744-bossarena-uEm41-s308: caught at full health, dead 11 s later). The
// player mashes to break free, which starts the grabber's NearEscape: it puts the player into his
// own escape (0x008B0880). In a run that escape comes after kHoldRelease if he is still held (the
// far grabs drain a little and pull him in; they do not kill). research/re5-engine-map.md.
struct BossHold {
    const char* hold;
    const char* escape;
};
constexpr BossHold kLethalHolds[] = {
    {"cEm40ActNearCatchOk", "cEm40ActNearEscape"},
    {"cEm41ActNearCatchOk", "cEm40ActNearEscape"},
    {"cEm82AtkDrillWait", "cEm82AtkDrillRelease"},  // Uroboros Wesker's drill (before its DrillDie)
};
constexpr double kHoldRelease = 4.0;

const BossHold* LethalHold(const std::string& action) {
    for (const BossHold& h : kLethalHolds) {
        if (action == h.hold) return &h;
    }
    return nullptr;
}

bool ReleaseHold(std::uintptr_t grabber, const BossHold& h) {
    const auto ids = engine::ActionIdsOf(grabber, h.escape);
    return !ids.empty() && engine::StartAction(grabber, ids.front(), h.escape);
}

// The arena's boss and its adds (an Uroboros Mkono called in by Wesker holds the same way).
void ReleaseBossHolds(double now) {
    struct Held {
        double since = 0.0;
        bool done = false;
    };
    static std::map<std::uintptr_t, Held> held;
    std::vector<std::uintptr_t> units;
    if (g->run->HasActiveRun()) {
        if (g->boss.unit) units.push_back(g->boss.unit);
        units.insert(units.end(), g_bossAddUnits.begin(), g_bossAddUnits.end());
    }
    std::map<std::uintptr_t, Held> still;
    for (const std::uintptr_t unit : units) {
        const std::string action = engine::CurrentActionName(unit);
        const BossHold* h = LethalHold(action);
        if (h == nullptr) continue;
        const auto it = held.find(unit);
        Held s = it != held.end() ? it->second : Held{now, false};
        if (!s.done && now - s.since >= kHoldRelease) {
            s.done = true;
            const bool ok = ReleaseHold(unit, *h);
            RM_LOGI("boss: %s held the player %.1f s in %s (a kill at its end); %s", engine::ClassName(unit).c_str(), now - s.since,
                    action.c_str(), ok ? (std::string(h->escape) + ", he is let go").c_str() : "no escape found, left as it is");
        }
        still[unit] = s;
    }
    held = std::move(still);
}

void TameBossKills() {
    const std::uintptr_t unit = g->boss.unit;
    if (!unit || !g->run->HasActiveRun()) return;
    static std::uintptr_t lastUnit = 0;
    static std::string lastAction;
    const std::string action = engine::CurrentActionName(unit);
    if (unit == lastUnit && action == lastAction) return;
    lastUnit = unit;
    lastAction = action;
    const std::string cls = engine::ClassName(unit);
    for (const ScriptedKill& k : kScriptedKills) {
        if (cls != k.cls || action != k.start) continue;
        const auto ids = engine::ActionIdsOf(unit, k.instead);
        const bool ok = !ids.empty() && engine::StartAction(unit, ids.front(), k.instead);
        RM_LOGI("boss: %s began %s (a scripted kill); %s", cls.c_str(), k.start,
                ok ? (std::string(k.instead) + " instead").c_str() : "left as it is (no replacement)");
        if (ok && k.hurt > 0.0) {
            // The player it held (the nearest one standing) takes a heavy hit, never the last health.
            std::uintptr_t nearest = 0;
            float best = 1.0e30f;
            for (int seat = 0; seat < 2; ++seat) {
                const auto p = engine::HumanPlayerInSlot(seat);
                const auto hp = p ? engine::ReadHp(p) : std::nullopt;
                if (!hp || hp->hp <= 0) continue;
                float d = 0.0f;
                for (int a = 0; a < 3; ++a) {
                    const float v = ReadOr<float>(p + re5::off::kUnitPosition + a * 4, 0.0f) - ReadOr<float>(unit + re5::off::kUnitPosition + a * 4, 0.0f);
                    d += v * v;
                }
                if (d < best) {
                    best = d;
                    nearest = p;
                }
            }
            if (const auto hp = nearest ? engine::ReadHp(nearest) : std::nullopt) {
                const int left = std::max(1, hp->hp - static_cast<int>(std::lround(hp->max * k.hurt)));
                SafeStore<std::int16_t>(nearest + re5::off::kHp, static_cast<std::int16_t>(left));
                RM_LOGI("boss: the held player takes %d (%d -> %d)", hp->hp - left, hp->hp, left);
            }
        }
        return;
    }
}

// The player camera's event camera (a grab's close-up) held while the player is in none of the
// moves that use it: logged once a time, with what was going on (2026-11-08: one boss arena went
// black for good with the player still aiming, build/runs/20261108-012025-bossarena-uEm81-s506,
// not seen again in five).
void WatchEventCamera(double now) {
    static double since = -1.0;
    static bool logged = false;
    const auto cam = areacams::LastCamera();
    const auto local = engine::LocalPlayer();
    const bool event = cam && local && g->match.inMatch && ReadOr<std::uintptr_t>(cam + re5::off::kCamCtrlCurrent, 0) == cam + 0x2DE0;
    const std::string action = event ? engine::CurrentActionName(local) : std::string();
    const bool held = event && action.find("_PL") == std::string::npos && action.find("EventAct") == std::string::npos &&
                      action.find("damage") == std::string::npos;
    if (!held) {
        since = -1.0;
        logged = false;
        return;
    }
    if (since < 0.0) since = now;
    if (logged || now - since < 5.0) return;
    logged = true;
    const auto app = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
    RM_LOGW("camera: the event camera has held for 5 s with the player in %s (boss %s in %s, app flags %08X)", action.c_str(),
            g->boss.unit ? engine::ClassName(g->boss.unit).c_str() : "-",
            g->boss.unit ? engine::CurrentActionName(g->boss.unit).c_str() : "-",
            app ? ReadOr<std::uint32_t>(app + re5::off::kAppFlags, 0) : 0u);
}

void DriveBossFall(double now) {
    const std::uintptr_t unit = g->boss.fallen;
    if (!g->boss.dead || !unit || !g->match.inMatch) return;
    const std::string cls = engine::ClassName(unit);
    const ScriptedFall* fall = nullptr;
    for (const ScriptedFall& f : kScriptedFalls) {
        if (cls == f.cls) fall = &f;
    }
    if (unit == g_fallDone) {
        // Fallen, one that fights on at zero health attacks no more (the user, 2026-11-22: "when you kill
        // wesker, he played the taking chris heart animation and said I died yet I won": after his
        // Shrink, cEm80ActAtkSyutoDie, the knife-hand's kill): an attack gives way to his fall again.
        static std::uintptr_t refallUnit = 0;
        static int refalls = 0;
        if (refallUnit != unit) {
            refallUnit = unit;
            refalls = 0;
        }
        const std::string now_ = fall ? engine::CurrentActionName(unit) : std::string();
        if (fall && now_.find("Atk") != std::string::npos && refalls < 20) {
            const auto ids = engine::ActionIdsOf(unit, fall->action);
            if (!ids.empty() && engine::StartAction(unit, ids.front(), fall->action, true)) {
                ++refalls;
                RM_LOGI("boss fall: %s began %s after its fall; %s again", cls.c_str(), now_.c_str(), fall->action);
            }
        }
        return;
    }
    if (now - g->boss.diedAt > kBossFallSeconds) return;
    if (!fall) {
        g_fallDone = unit;  // falls by itself (the Uroboros' death sequence)
        return;
    }
    const std::string current = engine::CurrentActionName(unit);
    if (current == fall->action || (FallingByItself(current) && current.find("Atk") == std::string::npos)) {
        RM_LOGI("boss fall: %s fell by itself (%s), %.2f s after its death", cls.c_str(), current.c_str(), now - g->boss.diedAt);
        g_fallDone = unit;
        return;
    }
    if (now - g->boss.diedAt < fall->after) return;
    const auto ids = engine::ActionIdsOf(unit, fall->action);
    if (!ids.empty() && engine::StartAction(unit, ids.front(), fall->action, true)) {
        g_fallDone = unit;
        RM_LOGI("boss fall: %s %s (action %d) %.2f s after its death (it was in %s)", cls.c_str(), fall->action, ids.front(),
                now - g->boss.diedAt, current.c_str());
    }
}

// A boss's add that is a boss itself (Uroboros Mkono in Wesker's arena) is given its fall like the
// arena's boss: at zero health it fights on (kScriptedFalls).
std::map<std::uintptr_t, double> g_addFalls;  // unit -> when its health was gone

// A boss's add that is a boss itself, dead (unit -> when): its refill stays lifted while it dies
// (hooks_combat SetBossAddUnits: it came back to 10000 after its kill, 2026-11-22), and its death, the
// Uroboros' cinematic (cEm40ActDead sets the application's event flags as it begins, 0x008B3020),
// leaves the player their control and camera (the user: "when you kill the spawned uroboros you get the
// whole sequence where it dies and you have to watch it").
std::map<std::uintptr_t, double> g_deadBossAdds;

bool StartActionSpec(std::uintptr_t unit, const std::string& spec);  // with the boss's second wind, below

bool QuietAdd(std::uintptr_t unit) {
    if (!g_bossAddUnits.count(unit)) return false;
    const std::string cls = engine::ClassName(unit);
    return std::any_of(std::begin(kScriptedFalls), std::end(kScriptedFalls), [&](const ScriptedFall& f) { return cls == f.cls; });
}

// Its end, the mod's (the user, 2026-11-22: "when you kill the spawned uroboros you get the whole
// sequence where it dies and you have to watch it"; its own death took the camera, flags cleared or
// not): a hit leaves it 1 health (hooks_combat), counted dead there, it dives into the floor and is
// gone 3 s later through its own delete (engine::DeleteUnit).
void QueueAddFall(std::uintptr_t unit, double now) {
    const std::string cls = engine::ClassName(unit);
    for (const ScriptedFall& f : kScriptedFalls) {
        if (cls == f.cls) g_deadBossAdds[unit] = now;
    }
}

void TameAddDeaths(double now) {
    static std::set<std::uintptr_t> logged;
    static std::set<std::uintptr_t> dived;
    for (auto it = g_deadBossAdds.begin(); it != g_deadBossAdds.end();) {
        const std::uintptr_t unit = it->first;
        const std::string cls = engine::ClassName(unit);
        if (cls.empty() || now - it->second > 20.0) {  // gone (deleted) or long past
            logged.erase(unit);
            dived.erase(unit);
            it = g_deadBossAdds.erase(it);
            continue;
        }
        if (const auto hp = engine::ReadHp(unit); hp && hp->hp <= 0) SafeStore<std::int16_t>(unit + re5::off::kHp, 1);
        if (dived.insert(unit).second) {
            const bool ok = StartActionSpec(unit, "cEm40ActDive");
            RM_LOGI("boss add: %s is beaten: it dives into the floor (%s)", cls.c_str(), ok ? "started" : "refused, gone at once");
            if (!ok) it->second = now - 3.0;
        }
        if (now - it->second >= 3.0) {
            const bool gone = engine::DeleteUnit(unit);
            RM_LOGI("boss add: %s removed after its dive: %s", cls.c_str(), gone ? "ok" : "FAILED");
            logged.erase(unit);
            dived.erase(unit);
            it = g_deadBossAdds.erase(it);
            continue;
        }
        const std::string action = engine::CurrentActionName(unit);
        if (action.find("Dead") != std::string::npos || action.find("Die") != std::string::npos) {
            const auto app = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
            const auto events = app ? ReadOr<std::uint32_t>(app + re5::off::kAppEventFlags, 0) : 0u;
            const auto flags = app ? ReadOr<std::uint32_t>(app + re5::off::kAppFlags, 0) : 0u;
            constexpr std::uint32_t kDeathEvents = 0x80000000u | 0x20000000u;
            bool changed = false;
            if (app && (events & kDeathEvents) != 0) changed = SafeStore<std::uint32_t>(app + re5::off::kAppEventFlags, events & ~kDeathEvents) || changed;
            if (app && (flags & 0x200u) != 0) changed = SafeStore<std::uint32_t>(app + re5::off::kAppFlags, flags & ~0x200u) || changed;
            const auto cam = areacams::LastCamera();
            if (cam && ReadOr<std::uintptr_t>(cam + re5::off::kCamCtrlCurrent, 0) == cam + 0x2DE0) {
                changed = SafeStore<std::uintptr_t>(cam + re5::off::kCamCtrlCurrent, cam + 0xDF0) || changed;
            }
            if (changed && logged.insert(it->first).second) {
                RM_LOGI("boss add: %s's %s would take the player's control and camera (flags %08X %08X); kept with the player",
                        engine::ClassName(it->first).c_str(), action.c_str(), events, flags);
            }
        }
        ++it;
    }
}

void DriveAddFalls(double now) {
    for (auto it = g_addFalls.begin(); it != g_addFalls.end();) {
        const std::uintptr_t unit = it->first;
        const double diedAt = it->second;
        const std::string cls = engine::ClassName(unit);
        const ScriptedFall* fall = nullptr;
        for (const ScriptedFall& f : kScriptedFalls) {
            if (cls == f.cls) fall = &f;
        }
        const std::string current = fall ? engine::CurrentActionName(unit) : std::string();
        if (!fall || now - diedAt > kBossFallSeconds || current == fall->action ||
            (FallingByItself(current) && current.find("Atk") == std::string::npos)) {
            it = g_addFalls.erase(it);
            continue;
        }
        if (now - diedAt < fall->after) {
            ++it;
            continue;
        }
        const auto ids = engine::ActionIdsOf(unit, fall->action);
        const bool ok = !ids.empty() && engine::StartAction(unit, ids.front(), fall->action, true);
        RM_LOGI("boss add fall: %s %s %s", cls.c_str(), fall->action, ok ? "started" : "refused");
        it = g_addFalls.erase(it);
    }
}

// A boss's second wind (MapBoss phases; the user, 2026-11-22, Midnight Wesker: "I want him to kneel
// and that it looks like he's dead, then it he should get back up and play some voiceline and call
// in some enemies ... then when you end him for the second time, he's getting a couple of
// executioners to spawn, an uroboros mkono"). When its health is gone with a phase left, the boss
// goes down instead (rm::RunController::BossWouldDie): its down action, no hurt while down, kept down
// (an attack it begins gives way to the down action again); then its health back, its rise action
// (a taunt and its voice line) and the director's adds. A phase's action is an engine action name,
// "#n" picking the nth of that name ("cEm80ActProduction#3").
struct BossDown {
    std::uintptr_t unit = 0;
    int generation = -1;
    bool down = false;
    double until = 0.0;
    double keptAt = 0.0;  // the down action started again (at most every 0.4 s)
    int hp = 0;
    int index = 0;
    int count = 0;
    rm::BossPhase phase;
    bool downSeen = false;  // a transform phase: its down action has been seen running
};
BossDown g_bossDown;
// The last hit the arena's boss took: when, and whether an explosion (a launcher's, or nothing of a
// player's hands: grenades, mines, barrels) made it (boss tuning flinch_only_explosives).
struct BossLastHit {
    double at = -1.0e9;
    bool explosive = false;
} g_bossLastHit;

bool BossIsDown(std::uintptr_t unit) {
    return unit != 0 && g_bossDown.down && unit == g_bossDown.unit && g_bossDown.generation == g->matchGeneration;
}

// "name" or "name#n" (the nth action of that name, from 0).
bool StartActionSpec(std::uintptr_t unit, const std::string& spec) {
    if (!unit || spec.empty()) return false;
    const auto hash = spec.find('#');
    const std::string name = spec.substr(0, hash);
    const std::size_t nth = hash == std::string::npos ? 0 : static_cast<std::size_t>(std::max(0, std::atoi(spec.c_str() + hash + 1)));
    const auto ids = engine::ActionIdsOf(unit, name.c_str());
    if (ids.empty()) return false;
    const int id = ids[std::min(nth, ids.size() - 1)];
    return engine::StartAction(unit, id, name.c_str(), true);
}

// The second form of a boss that has one (Uroboros Wesker: the game's own switch) when it does not
// have it yet.
bool SetEm82Pose(std::uintptr_t unit);
void TakeSecondForm(std::uintptr_t unit, const char* why) {
    if (engine::ClassName(unit) != "uEm82" || !engine::Caps().em82Tuning) return;
    if (ReadOr<std::uint8_t>(unit + re5::off::kEm82Pose, 0) == 1) {
        RM_LOGI("boss: uEm82 has his second form (%s)", why);
        return;
    }
    RM_LOGI("boss: uEm82 takes his second form through the game's switch (%s): %s", why, SetEm82Pose(unit) ? "ok" : "FAILED");
}

// The application flags Uroboros Wesker's transformation sets as it begins, cleared when it ended
// some other way (its own end clears them).
void ClearTransformFlags(const char* why) {
    const auto app = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
    if (!app) return;
    const auto events = ReadOr<std::uint32_t>(app + re5::off::kAppEventFlags, 0);
    const auto flags = ReadOr<std::uint32_t>(app + re5::off::kAppFlags, 0);
    if ((events & re5::off::kEm82StageChangeEventFlags) == 0 && (flags & re5::off::kEm82StageChangeAppFlags) == 0) return;
    SafeStore<std::uint32_t>(app + re5::off::kAppEventFlags, events & ~re5::off::kEm82StageChangeEventFlags);
    SafeStore<std::uint32_t>(app + re5::off::kAppFlags, flags & ~re5::off::kEm82StageChangeAppFlags);
    RM_LOGW("boss: the transformation's application flags were still set (%s): %08X %08X, cleared", why, events, flags);
}

// The event flags a boss's death sets as it begins (the Uroboros' cEm40ActDead, Uroboros Wesker's last fall:
// kEm82StageChangeEventFlags, 0x200), cleared: a run has no story scene after it (the user, 2026-11-23: after
// Uroboros Wesker "you get the "wesker" as next stage, but the next stage never comes": the match object ran
// on 20 s after its time-up was asked, the story's end in the way). Logs the first clearing for each `unit`.
// True when it cleared any.
bool ClearBossEventFlags(std::uintptr_t unit, const char* why) {
    const auto app = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
    if (!app) return false;
    const auto events = ReadOr<std::uint32_t>(app + re5::off::kAppEventFlags, 0);
    const auto flags = ReadOr<std::uint32_t>(app + re5::off::kAppFlags, 0);
    if ((events & re5::off::kEm82StageChangeEventFlags) == 0 && (flags & re5::off::kEm82StageChangeAppFlags) == 0) return false;
    SafeStore<std::uint32_t>(app + re5::off::kAppEventFlags, events & ~re5::off::kEm82StageChangeEventFlags);
    SafeStore<std::uint32_t>(app + re5::off::kAppFlags, flags & ~re5::off::kEm82StageChangeAppFlags);
    static std::uintptr_t logged = 0;
    if (logged != unit) {
        logged = unit;
        RM_LOGW("boss: %s left the application's event flags set (%s): %08X %08X, cleared (no story scene in a run)",
                unit ? engine::ClassName(unit).c_str() : "-", why, events, flags);
    }
    return true;
}

// The arena's boss, dead: its death's event flags cleared each tick while the match lasts and while the stage
// change waits (its last fall is played again and again: DriveBossFall).
void ClearDeadBossFlags(double now) {
    if (!g->run->HasActiveRun() || !g->boss.dead || !g->boss.fallen || now - g->boss.diedAt < 0.3) return;
    if (!g->match.inMatch && !g->transition.pending) return;
    ClearBossEventFlags(g->boss.fallen, "after its death");
}

void ClearElementStatus(std::uintptr_t enemy);  // with the elements, below

bool BossGoesDown(std::uintptr_t unit, double now) {
    if (!unit || unit != g->boss.unit) return false;
    if (BossIsDown(unit)) {
        SafeStore<std::int16_t>(unit + re5::off::kHp, 1);  // nothing ends it while down
        return true;
    }
    const auto start = g->run->BossWouldDie(now);
    if (!start) return false;  // no phase left: the real death
    BossDown& d = g_bossDown;
    d = {};
    d.unit = unit;
    d.generation = g->matchGeneration;
    d.down = true;
    d.until = now + start->phase.down_seconds;
    d.keptAt = now;
    d.hp = start->hp;
    d.index = start->index;
    d.count = start->count;
    d.phase = start->phase;
    // Its burns and poisons (the flamethrower's stacks too) end with the phase (the user, 2026-11-22:
    // "poison stacks should clear on bosses when they pass a phase").
    ClearElementStatus(unit);
    SafeStore<std::int16_t>(unit + re5::off::kHp, 1);
    const bool down = StartActionSpec(unit, d.phase.down_action);
    if (d.phase.transform && !down) TakeSecondForm(unit, "its down action was refused");
    d.downSeen = d.phase.transform && !down;  // refused: nothing to wait for but down_seconds
    std::string adds;
    for (const rm::BossAdd& a : d.phase.adds) adds += " " + a.unit_class + "x" + std::to_string(a.count);
    RM_LOGI("boss: %s goes down, phase %d of %d (%s %s, %.0f s; then %d health, %s, adds:%s)", engine::ClassName(unit).c_str(), d.index + 1,
            d.count, d.phase.down_action.empty() ? "no action" : d.phase.down_action.c_str(), down ? "started" : "refused",
            d.phase.down_seconds, d.hp, d.phase.rise_action.empty() ? "no rise action" : d.phase.rise_action.c_str(),
            adds.empty() ? " none" : adds.c_str());
    return true;
}

void DriveBossDown(double now) {
    BossDown& d = g_bossDown;
    if (!d.down) return;
    if (d.generation != g->matchGeneration || d.unit != g->boss.unit || !g->run->HasActiveRun() ||
        g->run->phase() != rm::Phase::ArenaActive) {
        if (d.phase.transform) ClearTransformFlags("its down was dropped");
        d = {};
        return;
    }
    if (d.phase.transform) {
        // The story's transformation plays to its own end (its end clears the flags its start set and
        // applies the form); never cut short, never started again. At most 20 s.
        const std::string action = engine::CurrentActionName(d.unit);
        const std::string downName = d.phase.down_action.substr(0, d.phase.down_action.find('#'));
        if (action == downName) d.downSeen = true;
        const auto hp = engine::ReadHp(d.unit);
        if (hp && hp->hp <= 0) SafeStore<std::int16_t>(d.unit + re5::off::kHp, 1);
        const bool done = d.downSeen && action != downName;
        if ((!done || now < d.until) && now - (d.until - d.phase.down_seconds) < 20.0) return;
        if (!done) RM_LOGW("boss: %s's %s ran 20 s; its form is taken without it", engine::ClassName(d.unit).c_str(), downName.c_str());
        ClearTransformFlags("after its transformation");
        TakeSecondForm(d.unit, done ? "its transformation ended" : "its transformation ran out");
        now = std::max(now, d.until);
    } else if (now < d.until) {
        // Kept down: anything but the down action or a hurt reaction (an attack, a step) gives way to it.
        const std::string action = engine::CurrentActionName(d.unit);
        const std::string downName = d.phase.down_action.substr(0, d.phase.down_action.find('#'));
        if (!downName.empty() && action != downName && action.find("Dmg") == std::string::npos && now - d.keptAt >= 0.4) {
            d.keptAt = now;
            StartActionSpec(d.unit, d.phase.down_action);
        }
        const auto hp = engine::ReadHp(d.unit);
        if (hp && hp->hp <= 0) SafeStore<std::int16_t>(d.unit + re5::off::kHp, 1);
        return;
    }
    d.down = false;
    // The game's dead mark (+0x18DC bit 0x80, set by its own enemy death at 0 health) turns every hit
    // away; the hooks keep him at 1 so it is never set, and one that was set anyway goes here.
    if (const auto flags = ReadOr<std::uint32_t>(d.unit + re5::off::kEnemyHitFlags, 0); flags & 0x80u) {
        SafeStore<std::uint32_t>(d.unit + re5::off::kEnemyHitFlags, flags & ~0x80u);
        RM_LOGW("boss: %s carried the game's dead mark (flags %08X): cleared, so hits reach him again", engine::ClassName(d.unit).c_str(),
                flags);
    }
    const bool healed = engine::SetHealth(d.unit, d.hp);
    const bool rose = StartActionSpec(d.unit, d.phase.rise_action);
    const rm::MapDef* map = CurrentMap();
    const std::string name = map && map->boss ? Upper(Plain(map->boss->name)) : std::string("THE BOSS");
    g->notice = d.phase.transform ? name + " TAKES HIS SECOND FORM"
                : d.phase.adds.empty() ? name + " GETS BACK UP" : name + " GETS BACK UP AND CALLS FOR HELP";
    g->noticeUntil = now + 4.0;
    RM_LOGI("boss: %s gets back up, phase %d of %d: health %d %s, %s %s", engine::ClassName(d.unit).c_str(), d.index + 1, d.count, d.hp,
            healed ? "set" : "NOT set", d.phase.rise_action.empty() ? "no rise action" : d.phase.rise_action.c_str(), rose ? "started" : "refused");
}

// Developer "watch <class>": the first enemy of that class, its action and health logged on every
// change, at zero health too (the Wesker bosses do not die there: what do they do instead).
struct UnitWatch {
    std::string cls;
    std::uintptr_t unit = 0;
    int hp = -1;
    int action = -2;
    std::uint64_t guard = 0;
    double since = 0.0;
};
UnitWatch g_watch;
// Developer "bring ... <pin s>": the unit kept where it was put for that long (re-placed every
// frame), so a test's shot finds it there whatever it does meanwhile.
struct UnitPin {
    std::uintptr_t unit = 0;
    float dest[3] = {};
    double until = 0.0;
    bool turn = false;  // held facing `yaw` too (dev bring ... away)
    float yaw = 0.0f;
};

// Developer "screenwatch on|off": what can turn the picture black, logged on every change: the
// fader's state, the application's flag word, the player camera's current camera and zone answer,
// and the player's action.
bool g_screenWatch = false;
std::string g_screenWatchLast;

void WatchScreen() {
    if (!g_screenWatch) return;
    char line[512];
    const auto fader = engine::Caps().faderState ? ReadOr<std::uintptr_t>(re5::addr::kFadeInstance, 0) : 0;
    std::uint32_t fs[4] = {};
    for (int k = 0; k < 4 && fader; ++k) fs[k] = ReadOr<std::uint32_t>(fader + re5::off::kFaderState + k * 4, 0);
    const auto app = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
    const auto appFlags = app ? ReadOr<std::uint32_t>(app + re5::off::kAppFlags, 0) : 0;
    const auto cam = areacams::LastCamera();
    const auto current = cam ? ReadOr<std::uintptr_t>(cam + re5::off::kCamCtrlCurrent, 0) : 0;
    const char* which = !current ? "-" : current == cam + 0xDF0 ? "own" : current == cam + 0x2DE0 ? "event" : "other";
    const auto local = engine::LocalPlayer();
    std::snprintf(line, sizeof(line), "fader %08X %08X %08X %08X | app flags %08X | camera %s answer %d zone %d forced %u | player %s",
                  fs[0], fs[1], fs[2], fs[3], appFlags, which, cam ? ReadOr<std::int32_t>(cam + re5::off::kCamCtrlZoneAnswer, -1) : -1,
                  cam ? ReadOr<std::int32_t>(cam + re5::off::kCamCtrlZoneCamera, -1) : -1,
                  cam ? ReadOr<std::uint32_t>(cam + re5::off::kCamCtrlAreaFlags, 0) & 1u : 0u,
                  local ? engine::CurrentActionName(local).c_str() : "-");
    if (g_screenWatchLast == line) return;
    g_screenWatchLast = line;
    RM_LOGW("screenwatch: %s", line);
}
UnitPin g_pin;

// ---- M10 F0, local co-op research (developer mode) -----------------------------------------
// "coopwatch on|off": the game work fields the Mercenaries menus write (Solo/Duo, the Duo screens,
// the players' costumes and pads), the players, the camera viewports and the virtual pads, logged
// on every change. "pad <user> ...": a virtual XInput pad (hooks.h SetVirtualPad) for a second
// player in tests. "mercenaries solo|duo|split": the game's own Mercenaries menu with no run, its
// first page answered with that mode. "saveguard on|off": the game's save write held (a test's plain
// match must not write savedata.bin).
bool g_coopWatch = false;
double g_coopNext = 0.0;
std::map<int, std::uint32_t> g_coopGw;
std::string g_coopPlayersLast, g_coopViewsLast, g_coopPadsLast;
bool g_devSaveGuard = false;
unsigned g_devMortalSeats = 0;
void RegisterElite(std::uintptr_t unit, const std::string& element, double now);  // with the elites, below  // "mortal <seat> on|off": dev invulnerability spares that player (M10 tests)
double g_padRelease[4] = {0.0, 0.0, 0.0, 0.0};
unsigned short g_padReleaseButtons[4] = {0, 0, 0, 0};
bool g_padReleaseSticks[4] = {false, false, false, false};

void WatchCoop(double now) {
    if (!g_coopWatch || now < g_coopNext) return;
    g_coopNext = now + 0.2;
    const auto gw = ReadOr<std::uintptr_t>(ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0) + re5::off::kGameWork, 0);
    if (gw) {
        std::string changes;
        const auto scan = [&](int from, int to) {
            for (int off = from; off < to; off += 4) {
                const auto v = ReadOr<std::uint32_t>(gw + static_cast<std::size_t>(off), 0);
                const auto it = g_coopGw.find(off);
                if (it != g_coopGw.end() && it->second == v) continue;
                char part[48];
                if (it == g_coopGw.end()) {
                    std::snprintf(part, sizeof(part), " +%03X=%X", off, v);
                } else {
                    std::snprintf(part, sizeof(part), " +%03X %X->%X", off, it->second, v);
                }
                changes += part;
                g_coopGw[off] = v;
            }
        };
        scan(0x58, 0x5C);
        scan(0x470, 0x4D0);
        scan(0x5C8, 0x664);
        scan(0x79C, 0x7A0);
        if (!changes.empty()) RM_LOGW("coopwatch: gw%s", changes.c_str());
    }
    const auto players = engine::ReadPlayers();
    std::string line = "count " + std::to_string(players.count) + " local slot " + std::to_string(players.localSlot);
    for (const auto& p : players.players) {
        if (!p.object) continue;
        char part[192];
        std::snprintf(part, sizeof(part), " | slot %d %s number %d control %d hp %d/%d @%08X", p.slot, p.className.c_str(), p.number,
                      p.control, p.hp.hp, p.hp.max, static_cast<unsigned>(p.object));
        line += part;
    }
    if (line != g_coopPlayersLast) {
        g_coopPlayersLast = line;
        RM_LOGW("coopwatch: players %s", line.c_str());
    }
    std::string views;
    if (const auto cam = ReadOr<std::uintptr_t>(re5::addr::kSCameraInstance, 0)) {
        for (int i = 0; i < re5::off::kSCameraViewportCount; ++i) {
            const auto vp = cam + re5::off::kSCameraViewports + static_cast<std::size_t>(i) * re5::off::kViewportSize;
            const auto active = ReadOr<std::uint8_t>(vp + re5::off::kViewportActive, 0);
            const auto camera = ReadOr<std::uintptr_t>(vp + re5::off::kViewportCamera, 0);
            if (!active && !camera) continue;
            std::int32_t r[4] = {};
            for (int k = 0; k < 4; ++k) r[k] = ReadOr<std::int32_t>(vp + re5::off::kViewportRegion + static_cast<std::size_t>(k) * 4, 0);
            char part[224];
            std::snprintf(part, sizeof(part), " | vp%d active %u no %u scene %u mode %u attr %X region %d %d %d %d camera %s", i, active,
                          ReadOr<std::uint8_t>(vp + 0x11, 0), ReadOr<std::uint8_t>(vp + 0x12, 0), ReadOr<std::uint8_t>(vp + 0x13, 0),
                          ReadOr<std::uint32_t>(vp + 0x0C, 0), r[0], r[1], r[2], r[3],
                          camera ? engine::ClassName(camera).c_str() : "-");
            views += part;
        }
    }
    if (views != g_coopViewsLast) {
        g_coopViewsLast = views;
        RM_LOGW("coopwatch: viewports%s", views.empty() ? " none" : views.c_str());
    }
    char pads[256];
    std::string padLine;
    for (int u = 0; u < 4; ++u) {
        const VirtualPad v = GetVirtualPad(u);
        std::snprintf(pads, sizeof(pads), " | user %d %s%s", u, XInputPolls(u) ? "polled" : "not polled",
                      v.on ? (" virtual " + std::to_string(v.buttons) + " " + std::to_string(v.lx) + "," + std::to_string(v.ly)).c_str() : "");
        padLine += pads;
    }
    if (padLine != g_coopPadsLast) {
        g_coopPadsLast = padLine;
        RM_LOGW("coopwatch: pads%s", padLine.c_str());
    }
}

// Virtual pad presses end by themselves ("pad <user> A [ms]").
void UpdateVirtualPads(double now) {
    for (int u = 0; u < 4; ++u) {
        if (g_padRelease[u] <= 0.0 || now < g_padRelease[u]) continue;
        VirtualPad v = GetVirtualPad(u);
        v.buttons = static_cast<unsigned short>(v.buttons & ~g_padReleaseButtons[u]);
        v.lt = v.rt = 0;
        if (g_padReleaseSticks[u]) v.lx = v.ly = v.rx = v.ry = 0;
        SetVirtualPad(u, v);
        g_padRelease[u] = 0.0;
        g_padReleaseButtons[u] = 0;
        g_padReleaseSticks[u] = false;
    }
}

// `triggers`: 1 LT, 2 RT.
unsigned short PadButtonBits(const std::string& names, int& triggers) {
    static const std::map<std::string, unsigned> bits = {
        {"UP", 0x0001}, {"DOWN", 0x0002}, {"LEFT", 0x0004}, {"RIGHT", 0x0008}, {"START", 0x0010}, {"BACK", 0x0020},
        {"LS", 0x0040}, {"RS", 0x0080}, {"LB", 0x0100}, {"RB", 0x0200}, {"A", 0x1000}, {"B", 0x2000}, {"X", 0x4000}, {"Y", 0x8000}};
    unsigned short out = 0;
    std::istringstream parts(names);
    std::string name;
    while (std::getline(parts, name, '+')) {
        for (auto& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (name == "LT" || name == "RT") {
            triggers |= name == "LT" ? 1 : 2;
            continue;
        }
        const auto it = bits.find(name);
        if (it != bits.end()) out = static_cast<unsigned short>(out | it->second);
    }
    return out;
}

std::uintptr_t FirstEnemyOf(const std::string& cls) {
    for (const auto& e : engine::ReadEnemyStates()) {
        if (engine::ClassName(e.object) == cls) return e.object;
    }
    return 0;
}

// Developer "watchplayer on|off": the local player's action on every change (what a boss's move
// did to him: Wesker's knee strike left the screen black once, build/runs/20261108-012025-...).
bool g_watchPlayer = false;
std::string g_watchPlayerAction;

// A boss arena logs the boss's and the player's actions on every change (the developer watch's
// lines, a few hundred a fight), so a playtest's log shows what a boss did (Wesker's knee strike
// left the screen black once in six arenas, cause unknown).
bool g_bossWatch = false;
void StartBossWatch(const std::string& cls) {
    g_watch = {};
    g_watch.cls = cls;
    g_watchPlayer = true;
    g_watchPlayerAction.clear();
    g_bossWatch = true;
}
void StopBossWatch() {
    if (!g_bossWatch) return;
    g_watch = {};
    g_watchPlayer = false;
    g_bossWatch = false;
}

// Developer "wpwatch on|off": the weapon units the player object points to (uWp*), each one's
// state at +0x10E0 (the flamethrower uWp21's update, 0x00BA4EC0, makes its stream, the effect
// list wp2103, only in states 6, 8 and 9) and that stream at +0x1C90, with the player's action,
// on every change.
bool g_wpWatch = false;
std::string g_wpWatchLast;

void WatchWeapons() {
    const auto local = engine::LocalPlayer();
    if (!g_wpWatch || !local) return;
    std::string line;
    for (std::size_t off = 0; off < 0x4000; off += 4) {
        const auto p = ReadOr<std::uintptr_t>(local + off, 0);
        if (p < 0x00400000 || p > 0x7FFF0000 || (p & 3)) continue;
        const std::string name = engine::ClassName(p);
        if (name.rfind("uWp", 0) != 0) continue;
        char part[128];
        std::snprintf(part, sizeof(part), " +%zX %s %08X state %d stream %08X", off, name.c_str(), static_cast<unsigned>(p),
                      ReadOr<std::int32_t>(p + 0x10E0, -1), ReadOr<std::uint32_t>(p + 0x1C90, 0));
        line += part;
    }
    line += " | player " + std::to_string(engine::CurrentActionId(local)) + " " + engine::CurrentActionName(local);
    if (line == g_wpWatchLast) return;
    g_wpWatchLast = line;
    RM_LOGW("wpwatch:%s", line.c_str());
}

// Uroboros Aheri's four cores (uEm42Core, at uEm42 +0x2104..+0x2110, made by its init 0x008C0450):
// each one's action and health logged on every change while it is a boss, so a playtest shows what
// shooting them does (they open and close on their own timer; damage, break and regrow are their
// actions). research/re5-engine-map.md "Uroboros Aheri".
void WatchAheriCores() {
    static std::string last[4];
    const std::uintptr_t boss = g->boss.unit;
    if (!boss || engine::ClassName(boss) != "uEm42") {
        for (auto& l : last) l.clear();
        return;
    }
    for (int i = 0; i < 4; ++i) {
        const auto core = ReadOr<std::uintptr_t>(boss + 0x2104 + i * 4, 0);
        if (!core || engine::ClassName(core) != "uEm42Core") continue;
        const auto hp = engine::ReadHp(core);
        char line[160];
        std::snprintf(line, sizeof(line), "%s hp %d/%d flags %02X", engine::CurrentActionName(core).c_str(), hp ? hp->hp : -1,
                      hp ? hp->max : -1, ReadOr<std::uint8_t>(core + 0x18DC, 0));
        if (last[i] == line) continue;
        last[i] = line;
        const auto bossHp = engine::ReadHp(boss);
        RM_LOGI("aheri: core %d %s (Aheri %s, hp %d)", i, line, engine::CurrentActionName(boss).c_str(), bossHp ? bossHp->hp : -1);
    }
}

void WatchUnit(double now) {
    WatchAheriCores();
    if (g_pin.unit && now < g_pin.until) {
        engine::WarpUnit(g_pin.unit, g_pin.dest);
        if (g_pin.turn) engine::TurnTo(g_pin.unit, g_pin.yaw, 0);
    }
    WatchScreen();
    WatchCoop(now);
    UpdateVirtualPads(now);
    WatchWeapons();
    if (g_watchPlayer) {
        const auto local = engine::LocalPlayer();
        const std::string action = local ? engine::CurrentActionName(local) : std::string("-");
        if (action != g_watchPlayerAction) {
            const auto hp = local ? engine::ReadHp(local) : std::nullopt;
            RM_LOGW("watch: player action %d %s, hp %d", local ? engine::CurrentActionId(local) : -1, action.c_str(), hp ? hp->hp : -1);
            g_watchPlayerAction = action;
        }
    }
    UnitWatch& w = g_watch;
    if (w.cls.empty()) return;
    const std::uintptr_t unit = FirstEnemyOf(w.cls);
    if (unit != w.unit) {
        RM_LOGW("watch: %s %08X %s", w.cls.c_str(), static_cast<unsigned>(unit), unit ? "found" : "gone");
        w.unit = unit;
        w.hp = -1;
        w.action = -2;
        w.since = now;
    }
    if (!unit) return;
    const auto hp = engine::ReadHp(unit);
    const int h = hp ? hp->hp : -1;
    const int action = engine::CurrentActionId(unit);
    // What the enemy hit check (0x009E0700, its collector 0x00963C90) turns a hit away by: the
    // gate +0x10E0 == 0x80000000, the byte +0x1E24, bit 0x80 of +0x18DC; its hit record +0x129C.
    const auto gate = ReadOr<std::uint32_t>(unit + 0x10E0, 0);
    const auto block = ReadOr<std::uint8_t>(unit + 0x1E24, 0);
    const auto flags = ReadOr<std::uint32_t>(unit + 0x18DC, 0);
    const auto record = ReadOr<std::uintptr_t>(unit + 0x129C, 0);
    const std::uint64_t guard = (static_cast<std::uint64_t>(gate) << 32) ^ (static_cast<std::uint64_t>(block) << 24) ^ (flags & 0x80) ^ (record ? 1 : 0);
    if (h == w.hp && action == w.action && guard == w.guard) return;
    float pos[3];
    for (int k = 0; k < 3; ++k) pos[k] = ReadOr<float>(unit + re5::off::kUnitPosition + k * 4, 0.0f);
    RM_LOGW("watch: %s hp %d/%d action %d %s at %.0f %.0f %.0f (%.2f s since the last change); gate %08X block %u flags %08X record %08X",
            w.cls.c_str(), h, hp ? hp->max : -1, action, engine::CurrentActionName(unit).c_str(), pos[0], pos[1], pos[2],
            now - w.since, gate, block, flags, static_cast<unsigned>(record));
    w.hp = h;
    w.action = action;
    w.guard = guard;
    w.since = now;
}

void WakeUroboros() {
    const std::uintptr_t unit = g->boss.unit;
    if (!unit || g->boss.dead || engine::ClassName(unit) != "uEm40") return;
    if (!engine::Caps().bossBrain) {
        static bool warned = false;
        if (!warned) RM_LOGW("boss: uEm40's brain cannot be released (signature check failed); it will only walk");
        warned = true;
        return;
    }
    if (ReadOr<std::uint8_t>(unit + re5::off::kEm40StoryWait, 0) == 0) return;  // released already
    SafeStore<std::uint8_t>(unit + re5::off::kEm40StoryWait, 0);
    SafeStore<std::uint8_t>(unit + re5::off::kEm40WakeRoar, 1);
    for (const auto& [offset, life] : {std::pair<std::size_t, std::int16_t>{re5::off::kEm40ArmLLife, kEm40ArmLife},
                                       {re5::off::kEm40ArmRLife, kEm40ArmLife},
                                       {re5::off::kEm40HeadLife, kEm40HeadLife}}) {
        SafeStore<std::int16_t>(unit + offset, life);
        SafeStore<std::int16_t>(unit + offset + 2, life);
    }
    RM_LOGI("boss: uEm40's own brain released; arms %d, head %d", kEm40ArmLife, kEm40HeadLife);
}

// ROADMAP M1: on a stage listed in maps.json the run owns the arena. The game's own spawns
// stay off for the whole match (also between arenas), and the core's director decides what
// to spawn where; the adapter spawns it and reports which unit became which ticket.
// M10: the player the director spawns around. Solo: the local player. Co-op: each standing player
// in turn, a few seconds each, so enemies come for both; never a fallen one.
std::uintptr_t DirectorFocusPlayer(double now) {
    if (g->run->SeatCount() < 2) return engine::LocalPlayer();
    std::vector<std::uintptr_t> standing;
    for (int seat = 0; seat < 2; ++seat) {
        const auto unit = engine::HumanPlayerInSlot(seat);
        const auto hp = unit ? engine::ReadHp(unit) : std::nullopt;
        if (hp && hp->hp > 0) standing.push_back(unit);
    }
    if (standing.empty()) return engine::LocalPlayer();
    static double switchedAt = 0.0;
    static std::size_t turn = 0;
    if (now - switchedAt > 4.0) {
        switchedAt = now;
        ++turn;
    }
    return standing[turn % standing.size()];
}

// A boss's adds with a health of their own, set while they settle (as the boss's).
struct AddHealth {
    std::uintptr_t unit = 0;
    int hp = 0;
    double spawnedAt = 0.0;
};
std::vector<AddHealth> g_addHealth;

void DriveDirector(double now) {
    WatchUnit(now);  // a developer watch, quiet or not
    rm::RunController& run = *g->run;
    const bool directorStage = g->match.inMatch && run.HasActiveRun() && run.capabilities().Has(rm::cap::kDirector) &&
                               CurrentMap() != nullptr;
    director::BlockNativeSpawns(directorStage || g->devQuiet || mapeditor::HoldWaves());
    run.SetMapStage(g->match.inMatch ? CurrentMapKey() : -1);
    if (!g->match.inMatch) {
        g->directorUnits.clear();
        g->boss = {};
        g_bossAddUnits.clear();
        g_addFalls.clear();
        g_deadBossAdds.clear();
        g_addHealth.clear();
        g_bossDown = {};
        StopBossWatch();
        g_stuckTracks.clear();
        g_trapSpots.clear();
        g_stuckRemaining = -1;
    }
    if (!run.DirectorActive() || run.phase() != rm::Phase::ArenaActive || g->devQuiet || mapeditor::HoldWaves()) return;
    // M6: a boss's health is the arena's, not the story's. Set while it settles (its first
    // updates may still write its own).
    if (g->boss.unit && g->boss.hp > 0 && now - g->boss.spawnedAt < 3.0) {
        const auto hp = engine::ReadHp(g->boss.unit);
        if (hp && hp->max != g->boss.hp && hp->hp > 0 && engine::SetHealth(g->boss.unit, g->boss.hp)) {
            RM_LOGI("director: boss health %d/%d -> %d", hp->hp, hp->max, g->boss.hp);
        }
    }
    // A boss's add that is a boss itself takes its health the same way (Uroboros Mkono's own is 32767).
    for (auto it = g_addHealth.begin(); it != g_addHealth.end();) {
        const auto hp = engine::ReadHp(it->unit);
        if (hp && hp->max != it->hp && hp->hp > 0 && engine::SetHealth(it->unit, it->hp)) {
            static int healthLogs = 0;
            if (healthLogs++ < 40) RM_LOGI("director: %s health %d/%d -> %d", engine::ClassName(it->unit).c_str(), hp->hp, hp->max, it->hp);
        }
        it = now - it->spawnedAt > 3.0 ? g_addHealth.erase(it) : it + 1;
    }
    // A moment before the first enemies: the arena's inventory, chests and carried state are
    // set up first, and the player gets their bearings.
    // A boss waits longer, counted down on screen (it came too soon, user playtest 2026-11-03).
    constexpr double kDirectorGraceSeconds = 3.0;
    constexpr double kBossGraceSeconds = 8.0;
    const rm::MapDef* arenaMap = CurrentMap();
    const bool bossArena = arenaMap != nullptr && arenaMap->boss.has_value();
    const double grace = bossArena ? kBossGraceSeconds : kDirectorGraceSeconds;
    // A boss waiting at its story spot for the player (Uroboros Mkono in its room) is found, not
    // counted down to.
    const bool bossWaits = bossArena && arenaMap->boss->spawn && arenaMap->boss->trigger > 0.0;
    const bool noBossYet = bossArena && run.director() != nullptr && run.director()->alive() + run.director()->pending() == 0 &&
                           run.director()->dead() == 0;
    if (g->arenaBeganAt >= 0.0 && now - g->arenaBeganAt < grace) {
        if (noBossYet) {
            const int left = static_cast<int>(std::ceil(grace - (now - g->arenaBeganAt)));
            g->notice = bossWaits ? "FIND " + Upper(Plain(arenaMap->boss->name))
                                  : Upper(Plain(arenaMap->boss->name)) + " IS COMING   " + std::to_string(left);
            g->noticeUntil = now + 0.3;
        }
        return;
    }
    if (noBossYet && bossWaits && run.director()->WaitingForPlayer()) {
        g->notice = "FIND " + Upper(Plain(arenaMap->boss->name));
        g->noticeUntil = now + 0.3;
    }
    std::optional<std::array<double, 3>> player;
    if (const auto local = DirectorFocusPlayer(now)) {
        player = std::array<double, 3>{ReadOr<float>(local + re5::off::kUnitPosition, 0.0f),
                                       ReadOr<float>(local + re5::off::kUnitPosition + 4, 0.0f),
                                       ReadOr<float>(local + re5::off::kUnitPosition + 8, 0.0f)};
    }
    // A boss comes from a point with nothing between it and the player, when the map has one.
    // Never preferably near a spot an enemy stood stuck at this match (g_trapSpots).
    rm::Director::PointFilter prefer = [](const std::array<double, 3>& p) { return !NearTrap(p); };
    if (bossArena && player) prefer = [&](const std::array<double, 3>& p) { return OpenToPlayer(*player, p) && !NearTrap(p); };
    // Co-op: every standing player, so the director shares the spawns evenly between them (the user,
    // 2026-11-22: "they have a tendency for rushing 1 player and letting the other with nothing, they
    // should spawn evenly"); before, the whole first fill came around whoever had the 4 s focus.
    std::vector<rm::PlayerSpot> players;
    std::uintptr_t seatUnit[2] = {0, 0};
    if (run.SeatCount() > 1) {
        for (int seat = 0; seat < 2; ++seat) {
            const auto unit = engine::HumanPlayerInSlot(seat);
            const auto hp = unit ? engine::ReadHp(unit) : std::nullopt;
            if (!hp || hp->hp <= 0) continue;
            seatUnit[seat] = unit;
            players.push_back(rm::PlayerSpot{seat, {ReadOr<float>(unit + re5::off::kUnitPosition, 0.0f), ReadOr<float>(unit + re5::off::kUnitPosition + 4, 0.0f),
                                                    ReadOr<float>(unit + re5::off::kUnitPosition + 8, 0.0f)}});
        }
    }
    if (players.empty() && player) players.push_back(rm::PlayerSpot{0, *player});
    for (const rm::SpawnRequest& r : run.DirectorTick(now, players, prefer)) {
        director::SpawnSpec spec;
        spec.unitClass = r.unit_class;
        for (int i = 0; i < 3; ++i) spec.pos[i] = static_cast<float>(r.pos[i]);
        // It faces the player it came for.
        std::optional<std::array<double, 3>> towards = player;
        for (const rm::PlayerSpot& p : players) {
            if (p.seat == r.seat) towards = p.pos;
        }
        if (towards) spec.facing = static_cast<float>(std::atan2((*towards)[0] - r.pos[0], (*towards)[2] - r.pos[2]));
        // A boss at its story spot turns the way the story turns it (its set's angle).
        if (r.facing) spec.facing = static_cast<float>(*r.facing);
        spec.weapon = static_cast<int>(r.arm);
        spec.fields = r.fields;
        // A boss senses the player across its arena: the widest search the game's own spawns use
        // (search type 1 and a circle of 8000 units, seen once in the survey; most use 1000). It
        // walked off into a wall with its descriptor's own (user playtest 2026-11-03, the Uroboros).
        if (r.boss || r.add) {
            spec.fields.emplace_back("search_type", 1.0);
            spec.fields.emplace_back("search_forward", 0.0);
            spec.fields.emplace_back("search_circle", 8000.0);
        }
        const float* pos = spec.pos;
        // A class whose archive is not loaded would hang the game when created; the director
        // stops picking it for this arena.
        if (resources::Available() && !resources::ArchiveLoaded(r.unit_class)) {
            RM_LOGW("director: %s is not loaded on this stage; not spawned, dropped for this arena", r.unit_class.c_str());
            run.DirectorClassUnavailable(r.unit_class);
            run.DirectorSpawnFailed(r.ticket);
            continue;
        }
        const std::uintptr_t unit = director::Spawn(spec);
        if (!unit) {
            RM_LOGW("director: %s at %.0f %.0f %.0f failed", r.unit_class.c_str(), pos[0], pos[1], pos[2]);
            run.DirectorSpawnFailed(r.ticket);
            continue;
        }
        std::string id = "dir_" + std::to_string(r.ticket);
        g->directorUnits[unit] = id;
        run.DirectorSpawned(r.ticket, id);
        if (!r.elite.empty()) RegisterElite(unit, r.elite, now);
        // Co-op: it starts out after the player it came for (uEnemy +0x1BA4, the target the Majini's own
        // search sets; it may change its mind later as the game's AI does). Never a boss.
        const std::uintptr_t forPlayer = r.seat >= 0 && r.seat < 2 && players.size() > 1 ? seatUnit[r.seat] : 0;
        if (forPlayer && !r.boss) SafeStore<std::uintptr_t>(unit + re5::off::kEnemyTarget, forPlayer);
        if (r.add) {
            g_bossAddUnits.insert(unit);
            if (r.hp > 0) g_addHealth.push_back({unit, r.hp, now});
            RM_LOGI("director: the boss's add %s%s", r.unit_class.c_str(), r.hp > 0 ? (", health " + std::to_string(r.hp)).c_str() : "");
        }
        // Its class's own health (economy.json enemy_health: the game's Mercenaries values), as it settles.
        if (!r.boss && !(r.add && r.hp > 0)) {
            const auto& health = g->content->economy().enemy_health;
            if (const auto it = health.find(r.unit_class); it != health.end()) g_addHealth.push_back({unit, it->second, now});
        }
        if (r.boss) {
            g->boss = {unit, r.hp, now};
            StartBossWatch(r.unit_class);
            RM_LOGI("director: boss %s (%s) spawned, health %d", r.unit_class.c_str(),
                    CurrentMap() && CurrentMap()->boss ? CurrentMap()->boss->name.c_str() : "?", r.hp);
        }
        const rm::Director* d = run.director();
        char forWhom[48] = "";
        if (players.size() > 1 && r.seat >= 0 && d) {
            std::snprintf(forWhom, sizeof(forWhom), "; for P%d (P1 %d, P2 %d)", r.seat + 1, d->ForSeat(0), d->ForSeat(1));
        }
        RM_LOGI("director: %s (arm %llX, %zu fields) at %.0f %.0f %.0f -> %08X; %d alive, %d dead of %d%s", r.unit_class.c_str(),
                static_cast<unsigned long long>(r.arm), r.fields.size(), pos[0], pos[1], pos[2], static_cast<unsigned>(unit),
                d ? d->alive() : 0, d ? d->dead() : 0, d ? d->budget() : 0, forWhom);
    }
    TraceDirectorArena(now, player);
    RescueStuckEnemies(now, player);
    WakeUroboros();
}

// M10 diagnostics (2026-11-21, the user: when either player falls, the other's HUD, weapons and
// movement stop): for 20 s after a co-op player first reaches zero health, once a second, the
// Mercenaries phase, the application flags, the camera and both players' actions and health.
void LogCoopState(const char* tag) {
    const auto app = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
    const auto work = app ? ReadOr<std::uintptr_t>(app + re5::off::kGameWork, 0) : 0;
    const auto cam = areacams::LastCamera();
    const auto current = cam ? ReadOr<std::uintptr_t>(cam + re5::off::kCamCtrlCurrent, 0) : 0;
    std::string seats;
    for (int seat = 0; seat < 2; ++seat) {
        const auto unit = engine::HumanPlayerInSlot(seat);
        const auto hp = unit ? engine::ReadHp(unit) : std::nullopt;
        char where[64] = "-";
        if (unit) {
            std::snprintf(where, sizeof(where), "%.0f %.0f %.0f", ReadOr<float>(unit + re5::off::kUnitPosition, 0.0f),
                          ReadOr<float>(unit + re5::off::kUnitPosition + 4, 0.0f), ReadOr<float>(unit + re5::off::kUnitPosition + 8, 0.0f));
        }
        char line[256];
        std::snprintf(line, sizeof(line), " | P%d %08X %s hp %d flags %08X at %s", seat + 1, static_cast<unsigned>(unit),
                      unit ? engine::CurrentActionName(unit).c_str() : "-", hp ? hp->hp : -1,
                      unit ? ReadOr<std::uint32_t>(unit + re5::off::kPlayerActionFlags, 0) : 0u, where);
        seats += line;
    }
    RM_LOGI("co-op %s: Mercenaries phase %d, app flags %08X, screen flags %08X, camera %08X %s, timer state %d%s", tag,
            work ? ReadOr<std::int32_t>(work + re5::off::kGameWorkMercPhase, -1) : -1,
            app ? ReadOr<std::uint32_t>(app + re5::off::kAppFlags, 0) : 0u, app ? ReadOr<std::uint32_t>(app + re5::off::kAppScreenFlags, 0) : 0u,
            static_cast<unsigned>(cam), !current ? "-" : current == cam + 0xDF0 ? "own" : current == cam + 0x2DE0 ? "event" : "other",
            ReadMercTimer().state, seats.c_str());
}

// The characters' own names on the HUD (hud_names; the user, 2026-11-21: "Try to add the correct
// names of the characters in game"): a run's player wearing another character's costume slots
// (Leon Chris's, Ada Sheva's) gets their name in that character's box while the match plays. Two
// players on one base character share its box: the game's name stays. Twice a second.
void UpdateHudNames(double now) {
    static double next = 0.0;
    if (now < next) return;
    next = now + 0.5;
    std::string box[2];
    rm::RunController& run = *g->run;
    if (g->match.inMatch && run.HasActiveRun()) {
        static const char* const kBase[2] = {"chris", "sheva"};
        bool claimed[2] = {false, false};
        bool clash[2] = {false, false};
        for (int seat = 0; seat < std::max(1, run.SeatCount()); ++seat) {
            rm::SeatScope scope(run, seat);
            const std::string id = run.state().character_id;
            int costume = -1;
            if (const rm::CharacterDef* c = g->content->FindCharacter(id)) {
                for (const rm::SkinDef& s : c->skins) {
                    if (s.id == run.state().skin_id) costume = static_cast<int>(s.costume_index);
                }
            }
            for (int b = 0; b < 2; ++b) {
                const rm::CharacterDef* base = g->content->FindCharacter(kBase[b]);
                const bool onBase = base != nullptr && std::any_of(base->skins.begin(), base->skins.end(),
                                                                    [&](const rm::SkinDef& s) { return s.costume_index == costume; });
                if (!onBase) continue;
                const std::string name = id != kBase[b] && hudnames::HasName(id) ? id : std::string();
                if (claimed[b] && box[b] != name) clash[b] = true;
                claimed[b] = true;
                box[b] = name;
            }
        }
        for (int b = 0; b < 2; ++b) {
            if (clash[b]) box[b].clear();
        }
    }
    hudnames::SetWanted(box[0], box[1], CockpitObject(0), CockpitObject(1));
}

// The run's element guns, each player's (gun_looks.h): their pictures and models in the element's
// colours while the run lasts. Twice a second.
void UpdateGunLooks(double now) {
    static double next = 0.0;
    if (now < next) return;
    next = now + 0.5;
    std::vector<gunlooks::Gun> guns;
    rm::RunController& run = *g->run;
    if (run.HasActiveRun()) {
        for (int seat = 0; seat < std::max(1, run.SeatCount()); ++seat) {
            rm::SeatScope scope(run, seat);
            for (const rm::WeaponInstance& w : run.state().weapons) {
                const rm::WeaponBaseDef* def = w.elements.empty() ? nullptr : g->content->FindWeapon(w.base_id);
                if (def == nullptr || def->game_item < 0) continue;
                guns.push_back({static_cast<std::uint32_t>(def->game_item), std::string(rm::ElementName(w.elements.front())), w.element_evolved});
            }
        }
    }
    gunlooks::SetWanted(std::move(guns));
}

void WatchCoopFall(double now) {
    static double started = -1.0;
    static double next = 0.0;
    static int generation = -1;
    if (!g->match.inMatch || !g->run->HasActiveRun() || g->run->SeatCount() < 2) {
        started = -1.0;
        return;
    }
    if (generation != g->matchGeneration) {
        generation = g->matchGeneration;
        started = -1.0;
    }
    const bool fallen = g->match.seatZeroHpSince[0] >= 0 || g->match.seatZeroHpSince[1] >= 0;
    if (started < 0.0) {
        if (!fallen) return;
        started = now;
        next = now;
    }
    if (now - started > 20.0 || now < next) return;
    next = now + 1.0;
    char tag[32];
    std::snprintf(tag, sizeof(tag), "fall +%.0f s", now - started);
    LogCoopState(tag);
}

void DriveArena(double now) {
    rm::RunController& run = *g->run;
    if (run.phase() != rm::Phase::ArenaActive) return;

    // A boss's fall plays before the world stops for the results (the Uroboros' death, Wesker's
    // stagger: DriveBossFall); nothing ends the arena meanwhile, and a boss beaten stays beaten.
    const bool bossDown = g->boss.dead && run.IsArenaComplete();
    if (bossDown && now - g->boss.diedAt < kBossFallSeconds) return;
    // M10: in co-op a player at zero health is down (the match goes on: SetCoopDeathHold); the run
    // fails when both are.
    if (!bossDown && run.SeatCount() > 1) {
        for (int seat = 0; seat < run.SeatCount() && seat < 2; ++seat) {
            const double since = g->match.seatZeroHpSince[static_cast<std::size_t>(seat)];
            if (run.SeatDown(seat) || since < 0 || now - since < 2.0) continue;
            // Dying is not down: the other player can still help them up (the game's revive). Down
            // is a death action (die_common, an execution's die_*), or a minute at zero.
            const auto unit = engine::HumanPlayerInSlot(seat);
            const std::string action = unit ? engine::CurrentActionName(unit) : std::string();
            if (action.rfind("cPlAction_pl_act_die", 0) != 0 && now - since < 60.0) continue;
            SeatTurn turn(seat);
            Report(run.OnPlayerDied(now), seat == 0 ? "player 1 down" : "player 2 down");
            g->notice = "PLAYER " + std::to_string(seat + 1) + " IS DOWN";
            g->noticeUntil = now + 4.0;
            if (run.phase() != rm::Phase::ArenaActive) return;  // both down: the run failed
        }
    } else if (!bossDown && g->match.zeroHpSince >= 0 && now - g->match.zeroHpSince >= 2.0) {
        // Player death: HP held at zero (Mercenaries solo has no revive).
        Report(run.OnPlayerDied(now), "player died");
        return;
    }
    if (run.IsArenaComplete()) {
        const int reach = run.state().arena_count;
        const auto result = run.CompleteArena(bossDown ? g->boss.diedAt : now);
        if (result.ok()) {
            SetStatus("arena cleared in " + std::to_string(static_cast<int>(result->time_seconds)) + " s");
            RM_LOGI("arena %d cleared in %.0f s, rating %s, damage taken %.0f", result->arena, result->time_seconds,
                    std::string(rm::RatingName(result->rating)).c_str(), result->damage_taken);
            if (run.state().arena_count > reach) {
                RM_LOGI("endless: the run map now reaches arena %d", run.state().arena_count);
                LogRunMap();
            }
            if (g->settings.endMatchOnClear && g->match.inMatch) {
                RequestMercMatchEnd();
                g->arenaEndRequested = true;
                RM_LOGI("arena clear: requested mercenaries time-up to end the match");
            }
        } else {
            Report(result.status(), "complete arena");
        }
        return;
    }
}

const char* BossArchiveForRun();   // the specials' borrowed boss moves, below
bool UroborosFormPossible();       // Midnight Wesker with the virus: Uroboros Wesker's archives, below
const char* PartnerClassForRun();  // Josh's backup partner, below

// The plaga a Majini of this type (descriptor mPlagaType) bursts into. The game's set-record
// load (0x0072AB20) queues it for the stage's own Majini; a run-planned guest's comes with it.
const char* PlagaClass(int type) {
    switch (type) {
        case 1: return "uEm0d";
        case 2: return "uEm0e";
        case 4: return "uEm0c";
        case 8: return "uEm0b";
        default: return nullptr;
    }
}

// M3: from START RUN on, every load of the run brings every item the content hands out with the
// player's items (rewards, the shop, chests and carried-over purchases may hold any of them)
// and the armed stage's roster with its enemies (a class or weapon the stage does not use
// itself loads too): the run map node's, with its planned guests (M3.3), when the stage is the
// node's. Outside runs nothing extra loads.
void UpdatePreloads() {
    if (!resources::Available()) return;
    const bool runLoads = g->run->HasActiveRun() || g->rogueModePending || autopilot::Armed();
    const bool planned = g->run->HasActiveRun() && CurrentMapKey() == g->run->PlannedMapKey();
    const std::vector<std::string> guests = planned ? g->run->PlannedGuests() : std::vector<std::string>{};
    const char* bossArchive = runLoads ? BossArchiveForRun() : nullptr;
    const char* partnerClass = runLoads ? PartnerClassForRun() : nullptr;
    const bool uroboros = runLoads && UroborosFormPossible();
    static int lastStage = -2;
    static bool lastUroboros = false;
    static bool lastRun = false;
    static std::vector<std::string> lastGuests;
    static const char* lastBoss = nullptr;
    static const char* lastPartner = nullptr;
    static bool lastEffects = false;
    static int lastEdits = -1;
    // The mod's own effects with a run's loads, once built and redirected (UpdateModRedirects).
    const bool effects = runLoads && !effectspack::Ready().empty();
    if (runLoads == lastRun && CurrentMapKey() == lastStage && guests == lastGuests && bossArchive == lastBoss &&
        partnerClass == lastPartner && effects == lastEffects && mapeditor::Serial() == lastEdits && uroboros == lastUroboros) {
        return;
    }
    lastUroboros = uroboros;
    lastEdits = mapeditor::Serial();
    lastEffects = effects;
    lastRun = runLoads;
    lastStage = CurrentMapKey();
    lastGuests = guests;
    lastBoss = bossArchive;
    lastPartner = partnerClass;
    resources::Extras extras;
    std::vector<std::string> layouts;  // the campaign area's ladders (world::SetStageLayouts)
    if (runLoads) {
        // Every gun, and every other item perks, rewards and the shop hand out: a first aid
        // spray carried to a stage that does not load it ends the game ("Failed open file ...
        // it0304.mod").
        auto addItem = [&](std::int64_t item) {
            const auto id = static_cast<std::uint16_t>(item);
            if (item > 0 && item <= 0xFFFF && std::find(extras.playerItems.begin(), extras.playerItems.end(), id) == extras.playerItems.end()) {
                extras.playerItems.push_back(id);
            }
        };
        for (const rm::WeaponBaseDef& w : g->content->weapons()) {
            if ((w.game_item >> 8) == 1) addItem(w.game_item);
        }
        for (const rm::EquipmentDef& e : g->content->loadouts().equipment) addItem(e.game_item);
        // A stage's own computer partner (the Port's Josh) comes with his own gear, which only the
        // player's own loadout may happen to load: his knife's model missing ended the game as
        // Wesker ("Failed open file ... wp0100.mod", user playtest 2026-11-03; as Sheva it was
        // there). Every player knife and the rocket launcher (Sheva's, the rest of what that
        // stage loaded then) go too, about 3 MB.
        for (const std::int64_t item : {0x0101, 0x010E, 0x0123, 0x0124, 0x010D}) addItem(item);
        for (const rm::PerkDef& perk : g->content->perks()) {
            for (const rm::EffectDef& e : perk.effects) addItem(static_cast<std::int64_t>(e.params.game_item));
            if (perk.build) {
                for (const rm::CharmDef& c : perk.build->charms) {
                    for (const std::int64_t item : c.craft_items) addItem(item);
                }
            }
        }
        // The charms' crafted items (Classic Jill's Reloading Tool: the launcher's flame, acid and freeze rounds).
        for (const rm::CharacterDef& ch : g->content->characters()) {
            for (const rm::SkinDef& skin : ch.skins) {
                for (const rm::CharmDef& c : skin.build.charms) {
                    for (const std::int64_t item : c.craft_items) addItem(item);
                }
            }
        }
        auto addWeapon = [&](std::int64_t arm) {
            const auto id = static_cast<std::uint32_t>(arm);
            if (arm > 0xFFFF && std::find(extras.enemyWeapons.begin(), extras.enemyWeapons.end(), id) == extras.enemyWeapons.end()) {
                extras.enemyWeapons.push_back(id);
            }
        };
        // The chest statue (M4.1), so chests work on any stage.
        extras.enemyClasses.push_back("uOm0100");
        // The boss whose moves the build's specials borrow (M8: its motion lists; nothing of it is
        // created). As a class, so its own weapons come along.
        if (bossArchive != nullptr) extras.enemyClasses.push_back(bossArchive);
        // Midnight Wesker with the Uroboros Virus: Uroboros Wesker's body (uEm82) and arm (uEm8c) for his transformation.
        if (uroboros) {
            for (const char* name : {"uEm82", "uEm8c"}) {
                if (std::find(extras.enemyClasses.begin(), extras.enemyClasses.end(), name) == extras.enemyClasses.end()) {
                    extras.enemyClasses.push_back(name);
                }
            }
        }
        // The boss Jill's SMG (uWp76, arm 0x70176) for the twin guns spike (E16, dev "twinguns").
        if (bossArchive != nullptr && std::string_view(bossArchive) == "uEm84") addWeapon(0x70176);
        // The partner the build's backup calls in (E22): her class with its effects (0x007D5820
        // adds the uPl01 archive); her gear is among the run's guns and knives.
        if (partnerClass != nullptr) extras.enemyClasses.push_back(partnerClass);
        // The game's Organize/Buy screen (M7.1).
        if (g->settings.nativeItemBox && engine::Caps().itemBox) extras.uiArchives.push_back("ShopResource");
        const rm::MapDef* own = CurrentMap();
        const std::optional<rm::MapDef> map =
            own == nullptr ? std::nullopt : planned ? g->run->ArenaMap(CurrentMapKey()) : std::optional<rm::MapDef>(*own);
        if (map) {
            extras.enemyArchives = map->preload;
            layouts = map->layouts;
            if (map->boss) extras.enemyClasses.push_back(map->boss->unit_class);
            auto addClass = [&](const std::string& name) {
                if (std::find(extras.enemyClasses.begin(), extras.enemyClasses.end(), name) == extras.enemyClasses.end()) {
                    extras.enemyClasses.push_back(name);
                }
            };
            // In chapter 3's areas (s3xx) the game hands a Majini given uWp5f a uWp6f and one
            // given uWp60 a uWp63 (0x0072AB20: the save's stage number / 100 == 3): both load.
            const bool chapter3 = map->stage / 100 == 3;
            auto addArm = [&](std::int64_t arm) {
                addWeapon(arm);
                if (chapter3 && arm == 0x7015F) addWeapon(0x7016F);
                if (chapter3 && arm == 0x70160) addWeapon(0x70163);
            };
            // The class archive brings what the class itself needs (its parts, its own weapons,
            // uEm10Eff for the Majini; 0x007D5820); its descriptors' weapons and plagas are added.
            std::vector<rm::MapEnemy> enemies = map->roster;
            if (map->boss) {
                for (const rm::BossPhase& phase : map->boss->phases) {
                    for (const rm::BossAdd& add : phase.adds) {
                        const rm::BossAddSource source = rm::FindBossAdd(*g->content, add.unit_class);
                        enemies.push_back(source.enemy);
                        if (source.boss && source.home != nullptr) {
                            for (const std::string& archive : source.home->preload) {
                                if (std::find(extras.enemyArchives.begin(), extras.enemyArchives.end(), archive) == extras.enemyArchives.end()) {
                                    extras.enemyArchives.push_back(archive);
                                }
                            }
                        }
                    }
                }
            }
            for (const rm::MapEnemy& e : enemies) {
                addClass(e.unit_class);
                for (const std::int64_t arm : e.arms) addArm(arm);
                for (const rm::EnemyProfile& p : e.profiles) {
                    for (const auto& [field, value] : p.fields) {
                        if (field == "arm") addArm(static_cast<std::int64_t>(value));
                        if (field == "plaga") {
                            if (const char* plaga = PlagaClass(static_cast<int>(value))) addClass(plaga);
                        }
                    }
                }
            }
        }
        std::string guestLine;
        for (const std::string& guest : guests) guestLine += " " + guest;
        if (!guestLine.empty()) RM_LOGI("resources: stage %d brings the run's guests:%s", CurrentMapKey(), guestLine.c_str());
    }
    if (effects) extras.enemyArchives.push_back(rm::fx::kEffectsArchive);
    world::SetStageLayouts(layouts);
    // The map's objects a run does not build (maps.json "hide_models" and the map editor's).
    std::vector<std::string> hidden;
    if (runLoads) {
        if (const std::optional<rm::MapDef> arena = g->run->ArenaMap(CurrentMapKey())) hidden = arena->hide_models;
    }
    world::SetHiddenModels(g_devHiddenModels ? *g_devHiddenModels : hidden);
    RM_LOGI("resources: %s, stage %d: %zu player items, %zu enemy classes, %zu enemy weapons and %zu archives go with every load",
            runLoads ? "run" : "no run", CurrentMapKey(), extras.playerItems.size(), extras.enemyClasses.size(),
            extras.enemyWeapons.size(), extras.enemyArchives.size());
    resources::SetRunExtras(std::move(extras));
}

// M4.1: a run on a map with chest positions brings its own chests. The stage's time-bonus
// statues stay off from START RUN on (they are created while the match loads); each arena
// places the positions its director picked, once, when the match is running.
void PlaceArenaChests() {
    if (!world::Available()) return;
    rm::RunController& run = *g->run;
    const bool runLoads = run.HasActiveRun() || g->rogueModePending || autopilot::Armed();
    const rm::MapDef* map = CurrentMap();
    world::BlockNativeChests(runLoads && map != nullptr && !map->chests.empty() && run.capabilities().Has(rm::cap::kDirector));
    const rm::Director* director = run.director();
    if (!director || !run.DirectorActive() || run.phase() != rm::Phase::ArenaActive || !g->match.inMatch) return;
    const std::uint64_t key = (static_cast<std::uint64_t>(g->matchGeneration) << 8) | static_cast<std::uint64_t>(run.state().arena_index);
    if (g->chestsPlacedFor == key) return;
    g->chestsPlacedFor = key;
    int placed = 0;
    for (const auto& p : director->chests()) {
        const float pos[3] = {static_cast<float>(p[0]), static_cast<float>(p[1]), static_cast<float>(p[2])};
        if (world::PlaceChest(pos, 30)) ++placed;
    }
    RM_LOGI("chests: %d of %zu placed for arena %d", placed, director->chests().size(), run.state().arena_index);
}

// The countdown floor only applies while an arena is being fought.
void UpdateTimerPolicy() {
    // The whole run (arenas, rewards, shop, route choice) happens inside one match, so the
    // countdown is held for as long as the run is alive; it is released when the run ends.
    const rm::Phase phase = g->run->phase();
    const bool alive = g->run->HasActiveRun() && phase != rm::Phase::RunComplete && phase != rm::Phase::RunFailed;
    const bool hold = g->settings.timerPolicy == "hold" && alive && !g->transition.pending;
    SetMercTimerFloor(hold ? g->settings.timerHoldSeconds : -1.0f);
    // A run has no clock and no score on screen, from the first arena to the stage changes
    // and the run's last screens; the floor keeps the countdown from ending the match.
    SetMercHudHidden(g->run->HasActiveRun() && !g->settings.mercHud);
}

// Developer probe: the scene request fields of the scene manager (what the game's own
// Retry/Quit paths write), logged on change.
void ProbeScene() {
    static std::uint32_t lastRequest = 0xFFFFFFFF;
    static std::uint32_t lastArg = 0xFFFFFFFF;
    const auto scene = ReadOr<std::uintptr_t>(re5::addr::kSceneManager, 0);
    if (!scene) return;
    const auto request = ReadOr<std::uint32_t>(scene + re5::off::kSceneRequest, 0);
    const auto arg = ReadOr<std::uint32_t>(scene + re5::off::kSceneRequestArg, 0);
    if (request != lastRequest || arg != lastArg) {
        RM_LOGI("scene request %08X arg %08X (was %08X/%08X)", request, arg, lastRequest, lastArg);
        lastRequest = request;
        lastArg = arg;
    }
    // Game-flow object: current scene (+0x38), transition target/arg/pending (+0x1304/+0x130C/+0x131C),
    // result (+0x12B4), busy flags (+0x12E0/+0x12E4/+0x12F0).
    static std::array<std::uint32_t, 8> lastFlow{};
    static bool flowSeen = false;
    const auto flow = ReadOr<std::uintptr_t>(re5::addr::kGameFlow, 0);
    if (!flow) return;
    const std::array<std::uint32_t, 8> now = {
        ReadOr<std::uint32_t>(flow + 0x38, 0),   ReadOr<std::uint32_t>(flow + 0x1304, 0),
        ReadOr<std::uint32_t>(flow + 0x130C, 0), ReadOr<std::uint32_t>(flow + 0x131C, 0) & 0xFF,
        ReadOr<std::uint32_t>(flow + 0x12B4, 0), ReadOr<std::uint32_t>(flow + 0x12E0, 0),
        ReadOr<std::uint32_t>(flow + 0x12E4, 0), ReadOr<std::uint32_t>(flow + 0x12F0, 0),
    };
    if (!flowSeen || now != lastFlow) {
        RM_LOGI("game flow: scene %08X target %X arg %X pending %X result %08X busy %X/%X/%X", now[0], now[1], now[2],
                now[3], now[4], now[5], now[6], now[7]);
        lastFlow = now;
        flowSeen = true;
    }
}

void ApplyHeals() {
    rm::RunController& run = *g->run;
    if (run.PendingHeal() <= 0.0) return;
    const std::uintptr_t local = engine::LocalPlayer();
    const auto hp = local ? engine::ReadHp(local) : std::nullopt;
    // Mercenaries refills HP at every match start, so a heal is kept until the
    // player is alive and hurt; a shop heal therefore carries into the fight.
    if (!hp || hp->hp <= 0 || hp->hp >= hp->max) return;
    for (const auto& request : run.ConsumeHealRequests()) {
        const auto current = engine::ReadHp(local);
        if (!current) break;
        const int amount = static_cast<int>(std::lround(request.fraction_of_max * current->max));
        engine::WriteHp(local, current->hp + amount);
        RM_LOGI("heal %+d hp from %s (%d -> %d/%d)", amount, request.source.c_str(), current->hp,
                std::min(current->hp + amount, current->max), current->max);
    }
}

// Time-bonus pickups during a run's arena are chests; the countdown add is suppressed for
// as long as a run is alive (the countdown is held anyway).
void UnitPosition(std::uintptr_t unit, float out[3]);

// M10: the player nearest a point (a chest just opened): its seat (0 in solo or unknown).
int NearestSeat(const float pos[3]) {
    const int count = g->run->SeatCount();
    int best = 0;
    float bestDistance = -1.0f;
    for (int seat = 0; seat < count; ++seat) {
        const auto unit = engine::HumanPlayerInSlot(seat);
        if (!unit) continue;
        float p[3] = {};
        UnitPosition(unit, p);
        const float dx = p[0] - pos[0], dy = p[1] - pos[1], dz = p[2] - pos[2];
        const float d = dx * dx + dy * dy + dz * dz;
        if (bestDistance < 0.0f || d < bestDistance) {
            bestDistance = d;
            best = seat;
        }
    }
    return best;
}

void OpenChests(double now) {
    rm::RunController& run = *g->run;
    SuppressMercAddTime(run.HasActiveRun() && g->match.inMatch);
    // Keys (M8): a chest opened without a key stands again at its spot a moment later.
    for (auto it = g->relockChests.begin(); it != g->relockChests.end();) {
        if (now < it->at) {
            ++it;
            continue;
        }
        if (run.phase() == rm::Phase::ArenaActive) {
            const std::uintptr_t unit = world::PlaceChest(it->pos.data(), 30);
            RM_LOGI("keys: locked chest back at %.0f %.0f %.0f -> %08X", it->pos[0], it->pos[1], it->pos[2],
                    static_cast<unsigned>(unit));
        }
        it = g->relockChests.erase(it);
    }
    const int pickups = TakeTimeBonusPickups();
    for (int i = 0; i < pickups; ++i) {
        float pos[3] = {};
        const bool located = TakeTimeBonusPosition(pos);
        if (run.phase() != rm::Phase::ArenaActive) break;
        // M10: the chest is the nearest player's (their items, their gun refined).
        SeatTurn turn(located && run.SeatCount() > 1 ? NearestSeat(pos) : 0);
        const auto chest = run.OpenChest(now, EquippedWeaponBaseId());
        if (!chest.ok()) {
            Report(chest.status(), "open chest");
            continue;
        }
        if (chest->locked) {
            g->notice = "LOCKED   KILL MAJINI FOR KEYS";
            g->noticeUntil = now + 3.0;
            if (located) g->relockChests.push_back({{pos[0], pos[1], pos[2]}, now + 2.5});
            RM_LOGI("keys: chest locked (no key)%s", located ? ", it comes back" : "");
            continue;
        }
        std::string line = "CHEST";
        if (!chest->weapon_name.empty()) line += "   " + Upper(Plain(chest->weapon_name));
        if (!chest->item_name.empty()) {
            line += "   " + Upper(Plain(chest->item_name)) + (chest->item_count > 1 ? " X" + std::to_string(chest->item_count) : "");
        }
        if (chest->supplies > 0) line += "   " + std::to_string(chest->supplies) + " SUPPLIES";
        if (!chest->refined_name.empty()) line += "   " + Upper(Plain(chest->refined_name)) + " REFINED TO " + Upper(chest->refined_rarity);
        if (chest->key_used) line += "   KEY USED";
        if (!chest->charm.empty()) line = Upper(Plain(chest->charm)) + "   " + line;
        g->notice = line;
        g->noticeUntil = now + 4.0;
        RM_LOGI("chest %d: %s", chest->number, line.c_str());
    }
}

// ---- Build specials (M8): the button combo, the move, its HUD ---------------------------------
// The combo: the keyboard key (adapter.json special_key_scancode, default Q) or the controller
// buttons held together (special_pad, default LB and RB): XInput bits for XInput pads, and the
// DirectInput button numbers the game's own config.ini [JOYPAD] gives those names.
std::map<std::string, int> g_joypadButtons;

void LoadJoypadMapping() {
    wchar_t docs[MAX_PATH] = {};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, 0, docs))) return;
    std::ifstream in(std::filesystem::path(docs) / L"CAPCOM" / L"RESIDENT EVIL 5" / L"config.ini");
    std::string line;
    bool joypad = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty() && line.front() == '[') {
            joypad = line == "[JOYPAD]";
            continue;
        }
        const auto eq = line.find('=');
        if (!joypad || eq == std::string::npos) continue;
        const std::string name = line.substr(0, eq), value = line.substr(eq + 1);
        if (!value.empty() && std::isdigit(static_cast<unsigned char>(value[0]))) g_joypadButtons[name] = std::atoi(value.c_str());
    }
    // The game's names for the stick clicks.
    if (g_joypadButtons.count("LSTICK_PUSH")) g_joypadButtons["LS"] = g_joypadButtons["LSTICK_PUSH"];
    if (g_joypadButtons.count("RSTICK_PUSH")) g_joypadButtons["RS"] = g_joypadButtons["RSTICK_PUSH"];
    RM_LOGI("special: %zu controller buttons named by the game's config.ini", g_joypadButtons.size());
}

std::uint16_t XInputBit(const std::string& name) {
    static const std::map<std::string, int> bits = {
        {"A", 0x1000}, {"B", 0x2000}, {"X", 0x4000}, {"Y", 0x8000}, {"LB", 0x0100}, {"RB", 0x0200},
        {"BACK", 0x0020}, {"START", 0x0010}, {"LS", 0x0040}, {"RS", 0x0080}};
    const auto it = bits.find(name);
    return it != bits.end() ? static_cast<std::uint16_t>(it->second) : std::uint16_t{0};
}

// The combos: slot 0 the build's special, slot 1 its special_2 (Wesker's burst).
int SpecialKey(int slot) { return slot == 1 ? g->settings.special2Key : g->settings.specialKey; }
const std::vector<std::string>& SpecialPad(int slot) { return slot == 1 ? g->settings.special2Pad : g->settings.specialPad; }

// Held now, and on which device (for the log).
bool SpecialComboDown(int slot, const char** source = nullptr) {
    // M10: player 1 has the keyboard, the DirectInput pad and their XInput pad; player 2 their pad.
    const int seat = g->run->ActiveSeat();
    if (seat == 0 && RawKeyDown(SpecialKey(slot))) {
        if (source) *source = "keyboard";
        return true;
    }
    const auto& names = SpecialPad(slot);
    if (names.empty()) return false;
    const unsigned short xbuttons = seat == 0 ? RawXInputButtons() : RawXInputButtonsOf(PadUserOfSeat(seat));
    bool xinput = true, dinput = seat == 0;
    for (const std::string& name : names) {
        const std::uint16_t bit = XInputBit(name);
        xinput = xinput && bit != 0 && (xbuttons & bit) == bit;
        const auto it = g_joypadButtons.find(name);
        dinput = dinput && it != g_joypadButtons.end() && RawJoyButton(it->second);
    }
    if (source) *source = xinput ? "XInput pad" : "DirectInput pad";
    return xinput || dinput;
}

// The binding as the input hooks hide it from the game (all of a pad combo's buttons, or none
// of them on a device that cannot name one).
OwnedInput OwnedFor(int slot) {
    OwnedInput o;
    o.key = SpecialKey(slot);
    bool xinput = true, joy = true;
    for (const std::string& name : SpecialPad(slot)) {
        const std::uint16_t bit = XInputBit(name);
        xinput = xinput && bit != 0;
        o.xinput = static_cast<unsigned short>(o.xinput | bit);
        const auto it = g_joypadButtons.find(name);
        joy = joy && it != g_joypadButtons.end() && it->second >= 0 && it->second < 32;
        if (joy) o.joy |= 1u << it->second;
    }
    if (!xinput) o.xinput = 0;
    if (!joy) o.joy = 0;
    return o;
}

std::string SpecialBindingText(int slot) {
    char key[32] = {};
    if (GetKeyNameTextA(SpecialKey(slot) << 16, key, sizeof(key)) <= 0) std::snprintf(key, sizeof(key), "KEY %02X", SpecialKey(slot));
    std::string pad;
    for (const std::string& name : SpecialPad(slot)) pad += (pad.empty() ? "" : "+") + name;
    if (g->run->ActiveSeat() > 0) return pad;  // M10: player 2 has only their pad
    return Upper(key) + (pad.empty() ? "" : " / " + pad);
}

// What the player may do a special in: on his feet and in control (standing, moving, aiming,
// firing, reloading, the knife, a melee or a dodge), not grabbed, hit, down, using an item or in
// a story action (user playtest 2026-11-03: specials while grabbed and downed).
bool ActionAllowsSpecial(const std::string& action) {
    static const char* const kAllowed[] = {
        "cPlAction_pl_act_wait", "cPlAction_pl_act_relax", "cPlAction_pl_act_walk", "cPlAction_pl_act_run",
        "cPlAction_pl_act_back", "cPlAction_pl_act_turn", "cPlAction_pl_act_wall_", "cPlAction_pl_act_weapon_",
        "cPlAction_pl_act_knife_", "cPlAction_pl_act_ready_wait", "cPlAction_pl_act_attack_", "cPlAction_pl_act_avoid_",
    };
    for (const char* prefix : kAllowed) {
        if (action.rfind(prefix, 0) == 0) return true;
    }
    return false;
}

// Sniper rifles (the weapon records whose scope type is not 0) aim over the shoulder like any gun in
// a run; the scope is a button away while aiming (the user, 2026-11-09). The game reads the scope
// type of the gun in hand every frame (the camera, the reticle: research/re5-engine-map.md "Gun
// stat tables"), so 0 plays it the normal guns' way and the real value brings the scope back; the
// aim is started over so its opening sees the change. Off again when the player stops aiming.
struct ScopeState {
    std::map<std::uintptr_t, std::int32_t> originals;  // weapon record's scope type -> the game's value
};
ScopeState g_scope;
// Each player's (M10 local co-op; index = seat): the scope open, the button last tick, the aim, the
// record of the scoped gun in hand. The records are the game's, one per gun model: a model scoped
// for one player is scoped for both while they both hold it.
struct ScopeSeat {
    bool open = false;
    bool buttonWas = false;
    double aimedAt = -1.0e9;
    std::uintptr_t held = 0;
};
std::array<ScopeSeat, 2> g_scopeSeats;
constexpr double kScopeAimGrace = 0.4;  // a moment out of the aim's actions (a shot's end) keeps it

void RestoreScopes() {
    for (const auto& [address, value] : g_scope.originals) SafeStore<std::int32_t>(address, value);
    if (!g_scope.originals.empty()) RM_LOGI("scope: the game's %zu scopes put back", g_scope.originals.size());
    g_scope = {};
    g_scopeSeats = {};
}

// The scope button: player 1's Z or their pad's right stick click; player 2's pad's.
bool ScopeButtonDown(int seat) {
    const auto joy = [](const char* name) {
        const auto it = g_joypadButtons.find(name);
        return it != g_joypadButtons.end() && RawJoyButton(it->second);
    };
    if (seat > 0) {
        const unsigned short x = RawXInputButtonsOf(PadUserOfSeat(seat));
        return (x & XInputBit("RS")) != 0 && (x & XInputBit("LS")) == 0;
    }
    if (RawKeyDown(g->settings.scopeKey)) return true;
    const unsigned short xbuttons = RawXInputButtons();
    // The right stick's click alone: with the left one too it is the second special.
    const bool right = (xbuttons & XInputBit("RS")) != 0 || joy("RS");
    const bool left = (xbuttons & XInputBit("LS")) != 0 || joy("LS");
    return right && !left;
}

// The active player's turn (SeatTurn): their gun, aim and button; the records are written once
// every player had their turn (ApplyScopes).
void DriveScope(double now) {
    if (!engine::Caps().weaponScope || !g->settings.sniperNormalAim) return;
    const int seat = std::clamp(g->run->ActiveSeat(), 0, 1);
    ScopeSeat& me = g_scopeSeats[static_cast<std::size_t>(seat)];
    const auto local = g->match.inMatch && g->run->HasActiveRun() ? engine::LocalPlayer() : 0;
    if (!local) {
        if (seat == 0 && !g_scope.originals.empty()) RestoreScopes();
        me = {};
        return;
    }
    if (g_scope.originals.empty()) {
        for (int i = 0; i < re5::addr::kWeaponRecordCount; ++i) {
            const auto address = re5::addr::kWeaponRecords + static_cast<std::size_t>(i) * re5::addr::kWeaponRecordSize + re5::off::kWeaponScopeType;
            const auto value = ReadOr<std::int32_t>(address, 0);
            if (value != 0) g_scope.originals[address] = value;
        }
        RM_LOGI("scope: %zu scoped guns aim like any gun in a run", g_scope.originals.size());
        if (g_scope.originals.empty()) return;
    }
    // The gun in hand, if it is one of them.
    std::uintptr_t held = 0;
    const auto inv = local + re5::off::kPlayerInventory;
    for (int i = 0; i < re5::off::kInventorySlots && !held; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1 || ReadOr<std::int32_t>(slot + re5::off::kSlotEquipped, 0) != 1) continue;
        const auto raw = ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0);
        const auto address = re5::addr::kWeaponRecords + (raw & 0xFF) * re5::addr::kWeaponRecordSize + re5::off::kWeaponScopeType;
        if ((raw & 0xFF00) == 0x100 && g_scope.originals.count(address)) held = address;
    }
    me.held = held;
    const std::string action = engine::CurrentActionName(local);
    if (held && (action.rfind("cPlAction_pl_act_weapon_ready", 0) == 0 || action.rfind("cPlAction_pl_act_weapon_fire", 0) == 0)) me.aimedAt = now;
    const bool aiming = held && now - me.aimedAt < kScopeAimGrace;
    const bool button = ScopeButtonDown(seat);
    const bool pressed = button && !me.buttonWas;
    me.buttonWas = button;
    const bool wasOpen = me.open;
    if (!aiming) me.open = false;
    else if (pressed) me.open = !me.open;
    if (me.open == wasOpen || !aiming) return;
    // The record now, before the aim starts over (the other players' turns come later this tick).
    const auto it = g_scope.originals.find(held);
    if (it != g_scope.originals.end()) SafeStore<std::int32_t>(held, me.open ? it->second : 0);
    RM_LOGI("scope: player %d %s (%s)", seat + 1, me.open ? "through the scope" : "over the shoulder", action.c_str());
    static const char* const kAimStart = "cPlAction_pl_act_weapon_ready_begin";
    const auto ids = engine::ActionIdsOf(local, kAimStart);
    if (ids.empty() || !engine::StartAction(local, ids.front(), kAimStart)) RM_LOGW("scope: the aim could not be started over");
}

// Every scoped gun's record: its own scope while a player has it open, else over the shoulder.
void ApplyScopes() {
    for (const auto& [address, value] : g_scope.originals) {
        bool open = false;
        for (const ScopeSeat& s : g_scopeSeats) open = open || (s.open && s.held == address);
        const std::int32_t wanted = open ? value : 0;
        if (ReadOr<std::int32_t>(address, wanted) != wanted) SafeStore<std::int32_t>(address, wanted);
    }
}

// The game's own screens and pause: its pause menu, a paused world, the item screen.
bool ItemScreenOpen() {
    const auto game = ReadMercTimer().object;
    const auto flags = game ? ReadOr<std::uintptr_t>(game + re5::off::kGameItemScreen, 0) : 0;
    const bool open = flags != 0 && ReadOr<std::uint8_t>(flags, 0) == 1;
    static int last = -1;
    if (static_cast<int>(open) != last) {
        if (last >= 0) RM_LOGI("hud: item screen flag %d -> %d", last, static_cast<int>(open));
        last = open;
    }
    return open;
}

bool GamePaused() {
    const auto app = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
    const auto screens = app ? ReadOr<std::uint32_t>(app + re5::off::kAppScreenFlags, 0) : 0;
    const auto flags = app ? ReadOr<std::uint32_t>(app + re5::off::kAppFlags, 0) : 0;
    return (screens & re5::off::kAppScreensPaused) != 0 || (flags & (re5::off::kAppPauseRequest | re5::off::kAppPaused)) != 0 ||
           matchui::PauseMenuOpen();
}

// Why a special cannot start now ("" when it can).
std::string SpecialBlocked(std::uintptr_t local) {
    if (!local) return "no player";
    if (matchui::IsOpen() || overlay::IsFocused()) return "a mod screen";
    if (GamePaused()) return "paused";
    if (ItemScreenOpen()) return "the item screen";
    const auto hp = engine::ReadHp(local);
    if (!hp || hp->hp <= 0) return "down";
    // Bleeding out: the game holds a dying player at 1 HP (its dying camera, uEfCamDying, turns on
    // at exactly 1: 0x00852B00), and the specials worked there (user playtest 2026-11-03).
    if (hp->hp == 1) return "dying";
    const std::string action = engine::CurrentActionName(local);
    if (!action.empty() && !ActionAllowsSpecial(action)) return action;
    return "";
}

// The player's facing on the ground plane (uCoord quaternion, +Z forward).
bool PlayerFacing(std::uintptr_t player, float& fx, float& fz) {
    const float qx = ReadOr<float>(player + re5::off::kUnitRotation, 0.0f), qy = ReadOr<float>(player + re5::off::kUnitRotation + 4, 0.0f);
    const float qz = ReadOr<float>(player + re5::off::kUnitRotation + 8, 0.0f), qw = ReadOr<float>(player + re5::off::kUnitRotation + 12, 0.0f);
    const float norm = qx * qx + qy * qy + qz * qz + qw * qw;
    if (norm < 0.9f || norm > 1.1f) return false;
    fx = 2.0f * (qx * qz + qw * qy);
    fz = 1.0f - 2.0f * (qx * qx + qy * qy);
    const float len = std::sqrt(fx * fx + fz * fz);
    if (len < 0.01f) return false;
    fx /= len;
    fz /= len;
    return true;
}

// ---- Boss tuning (maps.json boss "tuning"; the user's picks, 2026-11-22, the boss tuning board) ----
// Uroboros Wesker (uEm82): his second form below a share of his health (the game's own switch,
// addr::kFnEm82SetPose), body hits at a share (hooks_combat SetBossBodyShare), his rage on a clock (the
// bit and timer his Tornado sets), and a ground slam, javelin or arm dance on a clock. Jill (uEm84):
// her attack chances and fire cooldowns (her own tables, patched while her arena runs, put back after),
// her close moves and her wide sweep on clocks, no flinching but to explosions, a roll aside when aimed at.
// A boss's flinch from damage that plays no reaction of its own (the user, 2026-11-22: "Jill, Wesker and
// Uroboros Wesker doesn't reac to flamethrower, maybe it would be nice that they flinch if they get X%
// damage while doing one animation or attack"): kBossFlinchShare of its health taken during one of its
// actions (from anything: the flame, burns, hits) plays its hurt reaction, at most every
// kBossFlinchCooldown, never while it is down, dying, holding a player or in a scripted move.
struct BossFlinchClass {
    const char* cls;
    const char* action;
};
constexpr BossFlinchClass kBossFlinches[] = {
    {"uEm84", "cEm84ActDmgNormalU"},  // Jill
    {"uEm81", "cEm80ActDmgS"},        // Wesker
    {"uEm80", "cEm80ActDmgS"},
    {"uEm82", "cEm82ActDmgS"},        // Uroboros Wesker
};
constexpr double kBossFlinchShare = 0.05;
constexpr double kBossFlinchCooldown = 4.0;
struct BossFlinch {
    std::uintptr_t unit = 0;
    int action = -2;
    int hpAtStart = -1;
    double cooldownUntil = 0.0;
    double forcedAt = -1.0e9;  // the mod's own flinch (Jill's explosives-only rule leaves it)
    int logs = 0;
};
BossFlinch g_bossFlinch;
bool DyingAction(const std::string& action);  // with DriveZeroHealth, below

struct BossTuning {
    std::uintptr_t unit = 0;
    int generation = -1;
    bool secondForm = false;
    double nextRage = 0.0, nextSpecial = 0.0, nextMelee = 0.0, nextWide = 0.0, nextFlinchLog = 0.0;
    std::string lastAction;
    double aimSince = -1.0;
    bool aimHandled = false;
    double upSince = -1.0;      // Jill above the player since (the balcony)
    double nextJumpDown = 0.0;
    unsigned picks = 0;  // which special or move comes next (in turn)
} g_bossTuning;

bool WriteProtectedFloats(std::uintptr_t address, const float* values, std::size_t count) {
    const std::size_t bytes = count * sizeof(float);
    DWORD old = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(address), bytes, PAGE_READWRITE, &old)) return false;
    const bool ok = SafeWrite(address, values, bytes);
    VirtualProtect(reinterpret_cast<void*>(address), bytes, old, &old);
    return ok;
}

// Jill's tables: the arena's tuning while her arena runs (`boss`), the game's own otherwise.
void PatchJillTables(const rm::MapBoss* boss) {
    struct Table {
        std::uintptr_t address;
        std::size_t count;
        float original[11];
    };
    static Table tables[] = {{re5::addr::kJillAttackChance, 6, {}}, {re5::addr::kJillFireCooldownA, 11, {}},
                             {re5::addr::kJillFireCooldownB, 11, {}}};
    static bool applied = false;
    static bool saved = false;
    const bool want = boss != nullptr && engine::Caps().em84Tuning;
    if (want == applied) return;
    if (want) {
        if (!saved) {
            for (Table& t : tables) {
                for (std::size_t i = 0; i < t.count; ++i) t.original[i] = ReadOr<float>(t.address + i * 4, 0.0f);
            }
            saved = true;
        }
        float chance[6];
        const auto c = boss->tuning.find("attack_chance");
        for (std::size_t i = 0; i < 6; ++i) {
            chance[i] = c != boss->tuning.end() && c->second.size() == 6 ? static_cast<float>(c->second[i]) : tables[0].original[i];
        }
        const float cap = static_cast<float>(boss->Tuning("fire_cooldown_max", 0.0));
        float cooldownA[11], cooldownB[11];
        for (std::size_t i = 0; i < 11; ++i) {
            cooldownA[i] = cap > 0.0f ? std::min(tables[1].original[i], cap) : tables[1].original[i];
            cooldownB[i] = cap > 0.0f ? std::min(tables[2].original[i], cap) : tables[2].original[i];
        }
        const bool ok = WriteProtectedFloats(tables[0].address, chance, 6) && WriteProtectedFloats(tables[1].address, cooldownA, 11) &&
                        WriteProtectedFloats(tables[2].address, cooldownB, 11);
        RM_LOGI("boss tuning: Jill's tables: attack chance %.2f %.2f %.2f %.2f %.2f %.2f, fire cooldowns at most %.2f s -> %s", chance[0], chance[1],
                chance[2], chance[3], chance[4], chance[5], cap > 0.0f ? cap : 99.0f, ok ? "ok" : "FAILED");
        applied = true;
    } else {
        bool ok = true;
        for (const Table& t : tables) ok = WriteProtectedFloats(t.address, t.original, t.count) && ok;
        RM_LOGI("boss tuning: Jill's tables back to the game's own -> %s", ok ? "ok" : "FAILED");
        applied = false;
    }
}

// The nearest standing human player to `unit` and the distance (engine units).
std::uintptr_t NearestStanding(std::uintptr_t unit, float& distance) {
    std::uintptr_t nearest = 0;
    float best = 1.0e30f;
    for (int seat = 0; seat < 2; ++seat) {
        const auto p = engine::HumanPlayerInSlot(seat);
        const auto hp = p ? engine::ReadHp(p) : std::nullopt;
        if (!hp || hp->hp <= 0) continue;
        float d = 0.0f;
        for (int a = 0; a < 3; ++a) {
            const float v = ReadOr<float>(p + re5::off::kUnitPosition + a * 4, 0.0f) - ReadOr<float>(unit + re5::off::kUnitPosition + a * 4, 0.0f);
            d += v * v;
        }
        if (d < best) {
            best = d;
            nearest = p;
        }
    }
    distance = nearest ? std::sqrt(best) : 1.0e30f;
    return nearest;
}

bool ContainsAny(const std::string& s, std::initializer_list<const char*> parts) {
    for (const char* p : parts) {
        if (s.find(p) != std::string::npos) return true;
    }
    return false;
}

// The game's own switch to his second form (no C++ objects here: __try), its pose byte only (apply 0):
// with apply 1 it also takes the story's giant model and turns off his hit shapes 3 to 5, made for the
// lava finale where only the story's rockets end him. The pose byte alone is what his picker reads
// (0x009C8850): the second form's moves, his own body. (The user's "he's untargetable, no damage",
// 2026-11-22, was the game's dead mark from his first death, not the form: hooks_combat
// g_lastHealthBoss.)
bool SetEm82Pose(std::uintptr_t unit) {
    __try {
        reinterpret_cast<void(__thiscall*)(std::uintptr_t, int, int)>(re5::addr::kFnEm82SetPose)(unit, 1, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void DriveUroborosWesker(const rm::MapBoss& boss, std::uintptr_t unit, const std::string& action, double now) {
    BossTuning& t = g_bossTuning;
    if (!engine::Caps().em82Tuning) return;
    const auto hp = engine::ReadHp(unit);
    const double formAt = boss.Tuning("second_form_at", 0.0);
    if (!t.secondForm && formAt > 0.0 && hp && hp->max > 0 && hp->hp > 0 && hp->hp <= formAt * hp->max) {
        t.secondForm = true;
        const bool ok = ReadOr<std::uint8_t>(unit + re5::off::kEm82Pose, 0) == 1 || SetEm82Pose(unit);
        g->notice = Upper(Plain(boss.name)) + " TAKES HIS SECOND FORM";
        g->noticeUntil = now + 3.0;
        RM_LOGI("boss tuning: %s at %d/%d health: his second form %s (pose byte %d)", boss.name.c_str(), hp->hp, hp->max,
                ok ? "on" : "FAILED", ReadOr<std::uint8_t>(unit + re5::off::kEm82Pose, 0));
    }
    const double rageEvery = boss.Tuning("rage_every", 0.0);
    if (rageEvery > 0.0 && now >= t.nextRage) {
        t.nextRage = now + rageEvery;
        const auto flags = ReadOr<std::uint32_t>(unit + re5::off::kEm82Flags, 0);
        if ((flags & re5::off::kEm82RageBit) == 0) {
            SafeStore<float>(unit + re5::off::kEm82RageTimer, static_cast<float>(boss.Tuning("rage_seconds", 15.0)));
            SafeStore<std::uint32_t>(unit + re5::off::kEm82Flags, flags | re5::off::kEm82RageBit);
            RM_LOGI("boss tuning: %s enraged for %.0f s (in %s)", boss.name.c_str(), boss.Tuning("rage_seconds", 15.0), action.c_str());
        }
    }
    // His arm dance off (the user, 2026-11-24 on the Deck: "can you turn off the attack that instantly throws you off?":
    // its hit flung them 43.7 m, off the platform, and they died a second later): with arm_dance 0 it is cut the moment
    // he begins it, his wait in its place, and the specials leave it out.
    const bool armDance = boss.Tuning("arm_dance", 1.0) > 0.0;
    if (!armDance && action.find("ArmDancing") != std::string::npos && action != t.lastAction) {
        const bool cut = StartActionSpec(unit, "cEm82ActWait");
        static int told = 0;
        if (told++ < 8) RM_LOGI("boss tuning: %s's arm dance (%s) %s", boss.name.c_str(), action.c_str(), cut ? "cut, his wait instead" : "could not be cut");
    }
    const double specialsEvery = boss.Tuning("specials_every", 0.0);
    if (specialsEvery > 0.0 && now >= t.nextSpecial) {
        const bool busy = ContainsAny(action, {"Atk", "Dmg", "Drill", "Pinion", "Event", "StageChange", "CoreRev", "Jump"});
        if (busy) {
            t.nextSpecial = now + 0.5;
        } else {
            static const char* const kSpecials[] = {"cEm82AtkGroundHitStart", "cEm82AtkJavelinThrow", "cEm82AtkArmDancing"};
            const char* special = kSpecials[t.picks++ % (armDance ? 3 : 2)];
            const bool ok = StartActionSpec(unit, special);
            t.nextSpecial = now + (ok ? specialsEvery : 1.0);
            RM_LOGI("boss tuning: %s %s (in %s): %s", boss.name.c_str(), special, action.c_str(), ok ? "started" : "refused");
        }
    }
}

void DriveJill(const rm::MapBoss& boss, std::uintptr_t unit, const std::string& action, double now) {
    BossTuning& t = g_bossTuning;
    float distance = 0.0f;
    const std::uintptr_t player = NearestStanding(unit, distance);
    // Free to start something: not attacking, hurt, climbing, grabbed or dying.
    const bool free = !ContainsAny(action, {"Atck", "Dmg", "Die", "Climb", "Jump", "Hang", "Handrail", "Catch", "Caught", "Pinion",
                                            "Strip", "Sleep", "Appear", "Provoke", "WideFire", "Roll"});
    const double range = boss.Tuning("melee_range", 400.0);
    const double meleeEvery = boss.Tuning("melee_every", 0.0);
    // Height: she and the nearest player on one floor or not (the balcony is 4 m up).
    const float dy = player ? ReadOr<float>(unit + re5::off::kUnitPosition + 4, 0.0f) - ReadOr<float>(player + re5::off::kUnitPosition + 4, 0.0f)
                            : 0.0f;
    const bool sameFloor = std::fabs(dy) < 150.0f;
    // The user, 2026-11-22: "she goes up and uses the smgs but you are below so it doesnt do anything".
    // A climb she begins while the player is below gives way to a roll and burst at them; up there with
    // the player below, she jumps down.
    if (player && action != t.lastAction && dy < 100.0f &&
        ContainsAny(action, {"ClimbPiller_ReadyBgn", "JumpPiller_ReadyBgn", "ClimbPiller_2ndFloor", "JumpPiller_2ndFloor"})) {
        const bool ok = StartActionSpec(unit, "cEm84ActRollFire");
        RM_LOGI("boss tuning: Jill began %s with the player on the floor: %s", action.c_str(), ok ? "a roll and burst instead" : "left as it is");
    }
    if (player && dy > 200.0f && free) {
        if (t.upSince < 0.0) t.upSince = now;
        if (now - t.upSince > 1.0 && now >= t.nextJumpDown) {
            const bool ok = StartActionSpec(unit, "cEm84ActJumpDown");
            t.nextJumpDown = now + 2.0;
            RM_LOGI("boss tuning: Jill %.1f m above the player: jump down %s", dy / 100.0f, ok ? "started" : "refused");
        }
    } else if (dy <= 200.0f) {
        t.upSince = -1.0;
    }
    if (meleeEvery > 0.0 && now >= t.nextMelee && player) {
        if (free && distance <= range && sameFloor) {
            static const char* const kClose[] = {"cEm84ActAtckHiKick", "cEm84ActAtckAshibarai", "cEm84ActAtckSliding"};
            const char* move = kClose[t.picks++ % 3];
            const bool ok = StartActionSpec(unit, move);
            t.nextMelee = now + (ok ? meleeEvery : 0.5);
            RM_LOGI("boss tuning: Jill %s at %.1f m (in %s): %s", move, distance / 100.0f, action.c_str(), ok ? "started" : "refused");
        } else {
            t.nextMelee = now + 0.3;
        }
    }
    const double wideEvery = boss.Tuning("wide_fire_every", 0.0);
    if (wideEvery > 0.0 && now >= t.nextWide && player) {
        if (free && distance > range && sameFloor) {
            const bool ok = StartActionSpec(unit, "cEm84ActWideFire");
            t.nextWide = now + (ok ? wideEvery : 0.5);
            RM_LOGI("boss tuning: Jill's wide fire at %.1f m (in %s): %s", distance / 100.0f, action.c_str(), ok ? "started" : "refused");
        } else {
            t.nextWide = now + 0.5;
        }
    }
    // No flinching but to explosions: a hurt reaction a gun or a blade began gives way to an evasion, a
    // roll aside or a roll and burst in turn (the user, 2026-11-22: "even if she doesnt flinch she still
    // resets her atack she sould evade a bit or look more natural"; her guns up again read as a reset).
    if (boss.Tuning("flinch_only_explosives", 0.0) > 0.0 && action != t.lastAction && action.find("Dmg") != std::string::npos &&
        action.find("Die") == std::string::npos && now - g_bossLastHit.at < 0.5 && !g_bossLastHit.explosive &&
        now - g_bossFlinch.forcedAt > 1.0) {
        const std::string evade = (t.picks++ % 2 == 0) ? "cEm84ActRoll#" + std::to_string(t.picks % 4) : std::string("cEm84ActRollFire");
        const bool ok = StartActionSpec(unit, evade);
        if (now >= t.nextFlinchLog) {
            t.nextFlinchLog = now + 5.0;
            RM_LOGI("boss tuning: Jill shrugs off %s: %s %s", action.c_str(), evade.c_str(), ok ? "instead" : "refused");
        }
    }
    // A roll aside when a player holds their aim on her.
    const double dodge = boss.Tuning("dodge_chance", 0.0);
    if (dodge > 0.0) {
        bool aimed = false;
        for (int seat = 0; seat < 2 && !aimed; ++seat) {
            const auto p = engine::HumanPlayerInSlot(seat);
            if (!p || engine::CurrentActionName(p).find("weapon_ready") == std::string::npos) continue;
            float fx = 0.0f, fz = 0.0f;
            if (!PlayerFacing(p, fx, fz)) continue;
            const float dx = ReadOr<float>(unit + re5::off::kUnitPosition, 0.0f) - ReadOr<float>(p + re5::off::kUnitPosition, 0.0f);
            const float dz = ReadOr<float>(unit + re5::off::kUnitPosition + 8, 0.0f) - ReadOr<float>(p + re5::off::kUnitPosition + 8, 0.0f);
            const float len = std::sqrt(dx * dx + dz * dz);
            aimed = len > 1.0f && (dx * fx + dz * fz) / len > 0.94f;  // within about 20 degrees
        }
        if (!aimed) {
            t.aimSince = -1.0;
            t.aimHandled = false;
        } else {
            if (t.aimSince < 0.0) t.aimSince = now;
            if (!t.aimHandled && now - t.aimSince >= boss.Tuning("dodge_aim_seconds", 1.5)) {
                t.aimHandled = true;
                const double roll = static_cast<double>((t.picks * 2654435761u) % 1000u) / 1000.0;
                ++t.picks;
                if (roll < dodge && free) {
                    const std::string move = "cEm84ActRoll#" + std::to_string(t.picks % 4);
                    const bool ok = StartActionSpec(unit, move);
                    RM_LOGI("boss tuning: Jill rolls aside from an aim (%s): %s", move.c_str(), ok ? "started" : "refused");
                }
            }
        }
    }
}

void DriveBossFlinch(double now) {
    BossFlinch& f = g_bossFlinch;
    const std::uintptr_t unit = g->boss.unit;
    if (!unit || g->boss.dead || !g->match.inMatch || BossIsDown(unit)) {
        if (!unit) f = {};
        return;
    }
    const std::string cls = engine::ClassName(unit);
    const BossFlinchClass* entry = nullptr;
    for (const BossFlinchClass& c : kBossFlinches) {
        if (cls == c.cls) entry = &c;
    }
    const auto hp = engine::ReadHp(unit);
    if (entry == nullptr || !hp || hp->max <= 0 || hp->hp <= 0) return;
    const int action = engine::CurrentActionId(unit);
    if (f.unit != unit) {
        f = {};
        f.unit = unit;
    }
    // From the start of each action (and from a heal: a phase's health back), what it took since.
    if (action != f.action || hp->hp > f.hpAtStart) {
        f.action = action;
        f.hpAtStart = hp->hp;
        return;
    }
    if (f.hpAtStart - hp->hp < kBossFlinchShare * hp->max || now < f.cooldownUntil) return;
    const std::string doing = engine::CurrentActionName(unit);
    if (doing == entry->action || DyingAction(doing) ||
        ContainsAny(doing, {"Dmg", "Catch", "Kata", "Syuto", "Nee", "Pinion", "Drill", "Hold", "_PL", "Event", "StageChange", "Production",
                            "Hiza", "Shrink", "Appear", "Demo", "Hang", "Climb", "Jump"})) {
        return;  // keeps counting: it flinches once it is free
    }
    const int taken = f.hpAtStart - hp->hp;
    const bool ok = StartActionSpec(unit, entry->action);
    f.cooldownUntil = now + kBossFlinchCooldown;
    f.forcedAt = now;
    f.action = engine::CurrentActionId(unit);
    f.hpAtStart = hp->hp;
    if (f.logs++ < 12) {
        RM_LOGI("boss: %s took %d (%.1f%% of %d) in %s: %s %s", cls.c_str(), taken, 100.0 * taken / hp->max, hp->max, doing.c_str(),
                entry->action, ok ? "started" : "refused");
    }
}

void DriveBossTuning(double now) {
    const rm::MapDef* map = CurrentMap();
    const bool arena = g->match.inMatch && g->run->HasActiveRun() && g->run->phase() == rm::Phase::ArenaActive && map != nullptr &&
                       map->boss.has_value();
    const rm::MapBoss* boss = arena ? &*map->boss : nullptr;
    PatchJillTables(boss != nullptr && boss->unit_class == "uEm84" && !boss->tuning.empty() ? boss : nullptr);
    SetBossBodyShare(boss != nullptr && boss->unit_class == "uEm82" ? static_cast<float>(boss->Tuning("body_damage", 1.0)) : 1.0f);
    const std::uintptr_t unit = g->boss.unit;
    BossTuning& t = g_bossTuning;
    if (!boss || !unit || boss->tuning.empty()) {
        t = {};
        return;
    }
    if (t.unit != unit || t.generation != g->matchGeneration) {
        t = {};
        t.unit = unit;
        t.generation = g->matchGeneration;
        t.nextRage = now + boss->Tuning("rage_every", 0.0);
        t.nextSpecial = now + boss->Tuning("specials_every", 0.0);
        t.nextMelee = now + boss->Tuning("melee_every", 0.0);
        t.nextWide = now + boss->Tuning("wide_fire_every", 0.0);
        RM_LOGI("boss tuning: %s (%zu settings)", boss->name.c_str(), boss->tuning.size());
    }
    const std::string action = engine::CurrentActionName(unit);
    const std::string cls = engine::ClassName(unit);
    if (BossIsDown(unit)) {
        t.lastAction = action;
        return;  // down for its next phase (a transformation): nothing started on top
    }
    if (cls == "uEm82") DriveUroborosWesker(*boss, unit, action, now);
    else if (cls == "uEm84") DriveJill(*boss, unit, action, now);
    t.lastAction = action;
}

// ---- The info panel (the user, 2026-11-22) ----------------------------------------------------------
// A small card at the top right during an arena with what the game's HUD and the mod's own top line do
// not show: the arena's time against its par and the rating it would get now, kills and the kill chain,
// damage dealt and per second, damage taken, the run's credits, and a boss's health and phases.
struct PanelStats {
    std::string runId;
    int arena = -1;
    double dealt = 0.0;
    std::deque<std::pair<double, int>> recent;  // (time, damage) of the last few seconds
    int chain = 0;  // kills each within kChainSeconds of the one before
    int bestChain = 0;
    double lastKillAt = -1.0e9;
    int bossPhases = 0;  // the boss's phases begun this arena
} g_panel;
constexpr double kChainSeconds = 3.5;
constexpr double kDpsWindow = 5.0;

void PanelHit(int damage, bool killed, double now) {
    if (damage > 0) {
        g_panel.dealt += damage;
        g_panel.recent.emplace_back(now, damage);
    }
    if (killed) {
        g_panel.chain = now - g_panel.lastKillAt <= kChainSeconds ? g_panel.chain + 1 : 1;
        g_panel.bestChain = std::max(g_panel.bestChain, g_panel.chain);
        g_panel.lastKillAt = now;
    }
}

const char* RatingLetter(rm::Rating r) {
    switch (r) {
        case rm::Rating::S: return "S";
        case rm::Rating::A: return "A";
        case rm::Rating::B: return "B";
        default: return "C";
    }
}

ImU32 RatingColour(rm::Rating r) {
    switch (r) {
        case rm::Rating::S: return IM_COL32(255, 206, 84, 255);
        case rm::Rating::A: return IM_COL32(120, 220, 120, 255);
        case rm::Rating::B: return IM_COL32(110, 170, 255, 255);
        default: return IM_COL32(190, 190, 190, 255);
    }
}

std::string Clock(double seconds) {
    const int s = std::max(0, static_cast<int>(seconds));
    char text[16];
    std::snprintf(text, sizeof(text), "%d:%02d", s / 60, s % 60);
    return text;
}

// The kill stacks of a carried charm that has them (the Uroboros Virus; the user, 2026-11-24: "add it a counter, like an
// ammo counter"): its stacks and most, the transformation's seconds left (0: not transformed), and whether it is ready.
struct StackCounter {
    const rm::CharmDef* charm = nullptr;
    int stacks = 0, most = 0;
    double transformed = 0.0;
    bool ready = false;
};
StackCounter CharmCounter(double now) {
    StackCounter c;
    rm::RunController& run = *g->run;
    if (!run.HasActiveRun()) return c;
    for (const rm::CharmDef& charm : run.state().character.build.charms) {
        if (charm.kill_stack_max <= 0 || !run.CharmCarried(charm.id)) continue;
        c.charm = &charm;
        c.stacks = std::min(run.CharmStacks(), charm.kill_stack_max);
        c.most = charm.kill_stack_max;
        break;
    }
    c.transformed = run.TransformedLeft(now);
    c.ready = run.TransformReady(now);
    return c;
}

void DrawInfoPanel(const rm::RunSnapshot& s, double now) {
    if (!g->settings.infoPanel || !s.run_active || s.phase != rm::Phase::ArenaActive || !g->match.inMatch || s.seat_count > 1 ||
        matchui::IsOpen() || overlay::IsFocused() || mapeditor::Open()) {
        return;
    }
    if (g_panel.runId != s.run_id || g_panel.arena != s.arena) {
        g_panel = {};
        g_panel.runId = s.run_id;
        g_panel.arena = s.arena;
    }
    while (!g_panel.recent.empty() && now - g_panel.recent.front().first > kDpsWindow) g_panel.recent.pop_front();
    double windowDamage = 0.0;
    for (const auto& [at, damage] : g_panel.recent) windowDamage += damage;
    const double dps = windowDamage / kDpsWindow;
    if (now - g_panel.lastKillAt > kChainSeconds) g_panel.chain = 0;

    IDirect3DDevice9* device = overlay::FrameDevice();
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float k = std::min(display.x / 1280.0f, display.y / 720.0f);
    const float ox = (display.x - 1280.0f * k) * 0.5f;
    const float oy = (display.y - 720.0f * k) * 0.5f;
    const auto at = [&](float x, float y) { return ImVec2(ox + x * k, oy + y * k); };
    ImDrawList* list = ImGui::GetBackgroundDrawList();
    ImFont* serif = overlay::MenuFont();
    ImFont* body = ImGui::GetFont();
    ImFont* valueFont = serif ? serif : body;
    const ImU32 gold = IM_COL32(255, 210, 127, 255), white = IM_COL32(236, 236, 236, 255), dim = IM_COL32(160, 160, 160, 230);
    const ImU32 good = IM_COL32(120, 220, 120, 255), warn = IM_COL32(255, 140, 90, 255);

    // One cell of the grid: two to a row, a wide one alone (the boss).
    struct Cell {
        const char* icon;
        const char* label;
        std::string value;
        ImU32 colour;
        std::string note;   // small, after the value
        float bar = -1.0f;  // 0..1: a thin bar under the cell
        ImU32 barColour = 0;
        bool wide = false;
    };
    std::vector<Cell> cells;
    char text[64];
    const float timeShare = s.par_seconds > 0.0 ? static_cast<float>(std::min(1.0, s.arena_seconds / s.par_seconds)) : -1.0f;
    cells.push_back({"clock", "TIME", Clock(s.arena_seconds), s.par_seconds > 0.0 && s.arena_seconds > s.par_seconds ? warn : white,
                     s.par_seconds > 0.0 ? "/ " + Clock(s.par_seconds) : std::string(), timeShare,
                     timeShare >= 1.0f ? warn : IM_COL32(255, 210, 127, 200)});
    const rm::MapDef* arenaMap = CurrentMap();
    const bool bossArena = arenaMap != nullptr && arenaMap->boss.has_value();
    std::snprintf(text, sizeof(text), "%d", s.kills);
    cells.push_back({"skull", "KILLS", text, white, s.remaining > 0 && !bossArena ? std::to_string(s.remaining) + " left" : std::string()});
    std::snprintf(text, sizeof(text), "%.0f", g_panel.dealt);
    char note[32];
    std::snprintf(note, sizeof(note), "%.0f/s", dps);
    cells.push_back({"crosshair", "DAMAGE", text, white, note});
    if (s.damage_taken <= 0.0) {
        cells.push_back({"shield", "TAKEN", "NO HIT", good, std::string()});
    } else {
        std::snprintf(text, sizeof(text), "%.0f", s.damage_taken);
        cells.push_back({"shield", "TAKEN", text, warn, std::string()});
    }
    // The run's supplies and keys (out of the mod's top line while the panel shows them).
    std::snprintf(text, sizeof(text), "%lld", static_cast<long long>(s.supplies));
    cells.push_back({"supplies", "SUPPLIES", text, gold, std::string()});
    if (s.keys_needed) {
        std::snprintf(text, sizeof(text), "%d", s.keys);
        cells.push_back({"key", "KEYS", text, s.keys > 0 ? gold : dim, std::string()});
    }
    std::snprintf(text, sizeof(text), "%lld", static_cast<long long>(s.credits_pending));
    cells.push_back({"credits", "CREDITS", text, gold, std::string()});
    // The Uroboros Virus's stacks, as an ammo count: n / most, its bar filling; at the most gold, and red while he is
    // transformed (its seconds left).
    if (const StackCounter c = CharmCounter(now); c.charm != nullptr) {
        const ImU32 red = IM_COL32(230, 60, 70, 255);
        if (c.transformed > 0.0) {
            std::snprintf(text, sizeof(text), "%.0f s", std::ceil(c.transformed));
            const rm::CharmDef* t = g->run->TransformCharm();
            const double whole = t != nullptr && t->transform.special.duration_seconds > 0.0 ? t->transform.special.duration_seconds : 12.0;
            cells.push_back({"syringe", "UROBOROS", text, red, std::string(), static_cast<float>(std::clamp(c.transformed / whole, 0.0, 1.0)), red});
        } else {
            std::snprintf(text, sizeof(text), "%d", c.stacks);
            const bool full = c.stacks >= c.most;
            cells.push_back({"syringe", "VIRUS", text, full ? gold : white, "/ " + std::to_string(c.most) + (c.ready ? "  ready" : ""),
                             static_cast<float>(c.stacks) / static_cast<float>(std::max(1, c.most)), full ? gold : IM_COL32(200, 60, 70, 220)});
        }
    }
    if (g_panel.chain >= 2) {
        std::snprintf(text, sizeof(text), "x%d", g_panel.chain);
        const float left = static_cast<float>(std::clamp(1.0 - (now - g_panel.lastKillAt) / kChainSeconds, 0.0, 1.0));
        cells.push_back({"chain", "CHAIN", text, gold, "best x" + std::to_string(g_panel.bestChain), left, gold});
    } else {
        cells.push_back({"chain", "CHAIN", g_panel.bestChain >= 2 ? "best x" + std::to_string(g_panel.bestChain) : std::string("-"), dim, std::string()});
    }
    if (bossArena && g->boss.unit) {
        if (const auto hp = engine::ReadHp(g->boss.unit); hp && hp->max > 0) {
            const int phases = static_cast<int>(arenaMap->boss->phases.size()) + 1;
            const int phase = std::min(phases, 1 + (g_bossDown.unit == g->boss.unit ? g_bossDown.index + (g_bossDown.down ? 0 : 1) : 0));
            const float share = static_cast<float>(std::clamp(static_cast<double>(hp->hp) / hp->max, 0.0, 1.0));
            std::snprintf(text, sizeof(text), "%d%%", static_cast<int>(std::lround(share * 100.0f)));
            const bool down = BossIsDown(g->boss.unit);
            cells.push_back({"star", "BOSS", down ? std::string("DOWN") : std::string(text), down ? warn : white,
                             phases > 1 ? "phase " + std::to_string(phase) + "/" + std::to_string(phases) : std::string(), share,
                             IM_COL32(220, 70, 60, 230), true});
        }
    }

    // The card: the top right corner, where the mod's top line had the supplies and keys.
    const float width = 330.0f, rowH = 23.0f, pad = 9.0f, head = 20.0f, colGap = 14.0f;
    // In the corner, as far from the top as from the right (the user, 2026-11-22, twice: "the hud should
    // be a bit more higher", "Make the mod hud a bit higher, it is still too low").
    const float right = 1252.0f, top = 28.0f;
    const float colW = (width - pad * 2.0f - colGap) * 0.5f;
    int rows = 0;
    for (std::size_t i = 0, col = 0; i < cells.size(); ++i) {
        if (cells[i].wide) {
            if (col != 0) ++rows;
            ++rows;
            col = 0;
        } else if (++col == 2 || i + 1 == cells.size()) {
            ++rows;
            col = 0;
        }
    }
    const float height = head + rowH * static_cast<float>(rows) + pad * 0.6f;
    const ImVec2 a = at(right - width, top), b = at(right, top + height);
    list->AddRectFilled(a, b, IM_COL32(8, 9, 12, 172), 7.0f * k);
    list->AddRect(a, b, IM_COL32(255, 255, 255, 28), 7.0f * k, 0, 1.0f);
    list->AddLine(at(right - width + 10.0f, top + 1.0f), at(right - 10.0f, top + 1.0f), IM_COL32(255, 210, 127, 170), 2.0f * k);
    list->AddText(body, 11.5f * k, at(right - width + pad + 2.0f, top + 5.0f), dim, "ARENA INTEL");
    if (s.rating_now) {
        const ImVec2 c = at(right - pad - 8.0f, top + 11.0f);
        const ImU32 rc = RatingColour(*s.rating_now);
        list->AddCircleFilled(c, 8.5f * k, IM_COL32(0, 0, 0, 160), 20);
        list->AddCircle(c, 8.5f * k, rc, 20, 1.5f * k);
        const ImVec2 size = valueFont->CalcTextSizeA(13.0f * k, FLT_MAX, 0.0f, RatingLetter(*s.rating_now));
        list->AddText(valueFont, 13.0f * k, ImVec2(c.x - size.x * 0.5f, c.y - size.y * 0.5f), rc, RatingLetter(*s.rating_now));
        list->AddText(body, 11.0f * k, at(right - pad - 62.0f, top + 5.0f), dim, "RATING");
    }
    auto drawCell = [&](const Cell& c, float x0, float x1, float y) {
        const float iconSize = 15.0f;
        const ImVec2 i0 = at(x0, y + (rowH - iconSize) * 0.5f - 2.0f), i1 = at(x0 + iconSize, y + (rowH - iconSize) * 0.5f + iconSize - 2.0f);
        if (const auto tex = device ? icons::Texture(device, c.icon) : 0) {
            list->AddImage(static_cast<ImTextureID>(tex), i0, i1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, 230));
        } else {
            list->AddCircleFilled(ImVec2((i0.x + i1.x) * 0.5f, (i0.y + i1.y) * 0.5f), 4.0f * k, dim);
        }
        list->AddText(body, 11.0f * k, at(x0 + iconSize + 6.0f, y + 5.0f), dim, c.label);
        float x = x1;
        if (!c.note.empty()) {
            const ImVec2 ns = body->CalcTextSizeA(10.5f * k, FLT_MAX, 0.0f, c.note.c_str());
            list->AddText(body, 10.5f * k, ImVec2(ox + x * k - ns.x, oy + (y + 6.0f) * k), dim, c.note.c_str());
            x -= ns.x / k + 5.0f;
        }
        const float valueSize = 15.5f * k;
        const ImVec2 vs = valueFont->CalcTextSizeA(valueSize, FLT_MAX, 0.0f, c.value.c_str());
        list->AddText(valueFont, valueSize, ImVec2(ox + x * k - vs.x + 1.0f, oy + (y + 2.0f) * k + 1.0f), IM_COL32(0, 0, 0, 200), c.value.c_str());
        list->AddText(valueFont, valueSize, ImVec2(ox + x * k - vs.x, oy + (y + 2.0f) * k), c.colour, c.value.c_str());
        if (c.bar >= 0.0f) {
            const float bx0 = x0 + iconSize + 6.0f, by = y + rowH - 4.0f;
            list->AddRectFilled(at(bx0, by), at(x1, by + 2.5f), IM_COL32(255, 255, 255, 30), 1.0f * k);
            list->AddRectFilled(at(bx0, by), at(bx0 + (x1 - bx0) * c.bar, by + 2.5f), c.barColour, 1.0f * k);
        }
    };
    const float left = right - width + pad;
    float y = top + head;
    int col = 0;
    for (const Cell& c : cells) {
        if (c.wide) {
            if (col != 0) {
                y += rowH;
                col = 0;
            }
            drawCell(c, left, right - pad, y);
            y += rowH;
            continue;
        }
        const float x0 = left + static_cast<float>(col) * (colW + colGap);
        drawCell(c, x0, x0 + colW, y);
        // A thin divider between the two columns.
        if (col == 0) list->AddLine(at(x0 + colW + colGap * 0.5f, y + 4.0f), at(x0 + colW + colGap * 0.5f, y + rowH - 4.0f), IM_COL32(255, 255, 255, 22), 1.0f);
        if (++col == 2) {
            col = 0;
            y += rowH;
        }
    }
}

// The move in progress.
struct SpecialMove {
    std::string kind;  // empty: none
    std::string move;  // a dash special's move: "dash" or "lunge"
    double start = 0.0;
    double until = 0.0;
    double nextPulse = 0.0;
    float origin[3] = {};
    float end[3] = {};           // dash and lunge: where he stops, on the floor
    std::uintptr_t victim = 0;   // lunge: the enemy struck on arrival
    bool victimStaggered = false;
    float dirX = 0.0f, dirZ = 1.0f;
    int damage = 0;
    int hits = 0;
    int pulses = 0;
    bool borrowed = false;  // a boss's own moves play it (dual_smg: the shots land during the sweep)
    double seconds = 0.0;   // dual_smg: how long it fires without them
    std::set<std::uintptr_t> staggered;  // dual_smg: enemies its shots have staggered
    bool twinGuns = false;  // dual_smg: the boss Jill's two SMGs in her hands, firing
    bool twinWanted = false;  // dual_smg: they come once the hold runs (or the sweep fires without it)
    double nextTwinShot = 0.0;
    int twinShots = 0;
};
SpecialMove g_move;

// The boss Jill's two SMGs on the player (E16; research/re5-engine-map.md "Twin guns"). Seen in game
// 2026-11-05 (the mod's own runs, scripts/test_twinguns.sh): two uWp76 units sit in her hands
// (joints 13 and 8, her table's pose 1) and fire with the game's own effects (casings, smoke,
// sound); their shots (uWp86 shells) fly but hurt no enemy whatever their attack id (eight tried),
// and a player's gun builds the shot's attack group from the player (static), so every shot's
// attack is turned off (-1: the shell's update skips it) and Twin Fury's own pulses do the damage.
// Their archive loads with every stage of a Jill Battle Suit run.
std::uintptr_t g_twinGuns[2] = {0, 0};
int g_twinGunsGeneration = -1;  // the match they were made in (gone with it)
bool g_twinGunsInSpecial = true;  // dev "twinguns special off": Twin Fury without them (a control)

bool ArmTwinGuns(std::uintptr_t local, const char* why) {
    if (g_twinGunsGeneration != g->matchGeneration) g_twinGuns[0] = g_twinGuns[1] = 0;
    if (g_twinGuns[0] && g_twinGuns[1]) return true;
    if (!engine::Caps().twinGuns || !local) return false;
    if (resources::Available() && !resources::ArchiveLoaded("uWp76")) {
        static int said = 0;
        if (said++ < 2) RM_LOGI("twin guns: uWp76 is not loaded here (%s)", why);
        return false;
    }
    for (int n = 0; n < 2; ++n) {
        if (g_twinGuns[n]) continue;
        const std::uintptr_t entry = re5::addr::kItemJointTable + static_cast<std::uintptr_t>(1 + n * 2) * 0x30;
        const int joint = ReadOr<std::int32_t>(entry, -1);
        float offset[3], euler[3];
        for (int k = 0; k < 3; ++k) {
            offset[k] = ReadOr<float>(entry + 0x10 + k * 4, 0.0f);
            euler[k] = ReadOr<float>(entry + 0x20 + k * 4, 0.0f);
        }
        const std::uintptr_t gun = engine::CreateTwinGun();
        const bool attached = gun && joint >= 0 && engine::AttachTwinGun(gun, local, joint, offset, euler);
        if (gun && !attached) engine::DeleteUnit(gun);
        g_twinGuns[n] = attached ? gun : 0;
    }
    g_twinGunsGeneration = g->matchGeneration;
    RM_LOGI("twin guns: %08X %08X in her hands (%s)", static_cast<unsigned>(g_twinGuns[0]), static_cast<unsigned>(g_twinGuns[1]), why);
    return g_twinGuns[0] && g_twinGuns[1];
}

void DisarmTwinGuns(const char* why) {
    if (g_twinGunsGeneration != g->matchGeneration) g_twinGuns[0] = g_twinGuns[1] = 0;  // gone with their match
    bool any = false;
    for (std::uintptr_t& gun : g_twinGuns) {
        if (gun) any = engine::DeleteUnit(gun) || any;
        gun = 0;
    }
    if (any) RM_LOGI("twin guns: put away (%s)", why);
}

// Both guns fire once along (fx, fz), each from the gun itself; the game's shots hurt nobody, so each
// shot's hit is the mod's (TwinShotHit, from the muzzle and direction kept here). Returns the shots.
constexpr int kTwinMuzzleBones[2] = {11, 6};  // the boss's: gun 0 at bone 11, gun 1 at bone 6
constexpr float kTwinSpread = 0.10f;          // radians either side: the stream sprays a little
float g_twinMuzzle[2][3] = {};
float g_twinDir[2][3] = {};
bool g_twinFired[2] = {false, false};
int FireTwinGunsOnce(std::uintptr_t local, float fx, float fz) {
    g_twinFired[0] = g_twinFired[1] = false;
    if (!local || g_twinGunsGeneration != g->matchGeneration) return 0;
    static std::mt19937 spreadRng{std::random_device{}()};
    std::uniform_real_distribution<float> spread(-kTwinSpread, kTwinSpread);
    world::WatchCreated("uWp86");
    int fired = 0;
    float feet[3];
    UnitPosition(local, feet);
    for (int n = 0; n < 2; ++n) {
        if (!g_twinGuns[n]) continue;
        const float a = spread(spreadRng);
        const float dir[3] = {fx * std::cos(a) - fz * std::sin(a), 0.0f, fx * std::sin(a) + fz * std::cos(a)};
        // From the gun in her hand (its own matrix: the user, 2026-11-23, "try to make it come out of the smgs
        // and not from the front of the character, you have Boss jill as an example"). The boss's bone ids 11 and
        // 6 are mapped through each model's own bone table, so on the player they were not her hands. A point
        // 0.6 m in front of her looked wrong too (user playtest 2026-11-07).
        float muzzle[3];
        bool fromGun = engine::UnitWorldPosition(g_twinGuns[n], muzzle);
        if (fromGun) {
            const float dx = muzzle[0] - feet[0], dy = muzzle[1] - feet[1], dz = muzzle[2] - feet[2];
            fromGun = dx * dx + dz * dz < 150.0f * 150.0f && dy > 20.0f && dy < 220.0f;  // in her reach, above her feet
        }
        if (!fromGun && !engine::JointPosition(local, kTwinMuzzleBones[n], muzzle)) {
            const float side = n == 0 ? 25.0f : -25.0f;  // her right and left hands
            muzzle[0] = ReadOr<float>(local + re5::off::kUnitPosition, 0.0f) + fx * 30.0f + fz * side;
            muzzle[1] = ReadOr<float>(local + re5::off::kUnitPosition + 4, 0.0f) + 120.0f;
            muzzle[2] = ReadOr<float>(local + re5::off::kUnitPosition + 8, 0.0f) + fz * 30.0f - fx * side;
        }
        static int traced = 0;
        if (traced < 4) {
            ++traced;
            RM_LOGI("twin guns: gun %d shot from %.0f %.0f %.0f (%s; her feet at %.0f %.0f %.0f)", n, muzzle[0], muzzle[1], muzzle[2],
                    fromGun ? "the gun" : "her hand's bone", feet[0], feet[1], feet[2]);
        }
        if (engine::FireTwinGun(g_twinGuns[n], muzzle, dir)) {
            ++fired;
            g_twinFired[n] = true;
            for (int k = 0; k < 3; ++k) {
                g_twinMuzzle[n][k] = muzzle[k];
                g_twinDir[n][k] = dir[k];
            }
        }
    }
    for (const std::uintptr_t s : world::TakeCreated()) SafeStore<std::uint32_t>(s + 0x1CA0, 0xFFFFFFFFu);
    world::WatchCreated("");
    return fired;
}
bool g_comboHeld[2] = {false, false};
double g_specialDeniedUntil = 0.0;
double g_burstUntil = -1.0;  // the burst's ring shows it acting until then

constexpr double kSmgPulse = 0.15;
constexpr double kTwinShotEvery = 0.08;  // the twin guns' fire rate (the boss's: every 3 frames)
constexpr float kSmgRange = 1400.0f;     // 14 m
constexpr float kSmgCone = 0.766f;       // cos 40 degrees
constexpr double kBackupPulse = 1.2;
constexpr float kBackupRange = 1800.0f;  // 18 m
constexpr int kBackupDamage = 150;

void EndSpecialMove(const char* why) {
    if (g_move.kind.empty()) return;
    RM_LOGI("special: %s%s%s over (%s): %d pulses, %d hits%s%s", g_move.kind.c_str(), g_move.move.empty() ? "" : " ",
            g_move.move.c_str(), why, g_move.pulses, g_move.hits,
            g_move.staggered.empty() ? "" : (", " + std::to_string(g_move.staggered.size()) + " staggered").c_str(),
            g_move.twinGuns ? (", " + std::to_string(g_move.twinShots) + " twin gun shots").c_str() : "");
    if (g_move.twinGuns) DisarmTwinGuns("the sweep is over");
    g_move = {};
}

// Enemies in front of the player within range (cone: cos of the half angle; -1 = all around).
std::vector<std::pair<std::uintptr_t, float>> EnemiesAround(std::uintptr_t player, float range, float cone, float fx, float fz) {
    std::vector<std::pair<std::uintptr_t, float>> out;
    const float px = ReadOr<float>(player + re5::off::kUnitPosition, 0.0f), pz = ReadOr<float>(player + re5::off::kUnitPosition + 8, 0.0f);
    for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
        if (e.hp <= 0) continue;
        const float dx = ReadOr<float>(e.object + re5::off::kUnitPosition, 0.0f) - px;
        const float dz = ReadOr<float>(e.object + re5::off::kUnitPosition + 8, 0.0f) - pz;
        const float d = std::sqrt(dx * dx + dz * dz);
        if (d > range) continue;
        if (cone > -1.0f && d > 1.0f && (dx * fx + dz * fz) / d < cone) continue;
        out.emplace_back(e.object, d);
    }
    return out;
}

// ---- Wesker's moves (Uroboros Speed) -------------------------------------------------------------
// The special (slot 0) dashes, or lunges (his long-range melee) at an enemy ahead: a staggered one
// first, the state the game's melee prompt follows. He turns to face it the game's way
// (engine::TurnTo) and ends in front of it facing it, so the game's own melee prompt is up and his
// own melee move finishes it. The second special (slot 1) is the burst. Every move is checked
// against the level with the game's own segment query, the one its dodges use
// (engine::CastSegment): he stops short of walls and lands on a floor within a step of his own,
// else he does not move. The dash and the lunge play his own forward dodge (engine::StartDodge),
// started the way the game starts one. A Majini he hits takes the game's own reaction
// (engine::StartAction).
constexpr double kDashSeconds = 0.15;
constexpr double kLungeSeconds = 0.2;
constexpr double kBurstSeconds = 0.3;
constexpr float kChestHeight = 110.0f;    // the wall check's height above his feet
constexpr float kWallMargin = 60.0f;      // he stops this far before a wall
constexpr float kMaxStep = 150.0f;        // a floor further above or below is not taken
constexpr float kDashHitRadius = 120.0f;  // enemies this close to the dash's line are hit
constexpr int kDashDamage = 200;
constexpr float kLungeRange = 1200.0f;       // 12 m: an enemy lined up ahead
constexpr float kLungeCone = 0.906f;         // cos 25 degrees
constexpr float kStaggeredRange = 1000.0f;   // 10 m: a staggered enemy anywhere ahead
constexpr float kStaggeredCone = 0.643f;     // cos 50 degrees
constexpr float kLungeStop = 110.0f;         // he ends this far in front of the enemy
constexpr int kLungeDamage = 300;
constexpr int kLungeDamageStaggered = 650;   // a staggered one takes his ranged melee: blown away
constexpr float kBurstRadius = 350.0f;
constexpr int kBurstDamage = 350;
constexpr double kLungeCooldown = 1.2;       // times the special's cooldown

struct DashPlan {
    std::string move;  // "dash", "lunge"
    std::uintptr_t target = 0;
    bool staggered = false;
    float end[3] = {};
    float distance = 0.0f;  // engine units travelled
    std::string why;        // for the log: what shaped it
};
std::string g_armedMove;    // the HUD: what the button would do now
double g_armedAt = -1.0;

float Horizontal(const float a[3], const float b[3]) {
    const float dx = b[0] - a[0], dz = b[2] - a[2];
    return std::sqrt(dx * dx + dz * dz);
}

// A character reeling in a state the game's melee prompt follows (a head, knee or leg hit, a stagger).
bool Staggered(std::uintptr_t enemy) {
    const std::string action = engine::CurrentActionName(enemy);
    if (action.rfind("cEm", 0) != 0 || action.find("ActDmg") == std::string::npos) return false;
    for (const char* moving : {"Flyoff", "Fall", "Fire", "Ice", "Ladder"}) {
        if (action.find(moving) != std::string::npos) return false;
    }
    return true;
}

// The floor under (x, z) near height y: a cast from a step above down past a step below.
bool FloorAt(float x, float y, float z, float& floorY) {
    const float from[3] = {x, y + kMaxStep, z};
    const float to[3] = {x, y - 2.0f * kMaxStep, z};
    const auto r = engine::CastSegment(from, to);
    if (!r || r->flags == 0) return false;
    floorY = r->hit[1];
    return std::fabs(floorY - y) <= kMaxStep;
}

// How far he can go from `from` along (dx, dz), up to `want`: the wall check at chest height, then
// a floor at the end (shortened in fifths until there is one). Writes the end; 0 = no move.
float ClearDistance(const float from[3], float dx, float dz, float want, float end[3], std::string& why) {
    for (int k = 0; k < 3; ++k) end[k] = from[k];
    float reach = want;
    const float a[3] = {from[0], from[1] + kChestHeight, from[2]};
    const float b[3] = {from[0] + dx * want, from[1] + kChestHeight, from[2] + dz * want};
    const auto wall = engine::CastSegment(a, b);
    if (!wall) {
        why = "no collision query";
        return 0.0f;
    }
    char text[96];
    if (wall->Blocked()) {
        const float hitAt[3] = {wall->hit[0], from[1], wall->hit[2]};
        reach = std::clamp(Horizontal(from, hitAt) - kWallMargin, 0.0f, want);
        std::snprintf(text, sizeof(text), "wall at %.1f m (flags %X)", (reach + kWallMargin) / 100.0f, wall->flags);
    } else {
        std::snprintf(text, sizeof(text), "clear (flags %X)", wall->flags);
    }
    why = text;
    for (int fifth = 5; fifth >= 1; --fifth) {
        const float d = reach * static_cast<float>(fifth) / 5.0f;
        if (d < 30.0f) break;
        float floorY = 0.0f;
        if (FloorAt(from[0] + dx * d, from[1], from[2] + dz * d, floorY)) {
            end[0] = from[0] + dx * d;
            end[1] = floorY;
            end[2] = from[2] + dz * d;
            if (fifth < 5) why += ", floor at " + std::to_string(fifth * 20) + " percent";
            return d;
        }
    }
    why += ", no floor";
    return 0.0f;
}

// What the special's button does now, with the world checked.
DashPlan PlanDash(std::uintptr_t local, float dashDistance) {
    DashPlan plan;
    float origin[3];
    for (int k = 0; k < 3; ++k) origin[k] = ReadOr<float>(local + re5::off::kUnitPosition + k * 4, 0.0f);
    float fx = 0.0f, fz = 1.0f;
    PlayerFacing(local, fx, fz);
    // Lunge: staggered enemies ahead first (a wider cone), then the nearest lined up.
    struct Candidate {
        std::uintptr_t enemy;
        float d;
        bool staggered;
    };
    std::vector<Candidate> ahead;
    for (const auto& [enemy, d] : EnemiesAround(local, kLungeRange, kStaggeredCone, fx, fz)) {
        const bool staggered = d <= kStaggeredRange && Staggered(enemy);
        if (!staggered) {
            const float ex = ReadOr<float>(enemy + re5::off::kUnitPosition, 0.0f) - origin[0];
            const float ez = ReadOr<float>(enemy + re5::off::kUnitPosition + 8, 0.0f) - origin[2];
            if (d > 1.0f && (ex * fx + ez * fz) / d < kLungeCone) continue;
        }
        ahead.push_back({enemy, d, staggered});
    }
    std::sort(ahead.begin(), ahead.end(), [](const Candidate& a, const Candidate& b) {
        return a.staggered != b.staggered ? a.staggered : a.d < b.d;
    });
    int tried = 0;
    for (const Candidate& c : ahead) {
        if (tried++ >= 3) break;
        float at[3];
        for (int k = 0; k < 3; ++k) at[k] = ReadOr<float>(c.enemy + re5::off::kUnitPosition + k * 4, 0.0f);
        if (std::fabs(at[1] - origin[1]) > 2.0f * kMaxStep || c.d < kLungeStop + 50.0f) continue;
        const float dx = (at[0] - origin[0]) / c.d, dz = (at[2] - origin[2]) / c.d;
        const float want = c.d - kLungeStop;
        std::string why;
        float end[3];
        const float reach = ClearDistance(origin, dx, dz, want, end, why);
        if (reach >= want * 0.85f) {
            plan.move = "lunge";
            plan.target = c.enemy;
            plan.staggered = c.staggered;
            plan.distance = reach;
            for (int k = 0; k < 3; ++k) plan.end[k] = end[k];
            plan.why = engine::ClassName(c.enemy) + (c.staggered ? " staggered" : "") + " at " +
                       std::to_string(static_cast<int>(c.d / 100.0f)) + " m, " + why;
            return plan;
        }
    }
    plan.move = "dash";
    plan.distance = ClearDistance(origin, fx, fz, dashDistance, plan.end, plan.why);
    return plan;
}

// A Majini's reaction to one of his hits (other classes have other actions at these ids: the
// class name check in engine::StartAction leaves them alone).
const char* ReactionClass(int id) {
    switch (id) {
        case re5::off::kEm10DmgHead: return "cEm10ActDmgHead";
        case re5::off::kEm10DmgFlyoff: return "cEm10ActDmgFlyoff";
        case re5::off::kEm10DmgYoroke: return "cEm10ActDmgYoroke";
        default: return "";
    }
}

// One of his hits: damage, then (if it lives, and `reaction` >= 0) the game's reaction.
std::string StrikeEnemy(std::uintptr_t enemy, int damage, int reaction, double now) {
    if (!director::Damage(enemy, damage)) return "missed";
    ++g_move.hits;
    g_specialVictims[enemy] = now;
    const auto hp = engine::ReadHp(enemy);
    if (!hp || hp->hp <= 0) return "killed";
    if (reaction < 0) return "hit";
    return engine::StartAction(enemy, reaction, ReactionClass(reaction)) ? "reacts" : "hit (no reaction)";
}

// ---- The rarity remake: elements and legendary effects in the world (rm::WeaponProc) -------------
// The core decides what a hit or a kill does (a burn, a freeze, an arc, a blast); this plays it.
// The damage goes through the game's SubHp (director::Damage) and the deaths it causes are the
// player's (g_specialVictims). Reactions are the enemies' own actions, found by name in their
// table, and only for the classes whose reactions were seen in game (scripts/test_reactions.sh,
// 2026-11-08: the town, village and soldier Majini, uEm10, uEm12 and uEm14): on fire, frozen,
// acid, flash, blown away, a stagger, a head burst. The town's women, uEm11 (Public Assembly),
// joined them 2026-11-24 (the user: female Majini "don't care that much for anything elemental
// related"): their actions are the same cEm10Act table (their log lines name cEm10ActWalk and
// cEm10ActDeadNormal), and their effect files (em11: 06 08 0d 0f 16 20 21 22 24) are exactly
// those uEm12's and uEm14's have in common, so every reaction seen on both asks only for files
// em11 has. Not uEm13 (the Mines' big Majini): it lacks 06 and 0f. The burning
// soldier's death (DeadArmyBurn) asks for an effect file no PC archive has (em1026.efl: the game
// ends), so it is never used; other classes take the damage alone. The boss takes none of it (the
// core gives it more damage instead). A hit's procs are queued inside the game's damage call and
// played on the next tick.
constexpr double kElementTick = 0.5;
constexpr double kReactionCooldown = 3.0;  // a reaction the mod starts, at most this often per enemy
constexpr const char* kReactionClasses[] = {"uEm10", "uEm11", "uEm12", "uEm14"};

enum class Reaction { Fire, Ice, Acid, Flash, Flyoff, Yoroke, HeadBurst, None };
constexpr std::size_t kReactionKinds = 7;
constexpr const char* kReactionSuffix[kReactionKinds] = {"ActDmgFire",   "ActDmgIce",    "ActDmgSulfate",        "ActDmgFlash",
                                                         "ActDmgFlyoff", "ActDmgYoroke", "ActDeadHeadExplosion"};

struct ClassReactions {
    std::array<int, kReactionKinds> id{};
    std::array<std::string, kReactionKinds> name;
};
std::map<std::string, ClassReactions> g_classReactions;

struct ElementStatus {
    double burnUntil = 0.0, burnDps = 0.0;
    double poisonUntil = 0.0, poisonDps = 0.0;
    double frozenUntil = 0.0;
    double nextTick = 0.0;
    double owed = 0.0;          // damage below one point, carried to the next tick
    double reactedAt = -100.0;  // the last reaction the mod started on it
    // Plague (evolved Toxic): while poisoned by it, its death lets out a cloud (PlagueOnDeath).
    double cloudFraction = 0.0, cloudRadius = 0.0, cloudSeconds = 0.0;
    bool clouded = false;       // its cloud is out already
    // The flamethrower's (weapons.json stream_*; the user, 2026-11-22): its fast burn, until a total is
    // dealt (FlameBurn), and its poison stacks, until the enemy dies (PoisonStack).
    double flameBurnLeft = 0.0, flameBurnDps = 0.0, nextFlameTick = 0.0;
    int stacks = 0;
    double stackDps = 0.0, lastStackAt = -100.0, nextStackTick = 0.0;
};
std::map<std::uintptr_t, ElementStatus> g_elementStatus;

struct QueuedProc {
    std::uintptr_t enemy = 0;  // the hit's target or the kill's victim
    float at[3] = {};          // where it was then
    rm::WeaponProc proc;
};
std::vector<QueuedProc> g_queuedProcs;
std::map<std::string, int> g_procLogged;  // log lines per proc kind this match

bool StatusActive(std::uintptr_t enemy, double now, double ElementStatus::*until) {
    const auto it = g_elementStatus.find(enemy);
    return it != g_elementStatus.end() && now < it->second.*until;
}

// Every status of it ends (a boss passing a phase): burns, poisons, the flamethrower's stacks, a chill.
void ClearElementStatus(std::uintptr_t enemy) {
    const auto it = g_elementStatus.find(enemy);
    if (it == g_elementStatus.end()) return;
    const ElementStatus& st = it->second;
    RM_LOGI("elements: %s's statuses end (%d poison stacks%s%s)", engine::ClassName(enemy).c_str(), st.stacks,
            st.burnUntil > 0.0 || st.flameBurnLeft > 0.0 ? ", a burn" : "", st.poisonUntil > 0.0 ? ", a poison" : "");
    g_elementStatus.erase(it);
}

// Poisoned: by a hit's poison, or by the flamethrower's stacks (they never end).
bool PoisonedNow(std::uintptr_t enemy, double now) {
    const auto it = g_elementStatus.find(enemy);
    return it != g_elementStatus.end() && (now < it->second.poisonUntil || it->second.stacks > 0);
}

bool FrozenNow(std::uintptr_t enemy, double now) { return StatusActive(enemy, now, &ElementStatus::frozenUntil); }

void UnitPosition(std::uintptr_t unit, float out[3]) {
    for (int k = 0; k < 3; ++k) out[k] = ReadOr<float>(unit + re5::off::kUnitPosition + k * 4, 0.0f);
}

const ClassReactions* ReactionsOf(std::uintptr_t enemy) {
    const std::string cls = engine::ClassName(enemy);
    if (std::none_of(std::begin(kReactionClasses), std::end(kReactionClasses), [&cls](const char* c) { return cls == c; })) {
        return nullptr;
    }
    auto it = g_classReactions.find(cls);
    if (it == g_classReactions.end()) {
        ClassReactions r;
        r.id.fill(-1);
        const auto names = engine::ActionNames(enemy);
        if (names.empty()) return nullptr;  // not readable yet: looked up again later
        std::string found;
        for (std::size_t k = 0; k < kReactionKinds; ++k) {
            const std::string suffix = kReactionSuffix[k];
            for (std::size_t i = 0; i < names.size(); ++i) {
                const std::string& n = names[i];
                if (n.size() > suffix.size() && n.compare(n.size() - suffix.size(), suffix.size(), suffix) == 0) {
                    r.id[k] = static_cast<int>(i);
                    r.name[k] = n;
                    break;
                }
            }
            found += " " + suffix.substr(3) + "=" + std::to_string(r.id[k]);
        }
        RM_LOGI("elements: %s reactions:%s", cls.c_str(), found.c_str());
        it = g_classReactions.emplace(cls, std::move(r)).first;
    }
    return &it->second;
}

// Not while it grabs the player, climbs, falls, flies, gets up or dies: a reaction then could
// leave the player held or the enemy stuck.
bool CanReact(std::uintptr_t enemy) {
    const std::string action = engine::CurrentActionName(enemy);
    if (action.empty()) return false;
    for (const char* busy : {"Catch", "Hang", "Hold", "Dead", "Fall", "Ladder", "Jump", "Landing", "Window", "Wall", "Appear",
                             "Demo", "Sit", "Door", "Ride", "Rise", "Flyoff", "Eat"}) {
        if (action.find(busy) != std::string::npos) return false;
    }
    return true;
}

// Starts one of its reactions; `force` skips the cooldown (a kill's), `dead` allows it at zero health.
bool React(std::uintptr_t enemy, Reaction r, double now, bool force = false, bool dead = false) {
    if (r == Reaction::None || enemy == g->boss.unit) return false;
    const ClassReactions* cr = ReactionsOf(enemy);
    if (cr == nullptr) return false;
    const auto k = static_cast<std::size_t>(r);
    const int id = cr->id[k];
    if (id < 0) return false;
    if (engine::CurrentActionId(enemy) == id) return true;  // already in it
    ElementStatus& st = g_elementStatus[enemy];
    if (!force && now - st.reactedAt < kReactionCooldown) return false;
    if (!dead && !CanReact(enemy)) return false;
    if (!engine::StartAction(enemy, id, cr->name[k].c_str(), dead)) return false;
    st.reactedAt = now;
    return true;
}

// The mod's elemental damage. A Majini it kills takes `onKill` first: a dead one takes no action
// and would only drop when its own one ends.
bool ElementDamage(std::uintptr_t enemy, double amount, double now, Reaction onKill) {
    if (enemy == 0 || enemy == g->boss.unit) return false;
    const auto hp = engine::ReadHp(enemy);
    if (!hp || hp->hp <= 0) return false;
    const int dmg = std::max(1, static_cast<int>(std::lround(amount)));
    if (dmg >= hp->hp) React(enemy, onKill, now, true);
    g_specialVictims[enemy] = now;
    // The panel's DAMAGE counts it as a hit's (the user, 2026-11-22: the flamethrower's "doesn't show
    // as dealing damage in hud"); a death it misses is DriveZeroHealth's.
    const bool done = director::Damage(enemy, dmg);
    if (done) PanelHit(std::min(dmg, hp->hp), dmg >= hp->hp, now);
    return done;
}

// An enemy at zero health that is not dying (the user, 2026-11-22: "the normal majini it kills it
// gives no kills and they behave weirdly by being able to walk around and deal damage"). The mod's
// own damage (the flamethrower's flame of its own, burns, poison, shock arcs, a straggler finished
// off) takes health outside a hit, and only the hit that kills starts a death: a Majini at zero drops
// when its current action ends (a walk never does), the other classes walk on (Popokarimu did after
// SubHp, 2026-11-08). One at zero for 1 s doing anything but dying gets its death: a Majini its
// blow-away reaction, any other class the death in its own action table (DieNormal, else Die, else
// Dead); 6 s on and still not dying, it is taken out (engine::DeleteUnit; it was counted dead at zero
// already, DetectEnemyDeaths). Only the director's own units; never while it holds the player,
// climbs or jumps (CanReact), never the arena's boss (DriveBossFall) nor a boss's add that is a boss
// itself (TameAddDeaths).
struct ZeroHealthTrack {
    double since = 0.0;
    bool tried = false;
};
std::map<std::uintptr_t, ZeroHealthTrack> g_zeroHealth;

bool DyingAction(const std::string& action) {
    if (action.empty()) return true;  // no action any more
    for (const char* d : {"Die", "Dead", "Death", "Erase", "Flyoff", "HeadExplosion"}) {
        if (action.find(d) != std::string::npos) return true;
    }
    return false;
}

int DeathActionOf(std::uintptr_t unit, std::string& name) {
    const auto names = engine::ActionNames(unit);
    int best = -1, bestRank = 99;
    for (std::size_t i = 0; i < names.size(); ++i) {
        const std::string& n = names[i];
        const int rank = n.find("DieNormal") != std::string::npos                                ? 0
                         : n.find("Die") != std::string::npos                                    ? 1
                         : n.find("Dead") != std::string::npos && n.find("Head") == std::string::npos ? 2
                                                                                                  : 99;
        if (rank < bestRank) {
            best = static_cast<int>(i);
            bestRank = rank;
            name = n;
        }
    }
    return best;
}

void DriveZeroHealth(double now) {
    if (!g->match.inMatch || !g->run->HasActiveRun() || g->run->phase() != rm::Phase::ArenaActive) {
        g_zeroHealth.clear();
        g_directorDead.clear();
        return;
    }
    static int logged = 0;
    std::set<std::uintptr_t> seen;
    for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
        const std::uintptr_t unit = e.object;
        if (e.hp > 0) {
            g_directorDead.erase(unit);
            continue;
        }
        // Only the director's own (a boss's parts and the stage's units are none of these), and the
        // little ones a boss lets out: U-8's spawns (uEmc5, 1 health; the user, 2026-11-22: "not the
        // spawns neither") and Uroboros Aheri's slimes (uEm42Slime, 300; "aheris little minions are not
        // affected by the flamethrower": at zero from the flame, no hit, they went on).
        if (!g_directorDead.count(unit) && !g->directorUnits.count(unit)) {
            const std::string cls = engine::ClassName(unit);
            if (cls != "uEmc5" && cls != "uEm42Slime") continue;
        }
        if (unit == g->boss.unit || g_bossAddUnits.count(unit) || g_deadBossAdds.count(unit)) continue;
        seen.insert(unit);
        ZeroHealthTrack& t = g_zeroHealth.try_emplace(unit, ZeroHealthTrack{now, false}).first->second;
        const std::string action = engine::CurrentActionName(unit);
        if (DyingAction(action) || !CanReact(unit) || now - t.since < 1.0) continue;
        const std::string cls = engine::ClassName(unit);
        if (!t.tried) {
            t.tried = true;
            bool started = false;
            std::string how;
            if (ReactionsOf(unit) != nullptr) {
                started = React(unit, Reaction::Flyoff, now, true, true);
                how = "its blow-away reaction";
            } else {
                std::string name;
                const int id = DeathActionOf(unit, name);
                started = id >= 0 && engine::StartAction(unit, id, name.c_str(), true);
                how = id >= 0 ? name : std::string("no death in its table");
            }
            if (logged++ < 16) {
                RM_LOGI("zero health: %s %08X still in %s 1 s at zero: %s %s", cls.c_str(), static_cast<unsigned>(unit), action.c_str(),
                        how.c_str(), started ? "started" : "refused");
            }
        } else if (now - t.since >= 6.0) {
            const bool gone = engine::DeleteUnit(unit);
            if (logged++ < 16) {
                RM_LOGW("zero health: %s %08X still in %s 6 s at zero: taken out (%s)", cls.c_str(), static_cast<unsigned>(unit), action.c_str(),
                        gone ? "ok" : "FAILED");
            }
            if (gone) t.since = now + 1.0e9;  // asked once
        }
    }
    for (auto it = g_zeroHealth.begin(); it != g_zeroHealth.end();) it = seen.count(it->first) ? std::next(it) : g_zeroHealth.erase(it);
}

// ---- The Perk Workshop's picks (2026-11-24) ---------------------------------------------------

std::vector<std::pair<std::uintptr_t, float>> EnemiesNear(const float at[3], float radius, std::uintptr_t except);  // below
bool LevelLog(const std::string& what);  // below

// How many of game item `id` the player carries (every slot of it); -1 without a player.
int CountItem(std::uint32_t id) {
    const auto player = engine::LocalPlayer();
    if (!engine::Caps().inventory || !player) return -1;
    const auto inv = player + re5::off::kPlayerInventory;
    int count = 0;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) == 1 && ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0) == id) {
            count += std::max(0, ReadOr<std::int32_t>(slot + re5::off::kSlotCount, 0));
        }
    }
    return count;
}

// Charms (rm::CharmDef): each player's carried charms go to the run (its rules: the Fidelity Card's chests, the
// Uroboros Virus's stacks, the Grapple Gun's grab escape and flip), and while a run lasts each charm's treasure
// shows the charm's picture (gun_looks, configs\charms) and name (mes_item). Twice a second; what a player carries
// is read only in a match (between arenas it stands).
void UpdateCharms(double now) {
    static double next = 0.0;
    if (now < next) return;
    next = now + 0.5;
    rm::RunController& run = *g->run;
    std::vector<gunlooks::Picture> pictures;
    std::map<std::uint32_t, std::string> names;
    if (run.HasActiveRun()) {
        ForEachSeatTurn([&] {
            const std::vector<rm::CharmDef>& charms = run.state().character.build.charms;
            if (charms.empty()) return;
            for (const rm::CharmDef& c : charms) {
                const auto item = static_cast<std::uint32_t>(c.game_item);
                if (!c.picture.empty()) pictures.push_back({item, g->paths.configDir / L"charms" / c.picture});
                names[item] = c.name;
            }
            if (!g->match.inMatch || !engine::LocalPlayer()) return;
            std::vector<std::string> carried;
            for (const rm::CharmDef& c : charms) {
                if (CountItem(static_cast<std::uint32_t>(c.game_item)) > 0) carried.push_back(c.id);
            }
            const bool had = !run.state().carried_charms.empty();
            run.SetCarriedCharms(carried);
            static std::map<int, std::size_t> told;
            if (told[g_adapterSeat] != carried.size() + (had ? 100 : 0)) {
                told[g_adapterSeat] = carried.size() + (had ? 100 : 0);
                std::string list;
                for (const std::string& id : carried) list += " " + id;
                RM_LOGI("charms: seat %d carries%s", g_adapterSeat, list.empty() ? " none" : list.c_str());
            }
        });
    }
    gunlooks::SetPictures(std::move(pictures));
    static std::map<std::uint32_t, std::string> named;
    if (names.empty() && !named.empty()) {
        nativemenu::RestoreItemNames();
        named.clear();
        RM_LOGI("charms: the treasures' names are the game's again");
    }
    for (const auto& [item, name] : names) {
        if (named.count(item) && named[item] == name) continue;
        if (nativemenu::SetItemName(item, name)) {
            named[item] = name;
            RM_LOGI("charms: item %04X is named %s", item, name.c_str());
        }
    }
}

// The Flash Pouch (the Perk Workshop, 2026-11-24: "Majini wearing face masks also get stunned, and enemies get
// stunned for longer"). A flash grenade a player throws (their count of them goes down in an arena) is watched
// for 15 s: the first enemy the game stuns with it (its DmgFlash) marks where it went off, and every Majini within
// kFlashReach of that point the game left alone (the masked ones) is stunned too (flash_masked); each stun of that
// throw plays once more as it ends (flash_extra_seconds: the game's stun lasts about as long).
constexpr float kFlashReach = 700.0f;
struct FlashWatch {
    double thrownAt = 0.0;
    bool masked = false, longer = false, centred = false;
    std::array<float, 3> centre{};
    std::map<std::uintptr_t, int> stunned;  // enemy -> 0 stunned, 1 played again
};
std::vector<FlashWatch> g_flashWatches;

void DriveFlashPouch(double now) {
    rm::RunController& run = *g->run;
    static std::array<int, 4> lastCount{-1, -1, -1, -1};
    if (!g->match.inMatch || !run.HasActiveRun() || run.phase() != rm::Phase::ArenaActive) {
        g_flashWatches.clear();
        lastCount.fill(-1);
        return;
    }
    ForEachSeatTurn([&] {
        const rm::SkinBuild& b = run.state().character.build;
        const auto seat = static_cast<std::size_t>(std::clamp(g_adapterSeat, 0, 3));
        const int count = CountItem(0x0108);
        if (count >= 0 && lastCount[seat] >= 0 && count < lastCount[seat] && (b.flash_masked || b.flash_extra_seconds > 0.0)) {
            FlashWatch w;
            w.thrownAt = now;
            w.masked = b.flash_masked;
            w.longer = b.flash_extra_seconds > 0.0;
            g_flashWatches.push_back(w);
            RM_LOGI("flash pouch: seat %d threw a flash grenade (%d left)", g_adapterSeat, count);
        }
        lastCount[seat] = count;
    });
    for (auto it = g_flashWatches.begin(); it != g_flashWatches.end();) {
        FlashWatch& w = *it;
        for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
            if (e.hp <= 0 || e.object == g->boss.unit) continue;
            const std::string action = engine::CurrentActionName(e.object);
            const bool flashed = action.size() > 8 && action.compare(action.size() - 8, 8, "DmgFlash") == 0;
            const auto s = w.stunned.find(e.object);
            if (flashed && s == w.stunned.end() && now - w.thrownAt <= 4.0) {
                w.stunned[e.object] = 0;
                if (!w.centred) {
                    w.centred = true;
                    UnitPosition(e.object, w.centre.data());
                    int more = 0;
                    for (const auto& [enemy, d] : EnemiesNear(w.centre.data(), kFlashReach, e.object)) {
                        (void)d;
                        if (!w.masked || w.stunned.count(enemy)) continue;
                        if (React(enemy, Reaction::Flash, now, true)) {
                            w.stunned[enemy] = 0;
                            ++more;
                        }
                    }
                    RM_LOGI("flash pouch: it went off by %s; %d more stunned (the masked)", engine::ClassName(e.object).c_str(), more);
                }
            } else if (!flashed && s != w.stunned.end() && s->second == 0 && w.longer && !DyingAction(action)) {
                s->second = 1;
                if (React(e.object, Reaction::Flash, now, true) && LevelLog("flash_again")) {
                    RM_LOGI("flash pouch: %s's stun plays again", engine::ClassName(e.object).c_str());
                }
            }
        }
        it = now - w.thrownAt > 15.0 ? g_flashWatches.erase(it) : std::next(it);
    }
}

// Scavenger's rounds (the Perk Workshop, 2026-11-24: "When she has no more ammo from any weapons she carries she
// should get ammo based on the weapon type (the bigger the class the more you have to wait and less ammo you
// get)"): with every gun in the grid that takes rounds empty and none of their rounds in it, the build's
// empty_ammo_regen for the gun in hand's category gives its rounds after its wait, again while it stays so.
void DriveEmptyAmmo(double now) {
    rm::RunController& run = *g->run;
    static std::array<double, 4> since{-1.0, -1.0, -1.0, -1.0};
    if (!g->match.inMatch || !run.HasActiveRun() || run.phase() != rm::Phase::ArenaActive || GamePaused() || ItemScreenOpen()) {
        since.fill(-1.0);
        return;
    }
    ForEachSeatTurn([&] {
        double& from = since[static_cast<std::size_t>(std::clamp(g_adapterSeat, 0, 3))];
        const auto& regen = run.state().character.build.empty_ammo_regen;
        const std::uintptr_t hand = EquippedGunSlot();
        const auto handItem = hand ? ReadOr<std::uint32_t>(hand + re5::off::kSlotItemId, 0) : 0u;
        const rm::WeaponBaseDef* held = hand ? WeaponForItem(handItem) : nullptr;
        const auto entry = held ? regen.find(std::string(rm::WeaponCategoryName(held->category))) : regen.end();
        const std::uint32_t heldAmmo = held ? AmmoItemForGun(handItem) : 0;
        if (regen.empty() || entry == regen.end() || heldAmmo == 0) {
            from = -1.0;
            return;
        }
        std::set<std::uint32_t> rounds;
        bool empty = true;
        for (const GridCell& c : ReadGrid()) {
            if (!c.record || (c.id >> 8) != 1) continue;
            const std::uint32_t ammo = AmmoItemForGun(c.id);
            if (ammo == 0) continue;
            rounds.insert(ammo);
            if (c.count > 0) empty = false;
        }
        for (const GridCell& c : ReadGrid()) {
            if (c.record && rounds.count(c.id) && c.count > 0) empty = false;
        }
        if (!empty) {
            from = -1.0;
            return;
        }
        if (from < 0.0) {
            from = now;
            return;
        }
        if (now - from < entry->second.seconds) return;
        from = now;
        const int given = GiveItem("scavenger", heldAmmo, entry->second.rounds);
        RM_LOGI("scavenger: every gun dry; %d of %04X for the %s", given, heldAmmo, held->id.c_str());
        if (given > 0) {
            g->notice = "SCAVENGED   " + std::to_string(given) + " ROUNDS";
            g->noticeUntil = now + 2.0;
        }
    });
}

// The starting guns a supply perk's gun of their kind replaced (g_startGunSwaps): once the new gun is in the grid
// the hands take it, and the old one goes once it is out of them (the game hangs when a record it holds goes).
// Given up after 20 s (the new gun never came: no room, not loaded).
void SettleStartingGunSwaps(double now) {
    for (auto it = g_startGunSwaps.begin(); it != g_startGunSwaps.end();) {
        if (!g->run->HasActiveRun() || it->runId != g->run->state().run_id) {
            it = g_startGunSwaps.erase(it);
            continue;
        }
        SeatTurn turn(it->seat);
        const auto player = engine::LocalPlayer();
        const rm::WeaponBaseDef* base = g->content->FindWeapon(it->newBase);
        if (!player || base == nullptr || base->game_item < 0 || !g->match.inMatch) {
            ++it;
            continue;
        }
        const auto newItem = RecordItemId(static_cast<std::uint32_t>(base->game_item));
        std::uintptr_t oldSlot = 0;
        int newCell = -1;
        const auto inv = player + re5::off::kPlayerInventory;
        for (int i = 0; i < re5::off::kInventorySlots; ++i) {
            const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
            if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1) continue;
            const auto id = SlotItemId(slot);
            if (id == it->oldItem) oldSlot = slot;
            if (id == newItem) newCell = ReadOr<std::int32_t>(slot + kSlotCell, -1);
        }
        if (!oldSlot) {  // gone already
            RM_LOGI("inventory: %04X is gone; %s is the starting gun", it->oldItem, it->newBase.c_str());
            it = g_startGunSwaps.erase(it);
            continue;
        }
        if (newCell < 0 || newCell >= kGridCells) {
            if (now - it->since > 20.0) {
                RM_LOGW("inventory: %s never came; %04X stays", it->newBase.c_str(), it->oldItem);
                it = g_startGunSwaps.erase(it);
            } else {
                ++it;
            }
            continue;
        }
        if (ReadOr<std::int32_t>(oldSlot + re5::off::kSlotEquipped, 0) == 1) {
            if (!it->handed) it->handed = TakeOutOfHand(player, oldSlot, newCell);
            ++it;  // out of the hands next time
            continue;
        }
        ClearSlot(oldSlot);
        RM_LOGI("inventory: %04X went; the hands hold %s (cell %d)", it->oldItem, it->newBase.c_str(), newCell + 1);
        it = g_startGunSwaps.erase(it);
    }
}

// A head a player's shot bursts is a kill (the user, 2026-11-24: "if the crit explodes the head,
// there's a chance that they still have enough hp to go by, that shouldn't be the case, its
// confusing"): the head-burst death with health left (a damage penalty below x1 on the hit that
// burst it): after 0.3 s in it the rest of its health is taken. The kill is the player's
// (g_specialVictims). Not the arena's boss or a boss's add.
// A Majini whose head a hit destroys may grow a Plaga out of its neck and fight on
// (cEm10ActDmgAppearPlaga / ...B, update 0x00BFF040; the game gives it new health, 3000 seen):
// that is the game's own and stays (the user, 2026-11-24: "they shouldn't count as dead when they
// spawn something, and the plaga should be counted when killed"; 0.3.0b killed it as it came out).
// It counts once, when the Plaga's health reaches zero.
void DriveHeadBursts(double now) {
    static int generation = -1;
    static std::set<std::uintptr_t> handled;
    static std::map<std::uintptr_t, double> burstSince;
    if (generation != g->matchGeneration || !g->match.inMatch || !g->run->HasActiveRun() || g->run->phase() != rm::Phase::ArenaActive) {
        generation = g->matchGeneration;
        handled.clear();
        burstSince.clear();
        return;
    }
    static int logged = 0;
    std::set<std::uintptr_t> bursting;
    for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
        const std::uintptr_t unit = e.object;
        if (unit == g->boss.unit || g_bossAddUnits.count(unit) || g_deadBossAdds.count(unit)) continue;
        const std::string action = engine::CurrentActionName(unit);
        const auto ends = [&action](const char* tail) {
            const std::size_t n = std::strlen(tail);
            return action.size() >= n && action.compare(action.size() - n, n, tail) == 0;
        };
        if (ends("DmgAppearPlaga") || ends("DmgAppearPlagaB")) {
            static std::set<std::uintptr_t> told;  // the game's own: it fights on (logged once a unit, for the playtests)
            if (told.insert(unit).second && logged++ < 16) {
                RM_LOGI("head burst: %s %08X grows its Plaga (%d health): it fights on, counted when that dies",
                        engine::ClassName(unit).c_str(), static_cast<unsigned>(unit), e.hp);
            }
            continue;
        }
        if (!ends("DeadHeadExplosion")) continue;
        bursting.insert(unit);
        if (e.hp <= 0) continue;
        const double since = burstSince.try_emplace(unit, now).first->second;
        if (now - since < 0.3 || handled.count(unit)) continue;
        handled.insert(unit);
        g_specialVictims[unit] = now;
        const bool done = director::Damage(unit, e.hp);
        if (logged++ < 16) {
            RM_LOGI("head burst: %s %08X in %s with %d health left: %s", engine::ClassName(unit).c_str(), static_cast<unsigned>(unit),
                    action.c_str(), e.hp, done ? "taken" : "could not be taken");
        }
    }
    for (auto it = burstSince.begin(); it != burstSince.end();) it = bursting.count(it->first) ? std::next(it) : burstSince.erase(it);
}

// Living enemies within `radius` of `at` (3D), nearest first; never `except` nor the boss.
std::vector<std::pair<std::uintptr_t, float>> EnemiesNear(const float at[3], float radius, std::uintptr_t except) {
    std::vector<std::pair<std::uintptr_t, float>> out;
    for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
        if (e.hp <= 0 || e.object == except || e.object == g->boss.unit) continue;
        float p[3];
        UnitPosition(e.object, p);
        const float dx = p[0] - at[0], dy = p[1] - at[1], dz = p[2] - at[2];
        const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (d <= radius) out.emplace_back(e.object, d);
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    return out;
}

// Sets it burning (a new burn keeps the higher rate and the later end); true when it took its
// on-fire reaction.
bool Ignite(std::uintptr_t enemy, double dps, double seconds, double now) {
    if (enemy == 0 || dps <= 0.0) return false;  // a boss burns too (2026-11-22: "add dot on bosses")
    ElementStatus& st = g_elementStatus[enemy];
    const bool fresh = now >= st.burnUntil;
    st.burnDps = fresh ? dps : std::max(st.burnDps, dps);
    st.burnUntil = std::max(st.burnUntil, now + seconds);
    if (!fresh) return false;
    st.nextTick = std::max(st.nextTick, now + kElementTick);
    return React(enemy, Reaction::Fire, now);
}

// The flamethrower's burn (Incendiary's stream_*): `dps` a second until `total` is dealt; a burn while
// one burns keeps the higher rate and tops its total up. True when it took its on-fire reaction.
constexpr double kFlameBurnTick = 0.2;
bool FlameBurn(std::uintptr_t enemy, double dps, double total, double now) {
    if (enemy == 0 || dps <= 0.0 || total <= 0.0) return false;
    ElementStatus& st = g_elementStatus[enemy];
    const bool fresh = st.flameBurnLeft <= 0.0;
    st.flameBurnDps = fresh ? dps : std::max(st.flameBurnDps, dps);
    st.flameBurnLeft = std::max(st.flameBurnLeft, total);
    if (!fresh) return false;
    st.nextFlameTick = now + kFlameBurnTick;
    return React(enemy, Reaction::Fire, now);
}

// The flamethrower's poison (Toxic's stream_*): one more stack of `dps` a second, at most every
// `every` s and up to `maxStacks`; the stacks tick once a second until the enemy dies. Plague's
// cloud as a hit's poison sets it. True when it took its acid reaction (its first stack).
constexpr double kStackTick = 1.0;
bool PoisonStack(std::uintptr_t enemy, double dps, double every, int maxStacks, double now, double cloudFraction, double cloudRadius,
                 double cloudSeconds) {
    if (enemy == 0 || dps <= 0.0) return false;
    ElementStatus& st = g_elementStatus[enemy];
    if (now - st.lastStackAt < every) return false;
    st.lastStackAt = now;
    const bool first = st.stacks <= 0;
    if (st.stacks < std::max(1, maxStacks)) ++st.stacks;
    st.stackDps = std::max(st.stackDps, dps);
    if (cloudFraction > 0.0) {
        st.cloudFraction = std::max(st.cloudFraction, cloudFraction);
        st.cloudRadius = std::max(st.cloudRadius, cloudRadius);
        st.cloudSeconds = std::max(st.cloudSeconds, cloudSeconds);
    }
    if (!first) return false;
    st.nextStackTick = now + kStackTick;
    return React(enemy, Reaction::Acid, now);
}

// The equipped gun's inventory record (0: none).
std::uintptr_t EquippedGunSlot();

std::vector<TestElementOption> TestElementOptions() {
    std::vector<TestElementOption> out;
    TestElementOption none;
    none.label = "NO ELEMENT";
    none.help = "The gun as it is, without an element.";
    out.push_back(std::move(none));
    for (const bool evolved : {false, true}) {
        for (const rm::Element e : rm::kAllElements) {
            const rm::ElementDef* d = g->content->FindElement(e, evolved);
            if (d == nullptr || (evolved && d == g->content->FindElement(e, false))) continue;
            TestElementOption o;
            o.element = e;
            o.evolved = evolved;
            o.label = Upper(Plain(d->name));
            o.help = (evolved ? Upper(Plain(g->content->FindElement(e)->name)) + " evolved. " : std::string()) + Capitalised(Plain(d->description)) + ".";
            out.push_back(std::move(o));
        }
    }
    return out;
}

const rm::WeaponInstance* TestElementGun() {
    const auto& weapons = g->run->state().weapons;
    if (const std::uintptr_t slot = EquippedGunSlot()) {
        if (const rm::WeaponBaseDef* def = WeaponForItem(ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0))) {
            for (const rm::WeaponInstance& w : weapons) {
                if (w.base_id == def->id) return &w;
            }
        }
    }
    for (const rm::WeaponInstance& w : weapons) {
        if (w.base_id == "flamethrower") return &w;
    }
    return weapons.empty() ? nullptr : &weapons.front();
}

std::uintptr_t EquippedGunSlot() {
    const auto player = engine::LocalPlayer();
    if (!engine::Caps().inventory || !player) return 0;
    const auto inv = player + re5::off::kPlayerInventory;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1) continue;
        if (ReadOr<std::int32_t>(slot + re5::off::kSlotEquipped, 0) != 1) continue;
        if ((ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0) >> 8) != 1) return 0;
        return slot;
    }
    return 0;
}

// A setting's effect lists, "a|b": each in turn.
std::vector<std::string> Alternatives(const std::string& value) {
    std::vector<std::string> out;
    std::size_t from = 0;
    while (from <= value.size()) {
        const std::size_t bar = value.find('|', from);
        const std::string one = value.substr(from, bar == std::string::npos ? std::string::npos : bar - from);
        if (!one.empty()) out.push_back(one);
        if (bar == std::string::npos) break;
        from = bar + 1;
    }
    return out;
}

// An element's look on `unit` (settings element_effects, by proc kind; an evolved element's own
// "<kind>_evolved" first): at most once a second for the same enemy and kind.
void PlayLook(const rm::WeaponProc& p, std::uintptr_t unit, double now) {
    // Off unless asked for (adapter.json element_lights): an enemy's status is its colour now (DriveEnemyTints).
    if (!g->settings.elementLights || !unit || !engine::Caps().effects || g->settings.elementEffects.empty()) return;
    const std::string kind(rm::ProcKindName(p.kind));
    auto it = p.evolved ? g->settings.elementEffects.find(kind + "_evolved") : g->settings.elementEffects.end();
    if (it == g->settings.elementEffects.end()) it = g->settings.elementEffects.find(kind);
    if (it == g->settings.elementEffects.end()) return;
    static std::map<std::pair<std::uintptr_t, std::string>, double> last;
    if (last.size() > 512) last.clear();
    double& at = last[{unit, kind}];
    if (now - at < 1.0 && at > 0.0) return;
    at = now;
    static std::map<std::string, int> logged;
    std::string played;
    for (const std::string& path : Alternatives(it->second)) {
        if (engine::PlayEffect(path.c_str(), unit)) {
            played = path;
            break;
        }
    }
    if (logged[it->second]++ < 3) {
        RM_LOGI("elements: look for %s: %s", kind.c_str(), played.empty() ? ("none in memory of " + it->second).c_str() : played.c_str());
    }
}

// Poisons it (a new poison keeps the higher rate and the later end); with Plague's numbers its
// death lets out a cloud. True when it took its acid reaction.
bool PoisonEnemy(std::uintptr_t enemy, double dps, double seconds, double now, double cloudFraction = 0.0, double cloudRadius = 0.0) {
    if (enemy == 0 || dps <= 0.0) return false;  // a boss is poisoned too
    ElementStatus& st = g_elementStatus[enemy];
    const bool fresh = now >= st.poisonUntil;
    st.poisonDps = fresh ? dps : std::max(st.poisonDps, dps);
    st.poisonUntil = std::max(st.poisonUntil, now + seconds);
    if (cloudFraction > 0.0) {
        st.cloudFraction = std::max(st.cloudFraction, cloudFraction);
        st.cloudRadius = std::max(st.cloudRadius, cloudRadius);
        st.cloudSeconds = std::max(st.cloudSeconds, seconds);
    }
    if (!fresh) return false;
    st.nextTick = std::max(st.nextTick, now + kElementTick);
    return React(enemy, Reaction::Acid, now);
}

void QueueProcs(std::uintptr_t enemy, const std::vector<rm::WeaponProc>& procs) {
    for (const rm::WeaponProc& p : procs) {
        QueuedProc q;
        q.enemy = enemy;
        UnitPosition(enemy, q.at);
        q.proc = p;
        g_queuedProcs.push_back(std::move(q));
    }
}

// Shock's lightning (settings element_arcs; 2026-11-11, the user: "couldn't we make our own ray's
// arc"): an arc between two units (their chests, followed as they move; where they were once gone)
// or from the player's gun, drawn over the picture each frame through the game's camera
// (DrawElementArcs), flickering, gone after its time.
struct ElementArc {
    std::uintptr_t from = 0, to = 0;  // 0: the player's gun (from) / the point (to)
    std::uintptr_t gunOwner = 0;      // from 0: the player whose gun it is (M10: either player)
    float a[3] = {}, b[3] = {};
    double born = 0.0, until = 0.0;
    std::uint32_t seed = 0;
};
std::vector<ElementArc> g_arcs;
constexpr float kArcHeight = 120.0f;  // an arc's ends: chest high
constexpr std::size_t kMaxArcs = 48;

void AddArc(std::uintptr_t from, std::uintptr_t to, double now, double seconds) {
    if (!g->settings.elementArcs || g_arcs.size() >= kMaxArcs || to == 0) return;
    ElementArc arc;
    arc.from = from;
    arc.to = to;
    if (!from) arc.gunOwner = engine::LocalPlayer();
    if (from) UnitPosition(from, arc.a);
    UnitPosition(to, arc.b);
    arc.born = now;
    arc.until = now + seconds;
    static std::uint32_t seeds = 0x2545F491u;
    seeds = seeds * 1664525u + 1013904223u;
    arc.seed = seeds;
    g_arcs.push_back(arc);
}

// ---- Held still (2026-11-24) ---------------------------------------------------------------------------------
// A unit held in its pose: its body's motion layers (0..2) at speed 0 until `until`, each put back to what it had
// after (the game sets a layer's speed when it starts a motion, so it is written every tick). The game's own freeze
// does the same (cEm10ActDmgIce's update 0x00C0F8C0 sets layer 0's speed to 0 for its hold, back to 1 after). The
// mod holds an enemy with no ice reaction of its own through a Cryo freeze (FreezeEnemy), and every enemy through a
// transformation's scene.
struct HeldUnit {
    double until = 0.0;
    std::array<float, 3> speeds{1.0f, 1.0f, 1.0f};  // each layer's before (the game's)
    bool saved = false;
    std::string why;
};
std::map<std::uintptr_t, HeldUnit> g_held;
int g_heldGeneration = -1;
constexpr int kHeldLayers = 3;

void HoldStill(std::uintptr_t unit, double until, const char* why) {
    if (!unit) return;
    HeldUnit& h = g_held[unit];
    h.until = std::max(h.until, until);
    h.why = why;
}

void ReleaseHeld(std::uintptr_t unit, const HeldUnit& h) {
    for (int n = 0; n < kHeldLayers; ++n) {
        const std::uintptr_t at = unit + re5::off::kMotionLayer0Speed + static_cast<std::size_t>(n) * re5::off::kMotionLayerStride;
        if (ReadOr<float>(at, -1.0f) == 0.0f) SafeStore<float>(at, h.saved ? h.speeds[static_cast<std::size_t>(n)] : 1.0f);
    }
}

// Each tick: the held ones kept still; one whose time is up, or dead, let go; one gone forgotten (nothing written).
void DriveHeld(double now) {
    if (g_heldGeneration != g->matchGeneration || !g->match.inMatch) {
        g_heldGeneration = g->matchGeneration;
        g_held.clear();
        return;
    }
    if (g_held.empty()) return;
    std::map<std::uintptr_t, int> hp;
    for (const engine::EnemyState& e : engine::ReadEnemyStates()) hp[e.object] = e.hp;
    static int logged = 0;
    for (auto it = g_held.begin(); it != g_held.end();) {
        const auto found = hp.find(it->first);
        if (found == hp.end()) {
            it = g_held.erase(it);
            continue;
        }
        HeldUnit& h = it->second;
        if (now >= h.until || found->second <= 0) {
            ReleaseHeld(it->first, h);
            it = g_held.erase(it);
            continue;
        }
        const int layers = std::min<int>(kHeldLayers, static_cast<int>(ReadOr<std::uint32_t>(it->first + re5::off::kMotionLayerCount, 0)));
        if (!h.saved) {
            for (int n = 0; n < layers; ++n) {
                const float v = ReadOr<float>(it->first + re5::off::kMotionLayer0Speed + static_cast<std::size_t>(n) * re5::off::kMotionLayerStride, 1.0f);
                h.speeds[static_cast<std::size_t>(n)] = v > 0.0f && v < 10.0f ? v : 1.0f;
            }
            h.saved = true;
            if (logged++ < 16) {
                RM_LOGI("held: %s %08X still (%s) for %.1f s, %d layers", engine::ClassName(it->first).c_str(), static_cast<unsigned>(it->first),
                        h.why.c_str(), h.until - now, layers);
            }
        }
        for (int n = 0; n < layers; ++n) {
            SafeStore<float>(it->first + re5::off::kMotionLayer0Speed + static_cast<std::size_t>(n) * re5::off::kMotionLayerStride, 0.0f);
        }
        ++it;
    }
}

// A Cryo freeze (the user, 2026-11-24: "cryo flame doesn't freeze anymore"): the game's own on the Majini that have
// it (their ice reaction: the pose held, the ice texture); any other enemy that can react (the big Majini, the
// chainsaw men, the dogs, ...: no ice reaction of their own, so they only took its colour and walked on) is held
// still by the mod for the freeze. Never a boss. True when it froze.
bool FreezeEnemy(std::uintptr_t enemy, double seconds, double now) {
    if (!enemy || enemy == g->boss.unit || seconds <= 0.0) return false;
    g_elementStatus[enemy].frozenUntil = now + seconds;
    if (React(enemy, Reaction::Ice, now, true)) return true;
    const ClassReactions* cr = ReactionsOf(enemy);
    if ((cr == nullptr || cr->id[static_cast<std::size_t>(Reaction::Ice)] < 0) && CanReact(enemy)) {
        HoldStill(enemy, now + seconds, "frozen, no ice of its own");
        return true;
    }
    return false;
}

void ApplyProc(const QueuedProc& q, double now) {
    const rm::WeaponProc& p = q.proc;
    const std::string kind(rm::ProcKindName(p.kind));
    int reached = 0;
    bool reacted = false;
    const char* note = "";
    const auto alive = [](std::uintptr_t u) {
        const auto hp = engine::ReadHp(u);
        return hp && hp->hp > 0;
    };
    switch (p.kind) {
        case rm::ProcKind::Burn:
            if (!alive(q.enemy)) {
                note = ", the target already dead";
                break;
            }
            reacted = Ignite(q.enemy, p.dps, p.seconds, now);
            PlayLook(p, q.enemy, now);
            reached = 1;
            break;
        case rm::ProcKind::Poison: {
            if (!alive(q.enemy)) {
                note = ", the target already dead";
                break;
            }
            reacted = PoisonEnemy(q.enemy, p.dps, p.seconds, now, p.cloud_dps_fraction, p.cloud_radius);
            PlayLook(p, q.enemy, now);
            reached = 1;
            break;
        }
        case rm::ProcKind::Freeze: {
            if (!alive(q.enemy) || q.enemy == g->boss.unit) {
                note = ", the target already dead";
                break;
            }
            reacted = FreezeEnemy(q.enemy, p.seconds, now);
            PlayLook(p, q.enemy, now);
            reached = 1;
            break;
        }
        case rm::ProcKind::FreezeAround: {
            // A Cryo gun's kill: each enemy around freezes by its own roll (never a boss).
            static std::mt19937 freezeRng{std::random_device{}()};
            std::uniform_real_distribution<double> roll(0.0, 1.0);
            for (const auto& [enemy, d] : EnemiesNear(q.at, static_cast<float>(p.radius), q.enemy)) {
                (void)d;
                if (enemy == g->boss.unit || !alive(enemy) || roll(freezeRng) >= p.chance) continue;
                FreezeEnemy(enemy, p.seconds, now);
                PlayLook(p, enemy, now);
                ++reached;
            }
            break;
        }
        case rm::ProcKind::Shock:
        case rm::ProcKind::Arc: {
            if (p.kind == rm::ProcKind::Shock && alive(q.enemy)) {
                reacted = React(q.enemy, Reaction::Flash, now);
                PlayLook(p, q.enemy, now);
            }
            int left = p.targets > 0 ? p.targets : 99;
            std::uintptr_t jumpFrom = q.enemy;
            for (const auto& [enemy, d] : EnemiesNear(q.at, static_cast<float>(p.radius), q.enemy)) {
                (void)d;
                if (left-- <= 0) break;
                PlayLook(p, enemy, now);  // the jump to it
                AddArc(jumpFrom, enemy, now, 0.35);
                if (p.kind == rm::ProcKind::Arc) jumpFrom = enemy;  // a chain: each jump from the last
                if (ElementDamage(enemy, p.damage, now, Reaction::Flyoff)) {
                    ++reached;
                    if (alive(enemy)) React(enemy, Reaction::Flash, now);
                }
            }
            break;
        }
        case rm::ProcKind::IgniteAround:
            if (alive(q.enemy)) {
                reacted = Ignite(q.enemy, p.dps, p.seconds, now);
                PlayLook(p, q.enemy, now);
            }
            for (const auto& [enemy, d] : EnemiesNear(q.at, static_cast<float>(p.radius), q.enemy)) {
                (void)d;
                Ignite(enemy, p.dps, p.seconds, now);
                PlayLook(p, enemy, now);
                ++reached;
            }
            break;
        case rm::ProcKind::PoisonCloud: {
            // Plague: the cloud of a poisoned enemy that died poisons those around it (no cloud of theirs).
            // It looks like the incendiary grenade's fire in green, on the dead one (rm::fx::kMiasmaSource).
            const std::string miasma = rm::fx::FlameEffectPath(rm::fx::kMiasmaCode, 0);
            const bool shown = engine::EffectInMemory(miasma.c_str()) && engine::PlayEffect(miasma.c_str(), q.enemy);
            static int miasmaLogs = 0;
            if (miasmaLogs++ < 3) RM_LOGI("elements: Plague's cloud on %08X: %s", static_cast<unsigned>(q.enemy), shown ? miasma.c_str() : "its old look");
            for (const auto& [enemy, d] : EnemiesNear(q.at, static_cast<float>(p.radius), q.enemy)) {
                (void)d;
                PoisonEnemy(enemy, p.dps, p.seconds, now);
                if (!shown) PlayLook(p, enemy, now);
                ++reached;
            }
            break;
        }
        case rm::ProcKind::Execute: {
            const auto hp = engine::ReadHp(q.enemy);
            if (!hp || hp->hp <= 0 || q.enemy == g->boss.unit) {
                note = ", the target already dead";
                break;
            }
            reacted = React(q.enemy, Reaction::HeadBurst, now, true);  // its head bursts: it dies by it
            g_specialVictims[q.enemy] = now;
            director::Damage(q.enemy, hp->hp);
            reached = 1;
            break;
        }
        case rm::ProcKind::Explode:
        case rm::ProcKind::Shatter: {
            // The victim's head bursts (an explosion); everyone around takes the blast and is thrown.
            if (p.kind == rm::ProcKind::Explode) reacted = React(q.enemy, Reaction::HeadBurst, now, true, true);
            PlayLook(p, q.enemy, now);
            for (const auto& [enemy, d] : EnemiesNear(q.at, static_cast<float>(p.radius), q.enemy)) {
                (void)d;
                const Reaction thrown = p.kind == rm::ProcKind::Explode ? Reaction::Flyoff : Reaction::Yoroke;
                if (ElementDamage(enemy, p.damage, now, Reaction::Flyoff)) {
                    ++reached;
                    if (alive(enemy)) {
                        // Absolute Zero (an evolved Cryo's shatter): those it hits freeze.
                        if (p.freeze_seconds > 0.0) {
                            FreezeEnemy(enemy, p.freeze_seconds, now);
                        } else {
                            React(enemy, thrown, now, true);
                        }
                    } else if (p.kind == rm::ProcKind::Explode && p.chain > 0) {
                        // Chain Reaction (evolved Explosive): one the blast killed blows up too, next tick.
                        QueuedProc next;
                        next.enemy = enemy;
                        UnitPosition(enemy, next.at);
                        next.proc = p;
                        next.proc.chain = p.chain - 1;
                        next.proc.source = p.source + " (chain)";
                        g_queuedProcs.push_back(std::move(next));
                    }
                }
            }
            break;
        }
        case rm::ProcKind::Overkill: {
            const auto closest = EnemiesNear(q.at, static_cast<float>(p.radius), q.enemy);
            if (!closest.empty() && ElementDamage(closest.front().first, p.damage, now, Reaction::Flyoff)) reached = 1;
            break;
        }
        case rm::ProcKind::Refill: {
            const std::uintptr_t slot = EquippedGunSlot();
            const int max = slot ? ReadOr<std::int32_t>(slot + re5::off::kSlotMax, 0) : 0;
            if (slot && max > 0 && SafeStore<std::int32_t>(slot + re5::off::kSlotCount, max)) reached = 1;
            break;
        }
    }
    if (g_procLogged[kind]++ < 12) {
        RM_LOGI("elements: %s (%s) on %s %08X: %.0f damage, %.0f per second for %.1f s, %.0f range, %d reached%s%s", kind.c_str(),
                p.source.c_str(), engine::ClassName(q.enemy).c_str(), static_cast<unsigned>(q.enemy), p.damage, p.dps, p.seconds,
                p.radius, reached, reacted ? ", its own reaction" : "", note);
    }
}

// A Plague-poisoned enemy died (however): its cloud poisons those around it, once.
void PlagueOnDeath(std::uintptr_t enemy, int maxHp, double now) {
    const auto it = g_elementStatus.find(enemy);
    if (it == g_elementStatus.end()) return;
    ElementStatus& st = it->second;
    if (st.clouded || st.cloudFraction <= 0.0 || st.cloudRadius <= 0.0 || (now >= st.poisonUntil + 0.5 && st.stacks <= 0)) return;
    st.clouded = true;
    QueuedProc q;
    q.enemy = enemy;
    UnitPosition(enemy, q.at);
    q.proc.kind = rm::ProcKind::PoisonCloud;
    q.proc.source = "plague";
    q.proc.element = "toxic";
    q.proc.evolved = true;
    q.proc.dps = st.cloudFraction * std::max(1, maxHp);
    q.proc.seconds = std::max(1.0, st.cloudSeconds);
    q.proc.radius = st.cloudRadius;
    g_queuedProcs.push_back(std::move(q));
}

// The flamethrower's elements (the user, 2026-11-11: "electricity has to look more like a ray that
// jumps from enemies, cryo ... after hitting the same enemy for a while it should freeze"). Its
// stream passes no hit to the mod (only its last point does: engine map "The flamethrower"), so
// while it fires (its fuel going down) every enemy in its flame takes its elements here: Shock arcs
// from the nearest one every stream_seconds to those around it, Cryo chills each one and freezes it
// after stream_seconds in the flame, Toxic poisons them, Incendiary sets them burning (Inferno
// spreads it). The flame: enemies within kFlameReach ahead of the player and kFlameHalfAngle of his
// facing, at about his height. The amounts scale from kStreamHitDamage, a hit's worth.
// The flame's damage is the mod's, whatever its look (the user, 2026-11-22: "flamethrower issue, at
// least with electric upgrade it deals no damage ... mini-bosses get NO damage from it whatsoever ...
// also bosses. which makes for a horrible experience"): with an element's look in place of the flame
// (settings flame_streams, SetFlameStream) the game's flame and its hits are gone, and the game's own
// flame passes almost none (its burn is no hit); its Majini kill was its on-fire reaction, which the
// burns of the mod start without the game's fire. So each one in the flame takes, every
// kStreamHitEvery, its share of the second here, scaled as a flamethrower hit (its level, affixes,
// perks): kStreamDps, its base damage, on everyone (the game's flame took a Majini, 1000, in about
// 3.5 s), the arena's boss through BossFlameDamage. Its burn and poison are worked out from it too.
// Shock's stuns it (the flash grenade's reaction) as the flame sets it flailing.
constexpr double kStreamDps = 300.0;
constexpr double kStreamHitEvery = 0.2;
std::string g_flameStreamPath;           // the look in place of the flame now ("" the flame)
std::string g_flameStreamCompanion;      // with it in place of the flame's second list (the mod's own effects)
bool g_flameStreamLoops = false;         // a recoloured flame: it keeps going by itself
rm::Element g_flameStreamElement = rm::Element::Incendiary;
// The stream's watch (per player: SeatTurn swaps it with the look above).
struct FlameStreamState {
    double nextLook = 0.0;
    int lastFuel = -1;
    double firingUntil = 0.0, lastTick = 0.0, nextArc = 0.0, nextStreamHit = 0.0, nextGunArc = 0.0;
    bool wasFiring = false;
    int firingLogs = 0;
    std::map<std::uintptr_t, std::pair<double, double>> chill;  // enemy -> seconds in the flame, last seen
};
FlameStreamState g_flameStreamState;

// The run's flamethrower's own element with a look in settings flame_streams that is in memory
// (its evolved one's first); looked at once a second, set for the local player's unit.
float FlameReachFactor();  // its reach over its level 1 reach (below, with the flame)

void UpdateFlameStreamLook(double now) {
    double& next = g_flameStreamState.nextLook;
    const int seat = g->run->ActiveSeat();
    if (now < next || g_flameUnit == 0 || !g->match.inMatch) {
        // The unit as it is now, every tick (a new match's flamethrower is another unit).
        SetFlameStream(seat, g_flameStreamPath.empty() || !g->match.inMatch ? 0 : g_flameUnit, g_flameStreamPath, g_flameStreamCompanion,
                       g_flameStreamLoops, g_flameStreamLoops ? g->settings.flameStreamScale * FlameReachFactor() : 1.0f);
        if (now < next) return;
    }
    next = now + 1.0;
    std::string path;
    rm::Element element = rm::Element::Incendiary;
    if (engine::Caps().flameStream && g->run->HasActiveRun() && g->match.inMatch && g_flameUnit != 0) {
        for (const rm::WeaponInstance& w : g->run->state().weapons) {
            if (w.base_id != "flamethrower") continue;
            for (const rm::Element e : w.elements) {
                const std::string key(rm::ElementName(e));
                auto it = w.element_evolved ? g->settings.flameStreams.find(key + "_evolved") : g->settings.flameStreams.end();
                if (it == g->settings.flameStreams.end()) it = g->settings.flameStreams.find(key);
                if (it == g->settings.flameStreams.end()) continue;
                for (const std::string& one : Alternatives(it->second)) {
                    if (!engine::EffectInMemory(one.c_str())) continue;
                    path = one;
                    break;
                }
                if (path.empty()) continue;
                element = e;
                break;
            }
            if (!path.empty()) break;
        }
    }
    // The mod's recoloured stream keeps going as the game's flame does; its recoloured second list
    // (as the game's flame with wp2104) only with settings flame_stream_companion.
    std::string companion;
    bool loops = false;
    for (const rm::fx::FlameLook& look : rm::fx::kFlameLooks) {
        if (!look.stream || path != rm::fx::FlameEffectPath(look.code, 0)) continue;
        loops = true;
        const std::string second = rm::fx::FlameEffectPath(look.code, 4);
        if (g->settings.flameStreamCompanion && engine::EffectInMemory(second.c_str())) companion = second;
    }
    if (path != g_flameStreamPath) {
        if (path.empty()) {
            RM_LOGI("flamethrower: player %d's: its flame again", seat + 1);
        } else {
            RM_LOGI("flamethrower: player %d's fires %s (%s) in place of its flame", seat + 1, path.c_str(), rm::ElementName(element).data());
        }
    }
    g_flameStreamPath = path;
    g_flameStreamCompanion = companion;
    g_flameStreamLoops = loops;
    g_flameStreamElement = element;
    SetFlameStream(seat, path.empty() ? 0 : g_flameUnit, path, companion, loops,
                   loops ? g->settings.flameStreamScale * FlameReachFactor() : 1.0f);
}

// A flamethrower hit's multiplier on `enemy` (the core's, as for the game's own flame hits).
double StreamMultiplier(std::uintptr_t enemy, double now) {
    rm::HitContext ctx;
    ctx.now = now;
    ctx.weapon_id = std::string("flamethrower");
    ctx.is_melee = false;
    ctx.base_damage = kStreamDps * kStreamHitEvery;
    if (const auto hp = engine::ReadHp(enemy)) {
        ctx.target_hp = hp->hp;
        ctx.target_hp_max = hp->max;
    }
    if (const auto me = engine::ReadHp(engine::LocalPlayer()); me && me->max > 0) {  // the player whose flame it is
        ctx.player_hp = me->hp;
        ctx.player_hp_max = me->max;
    }
    ctx.target_frozen = StatusActive(enemy, now, &ElementStatus::frozenUntil);
    ctx.target_poisoned = PoisonedNow(enemy, now);
    return g->run->ComputeOutgoingMultiplier(ctx).multiplier;  // its procs: the stream's elements below
}

// A second of the flame, before its multiplier: its base damage, the same on everyone (the user,
// 2026-11-22: "I was talking with base damage and you added % health damage, I don't like that").
double StreamDpsOf(std::uintptr_t enemy) {
    (void)enemy;
    return kStreamDps;
}

// The flame on the arena's boss (ElementDamage leaves bosses out): through the game's SubHp, where
// the hooks keep a boss with a phase left at 1 (DetectEnemyDeaths puts him down there), Uroboros
// Wesker at his body share (boss tuning body_damage, as his gunfire); nothing while he is down.
bool BossFlameDamage(std::uintptr_t boss, double amount, double now) {
    if (boss == 0 || boss != g->boss.unit || g->boss.dead || BossIsDown(boss)) return false;
    const auto hp = engine::ReadHp(boss);
    if (!hp || hp->hp <= 0) return false;
    const rm::MapDef* map = CurrentMap();
    if (map && map->boss && map->boss->unit_class == "uEm82") amount *= map->boss->Tuning("body_damage", 1.0);
    const int dmg = std::max(1, static_cast<int>(std::lround(amount)));
    const bool done = director::Damage(boss, dmg);
    if (done) PanelHit(std::min(dmg, hp->hp), false, now);
    return done;
}

// Uroboros Aheri (uEm42): the flame on her is her own hits (engine::EnemyMayHurt, her hit check: the
// user, 2026-11-22, "excella (uroboros aheri) doesn't get damaged by flamethrower so you can't get the
// smaller things to explode and neither does the main core receive any damage"). A core in the flame
// takes a core hit (region (core + 1) * 0x3C): its health goes down and it breaks as to gunfire; while
// her main core is out (+0x18DC bit 2) those hits are the main core's; her body in the flame a body hit
// (region 0), which takes her health (BossFlameDamage). The game's own flame is off while an element's
// look is in its place (Wp21FireDetour: no flame hits), and her cores are no enemies of the list.
constexpr float kAheriPartHeight = 600.0f;  // her cores stand on her mass, above or below the deck
constexpr int kAheriBones = 128;

std::uintptr_t AheriBoss() {
    const std::uintptr_t boss = g->boss.unit;
    if (!boss || g->boss.dead || BossIsDown(boss) || engine::ClassName(boss) != "uEm42") return 0;
    return boss;
}

void AheriFlameHit(std::uintptr_t boss, int region, double amount, double now) {
    const int dmg = std::max(1, static_cast<int>(std::lround(amount)));
    const auto answer = engine::EnemyMayHurt(boss, region, dmg);
    const bool mainCore = (ReadOr<std::uint8_t>(boss + 0x18DC, 0) & 4) != 0;
    if (region < 0x3C) {
        if (answer && *answer != 0) BossFlameDamage(boss, amount, now);
    } else {
        PanelHit(dmg, false, now);  // the panel's DAMAGE counts a core's
    }
    static std::map<int, int> logged;
    if (logged.size() > 16) logged.clear();
    int& n = logged[region / 0x3C + (mainCore ? 8 : 0)];
    if (n++ % 25 == 0) {
        const int core = region / 0x3C - 1;
        char part[96];
        if (region < 0x3C) {
            std::snprintf(part, sizeof(part), "body (health %d)", engine::ReadHp(boss) ? engine::ReadHp(boss)->hp : -1);
        } else if (mainCore) {
            std::snprintf(part, sizeof(part), "main core (%d of 2000)", ReadOr<std::int32_t>(boss + 0x2154, 0));
        } else {
            std::snprintf(part, sizeof(part), "core %d (health %d of %d)", core, ReadOr<std::int16_t>(boss + 0x1FC4 + core * 8, 0),
                          ReadOr<std::int16_t>(boss + 0x1FC6 + core * 8, 0));
        }
        RM_LOGI("flamethrower: Aheri's %s takes %d (%s; flags %08X; %d such hits)", part, dmg,
                !answer ? "her check faulted" : *answer ? "it hurts" : "no health", ReadOr<std::uint32_t>(boss + 0x1E2C, 0), n);
    }
}

constexpr int kBigBones = 48;           // a big one's bones the flame is tested against
constexpr int kBigEnemyHp = 6000;       // big: the boss, and one of this much health or more
constexpr float kFlameReach = 500.0f;             // 5 m at level 1; per_level reach_m more a level
float FlameReach() { return kFlameReach + static_cast<float>(FlamethrowerPerks().reach_m * 100.0 * (FlamethrowerLevel() - 1)); }
float FlameReachFactor() { return FlameReach() / kFlameReach; }
constexpr float kFlameCosHalfAngle = 0.866f;      // 30 degrees either side
constexpr float kFlameHeight = 250.0f;
constexpr double kStreamHitDamage = 120.0;

void DriveFlameStream(double now) {
    FlameStreamState& st = g_flameStreamState;  // this player's (SeatTurn)
    const int seat = g->run->ActiveSeat();
    int& lastFuel = st.lastFuel;
    double& firingUntil = st.firingUntil;
    double& lastTick = st.lastTick;
    double& nextStreamHit = st.nextStreamHit;
    double& nextArc = st.nextArc;
    bool& wasFiring = st.wasFiring;
    int& firingLogs = st.firingLogs;
    auto& chill = st.chill;
    const double dt = std::clamp(now - lastTick, 0.0, 0.25);
    lastTick = now;
    const auto player = engine::LocalPlayer();
    const std::uintptr_t slot = player && g->match.inMatch && g->run->phase() == rm::Phase::ArenaActive ? EquippedGunSlot() : 0;
    const bool lookInPlace = !g_flameStreamPath.empty();
    if (!slot || ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0) != kItemFlamethrower) {
        lastFuel = -1;
        chill.clear();
        if (wasFiring) KeepFlameStreamLook(seat, false);
        wasFiring = false;
        return;
    }
    const int fuel = ReadOr<std::int32_t>(slot + re5::off::kSlotCount, 0);
    if (lastFuel >= 0 && fuel < lastFuel) firingUntil = now + 0.35;
    lastFuel = fuel;
    // Its fire with the look in place of the flame (the fuel may not go down without the flame).
    const unsigned long fired = lookInPlace ? FlameStreamFiredAt(seat) : 0;
    if (fired != 0 && GetTickCount() - fired < 350) firingUntil = std::max(firingUntil, now + 0.05);
    const bool firing = now < firingUntil;
    if (firing != wasFiring) {
        if (firingLogs < 8) {
            ++firingLogs;
            RM_LOGI("flamethrower: %s (fuel %d%s)", firing ? "firing" : "stopped", fuel, lookInPlace ? ", the element's look" : "");
        }
        wasFiring = firing;
    }
    if (lookInPlace) KeepFlameStreamLook(seat, firing);
    if (!firing) return;
    const auto elements = g->run->ElementsOf("flamethrower");  // none: the flame's damage below all the same
    float fx = 0.0f, fz = 0.0f;
    if (!PlayerFacing(player, fx, fz)) return;
    float at[3];
    UnitPosition(player, at);
    std::vector<std::pair<std::uintptr_t, float>> inFlame;
    const float reach = FlameReach();
    const auto inConeAt = [&](const float p[3], float& dist, float height) {
        const float dx = p[0] - at[0], dz = p[2] - at[2];
        const float d = std::sqrt(dx * dx + dz * dz);
        if (d < 1.0f || d > reach || std::fabs(p[1] - at[1]) > height) return false;
        if ((dx * fx + dz * fz) / d < kFlameCosHalfAngle) return false;
        dist = d;
        return true;
    };
    const auto inCone = [&](const float p[3], float& dist) { return inConeAt(p, dist, kFlameHeight); };
    const std::uintptr_t aheri = AheriBoss();
    // Her cores in the flame (by their position or one of their first joints).
    std::vector<int> aheriCores;
    for (int i = 0; aheri && i < 4; ++i) {
        const auto core = ReadOr<std::uintptr_t>(aheri + 0x2104 + i * 4, 0);
        if (!core || engine::ClassName(core) != "uEm42Core") continue;
        float p[3], d = 0.0f;
        UnitPosition(core, p);
        bool hit = inConeAt(p, d, kAheriPartHeight);
        for (int bone = 0; !hit && bone < 16; ++bone) {
            float b[3];
            hit = engine::JointPosition(core, bone, b) && inConeAt(b, d, kAheriPartHeight);
        }
        if (hit) aheriCores.push_back(i);
    }
    for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
        if (e.hp <= 0 || (e.object == g->boss.unit && g->boss.dead)) continue;
        float p[3];
        UnitPosition(e.object, p);
        float d = 0.0f;
        bool hit = inCone(p, d);
        // A big one by its bones (the user, 2026-11-22: "U-8 Takes no flamethrower damage, not him, not
        // the legs": its origin is 4 to 5 m below the player and 7 to 25 m off while its legs are in
        // the flame): any of its first kBigBones in the flame counts, the nearest one its distance.
        if (!hit && (e.object == g->boss.unit || e.max >= kBigEnemyHp)) {
            const int bones = e.object == aheri ? kAheriBones : kBigBones;
            for (int bone = 0; bone < bones; ++bone) {
                float b[3], bd = 0.0f;
                if (!engine::JointPosition(e.object, bone, b) || !inCone(b, bd)) continue;
                if (!hit || bd < d) d = bd;
                hit = true;
            }
        }
        if (hit) inFlame.emplace_back(e.object, d);
    }
    std::sort(inFlame.begin(), inFlame.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    for (auto it = chill.begin(); it != chill.end();) {  // out of the flame a second: the chill is gone
        it = now - it->second.second > 1.0 ? chill.erase(it) : std::next(it);
    }
    if (inFlame.empty() && aheriCores.empty()) return;
    if (inFlame.empty()) {
        // Only her cores: their hits, no element's status (they are no enemies of their own).
        if (now >= nextStreamHit) {
            nextStreamHit = now + kStreamHitEvery;
            const double amount = StreamDpsOf(aheri) * kStreamHitEvery * StreamMultiplier(aheri, now);
            const bool mainCore = (ReadOr<std::uint8_t>(aheri + 0x18DC, 0) & 4) != 0;
            if (mainCore) {
                AheriFlameHit(aheri, 0x3C, amount, now);
            } else {
                for (const int i : aheriCores) AheriFlameHit(aheri, (i + 1) * 0x3C, amount, now);
            }
        }
        return;
    }
    // A Shock flamethrower: lightning from the gun to the nearest one in its flame, again and again.
    double& nextGunArc = st.nextGunArc;
    if (lookInPlace && g_flameStreamElement == rm::Element::Shock && now >= nextGunArc) {
        nextGunArc = now + 0.12;
        AddArc(0, inFlame.front().first, now, 0.16);
    }
    if (now >= nextStreamHit) {
        nextStreamHit = now + kStreamHitEvery;
        for (const auto& [enemy, dist] : inFlame) {
            (void)dist;
            const double amount = StreamDpsOf(enemy) * kStreamHitEvery * StreamMultiplier(enemy, now);
            if (enemy == g->boss.unit && enemy == aheri) {
                // Her body, her cores (or her main core while it is out: once a hit).
                AheriFlameHit(enemy, 0, amount, now);
                if ((ReadOr<std::uint8_t>(enemy + 0x18DC, 0) & 4) != 0) {
                    AheriFlameHit(enemy, 0x3C, amount, now);
                } else {
                    for (const int i : aheriCores) AheriFlameHit(enemy, (i + 1) * 0x3C, amount, now);
                }
                continue;
            }
            if (enemy == g->boss.unit) {
                BossFlameDamage(enemy, amount, now);
                continue;
            }
            const auto before = engine::ReadHp(enemy);
            ElementDamage(enemy, amount, now, lookInPlace ? Reaction::Flyoff : Reaction::Fire);
            const auto hp = engine::ReadHp(enemy);
            {
                // The first flame hit on each kind of enemy a match, to tell what it takes.
                static int generation = -1;
                static std::set<std::string> told;
                if (generation != g->matchGeneration) {
                    generation = g->matchGeneration;
                    told.clear();
                }
                const std::string cls = engine::ClassName(enemy);
                if (told.size() < 24 && told.insert(cls).second) {
                    RM_LOGI("flamethrower: %s in the flame, health %d -> %d of %d", cls.c_str(), before ? before->hp : -1, hp ? hp->hp : -1,
                            hp ? hp->max : -1);
                }
            }
            if (lookInPlace && g_flameStreamElement == rm::Element::Shock && hp && hp->hp > 0) React(enemy, Reaction::Flash, now);
        }
    }
    for (const auto& [el, evolved] : elements) {
        const rm::ElementDef* d = g->content->FindElement(el, evolved);
        if (d == nullptr) continue;
        rm::WeaponProc look;
        look.element = std::string(rm::ElementName(el));
        look.evolved = evolved;
        switch (el) {
            case rm::Element::Incendiary:
                look.kind = d->spread_radius > 0.0 ? rm::ProcKind::IgniteAround : rm::ProcKind::Burn;
                for (const auto& [enemy, dist] : inFlame) {
                    (void)dist;
                    // The flame's own burn: fast, until a total, of its damage a second here.
                    const double flameDps = StreamDpsOf(enemy) * StreamMultiplier(enemy, now);
                    const auto burn = [&](std::uintptr_t who) {
                        if (d->stream_dps_fraction > 0.0 && d->stream_total_fraction > 0.0) {
                            FlameBurn(who, flameDps * d->stream_dps_fraction, flameDps * d->stream_total_fraction, now);
                        } else {
                            Ignite(who, kStreamHitDamage * d->dps_fraction, d->seconds, now);
                        }
                    };
                    burn(enemy);
                    PlayLook(look, enemy, now);
                    if (d->spread_radius <= 0.0) continue;
                    float p[3];
                    UnitPosition(enemy, p);
                    for (const auto& [other, od] : EnemiesNear(p, static_cast<float>(d->spread_radius), enemy)) {
                        (void)od;
                        burn(other);
                    }
                }
                break;
            case rm::Element::Toxic:
                look.kind = rm::ProcKind::Poison;
                for (const auto& [enemy, dist] : inFlame) {
                    (void)dist;
                    // The flame's own poison: a slow stack a second that never ends.
                    if (d->stream_dps_fraction > 0.0 && d->stream_stack_seconds > 0.0) {
                        const double flameDps = StreamDpsOf(enemy) * StreamMultiplier(enemy, now);
                        PoisonStack(enemy, flameDps * d->stream_dps_fraction, d->stream_stack_seconds, d->stream_max_stacks, now,
                                    d->cloud_dps_fraction, d->radius, d->seconds);
                    } else {
                        PoisonEnemy(enemy, kStreamHitDamage * d->dps_fraction, d->seconds, now, d->cloud_dps_fraction, d->radius);
                    }
                    PlayLook(look, enemy, now);
                }
                break;
            case rm::Element::Cryo:
                for (const auto& [enemy, dist] : inFlame) {
                    (void)dist;
                    auto& [seconds, seen] = chill[enemy];
                    seconds += dt;
                    seen = now;
                    if (d->stream_seconds <= 0.0 || seconds < d->stream_seconds || FrozenNow(enemy, now)) continue;
                    seconds = 0.0;
                    QueuedProc q;
                    q.enemy = enemy;
                    UnitPosition(enemy, q.at);
                    q.proc.kind = rm::ProcKind::Freeze;
                    q.proc.source = d->name + " (flamethrower)";
                    q.proc.element = look.element;
                    q.proc.evolved = evolved;
                    q.proc.seconds = d->seconds;
                    g_queuedProcs.push_back(std::move(q));
                }
                break;
            case rm::Element::Shock:
                if (d->stream_seconds <= 0.0 || now < nextArc) break;
                nextArc = now + d->stream_seconds;
                {
                    QueuedProc q;
                    q.enemy = inFlame.front().first;
                    UnitPosition(q.enemy, q.at);
                    q.proc.kind = rm::ProcKind::Shock;
                    q.proc.source = d->name + " (flamethrower)";
                    q.proc.element = look.element;
                    q.proc.evolved = evolved;
                    q.proc.damage = kStreamHitDamage * d->damage_fraction;
                    q.proc.radius = d->radius;
                    q.proc.targets = d->targets;
                    g_queuedProcs.push_back(std::move(q));
                }
                break;
            case rm::Element::Explosive:
                break;  // its kills blow up as any gun's (the kill's procs)
        }
    }
}

// The effect gallery (settings effect_gallery, or Numpad * in an arena; 2026-11-11, the user: "how to
// turn on that ... do whatever you can to make them be color coded"): every kGalleryStep the next
// effect list in memory (the resource manager's table: engine::LoadedEffectLists) plays on the
// nearest enemy (else on the player), its name in the HUD's top line and the log. Numpad + and -
// step at once, Numpad 0 holds the one shown (it plays again), and Numpad 1 to 5 make it the look
// of an element: Incendiary, Shock, Cryo, Toxic, Explosive (its procs' looks; for Shock, Cryo and
// Toxic also the flamethrower's stream in place of its flame), at once and kept in
// <data>\\element_looks.json for every later game. The effects carry their own colours (an effect
// unit has none to set: uEffectVFR's properties are its coordinates and time rates, and the two
// words a start passes are masks of its parts), so a colour is picked by picking an effect.
constexpr double kGalleryStep = 3.0;
constexpr int kKeyNumpadMultiply = 0x37, kKeyNumpadMinus = 0x4A, kKeyNumpadPlus = 0x4E, kKeyNumpad0 = 0x52;
struct GalleryPick {
    int key;
    const char* element;  // rm::ElementName
    const char* label;
    std::vector<std::string> kinds;
    bool stream;  // also the flamethrower's stream
};
const std::vector<GalleryPick>& GalleryPicks() {
    static const std::vector<GalleryPick> picks = {
        {0x4F, "incendiary", "FIRE", {"burn", "ignite_around"}, false},
        {0x50, "shock", "SHOCK", {"shock", "arc"}, true},
        {0x51, "cryo", "CRYO", {"freeze", "shatter"}, true},
        {0x4B, "toxic", "TOXIC", {"poison", "poison_cloud"}, true},
        {0x4C, "explosive", "EXPLOSIVE", {"explode"}, false},
    };
    return picks;
}

// An effect's name for the HUD line (the game font has no underscore).
std::string GalleryName(const std::string& path) {
    std::string name = Upper(path.substr(path.rfind('\\') + 1));
    std::replace(name.begin(), name.end(), '_', '-');
    return name;
}

// A key's press (down now, not at the last call).
bool KeyPressed(int scancode) {
    static std::map<int, bool> was;
    const bool down = RawKeyDown(scancode);
    bool& before = was[scancode];
    const bool pressed = down && !before;
    before = down;
    return pressed;
}

void DriveEffectGallery(double now) {
    static std::vector<std::string> lists;
    static std::size_t index = 0;
    static double at = 0.0, listedAt = -100.0;
    static std::string shown;
    static bool on = false, started = false, held = false;
    if (!started) {
        started = true;
        on = g->settings.effectGallery;
    }
    const bool inArena = engine::Caps().effects && g->match.inMatch && g->run->phase() == rm::Phase::ArenaActive;
    if (KeyPressed(kKeyNumpadMultiply) && inArena) {
        on = !on;
        g->notice = on ? "EFFECT GALLERY ON" : "EFFECT GALLERY OFF";
        g->noticeUntil = now + 2.0;
        RM_LOGI("effect gallery: %s (Numpad *)", on ? "on" : "off");
        at = now + 1.0;
    }
    const bool step = KeyPressed(kKeyNumpadPlus), back = KeyPressed(kKeyNumpadMinus), hold = KeyPressed(kKeyNumpad0);
    std::vector<const GalleryPick*> picked;
    for (const GalleryPick& p : GalleryPicks()) {
        if (KeyPressed(p.key)) picked.push_back(&p);
    }
    if (!on || !inArena) return;
    if (hold) {
        held = !held;
        g->notice = held ? "EFFECT HELD" : "EFFECT GALLERY GOES ON";
        g->noticeUntil = now + 1.5;
    }
    for (const GalleryPick* p : picked) {
        if (shown.empty()) break;
        for (const std::string& kind : p->kinds) g->settings.elementEffects[kind] = shown;
        if (p->stream) g->settings.flameStreams[p->element] = shown;
        const bool saved = SaveElementLook(g->paths, p->kinds, p->stream ? std::string(p->element) : std::string(), shown);
        g->notice = std::string(p->label) + " LOOK   " + GalleryName(shown) + (saved ? "   SAVED" : "   NOT SAVED");
        g->noticeUntil = now + 3.0;
        RM_LOGI("effect gallery: %s is the %s look%s (%s)", shown.c_str(), p->element, p->stream ? " and its flamethrower stream" : "",
                saved ? "kept in element_looks.json" : "element_looks.json could not be written; this game only");
        at = now + 3.0;
    }
    if (now - listedAt > 30.0) {
        listedAt = now;
        std::vector<std::string> fresh = engine::LoadedEffectLists();
        if (fresh != lists) {
            const auto it = std::find(fresh.begin(), fresh.end(), shown);
            index = it != fresh.end() ? static_cast<std::size_t>(it - fresh.begin()) + 1 : 0;
            lists = std::move(fresh);
            std::string names;
            for (const std::string& l : lists) names += " " + l.substr(l.rfind('\\') + 1);
            RM_LOGI("effect gallery: %zu effect lists in memory:%s", lists.size(), names.c_str());
        }
    }
    if (lists.empty()) return;
    if (back) {
        index = (index + lists.size() - (shown.empty() ? 1 : 2)) % lists.size();
        at = 0.0;
    }
    if (step) at = 0.0;
    if (now < at) return;
    at = now + kGalleryStep;
    const auto player = engine::LocalPlayer();
    if (!player) return;
    float p[3];
    UnitPosition(player, p);
    const auto nearby = EnemiesNear(p, 2000.0f, 0);
    const std::uintptr_t target = nearby.empty() ? player : nearby.front().first;
    if (held && !shown.empty()) {
        engine::PlayEffect(shown.c_str(), target);
        return;
    }
    for (std::size_t tries = 0; tries < lists.size(); ++tries) {
        const std::size_t i = index++ % lists.size();
        const std::string& path = lists[i];
        if (!engine::PlayEffect(path.c_str(), target)) continue;
        shown = path;
        g->notice = "EFFECT " + GalleryName(path) + "   " + std::to_string(i + 1) + " OF " + std::to_string(lists.size());
        g->noticeUntil = now + kGalleryStep;
        RM_LOGI("effect gallery: %s on %s (%zu of %zu)", path.c_str(), engine::ClassName(target).c_str(), i + 1, lists.size());
        return;
    }
    RM_LOGI("effect gallery: none of the %zu lists would start", lists.size());
}

// A burn's or a poison's tick: the boss's through his own path (BossFlameDamage: held at 1 while a phase
// is left, nothing while down), anyone else's as the mod's elemental damage.
void DotDamage(std::uintptr_t enemy, double amount, double now, Reaction onKill) {
    if (enemy != 0 && enemy == g->boss.unit) {
        BossFlameDamage(enemy, amount, now);
        return;
    }
    ElementDamage(enemy, amount, now, onKill);
}

// Each tick: the queued procs, then the burns and poisons (every kElementTick).
void DriveElements(double now) {
    if (!g->match.inMatch || g->run->phase() != rm::Phase::ArenaActive) {
        g_elementStatus.clear();
        g_queuedProcs.clear();
        g_procLogged.clear();
        return;
    }
    std::vector<QueuedProc> queued;
    queued.swap(g_queuedProcs);
    for (const QueuedProc& q : queued) ApplyProc(q, now);
    if (g_elementStatus.empty()) return;
    std::set<std::uintptr_t> living;
    for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
        if (e.hp > 0) living.insert(e.object);
    }
    for (auto it = g_elementStatus.begin(); it != g_elementStatus.end();) {
        ElementStatus& st = it->second;
        const bool burning = now < st.burnUntil, poisoned = now < st.poisonUntil, frozen = now < st.frozenUntil;
        const bool flame = st.flameBurnLeft > 0.0, stacked = st.stacks > 0;
        if (!living.count(it->first) || (!burning && !poisoned && !frozen && !flame && !stacked && now - st.reactedAt > kReactionCooldown)) {
            it = g_elementStatus.erase(it);
            continue;
        }
        if (flame && now >= st.nextFlameTick) {
            st.nextFlameTick = now + kFlameBurnTick;
            const double dealt = std::min(st.flameBurnLeft, st.flameBurnDps * kFlameBurnTick);
            st.flameBurnLeft = std::max(0.0, st.flameBurnLeft - dealt);
            if (st.flameBurnLeft <= 0.0) st.flameBurnDps = 0.0;
            st.owed += dealt;
            const double whole = std::floor(st.owed);
            if (whole >= 1.0) {
                st.owed -= whole;
                DotDamage(it->first, whole, now, Reaction::Fire);
            }
        }
        if (stacked && now >= st.nextStackTick) {
            st.nextStackTick = now + kStackTick;
            st.owed += st.stacks * st.stackDps * kStackTick;
            const double whole = std::floor(st.owed);
            if (whole >= 1.0) {
                st.owed -= whole;
                DotDamage(it->first, whole, now, Reaction::Acid);
            }
        }
        if ((burning || poisoned) && now >= st.nextTick) {
            st.nextTick = now + kElementTick;
            st.owed += ((burning ? st.burnDps : 0.0) + (poisoned ? st.poisonDps : 0.0)) * kElementTick;
            const double whole = std::floor(st.owed);
            if (whole >= 1.0) {
                st.owed -= whole;
                DotDamage(it->first, whole, now, burning ? Reaction::Fire : Reaction::Acid);
            }
        }
        ++it;
    }
}

// ---- The levels of the guns the game gives none (weapons.json per_level; the user, 2026-11-22) -------
// The core adds their crit chance and their supplies a kill; the rest is played here. A hit's are
// decided in the game's damage call (LevelPerksOnHit: its extra damage at once, the rest queued) and
// played on the next tick (DriveLevelHits); the magazines, the free rounds and the extra rockets are
// watched for each player every tick (DriveGunLevelPerks). Only the director's own units take them,
// the boss only their damage (no stagger, stun or push).
struct GunLevel {
    const rm::WeaponBaseDef* base = nullptr;
    int steps = 0;  // its levels above 1 in the run (the highest of the run's guns of that kind)
    [[nodiscard]] const rm::WeaponLevelPerks& perks() const {
        static const rm::WeaponLevelPerks none;
        return base != nullptr ? base->per_level : none;
    }
};
GunLevel RunGunLevel(const std::string& baseId) {
    GunLevel out;
    out.base = g->content->FindWeapon(baseId);
    for (const rm::WeaponInstance& w : g->run->state().weapons) {
        if (w.base_id == baseId) out.steps = std::max(out.steps, w.level - 1);
    }
    return out;
}

int MagazineBonus(std::uint32_t recordId) {
    const rm::WeaponBaseDef* w = WeaponForItem(recordId);
    if (w == nullptr || w->per_level.magazine <= 0 || !g->run->HasActiveRun()) return 0;
    return w->per_level.magazine * RunGunLevel(w->id).steps;
}

bool LevelChance(double pctPerLevel, int steps) {
    static std::mt19937 rng{std::random_device{}()};
    return pctPerLevel > 0.0 && steps > 0 && std::uniform_real_distribution<double>(0.0, 1.0)(rng) < pctPerLevel / 100.0 * steps;
}

constexpr double kRampGap = 0.6;            // the Gatling: a pause this long between hits starts its ramp again
constexpr double kBlastWindow = 0.25;       // a launcher's shot: the enemies its blast hits within this of the first
constexpr double kRocketHitWindow = 2.5;    // the rocket's blast lands after the launcher left the hands
constexpr int kRocketMinDamage = 1500;      // ...and only a hit this big is the rocket's (a pistol's is far less)
constexpr double kRocketBackAfter = 2.0;    // an extra rocket: this long after the last one is gone
constexpr double kHeadshotWindow = 0.4;     // a pistol's hit: its head reaction within this is a headshot
constexpr double kRodStunBase = 2.0;        // the stun rod's own stun, about (its levels add to it)
constexpr float kPierceReach = 800.0f;      // the bow: the one behind, up to 8 m behind the target...
constexpr float kPierceWidth = 90.0f;       // ...and within 0.9 m of the arrow's line

struct LevelSeatState {
    double gatlingSince = 0.0, gatlingLastHit = -100.0;
    double rocketHeldAt = -100.0;
    int bowHits = 0;
    int statusTurn = 0;
    // A launcher's shot (its blast hits each enemy in it on its own): the enemies hit, the biggest hit.
    bool blastOpen = false;
    double blastAt = 0.0, blastDamage = 0.0, blastRadius = 0.0, blastFraction = 0.0;
    std::string blastGun;
    std::vector<std::pair<std::uintptr_t, std::array<float, 3>>> blastVictims;
    // The equipped gun's magazine, tick by tick.
    std::uintptr_t magSlot = 0;
    std::uint32_t magItem = 0;
    int magCount = -1;
    // The rocket launcher's arena: rockets given (the restock's first), seen in this arena, gone since.
    int rocketGeneration = -1, rocketsGiven = 0;
    bool rocketSeen = false;
    double rocketGoneSince = -1.0, rocketNextCheck = 0.0;
};
std::array<LevelSeatState, 4> g_levelSeats;
LevelSeatState& LevelSeat() { return g_levelSeats[static_cast<std::size_t>(std::clamp(g_adapterSeat, 0, 3))]; }

enum class LevelHitKind { Stagger, Status, Pierce, ArrowBlast, StunChain };
struct LevelHit {
    LevelHitKind kind = LevelHitKind::Stagger;
    std::uintptr_t enemy = 0;
    float at[3] = {};
    float from[3] = {};  // the shooter (the bow's line)
    double damage = 0.0;
    double radius = 0.0;
    double seconds = 0.0;
    int count = 0;
    bool poison = false;
    std::string gun;
};
std::vector<LevelHit> g_levelHits;

struct HeadshotCheck {
    std::uintptr_t enemy = 0;
    std::uintptr_t slot = 0;       // the pistol's record
    std::uint32_t item = 0;        // and its item then
    int actionAtHit = -1;
    double until = 0.0;
    double chance = 0.0;
    std::string gun;
};
std::vector<HeadshotCheck> g_headshotChecks;

// The stun rod's stun (and its chain's): it lasts until `until` (its levels' stun_s), the flash
// grenade's stun started again whenever it is out of it before then.
struct RodStun {
    double hitAt = 0.0, until = 0.0;
    int firstAction = -1;      // its action on the first tick after the hit (the rod's own reaction)
    bool logged = false;
};
std::map<std::uintptr_t, RodStun> g_rodStuns;
std::map<std::string, int> g_levelLogged;  // log lines per perk this match

bool LevelLog(const std::string& what) { return g_levelLogged[what]++ < 10; }

// Stunned: by the rod (or its chain) until its time, or in a stun reaction of its own.
bool StunnedNow(std::uintptr_t enemy, double now) {
    if (const auto it = g_rodStuns.find(enemy); it != g_rodStuns.end() && now < it->second.until) return true;
    const std::string action = engine::CurrentActionName(enemy);
    for (const char* stun : {"Flash", "Elec", "Stun", "Shock", "Spark", "Paraly"}) {
        if (action.find(stun) != std::string::npos) return true;
    }
    return false;
}

// In the game's damage call: the hit's extra damage (the Gatling's ramp; a stunned target's, with a
// levelled stun rod in the run), and what plays on the next tick.
double LevelPerksOnHit(const OutgoingHit& hit, const rm::HitContext& ctx, double multiplier) {
    if (hit.enemy == 0 || !g->run->HasActiveRun() || g->run->phase() != rm::Phase::ArenaActive) return 1.0;
    const double now = ctx.now;
    LevelSeatState& seat = LevelSeat();
    const bool boss = hit.enemy == g->boss.unit;
    double mult = 1.0;
    {
        const GunLevel rod = RunGunLevel("stun_rod");
        if (rod.steps > 0 && rod.perks().stunned_damage_pct > 0.0 && !boss && StunnedNow(hit.enemy, now)) {
            mult *= 1.0 + rod.perks().stunned_damage_pct / 100.0 * rod.steps;
            if (LevelLog("stunned")) RM_LOGI("level perks: a stunned %s takes x%.2f", engine::ClassName(hit.enemy).c_str(), mult);
        }
    }
    if (!ctx.weapon_id) return mult;
    std::string gun = *ctx.weapon_id;
    const bool melee = ctx.is_melee.value_or(false);
    // The rocket's blast lands once the launcher is gone from the hands (it is thrown away when fired).
    if (gun != "rocket_launcher" && !melee && now - seat.rocketHeldAt < kRocketHitWindow && hit.damage >= kRocketMinDamage) {
        if (LevelLog("rocket_hit")) RM_LOGI("level perks: a %d hit %.1f s after the rocket launcher was held is the rocket's", hit.damage, now - seat.rocketHeldAt);
        gun = "rocket_launcher";
    }
    if (gun == "rocket_launcher" || gun == "grenade_launcher") {
        if (LevelLog("launcher_hit:" + gun)) {
            RM_LOGI("level perks: a %s hit on %s, %d damage (x%.2f)", gun.c_str(), engine::ClassName(hit.enemy).c_str(), hit.damage, multiplier);
        }
    }
    // A build's headshot refund (Ada's Separate Ways, 2026-11-24: "a rifle headshot gives its round back"), by its
    // gun's category; the same check as a pistol level's (its head reaction within kHeadshotWindow).
    if (!melee && !boss) {
        const rm::WeaponBaseDef* own = g->content->FindWeapon(gun);
        const auto& refunds = g->run->state().character.build.headshot_refund;
        const auto r = own != nullptr ? refunds.find(std::string(rm::WeaponCategoryName(own->category))) : refunds.end();
        if (r != refunds.end() && r->second > 0.0) {
            if (const std::uintptr_t slot = EquippedGunSlot()) {
                HeadshotCheck c;
                c.enemy = hit.enemy;
                c.slot = slot;
                c.item = ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0);
                c.actionAtHit = engine::CurrentActionId(hit.enemy);
                c.until = now + kHeadshotWindow;
                c.chance = r->second;
                c.gun = gun;
                g_headshotChecks.erase(std::remove_if(g_headshotChecks.begin(), g_headshotChecks.end(),
                                                      [&](const HeadshotCheck& o) { return o.enemy == hit.enemy; }),
                                       g_headshotChecks.end());
                g_headshotChecks.push_back(std::move(c));
            }
        }
    }
    const GunLevel lv = RunGunLevel(gun);
    if (lv.base == nullptr || lv.steps <= 0 || !lv.perks().Any()) return mult;
    if (melee && gun != "stun_rod") return mult;  // a kick is no shot
    const rm::WeaponLevelPerks& pl = lv.perks();
    // The Gatling: more the longer it fires (a pause of kRampGap starts again).
    if (pl.ramp_pct > 0.0 && pl.ramp_seconds > 0.0) {
        if (now - seat.gatlingLastHit > kRampGap) seat.gatlingSince = now;
        seat.gatlingLastHit = now;
        const double ramp = pl.ramp_pct / 100.0 * lv.steps * std::min(1.0, (now - seat.gatlingSince) / pl.ramp_seconds);
        mult *= 1.0 + ramp;
    }
    const double damage = hit.damage * multiplier * mult;
    float at[3];
    UnitPosition(hit.enemy, at);
    const auto queue = [&](LevelHitKind kind) -> LevelHit& {
        LevelHit h;
        h.kind = kind;
        h.enemy = hit.enemy;
        std::copy(at, at + 3, h.at);
        h.damage = damage;
        h.gun = gun;
        g_levelHits.push_back(std::move(h));
        return g_levelHits.back();
    };
    if (!boss && LevelChance(pl.stagger_pct, lv.steps)) queue(LevelHitKind::Stagger);
    if (LevelChance(pl.status_pct, lv.steps)) queue(LevelHitKind::Status).poison = (seat.statusTurn++ & 1) != 0;
    // A launcher's wider blast: those just beyond the enemies its own blast hit (DriveLevelHits).
    if (pl.blast_m > 0.0 && pl.blast_fraction > 0.0) {
        if (!seat.blastOpen) {
            seat.blastOpen = true;
            seat.blastAt = now;
            seat.blastDamage = 0.0;
            seat.blastRadius = pl.blast_m * 100.0 * lv.steps;
            seat.blastFraction = pl.blast_fraction;
            seat.blastGun = gun;
            seat.blastVictims.clear();
        }
        seat.blastDamage = std::max(seat.blastDamage, damage);
        const bool known = std::any_of(seat.blastVictims.begin(), seat.blastVictims.end(), [&](const auto& v) { return v.first == hit.enemy; });
        if (!known) seat.blastVictims.push_back({hit.enemy, {at[0], at[1], at[2]}});
    }
    // The bow: the one behind the target, and an exploding arrow every so many hits.
    if (pl.pierce_pct > 0.0 && hit.attacker) {
        LevelHit& h = queue(LevelHitKind::Pierce);
        UnitPosition(hit.attacker, h.from);
        h.damage = damage * pl.pierce_pct / 100.0 * lv.steps;
    }
    if (pl.explode_every > 0 && pl.explode_radius_m > 0.0) {
        const int every = std::max(2, pl.explode_every - (lv.steps - 1));
        if (++seat.bowHits >= every) {
            seat.bowHits = 0;
            LevelHit& h = queue(LevelHitKind::ArrowBlast);
            h.radius = pl.explode_radius_m * 100.0;
            h.damage = damage * pl.explode_fraction;
        }
    }
    // The stun rod: its stun lasts longer and jumps to those around.
    if (gun == "stun_rod" && !boss) {
        const double stunFor = kRodStunBase + pl.stun_s * lv.steps;
        if (pl.stun_s > 0.0 || pl.stunned_damage_pct > 0.0) {
            RodStun& st = g_rodStuns[hit.enemy];
            st.hitAt = now;
            st.until = now + stunFor;
            st.firstAction = -1;
        }
        if (pl.chain_targets > 0 && pl.chain_m > 0.0) {
            LevelHit& h = queue(LevelHitKind::StunChain);
            h.count = pl.chain_targets * lv.steps;
            h.radius = pl.chain_m * 100.0;
            h.seconds = stunFor;
        }
    }
    // A pistol's headshot gives its round back (its head reaction within kHeadshotWindow).
    if (pl.headshot_refund_pct > 0.0 && !boss) {
        if (const std::uintptr_t slot = EquippedGunSlot()) {
            HeadshotCheck c;
            c.enemy = hit.enemy;
            c.slot = slot;
            c.item = ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0);
            c.actionAtHit = engine::CurrentActionId(hit.enemy);
            c.until = now + kHeadshotWindow;
            c.chance = pl.headshot_refund_pct / 100.0 * lv.steps;
            c.gun = gun;
            g_headshotChecks.erase(std::remove_if(g_headshotChecks.begin(), g_headshotChecks.end(),
                                                  [&](const HeadshotCheck& o) { return o.enemy == hit.enemy; }),
                                   g_headshotChecks.end());
            g_headshotChecks.push_back(std::move(c));
        }
    }
    return mult;
}

// A proximity bomb's blast (the Mine Layer build's wider one) or a hand grenade's (the Grenade Pouch's, Squad
// Tactics' cluster): the enemies it hit, its biggest hit, and the bomblets it lets out.
struct MineBlast {
    bool open = false;
    double at = 0.0, damage = 0.0, radius = 0.0, fraction = 0.0;
    int bomblets = 0;
    double bombletFraction = 0.0, bombletRadius = 0.0;
    std::vector<std::pair<std::uintptr_t, std::array<float, 3>>> victims;
};
MineBlast g_mineBlast;
MineBlast g_grenadeBlast;
// A cluster grenade's bomblets (Squad Tactics; the Perk Workshop, 2026-11-24: "The grenade explodes in several
// other grenades that detonate a bit after (player shouldn't take damage from all of them but enemies should)"):
// each goes off at its time and hurts the enemies around it (the mod's damage: never a player's).
struct Bomblet {
    double at = 0.0;
    std::array<float, 3> pos{};
    double damage = 0.0;
    float radius = 0.0f;
};
std::vector<Bomblet> g_bomblets;
// An incendiary grenade's hits on enemies, to set burning next tick (the Fire Pouch: "It applies burn (like the
// element)"): the enemy and the hit's damage.
std::vector<std::pair<std::uintptr_t, double>> g_grenadeBurns;

// A hit whose attacker is a hand grenade's unit (uWp06) or an incendiary grenade's (uWp07), while a player of the
// run has a build with grenade_damage, grenade_blast_m or cluster_bomblets (hand) or incendiary_burns (fire): its
// damage multiplier, and its enemy noted for the wider blast, the bomblets and the burn (DriveLevelHits lands
// them). Whose grenade it is is not known: the best of the run's players' builds. Hold g->mutex.
double GrenadeHit(const OutgoingHit& hit) {
    if (hit.enemy == 0 || hit.attacker == 0 || !g->match.inMatch || !g->run->HasActiveRun() ||
        g->run->phase() != rm::Phase::ArenaActive) {
        return 1.0;
    }
    const std::string cls = engine::ClassName(hit.attacker);
    if (cls == "uWp07") {
        bool burns = false;
        ForEachSeatTurn([&] { burns = burns || g->run->state().character.build.incendiary_burns; });
        if (burns && g_grenadeBurns.size() < 64) g_grenadeBurns.emplace_back(hit.enemy, static_cast<double>(hit.damage));
        return 1.0;
    }
    if (cls != "uWp06") return 1.0;
    double bonus = 0.0, radius = 0.0, fraction = 0.0, bombletFraction = 0.0, bombletRadius = 0.0;
    int bomblets = 0;
    ForEachSeatTurn([&] {
        const rm::SkinBuild& b = g->run->state().character.build;
        bonus = std::max(bonus, b.grenade_damage);
        if (b.grenade_blast_m * 100.0 > radius && b.grenade_blast_fraction > 0.0) {
            radius = b.grenade_blast_m * 100.0;
            fraction = b.grenade_blast_fraction;
        }
        if (b.cluster_bomblets > bomblets) {
            bomblets = b.cluster_bomblets;
            bombletFraction = b.cluster_damage_fraction;
            bombletRadius = b.cluster_radius_m * 100.0;
        }
    });
    if (bonus <= 0.0 && radius <= 0.0 && bomblets <= 0) return 1.0;
    const double now = Now();
    if (!g_grenadeBlast.open) {
        g_grenadeBlast = {};
        g_grenadeBlast.open = true;
        g_grenadeBlast.at = now;
        g_grenadeBlast.radius = radius;
        g_grenadeBlast.fraction = fraction;
        g_grenadeBlast.bomblets = bomblets;
        g_grenadeBlast.bombletFraction = bombletFraction;
        g_grenadeBlast.bombletRadius = bombletRadius;
    }
    g_grenadeBlast.damage = std::max(g_grenadeBlast.damage, hit.damage * (1.0 + bonus));
    const bool known = std::any_of(g_grenadeBlast.victims.begin(), g_grenadeBlast.victims.end(), [&](const auto& v) { return v.first == hit.enemy; });
    if (!known) {
        float at[3];
        UnitPosition(hit.enemy, at);
        g_grenadeBlast.victims.push_back({hit.enemy, {at[0], at[1], at[2]}});
    }
    if (LevelLog("grenade_hit")) {
        RM_LOGI("grenades: a hand grenade's hit on %s, %d damage x%.2f", engine::ClassName(hit.enemy).c_str(), hit.damage, 1.0 + bonus);
    }
    return 1.0 + bonus;
}

// A hit whose attacker is a proximity bomb's unit (uWp0a, the item 0x010A's: 109 hits "by=uWp0a" in the Deck's
// Safari run, 2026-11-23), while a player of the run has a build with mine_damage or mine_blast_m: its damage
// multiplier, and its enemy noted for the wider blast (DriveLevelHits lands it). 1 for any other hit (the
// user: "I don't know if it does more damage, also the blast should be bigger"). Hold g->mutex.
double MineHit(const OutgoingHit& hit) {
    if (hit.enemy == 0 || hit.attacker == 0 || !g->match.inMatch || !g->run->HasActiveRun() ||
        g->run->phase() != rm::Phase::ArenaActive) {
        return 1.0;
    }
    if (engine::ClassName(hit.attacker) != "uWp0a") return 1.0;
    double bonus = 0.0, radius = 0.0, fraction = 0.0;
    ForEachSeatTurn([&] {  // whose bomb it is is not known: the best of the run's players' builds
        const rm::SkinBuild& b = g->run->state().character.build;
        bonus = std::max(bonus, b.mine_damage);
        if (b.mine_blast_m * 100.0 > radius && b.mine_blast_fraction > 0.0) {
            radius = b.mine_blast_m * 100.0;
            fraction = b.mine_blast_fraction;
        }
    });
    if (bonus <= 0.0 && radius <= 0.0) return 1.0;
    const double now = Now();
    if (radius > 0.0) {
        if (!g_mineBlast.open) {
            g_mineBlast = {};
            g_mineBlast.open = true;
            g_mineBlast.at = now;
            g_mineBlast.radius = radius;
            g_mineBlast.fraction = fraction;
        }
        g_mineBlast.damage = std::max(g_mineBlast.damage, hit.damage * (1.0 + bonus));
        const bool known = std::any_of(g_mineBlast.victims.begin(), g_mineBlast.victims.end(), [&](const auto& v) { return v.first == hit.enemy; });
        if (!known) {
            float at[3];
            UnitPosition(hit.enemy, at);
            g_mineBlast.victims.push_back({hit.enemy, {at[0], at[1], at[2]}});
        }
    }
    if (LevelLog("mine_hit")) {
        RM_LOGI("mines: a bomb's hit on %s, %d damage x%.2f", engine::ClassName(hit.enemy).c_str(), hit.damage, 1.0 + bonus);
    }
    return 1.0 + bonus;
}

bool HeadAction(const std::string& action) {
    return action.find("DmgHead") != std::string::npos || action.find("DmgGGHead") != std::string::npos ||
           action.find("HeadExplosion") != std::string::npos;
}

// One twin gun shot's hit (Twin Fury, the user, 2026-11-23: "Twin Fury with real bullets"): the first living
// enemy along its line from the muzzle, within kSmgRange and kTwinShotWidth of it, takes `damage` (its first
// hit staggers it, the killing one blows it away), as the sweep's old pulses did to all in a cone.
constexpr float kTwinShotWidth = 70.0f;  // 0.7 m either side of the line
constexpr float kTwinShotRange = 1400.0f;
struct TwinShotResult {
    std::uintptr_t enemy = 0;
    bool killed = false;
};
TwinShotResult TwinShotHit(const float muzzle[3], const float dir[3], int damage, std::set<std::uintptr_t>& staggered, double now) {
    TwinShotResult r;
    float bestT = kTwinShotRange;
    for (const auto& [enemy, d] : EnemiesNear(muzzle, kTwinShotRange, 0)) {
        (void)d;
        const auto hp = engine::ReadHp(enemy);
        if (!hp || hp->hp <= 0) continue;
        float p[3];
        UnitPosition(enemy, p);
        const float vx = p[0] - muzzle[0], vz = p[2] - muzzle[2];
        const float t = vx * dir[0] + vz * dir[2];  // along the line (dir is level and unit length)
        if (t <= 0.0f || t >= bestT) continue;
        const float side = std::fabs(vx * dir[2] - vz * dir[0]);
        if (side > kTwinShotWidth) continue;
        if (p[1] > muzzle[1] + 100.0f || p[1] < muzzle[1] - 300.0f) continue;  // another floor
        bestT = t;
        r.enemy = enemy;
    }
    if (!r.enemy) return r;
    const auto hp = engine::ReadHp(r.enemy);
    r.killed = hp && damage >= hp->hp;
    if (r.killed) engine::StartAction(r.enemy, re5::off::kEm10DmgFlyoff, ReactionClass(re5::off::kEm10DmgFlyoff));
    if (!director::Damage(r.enemy, damage)) {
        r.enemy = 0;
        return r;
    }
    g_specialVictims[r.enemy] = now;
    if (!r.killed && !staggered.count(r.enemy) && engine::StartAction(r.enemy, re5::off::kEm10DmgYoroke, ReactionClass(re5::off::kEm10DmgYoroke))) {
        staggered.insert(r.enemy);
    }
    return r;
}

// ---- Elite enemies (the user, 2026-11-23: "Elite enemies get unlocked once you beat stage 12, those get an element
// like our weapons, and all of them have a special effect that you'll have to overcome, nothing of getting inmunity or
// negating damage or geeting more hp"; "More of the game's effects: Elite auras"). The core's director makes them
// (SpawnRequest::elite, economy.json "elites"); here each wears its element's look and has its threat: incendiary's
// hits set the player burning, shock sparks and bursts, cryo's hits slow, explosive blows up after its death, toxic
// leaves a poison cloud. No more health, no immunity.
struct EliteState {
    std::string element;
    double nextAura = 0.0;
    double nextShock = 0.0;  // shock: the next spark's start
    double shockAt = -1.0;   // ... its burst (-1: not sparking)
    bool dead = false;
    double diedAt = 0.0;
    float at[3] = {};  // where it last stood
    bool blasted = false;
    double cloudUntil = -1.0, nextCloudTick = 0.0, nextCloudLook = 0.0;
};
std::map<std::uintptr_t, EliteState> g_elites;

// An enemy's element status as its colour (the user, 2026-11-24: "the element light on them is too much, just
// change the hue to see they are still affected and that's it + the element light stays even if it doesn't do
// anything on them anymore, like for example when an enemy is done burning the element stays"). While it burns, is
// frozen or poisoned, each of its own materials (the unit's list +0xAC8, count +0xACC; a cMaterialStandard's colour
// at +0x30, RGBA: what Uroboros Aheri's death writes its mDeadColor to, 0x008C1F70) takes that status's tint over
// the game's own, and an elite its element's, fainter; the game's colours come back the moment it ends. Off with
// adapter.json enemy_tints false.
constexpr std::uintptr_t kDtiMaterialStandard = 0x0124AEB0;  // build/dti_all.txt
constexpr std::size_t kUnitMaterials = 0xAC8;
constexpr std::size_t kUnitMaterialCount = 0xACC;
constexpr std::size_t kMaterialColour = 0x30;
struct EnemyTint {
    std::string kind;  // the tint on it now ("" none)
    std::vector<std::pair<std::uintptr_t, std::array<float, 4>>> original;  // material -> its colour before
};
std::map<std::uintptr_t, EnemyTint> g_enemyTints;

std::array<float, 3> TintRgb(const std::string& kind) {
    if (kind == "burn") return {1.45f, 0.62f, 0.38f};
    if (kind == "frozen") return {0.55f, 0.85f, 1.5f};
    if (kind == "poison") return {0.62f, 1.35f, 0.5f};
    if (kind == "elite_incendiary") return {1.2f, 0.82f, 0.7f};
    if (kind == "elite_shock") return {1.18f, 1.15f, 0.65f};
    if (kind == "elite_cryo") return {0.78f, 0.95f, 1.25f};
    if (kind == "elite_toxic") return {0.82f, 1.18f, 0.76f};
    if (kind == "elite_explosive") return {1.25f, 0.72f, 0.72f};
    return {1.0f, 1.0f, 1.0f};
}

// Puts the game's colours back on `unit`, then `kind`'s tint over them ("" leaves them the game's).
void PutTint(std::uintptr_t unit, EnemyTint& t, const std::string& kind) {
    for (const auto& [material, colour] : t.original) SafeWrite(material + kMaterialColour, colour.data(), sizeof(colour));
    t.original.clear();
    t.kind.clear();
    if (kind.empty()) return;
    const auto list = ReadOr<std::uintptr_t>(unit + kUnitMaterials, 0);
    const int count = ReadOr<std::int32_t>(unit + kUnitMaterialCount, 0);
    if (!list || count <= 0 || count > 128) return;
    const auto rgb = TintRgb(kind);
    for (int i = 0; i < count; ++i) {
        const auto material = ReadOr<std::uintptr_t>(list + static_cast<std::size_t>(i) * 4, 0);
        if (material < 0x10000 || !engine::IsKindOf(material, kDtiMaterialStandard)) continue;
        std::array<float, 4> colour{};
        if (!SafeCopy(colour.data(), material + kMaterialColour, sizeof(colour))) continue;
        if (!std::all_of(colour.begin(), colour.end(), [](float v) { return std::isfinite(v) && v >= 0.0f && v <= 16.0f; })) continue;
        const std::array<float, 4> tinted{colour[0] * rgb[0], colour[1] * rgb[1], colour[2] * rgb[2], colour[3]};
        if (!SafeWrite(material + kMaterialColour, tinted.data(), sizeof(tinted))) continue;
        t.original.emplace_back(material, colour);
    }
    t.kind = kind;
    static int told = 0;
    if (told++ < 12) {
        const std::array<float, 4> first = t.original.empty() ? std::array<float, 4>{} : t.original.front().second;
        RM_LOGI("enemy tints: %s %08X %s on %zu of %d materials (the game's first: %.2f %.2f %.2f %.2f)", engine::ClassName(unit).c_str(),
                static_cast<unsigned>(unit), kind.c_str(), t.original.size(), count, first[0], first[1], first[2], first[3]);
    }
}

void DriveEnemyTints(double now) {
    static double next = 0.0;
    if (now < next) return;
    next = now + 0.2;
    const bool on = g->settings.enemyTints && g->match.inMatch && g->run->HasActiveRun();
    std::map<std::uintptr_t, std::string> want;
    std::set<std::uintptr_t> present;
    for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
        present.insert(e.object);
        if (!on || e.hp <= 0) continue;
        std::string kind;
        const auto st = g_elementStatus.find(e.object);
        if (FrozenNow(e.object, now)) {
            kind = "frozen";
        } else if (st != g_elementStatus.end() && (now < st->second.burnUntil || st->second.flameBurnLeft > 0.0)) {
            kind = "burn";
        } else if (PoisonedNow(e.object, now)) {
            kind = "poison";
        } else if (const auto elite = g_elites.find(e.object); elite != g_elites.end() && !elite->second.dead) {
            kind = "elite_" + elite->second.element;
        }
        if (!kind.empty()) want[e.object] = kind;
    }
    for (auto it = g_enemyTints.begin(); it != g_enemyTints.end();) {
        if (!present.count(it->first)) {
            it = g_enemyTints.erase(it);  // gone: its memory may be another unit's now, nothing is written
            continue;
        }
        const auto w = want.find(it->first);
        if (w == want.end()) {
            PutTint(it->first, it->second, "");  // its status ended, or it died: the game's colours again
            it = g_enemyTints.erase(it);
            continue;
        }
        ++it;
    }
    for (const auto& [unit, kind] : want) {
        EnemyTint& t = g_enemyTints[unit];
        if (t.kind != kind) PutTint(unit, t, kind);
    }
}
int g_eliteGeneration = -1;
struct PlayerElementState {
    double burnUntil = -1.0, nextBurn = 0.0, chillUntil = -1.0;
};
std::array<PlayerElementState, 4> g_playerElements;

void ResetElitesFor(int generation) {
    if (g_eliteGeneration == generation) return;
    g_eliteGeneration = generation;
    g_elites.clear();
    g_playerElements = {};
}

void RegisterElite(std::uintptr_t unit, const std::string& element, double now) {
    if (!unit) return;
    ResetElitesFor(g->matchGeneration);
    const auto& el = g->content->economy().elites;
    EliteState st;
    st.element = element;
    st.nextAura = now;
    st.nextShock = now + el.shock_every * 0.5;
    UnitPosition(unit, st.at);
    g_elites[unit] = st;
    static std::string toldRun;
    if (toldRun != g->run->state().run_id) {
        toldRun = g->run->state().run_id;
        g->toasts.Push("Elites: a glow marks each one's element and its trick");
    }
    RM_LOGI("elites: %s %08X is an elite (%s)", engine::ClassName(unit).c_str(), static_cast<unsigned>(unit), element.c_str());
}

// An elite's look: "elite_<element>" in element_effects, else its element's own (the explosive one, which has none,
// the game's own flame, apart from Incendiary's recoloured one).
// The look element_effects gives an element's own hit (Incendiary's burn, Shock's, Cryo's freeze,
// Toxic's poison); "" for Explosive, which has none.
std::string ElementHitLook(const std::string& element) {
    static const std::map<std::string, std::string> kKind = {{"incendiary", "burn"}, {"shock", "shock"}, {"cryo", "freeze"}, {"toxic", "poison"}};
    const auto kind = kKind.find(element);
    if (kind == kKind.end()) return {};
    const auto look = g->settings.elementEffects.find(kind->second);
    return look == g->settings.elementEffects.end() ? std::string() : look->second;
}

void PlayEliteLook(const std::string& element, std::uintptr_t unit) {
    if (!unit || !engine::Caps().effects) return;
    std::string paths;
    if (const auto own = g->settings.elementEffects.find("elite_" + element); own != g->settings.elementEffects.end()) {
        paths = own->second;
    } else if (element == "explosive") {
        paths = "effect\\efl\\wp\\wp21\\wp2103";
    } else {
        paths = ElementHitLook(element);
    }
    if (paths.empty()) return;
    for (const std::string& path : Alternatives(paths)) {
        if (engine::PlayEffect(path.c_str(), unit)) return;
    }
}

// The elites' threats take this much of a player's health (never their last point: they wear you down, they do not
// end a run on their own), as the developer's invulnerability allows.
void HurtPlayerBy(std::uintptr_t player, int seat, double fraction, const char* why) {
    if (!player || fraction <= 0.0) return;
    const bool invulnerable = (g->settings.devInvulnerable || mapeditor::Invulnerable()) && (g_devMortalSeats & (1u << seat)) == 0;
    if (invulnerable) return;
    const auto hp = engine::ReadHp(player);
    if (!hp || hp->hp <= 1 || hp->max <= 0) return;
    const int amount = std::max(1, static_cast<int>(std::lround(hp->max * fraction)));
    const int wanted = std::max(1, hp->hp - amount);
    engine::WriteHp(player, wanted);
    static std::map<std::string, int> logged;
    if (logged[why]++ < 3) RM_LOGI("elites: %s: player %d's health %d -> %d", why, seat + 1, hp->hp, wanted);
}

// A hit on the player by an elite (IncomingImpl, the player's turn): incendiary's burns, cryo's slows.
void EliteHitPlayer(std::uintptr_t attacker, int seat, double now) {
    const auto e = g_elites.find(attacker);
    if (e == g_elites.end() || e->second.dead || seat < 0 || seat >= static_cast<int>(g_playerElements.size())) return;
    const auto& el = g->content->economy().elites;
    PlayerElementState& st = g_playerElements[static_cast<std::size_t>(seat)];
    if (e->second.element == "incendiary") {
        if (now >= st.burnUntil) st.nextBurn = now + 0.5;
        st.burnUntil = now + el.burn_seconds;
    } else if (e->second.element == "cryo") {
        st.chillUntil = now + el.chill_seconds;
    }
}

// The player's speed taken away while chilled (ApplyMoveSpeed: a fraction of each step pulled back).
double EliteChill(int seat, double now) {
    if (seat < 0 || seat >= static_cast<int>(g_playerElements.size())) return 0.0;
    return now < g_playerElements[static_cast<std::size_t>(seat)].chillUntil ? g->content->economy().elites.chill_slow : 0.0;
}

void DriveElites(double now) {
    if (g_eliteGeneration != g->matchGeneration) {
        ResetElitesFor(g->matchGeneration);
        return;
    }
    if (g_elites.empty() && std::all_of(g_playerElements.begin(), g_playerElements.end(), [&](const PlayerElementState& s) { return now >= s.burnUntil; })) return;
    if (!g->match.inMatch || !g->run->HasActiveRun() || g->run->phase() != rm::Phase::ArenaActive || GamePaused() || ItemScreenOpen()) return;
    const auto& el = g->content->economy().elites;
    struct Standing {
        int seat = 0;
        std::uintptr_t unit = 0;
        float at[3] = {};
        double blastMult = 1.0;  // the build's own share of explosions (Safari Chris)
    };
    std::vector<Standing> players;
    ForEachSeatTurn([&] {
        const auto unit = engine::LocalPlayer();
        const auto hp = unit ? engine::ReadHp(unit) : decltype(engine::ReadHp(unit)){};
        if (!unit || !hp || hp->hp <= 0) return;
        Standing p;
        p.seat = g_adapterSeat;
        p.unit = unit;
        UnitPosition(unit, p.at);
        p.blastMult = g->run->state().character.build.explosion_damage_mult;
        players.push_back(p);
    });
    const auto within = [](const float a[3], const float b[3], double r) {
        const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
        return dx * dx + dz * dz <= static_cast<float>(r * r) && std::fabs(dy) < 250.0f;
    };
    for (auto it = g_elites.begin(); it != g_elites.end();) {
        const std::uintptr_t unit = it->first;
        EliteState& e = it->second;
        const auto hp = engine::ReadHp(unit);
        if (hp && hp->hp > 0) {
            UnitPosition(unit, e.at);
            if (g->settings.elementLights && now >= e.nextAura) {  // else its colour (DriveEnemyTints)
                e.nextAura = now + el.aura_every;
                PlayEliteLook(e.element, unit);
            }
            if (e.element == "shock") {
                if (e.shockAt < 0.0 && now >= e.nextShock) {
                    e.shockAt = now + el.shock_charge;  // it sparks: step away
                    PlayEliteLook("shock", unit);
                } else if (e.shockAt >= 0.0 && now >= e.shockAt) {
                    e.shockAt = -1.0;
                    e.nextShock = now + el.shock_every;
                    PlayEliteLook("shock", unit);
                    for (const Standing& p : players) {
                        if (!within(e.at, p.at, el.shock_radius)) continue;
                        AddArc(unit, p.unit, now, 0.35);
                        HurtPlayerBy(p.unit, p.seat, el.shock_fraction, "a charged elite's burst");
                    }
                }
            }
            ++it;
            continue;
        }
        if (!e.dead) {
            e.dead = true;
            e.diedAt = now;
            if (e.element == "toxic") {
                e.cloudUntil = now + el.cloud_seconds;
                e.nextCloudTick = now + 0.5;
            }
            if (hp && (e.element == "toxic" || e.element == "explosive")) PlayEliteLook(e.element, unit);  // its warning
            RM_LOGI("elites: the %s elite %08X is dead", e.element.c_str(), static_cast<unsigned>(unit));
        }
        if (e.element == "explosive" && !e.blasted && now - e.diedAt >= el.blast_delay) {
            e.blasted = true;
            int hurt = 0, reached = 0;
            for (const Standing& p : players) {
                if (!within(e.at, p.at, el.blast_radius)) continue;
                HurtPlayerBy(p.unit, p.seat, el.blast_fraction * p.blastMult, "a volatile elite's blast");
                ++hurt;
            }
            for (const auto& [enemy, d] : EnemiesNear(e.at, static_cast<float>(el.blast_radius), unit)) {
                (void)d;
                DotDamage(enemy, el.blast_enemy_damage, now, Reaction::Flyoff);
                const auto ehp = engine::ReadHp(enemy);
                if (ehp && ehp->hp > 0) React(enemy, Reaction::Flyoff, now, true);
                ++reached;
            }
            if (hp) React(unit, Reaction::HeadBurst, now, true, true);  // the body bursts, if it is still there
            RM_LOGI("elites: a volatile elite blew up (%d players, %d enemies within %.1f m)", hurt, reached, el.blast_radius / 100.0);
        }
        if (e.element == "toxic" && now < e.cloudUntil) {
            if (hp && now >= e.nextCloudLook) {
                e.nextCloudLook = now + 1.0;
                PlayEliteLook("toxic", unit);
            }
            if (now >= e.nextCloudTick) {
                e.nextCloudTick = now + 0.5;
                for (const Standing& p : players) {
                    if (within(e.at, p.at, el.cloud_radius)) HurtPlayerBy(p.unit, p.seat, el.cloud_fraction * 0.5, "a toxic elite's cloud");
                }
            }
        }
        const bool done = e.element == "explosive" ? e.blasted : e.element == "toxic" ? now >= e.cloudUntil : true;
        it = done ? g_elites.erase(it) : std::next(it);
    }
    // The players' burns (incendiary elites' hits).
    for (const Standing& p : players) {
        PlayerElementState& st = g_playerElements[static_cast<std::size_t>(std::clamp(p.seat, 0, 3))];
        if (now < st.burnUntil && now >= st.nextBurn) {
            st.nextBurn = now + 0.5;
            HurtPlayerBy(p.unit, p.seat, el.burn_fraction * 0.5, "burning (an incendiary elite's hit)");
            PlayEliteLook("incendiary", p.unit);
        }
    }
}

// Each tick: the hits' queued perks, the launchers' wider blasts, the pistols' headshots, the rod's stuns.
void DriveLevelHits(double now) {
    if (!g->match.inMatch || g->run->phase() != rm::Phase::ArenaActive) {
        g_levelHits.clear();
        g_headshotChecks.clear();
        g_rodStuns.clear();
        g_levelLogged.clear();
        for (LevelSeatState& s : g_levelSeats) s.blastOpen = false;
        g_mineBlast.open = false;
        return;
    }
    const auto alive = [](std::uintptr_t u) {
        const auto hp = engine::ReadHp(u);
        return hp && hp->hp > 0;
    };
    std::vector<LevelHit> queued;
    queued.swap(g_levelHits);
    for (const LevelHit& h : queued) {
        switch (h.kind) {
            case LevelHitKind::Stagger:
                if (alive(h.enemy) && React(h.enemy, Reaction::Yoroke, now) && LevelLog("stagger")) {
                    RM_LOGI("level perks: %s staggers %s", h.gun.c_str(), engine::ClassName(h.enemy).c_str());
                }
                break;
            case LevelHitKind::Status: {
                if (!alive(h.enemy)) break;
                rm::WeaponProc look;
                look.kind = h.poison ? rm::ProcKind::Poison : rm::ProcKind::Burn;
                look.element = h.poison ? "toxic" : "incendiary";
                if (h.poison) {
                    PoisonEnemy(h.enemy, h.damage * 0.06, 8.0, now);
                } else {
                    Ignite(h.enemy, h.damage * 0.1, 5.0, now);
                }
                PlayLook(look, h.enemy, now);
                if (LevelLog("status")) {
                    RM_LOGI("level perks: %s %s %s (%.0f a second)", h.gun.c_str(), h.poison ? "poisons" : "burns",
                            engine::ClassName(h.enemy).c_str(), h.damage * (h.poison ? 0.06 : 0.1));
                }
                break;
            }
            case LevelHitKind::Pierce: {
                float dir[3] = {h.at[0] - h.from[0], 0.0f, h.at[2] - h.from[2]};
                const float len = std::sqrt(dir[0] * dir[0] + dir[2] * dir[2]);
                if (len < 1.0f) break;
                dir[0] /= len;
                dir[2] /= len;
                std::uintptr_t best = 0;
                float bestT = 1.0e9f;
                for (const auto& [enemy, d] : EnemiesNear(h.at, kPierceReach, h.enemy)) {
                    (void)d;
                    float p[3];
                    UnitPosition(enemy, p);
                    const float rx = p[0] - h.from[0], rz = p[2] - h.from[2];
                    const float t = rx * dir[0] + rz * dir[2];
                    if (t <= len + 10.0f || t > len + kPierceReach || std::fabs(p[1] - h.at[1]) > 200.0f) continue;
                    const float px = rx - dir[0] * t, pz = rz - dir[2] * t;
                    if (std::sqrt(px * px + pz * pz) > kPierceWidth || t >= bestT) continue;
                    best = enemy;
                    bestT = t;
                }
                if (best != 0) {
                    DotDamage(best, h.damage, now, Reaction::Flyoff);
                    if (LevelLog("pierce")) RM_LOGI("level perks: the arrow goes through to %s, %.0f damage", engine::ClassName(best).c_str(), h.damage);
                }
                break;
            }
            case LevelHitKind::ArrowBlast: {
                int reached = 0;
                if (alive(h.enemy)) DotDamage(h.enemy, h.damage, now, Reaction::Flyoff);
                for (const auto& [enemy, d] : EnemiesNear(h.at, static_cast<float>(h.radius), h.enemy)) {
                    (void)d;
                    DotDamage(enemy, h.damage, now, Reaction::Flyoff);
                    if (alive(enemy)) React(enemy, Reaction::Flyoff, now, true);
                    ++reached;
                }
                if (LevelLog("arrow_blast")) RM_LOGI("level perks: the arrow explodes on %s, %.0f damage, %d around", engine::ClassName(h.enemy).c_str(), h.damage, reached);
                break;
            }
            case LevelHitKind::StunChain: {
                rm::WeaponProc look;
                look.kind = rm::ProcKind::Shock;
                look.element = "shock";
                int left = h.count;
                int reached = 0;
                std::uintptr_t from = h.enemy;
                for (const auto& [enemy, d] : EnemiesNear(h.at, static_cast<float>(h.radius), h.enemy)) {
                    (void)d;
                    if (left-- <= 0) break;
                    AddArc(from, enemy, now, 0.35);
                    PlayLook(look, enemy, now);
                    from = enemy;
                    RodStun& st = g_rodStuns[enemy];
                    st.hitAt = now;
                    st.until = now + h.seconds;
                    st.firstAction = -1;
                    if (React(enemy, Reaction::Flash, now, true)) ++reached;
                }
                if (LevelLog("stun_chain")) RM_LOGI("level perks: the rod's stun jumps from %s to %d (%d stunned)", engine::ClassName(h.enemy).c_str(), h.count - std::max(0, left), reached);
                break;
            }
        }
    }
    // The launchers' shots whose blast is over: those just beyond it take a share of its biggest hit.
    for (LevelSeatState& s : g_levelSeats) {
        if (!s.blastOpen || now - s.blastAt < kBlastWindow) continue;
        s.blastOpen = false;
        std::set<std::uintptr_t> taken;
        for (const auto& v : s.blastVictims) taken.insert(v.first);
        int reached = 0;
        for (const auto& [victim, pos] : s.blastVictims) {
            (void)victim;
            for (const auto& [enemy, d] : EnemiesNear(pos.data(), static_cast<float>(s.blastRadius), 0)) {
                (void)d;
                if (!taken.insert(enemy).second) continue;
                DotDamage(enemy, s.blastDamage * s.blastFraction, now, Reaction::Flyoff);
                if (alive(enemy)) React(enemy, Reaction::Flyoff, now, true);
                ++reached;
            }
        }
        if (LevelLog("blast:" + s.blastGun)) {
            RM_LOGI("level perks: %s's blast hit %zu, %.1f m wider reached %d more (%.0f each)", s.blastGun.c_str(), s.blastVictims.size(),
                    s.blastRadius / 100.0, reached, s.blastDamage * s.blastFraction);
        }
        s.blastVictims.clear();
    }
    // A bomb's or a hand grenade's blast that is over: those just beyond it take a share of its biggest hit
    // (mine_blast_m, grenade_blast_m), and a cluster grenade's bomblets are set to go off around it.
    const auto land = [&](MineBlast& blast, const char* what) {
        if (!blast.open || now - blast.at < kBlastWindow) return;
        blast.open = false;
        std::set<std::uintptr_t> taken;
        for (const auto& v : blast.victims) taken.insert(v.first);
        int reached = 0;
        for (const auto& [victim, pos] : blast.victims) {
            (void)victim;
            if (blast.radius <= 0.0 || blast.fraction <= 0.0) break;
            for (const auto& [enemy, d] : EnemiesNear(pos.data(), static_cast<float>(blast.radius), 0)) {
                (void)d;
                if (!taken.insert(enemy).second) continue;
                DotDamage(enemy, blast.damage * blast.fraction, now, Reaction::Flyoff);
                if (alive(enemy)) React(enemy, Reaction::Flyoff, now, true);
                ++reached;
            }
        }
        if (blast.bomblets > 0 && !blast.victims.empty()) {
            std::array<float, 3> centre{};
            for (const auto& v : blast.victims) {
                for (int k = 0; k < 3; ++k) centre[static_cast<std::size_t>(k)] += v.second[static_cast<std::size_t>(k)];
            }
            for (float& c : centre) c /= static_cast<float>(blast.victims.size());
            static std::uint32_t spin = 0x9E3779B9u;
            for (int i = 0; i < blast.bomblets; ++i) {
                spin = spin * 1664525u + 1013904223u;
                const double angle = (i + (spin >> 8) / 16777216.0 * 0.6) * 2.0 * 3.14159265358979 / blast.bomblets;
                const double reach = 120.0 + (spin & 0xFF) / 255.0 * 80.0;  // 1.2 to 2 m out
                Bomblet b;
                b.at = now + 0.25 + 0.18 * i;
                b.pos = {centre[0] + static_cast<float>(std::cos(angle) * reach), centre[1], centre[2] + static_cast<float>(std::sin(angle) * reach)};
                b.damage = blast.damage * blast.bombletFraction;
                b.radius = static_cast<float>(blast.bombletRadius);
                if (g_bomblets.size() < 32) g_bomblets.push_back(b);
            }
        }
        if (LevelLog(what)) {
            RM_LOGI("%s: a blast hit %zu, %.1f m wider reached %d more (%.0f each), %d bomblets", what, blast.victims.size(),
                    blast.radius / 100.0, reached, blast.damage * blast.fraction, blast.bomblets);
        }
        blast.victims.clear();
    };
    land(g_mineBlast, "mine_blast");
    land(g_grenadeBlast, "grenade_blast");
    // The bomblets that are due: the look of a blast on the nearest enemy (element_effects "cluster": the bombs'
    // own explosion when loaded), the damage to every enemy within reach.
    for (auto it = g_bomblets.begin(); it != g_bomblets.end();) {
        if (now < it->at) {
            ++it;
            continue;
        }
        const auto reached = EnemiesNear(it->pos.data(), it->radius, 0);
        if (!reached.empty()) {
            const auto look = g->settings.elementEffects.find("cluster");
            const std::string paths = look != g->settings.elementEffects.end() ? look->second
                                                                               : "effect\\efl\\wp\\wp0a\\wp0a01|effect\\efl\\wp\\wp0a\\wp0a00|effect\\efl\\core\\cr0012";
            for (const std::string& path : Alternatives(paths)) {
                if (engine::PlayEffect(path.c_str(), reached.front().first)) break;
            }
        }
        int hurt = 0;
        for (const auto& [enemy, d] : reached) {
            (void)d;
            DotDamage(enemy, it->damage, now, Reaction::Flyoff);
            if (alive(enemy)) React(enemy, Reaction::Yoroke, now, true);
            ++hurt;
        }
        if (LevelLog("bomblet")) RM_LOGI("grenades: a bomblet went off, %d enemies within %.1f m took %.0f", hurt, it->radius / 100.0, it->damage);
        it = g_bomblets.erase(it);
    }
    // An incendiary grenade's hits burn as the Incendiary element (its own numbers, of the grenade's hit).
    if (!g_grenadeBurns.empty()) {
        const rm::ElementDef* fire = g->content->FindElement(rm::Element::Incendiary);
        for (const auto& [enemy, damage] : g_grenadeBurns) {
            if (fire == nullptr || !alive(enemy)) continue;
            const bool lit = Ignite(enemy, damage * fire->dps_fraction, fire->seconds, now);
            if (LevelLog("grenade_burn")) {
                RM_LOGI("grenades: an incendiary grenade sets %s burning (%.0f a second for %.0f s)%s", engine::ClassName(enemy).c_str(),
                        damage * fire->dps_fraction, fire->seconds, lit ? "" : ", already burning");
            }
        }
        g_grenadeBurns.clear();
    }
    // A pistol's hit followed by its head reaction: a headshot, its round back by chance.
    for (auto it = g_headshotChecks.begin(); it != g_headshotChecks.end();) {
        const int id = engine::CurrentActionId(it->enemy);
        const std::string action = engine::CurrentActionName(it->enemy);
        const bool head = HeadAction(action) && (id != it->actionAtHit || action.find("HeadExplosion") != std::string::npos);
        if (!head && now < it->until) {
            ++it;
            continue;
        }
        if (head) {
            const bool same = ReadOr<std::uint32_t>(it->slot + re5::off::kSlotItemId, 0) == it->item &&
                              ReadOr<std::uint8_t>(it->slot + re5::off::kSlotValid, 0) == 1;
            const int count = ReadOr<std::int32_t>(it->slot + re5::off::kSlotCount, 0);
            const int max = ReadOr<std::int32_t>(it->slot + re5::off::kSlotMax, 0);
            const bool refund = same && count < max && LevelChance(it->chance * 100.0, 1);
            if (refund) SafeStore<std::int32_t>(it->slot + re5::off::kSlotCount, count + 1);
            if (LevelLog("headshot")) {
                RM_LOGI("level perks: a %s headshot on %s (%s)%s", it->gun.c_str(), engine::ClassName(it->enemy).c_str(), action.c_str(),
                        refund ? ", its round back" : "");
            }
        }
        it = g_headshotChecks.erase(it);
    }
    // The rod's stuns: started again (the flash grenade's) while out of a reaction before their time.
    for (auto it = g_rodStuns.begin(); it != g_rodStuns.end();) {
        RodStun& st = it->second;
        if (now >= st.until || !alive(it->first)) {
            it = g_rodStuns.erase(it);
            continue;
        }
        const int id = engine::CurrentActionId(it->first);
        if (st.firstAction < 0 && now - st.hitAt > 0.05) {
            st.firstAction = id;
            if (!st.logged && LevelLog("rod_reaction")) {
                RM_LOGI("level perks: the stun rod's hit put %s in %s", engine::ClassName(it->first).c_str(), engine::CurrentActionName(it->first).c_str());
            }
            st.logged = true;
        }
        const std::string action = engine::CurrentActionName(it->first);
        if (st.firstAction >= 0 && id != st.firstAction && action.find("Dmg") == std::string::npos) {
            if (React(it->first, Reaction::Flash, now, true) && LevelLog("rod_longer")) {
                RM_LOGI("level perks: %s stunned again, %.1f s after the rod's hit (%.1f s left)", engine::ClassName(it->first).c_str(),
                        now - st.hitAt, st.until - now);
            }
        }
        ++it;
    }
}

// Rounds from the grid's stock of `ammo` (an emptied stack goes, as the game's own reload does).
int TakeAmmo(std::uint32_t ammo, int want) {
    int taken = 0;
    for (const GridCell& c : ReadGrid()) {
        if (!c.record || ammo == 0 || c.id != ammo || c.count <= 0 || taken >= want) continue;
        const int take = std::min(want - taken, c.count);
        if (c.count - take <= 0) {
            ClearSlot(c.record);
        } else {
            SafeStore<std::int32_t>(c.record + re5::off::kSlotCount, c.count - take);
        }
        taken += take;
    }
    return taken;
}

// The Gatling's spin-up, for research (the user, 2026-11-22: "is there a way to make it spin faster?
// ... the animation before it shoots"): while it is held, its unit (uWp15, found among the player's
// pointers by its vtable) and the player's action and motion layers, logged when they change.
constexpr std::uintptr_t kVtableWp15 = 0x01032330;  // uWp15's vtable (static analysis 2026-11-22)
void DriveGatlingProbe(double now, const std::optional<std::string>& held) {
    struct Probe {
        std::uintptr_t unit = 0;
        double nextSearch = 0.0, lastAt = 0.0;
        int generation = -1, lines = 0;
        std::string last;
        bool missingLogged = false;
    };
    static std::array<Probe, 4> probes;
    Probe& p = probes[static_cast<std::size_t>(std::clamp(g_adapterSeat, 0, 3))];
    if (p.generation != g->matchGeneration) {
        p = {};
        p.generation = g->matchGeneration;
    }
    const auto player = engine::LocalPlayer();
    if (!player || !held || *held != "gatling") {
        p.unit = 0;
        return;
    }
    if (p.unit && ReadOr<std::uintptr_t>(p.unit, 0) != kVtableWp15) p.unit = 0;
    if (!p.unit && now >= p.nextSearch) {
        p.nextSearch = now + 1.0;
        for (std::size_t off = 0; off < 0x4000 && !p.unit; off += 4) {
            const auto ptr = ReadOr<std::uintptr_t>(player + off, 0);
            if (ptr < 0x00400000 || ptr > 0x7FFF0000 || (ptr & 3)) continue;
            if (ReadOr<std::uintptr_t>(ptr, 0) == kVtableWp15) {
                p.unit = ptr;
                RM_LOGI("gatling probe: its unit %08X at the player's +%zX", static_cast<unsigned>(ptr), off);
            }
        }
        if (!p.unit && !p.missingLogged) {
            p.missingLogged = true;
            RM_LOGI("gatling probe: no uWp15 among the player's pointers");
        }
    }
    if (!p.unit || p.lines >= 400 || now - p.lastAt < 0.1) return;
    const auto u = p.unit;
    char text[512];
    std::snprintf(text, sizeof(text),
                  "state %u, +10E0 %d, +1D4D %u, spin %.3f, +1D30 %.3f, counter %d, cadence %.3f | player %s, layers %04X@%.2f %04X@%.2f %04X@%.2f",
                  ReadOr<std::uint8_t>(u + 0x16, 0), ReadOr<std::int32_t>(u + 0x10E0, 0), ReadOr<std::uint8_t>(u + 0x1D4D, 0),
                  ReadOr<float>(u + 0x1D2C, 0.0f), ReadOr<float>(u + 0x1D30, 0.0f), ReadOr<std::int32_t>(u + 0x1D38, 0),
                  ReadOr<float>(u + 0x1D50, 0.0f), engine::CurrentActionName(player).c_str(),
                  ReadOr<std::uint16_t>(player + 0x380 + 4, 0xFFFF), ReadOr<float>(player + 0x380 + 0x24, 0.0f),
                  ReadOr<std::uint16_t>(player + 0x380 + 6 * 0xE0 + 4, 0xFFFF), ReadOr<float>(player + 0x380 + 6 * 0xE0 + 0x24, 0.0f),
                  ReadOr<std::uint16_t>(player + 0x380 + 7 * 0xE0 + 4, 0xFFFF), ReadOr<float>(player + 0x380 + 7 * 0xE0 + 0x24, 0.0f));
    if (p.last == text) return;
    p.last = text;
    p.lastAt = now;
    ++p.lines;
    RM_LOGI("gatling probe: %s, barrel %.2f", text, ReadOr<float>(u + 0x1D34, 0.0f));
}

// Each player's turn, every tick: the held gun's magazine (a free round, the bonus rounds after a
// reload), the rocket launcher's extra rockets, the Gatling's research log.
void DriveGunLevelPerks(double now) {
    rm::RunController& run = *g->run;
    if (!g->match.inMatch || !run.HasActiveRun() || run.phase() != rm::Phase::ArenaActive || !engine::Caps().inventory) return;
    LevelSeatState& s = LevelSeat();
    const auto held = EquippedWeaponBaseId();
    if (held && *held == "rocket_launcher") s.rocketHeldAt = now;
    DriveGatlingProbe(now, held);
    // The magazine.
    const std::uintptr_t slot = EquippedGunSlot();
    const std::uint32_t raw = slot ? ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0) : 0;
    const int count = slot ? ReadOr<std::int32_t>(slot + re5::off::kSlotCount, 0) : -1;
    if (slot != s.magSlot || raw != s.magItem) {
        s.magSlot = slot;
        s.magItem = raw;
        s.magCount = count;
    } else if (slot && s.magCount >= 0 && count != s.magCount) {
        const int last = s.magCount;
        s.magCount = count;
        const rm::WeaponBaseDef* w = WeaponForItem(raw);
        const GunLevel lv = w != nullptr ? RunGunLevel(w->id) : GunLevel{};
        if (w != nullptr && lv.steps > 0) {
            const rm::WeaponLevelPerks& pl = w->per_level;
            const int max = ReadOr<std::int32_t>(slot + re5::off::kSlotMax, 0);
            if (count == last - 1 && LevelChance(pl.free_round_pct, lv.steps)) {
                SafeStore<std::int32_t>(slot + re5::off::kSlotCount, count + 1);
                s.magCount = count + 1;
                if (LevelLog("free_round")) RM_LOGI("level perks: %s kept its round (%d)", w->id.c_str(), count + 1);
            } else if (count > last && pl.magazine > 0) {
                // The game's reload fills to the gun's own capacity (SyncGunMax raised the max by the bonus).
                const int bonus = pl.magazine * lv.steps;
                if (count == max - bonus && count < max) {
                    const bool infinite = (ReadOr<std::uint8_t>(slot + re5::off::kSlotLevelCapacity, 0) & re5::off::kSlotInfiniteBit) != 0;
                    const int got = infinite ? max - count : TakeAmmo(HeldAmmoItem(), max - count);
                    if (got > 0) {
                        SafeStore<std::int32_t>(slot + re5::off::kSlotCount, count + got);
                        s.magCount = count + got;
                    }
                    if (LevelLog("magazine")) {
                        RM_LOGI("level perks: %s reloaded to %d, +%d of its %d bonus rounds%s", w->id.c_str(), count, got, bonus,
                                infinite ? " (infinite)" : "");
                    }
                }
            }
        }
    } else {
        s.magCount = count;
    }
    // The rocket launcher: one more an arena every extra_every_levels levels, this long after the last is gone.
    if (s.rocketGeneration != g->matchGeneration) {
        s.rocketGeneration = g->matchGeneration;
        s.rocketsGiven = 1;  // the restock's (RestockWeapons)
        s.rocketSeen = false;
        s.rocketGoneSince = -1.0;
    }
    if (now < s.rocketNextCheck) return;
    s.rocketNextCheck = now + 0.5;
    const GunLevel rocket = RunGunLevel("rocket_launcher");
    const int every = rocket.perks().extra_every_levels;
    if (rocket.base == nullptr || every <= 0 || rocket.base->game_item < 0) return;
    const std::int64_t item = rocket.base->game_item;
    const auto owned = run.RestockWeaponItems();
    if (std::find(owned.begin(), owned.end(), item) == owned.end()) return;
    const int perArena = 1 + rocket.steps / every;
    if (g_inventoryBridge.Holds(item).value_or(true)) {
        s.rocketSeen = true;
        s.rocketGoneSince = -1.0;
        return;
    }
    if (!s.rocketSeen || s.rocketsGiven >= perArena) return;
    if (s.rocketGoneSince < 0.0) {
        s.rocketGoneSince = now;
        return;
    }
    if (now - s.rocketGoneSince < kRocketBackAfter) return;
    const int placed = GiveOrStash("rocket", item, 1);
    ++s.rocketsGiven;  // given or not, once: no retry every half second
    s.rocketGoneSince = -1.0;
    s.rocketSeen = false;
    RM_LOGI("level perks: rocket launcher %d of %d this arena %s", s.rocketsGiven, perArena, placed > 0 ? "given" : "had no room");
    if (placed > 0) g->toasts.Push("Rocket Launcher: " + std::to_string(s.rocketsGiven) + " of " + std::to_string(perArena) + " this arena");
}

// He turns to face a point at once, the game's way (engine::TurnTo); true when his rotation then
// faces it (within kFacingCone), which is what the game's melee prompt needs.
constexpr float kFacingCone = 0.94f;  // cos 20 degrees

bool FacePoint(std::uintptr_t local, const float at[3]) {
    const float dx = at[0] - ReadOr<float>(local + re5::off::kUnitPosition, 0.0f);
    const float dz = at[2] - ReadOr<float>(local + re5::off::kUnitPosition + 8, 0.0f);
    const float len = std::sqrt(dx * dx + dz * dz);
    if (len < 1.0f) return true;
    const float want = std::atan2(dx, dz);
    const bool turned = engine::TurnTo(local, want, 0);
    float fx = 0.0f, fz = 1.0f;
    const bool facing = PlayerFacing(local, fx, fz) && (fx * dx + fz * dz) / len >= kFacingCone;
    static int logged = 0;
    if (logged < 8 || (turned && !facing)) {
        ++logged;
        RM_LOGI("special: turn to %.2f %s; facing %.2f now (%s)", want, turned ? "done" : "refused", std::atan2(fx, fz),
                facing ? "on target" : "off target");
    }
    return facing;
}

// His own dodge plays over the move. A dodge still running after 1.5 s is ended (relax), so a
// dodge without its motion never holds him.
double g_dodgeAt = -1.0;
bool g_dodgeSeen = false;

void StartDodgeAnimation(std::uintptr_t local, const float toward[3]) {
    if (engine::StartDodge(local, toward)) {
        g_dodgeAt = Now();
        g_dodgeSeen = false;
    } else {
        static int refused = 0;
        if (refused++ < 3) RM_LOGI("special: no dodge animation (refused; current action %s)", engine::CurrentActionName(local).c_str());
    }
}

void WatchDodge(double now) {
    if (g_dodgeAt < 0.0) return;
    const auto local = engine::LocalPlayer();
    if (!local) {
        g_dodgeAt = -1.0;
        return;
    }
    const std::string action = engine::CurrentActionName(local);
    const bool dodging = action.rfind("cPlAction_pl_act_avoid", 0) == 0;
    if (dodging && !g_dodgeSeen) {
        g_dodgeSeen = true;
        RM_LOGI("special: dodge running as %s", action.c_str());
    }
    if (!dodging) {
        if (g_dodgeSeen || now - g_dodgeAt > 0.5) {
            if (!g_dodgeSeen) RM_LOGI("special: the dodge never started (current action %s)", action.c_str());
            g_dodgeAt = -1.0;
        }
        return;
    }
    if (now - g_dodgeAt > 1.5) {
        const bool back = engine::StartAction(local, re5::off::kPlActRelax, "cPlAction_pl_act_relax");
        RM_LOGW("special: dodge still running after 1.5 s (%s); back to relax: %s", action.c_str(), back ? "ok" : "refused");
        g_dodgeAt = -1.0;
    }
}

// ---- A computer partner (ROADMAP E22) -------------------------------------------------------------
// The game adds computer players itself: the Port stage's own code adds Josh with the game's
// add-player (slot 2, control 1) and places him at its story position (adapter.log 2026-11-03:
// he stood in wait near the map's origin all arena). The mod adds one the same way, next to the
// player. The add fills the save's player entry of the slot and game work's slot fields; the
// mod keeps copies and puts the save's back a second later (the new player reads its entry
// while it sets itself up) and game work's when the match is over, so nothing of it outlives
// the arena. Its class must be loaded with the stage, or the game ends ("Failed open file").
struct Partner {
    std::uintptr_t unit = 0;
    int slot = -1;
    int generation = -1;  // the match it was added in
    std::vector<std::uint8_t> saveCopy;
    double restoreSaveAt = -1.0;
    std::uint32_t gwBits = 0;
    std::int32_t gwControl = 0, gwSecond = 0, gwArg = 0;
    double addedAt = 0.0;
    int placeTries = 0;     // moves beside the player once the game has placed him
    double nextLogAt = 0.0;
    int logs = 0;
};
Partner g_partner;

// Josh's backup (the user, 2026-11-11: "while the partner is out it should give you your ammo and not
// your partners weapons ammo"): the game drops ammo for the partner's guns too. While the partner the
// mod added is in this match, ammo none of the player's guns takes is picked up as ammo for the gun
// in hand (else for the first gun in the grid that takes any). 0: kept as it is.
std::uint32_t PartnerAmmoSwap(std::uint32_t id) {
    if (!g_partner.unit || g_partner.generation != g->matchGeneration || !g->match.inMatch) return 0;
    static constexpr std::uint32_t kLauncherRounds[] = {0x0206, 0x0207, 0x0208, 0x020E, 0x020F, 0x0210};
    std::set<std::uint32_t> own;
    std::uint32_t first = 0;
    for (const GridCell& c : ReadGrid()) {
        if (!c.record || ItemStackMax(c.id) != 0) continue;  // guns only
        std::vector<std::uint32_t> takes;
        if (c.id == kItemGrenadeLauncher) {
            takes.assign(std::begin(kLauncherRounds), std::end(kLauncherRounds));  // any round it can load
        } else if (c.id != 0x010D) {  // the rocket launcher takes none
            if (const rm::WeaponBaseDef* w = WeaponForItem(c.id)) {
                if (const std::uint32_t a = AmmoItemFor(w->category)) takes.push_back(a);
            }
        }
        for (const std::uint32_t a : takes) {
            own.insert(a);
            if (first == 0) first = a;
        }
    }
    if (own.empty() || own.count(id)) return 0;
    const std::uint32_t held = HeldAmmoItem();
    return held != 0 && own.count(held) ? held : first;
}

constexpr double kPartnerPlaceAfter = 0.5;  // seconds: his setup puts him at the slot's own start first
constexpr float kPartnerBeside = 150.0f;    // he stands this far to the player's side
constexpr double kPartnerLogEvery = 3.0;

// The archive a player class loads from (0x007D5820: uPl04JoshCos1's is uPl04Josh).
std::string PlayerArchive(const std::string& cls) { return cls == "uPl04JoshCos1" ? "uPl04Josh" : cls; }

// Josh's Call for Backup: Sheva in her BSAA outfit (the add's character 1, costume 0). Her class
// loads with the stages of a run whose build has the special (UpdatePreloads).
struct Ally {
    int character;
    int costume;
    const char* cls;
};
constexpr Ally kBackupAlly = {1, 0, "uPl01ShebaNormal"};

// The ally class the run's build calls in, if any: the run's, or before it starts the build of the
// skin chosen in the menu.
const char* PartnerClassForRun() {
    rm::RunController& run = *g->run;
    const bool active = run.HasActiveRun();
    const rm::SkinDef* chosen = active ? nullptr : SelectedSkinDef(run);
    if (!active && chosen == nullptr) return nullptr;
    const rm::SkinBuild& build = active ? run.state().character.build : chosen->build;
    for (int slot = 0; slot < 2; ++slot) {
        if (build.Special(slot).kind == "backup") return kBackupAlly.cls;
    }
    return nullptr;
}

void RestorePartnerGameWork() {
    const auto gw = GameWorkPtr();
    if (!gw || g_partner.slot < 0) return;
    const std::size_t s = static_cast<std::size_t>(g_partner.slot) * 4;
    SafeStore<std::uint32_t>(gw + re5::off::kGameWorkPlayerBits, g_partner.gwBits);
    SafeStore<std::int32_t>(gw + re5::off::kGameWorkPlayerControl + s, g_partner.gwControl);
    SafeStore<std::int32_t>(gw + re5::off::kGameWorkPlayerSecond + s, g_partner.gwSecond);
    SafeStore<std::int32_t>(gw + re5::off::kGameWorkPlayerArg + s, g_partner.gwArg);
}

// Adds `character` in `costume` beside the local player; the unit, or 0 with the reason logged.
std::uintptr_t AddPartner(int character, int costume, const char* why) {
    const auto local = engine::LocalPlayer();
    const auto gw = GameWorkPtr();
    if (!local || !gw || !engine::Caps().partner) {
        RM_LOGW("partner: not added (%s): no player, game work or add-player", why);
        return 0;
    }
    if (g_partner.unit && g_partner.generation == g->matchGeneration) {
        RM_LOGI("partner: not added (%s): one is here already", why);
        return 0;
    }
    const std::string cls = engine::PlayerClassName(character, costume);
    if (cls.empty() || (resources::Available() && !resources::ArchiveLoaded(PlayerArchive(cls)))) {
        RM_LOGW("partner: not added (%s): %s (character %d, costume %d) is not loaded on this stage", why,
                cls.empty() ? "no class" : cls.c_str(), character, costume);
        return 0;
    }
    // A free slot: the Port stage's own Josh takes 2.
    const auto players = ReadOr<std::uintptr_t>(re5::addr::kSPlayerInstance, 0);
    int slot = -1;
    for (int s = 1; s < 4 && slot < 0; ++s) {
        if (players && ReadOr<std::uintptr_t>(players + re5::off::kSPlayerList + static_cast<std::size_t>(s) * 4, 1) == 0) slot = s;
    }
    if (slot < 0) {
        RM_LOGW("partner: not added (%s): no free player slot", why);
        return 0;
    }
    Partner p;
    p.slot = slot;
    p.saveCopy = engine::SavePlayerArea();
    if (p.saveCopy.empty()) {
        RM_LOGW("partner: not added (%s): the save's player entries are not readable", why);
        return 0;
    }
    const std::size_t s4 = static_cast<std::size_t>(slot) * 4;
    p.gwBits = ReadOr<std::uint32_t>(gw + re5::off::kGameWorkPlayerBits, 0);
    p.gwControl = ReadOr<std::int32_t>(gw + re5::off::kGameWorkPlayerControl + s4, 0);
    p.gwSecond = ReadOr<std::int32_t>(gw + re5::off::kGameWorkPlayerSecond + s4, 0);
    p.gwArg = ReadOr<std::int32_t>(gw + re5::off::kGameWorkPlayerArg + s4, 0);
    const std::uintptr_t unit = engine::AddPlayer(slot, character, costume);
    if (!unit) {
        engine::RestorePlayerArea(p.saveCopy);
        RM_LOGW("partner: not added (%s): the game refused %s in slot %d", why, cls.c_str(), slot);
        return 0;
    }
    // Beside the player (as the stage code places its Josh: the position before his first update).
    float fx = 0.0f, fz = 1.0f;
    PlayerFacing(local, fx, fz);
    const float at[3] = {ReadOr<float>(local + re5::off::kUnitPosition, 0.0f) - fz * 120.0f,
                         ReadOr<float>(local + re5::off::kUnitPosition + 4, 0.0f),
                         ReadOr<float>(local + re5::off::kUnitPosition + 8, 0.0f) + fx * 120.0f};
    for (int k = 0; k < 3; ++k) SafeStore<float>(unit + re5::off::kUnitPosition + static_cast<std::size_t>(k) * 4, at[k]);
    SafeStore<std::uint32_t>(unit + re5::off::kPlayerAddFlags, ReadOr<std::uint32_t>(unit + re5::off::kPlayerAddFlags, 0) | 1u);
    p.unit = unit;
    p.generation = g->matchGeneration;
    p.addedAt = Now();
    p.restoreSaveAt = Now() + 1.0;
    p.nextLogAt = Now() + kPartnerPlaceAfter;
    g_partner = std::move(p);
    SetPartnerUnit(unit);
    RM_LOGI("partner: %s (character %d, costume %d) added in slot %d at %.0f %.0f %.0f (%s): control %d, hp %d", cls.c_str(), character,
            costume, slot, at[0], at[1], at[2], why, ReadOr<std::int32_t>(unit + re5::off::kPlayerControl, -1),
            engine::ReadHp(unit) ? engine::ReadHp(unit)->hp : -1);
    return unit;
}

// Each tick: once the game has placed him (at the slot's own start, tens of metres away: adapter.log
// 2026-11-03) he is moved beside the player; the save's entries go back once he has set himself
// up; game work's slot fields when his match is over. His state is logged every few seconds.
void DrivePartner(double now) {
    if (g_partner.slot < 0) return;
    const auto local = engine::LocalPlayer();
    const auto hp = g_partner.unit ? engine::ReadHp(g_partner.unit) : std::nullopt;
    if (local && hp && g->match.inMatch && g->matchGeneration == g_partner.generation) {
        float me[3], him[3];
        for (int k = 0; k < 3; ++k) {
            me[k] = ReadOr<float>(local + re5::off::kUnitPosition + static_cast<std::size_t>(k) * 4, 0.0f);
            him[k] = ReadOr<float>(g_partner.unit + re5::off::kUnitPosition + static_cast<std::size_t>(k) * 4, 0.0f);
        }
        const float away = Horizontal(me, him);
        if (g_partner.placeTries < 3 && now - g_partner.addedAt >= kPartnerPlaceAfter && away > 2.0f * kPartnerBeside) {
            ++g_partner.placeTries;
            float fx = 0.0f, fz = 1.0f;
            PlayerFacing(local, fx, fz);
            const float to[3] = {me[0] - fz * kPartnerBeside, me[1], me[2] + fx * kPartnerBeside};
            const int copies = engine::WarpUnit(g_partner.unit, to);
            RM_LOGI("partner: %.1f m away at %.0f %.0f %.0f; moved beside the player (%d copies)", away / 100.0f, him[0], him[1], him[2],
                    copies);
        }
        if (now >= g_partner.nextLogAt && g_partner.logs < 40) {
            g_partner.nextLogAt = now + kPartnerLogEvery;
            ++g_partner.logs;
            const auto mine = engine::ReadHp(local);
            RM_LOGI("partner: %.1f m from the player (player at %.0f %.0f %.0f, hp %d, %s), %s, hp %d/%d", away / 100.0f, me[0], me[1],
                    me[2], mine ? mine->hp : -1, engine::CurrentActionName(local).c_str(), engine::CurrentActionName(g_partner.unit).c_str(),
                    hp->hp, hp->max);
        }
    }
    if (g_partner.restoreSaveAt >= 0.0 && now >= g_partner.restoreSaveAt) {
        g_partner.restoreSaveAt = -1.0;
        const bool ok = engine::RestorePlayerArea(g_partner.saveCopy);
        RM_LOGI("partner: the save's player entries put back: %s", ok ? "ok" : "FAILED");
    }
    if (!g->match.inMatch || g->matchGeneration != g_partner.generation) {
        if (g_partner.restoreSaveAt >= 0.0) engine::RestorePlayerArea(g_partner.saveCopy);
        RestorePartnerGameWork();
        RM_LOGI("partner: match over; game work's slot %d put back", g_partner.slot);
        g_partner = {};
        SetPartnerUnit(0);
    }
}

// ---- Borrowed boss moves -------------------------------------------------------------------------
// A special plays the matching boss's own moves on the player (user playtest 2026-11-03: "the
// ability doesn't get her twin smg out and do the sweep like in the campaign"; "wesker has in the
// campaign animations, try to use them"): the boss Jill's (uEm84) WideFire on the playable Jill,
// the boss Wesker's (uEm80) dash-strike, kick and knee on his. Every player model shares one
// skeleton and these lists' tracks name its bones (checked offline: em84atk uses exactly the bone
// ids of Jill's own pl02action, em80 all of Wesker's pl03action but two). Their archive loads with
// the run's stages (UpdatePreloads); a move looks its list up (never loads it), binds it to a free
// motion list slot of the player's model through the game's own setter, puts the player in a
// hold (the player's test action: no motion of its own, never done by itself) and plays the
// steps on the body layer; after the last one the player is back to relax. While it holds, the
// action's "done" bit stays clear, so the stick does not end it. Anything missing, a list whose
// body tracks do not reach the model's joints, or a hold the game refuses leaves the move as it
// was before (the dodge, or no animation), with a log line saying why.
struct BossMotionSource {
    const char* character;  // the run's character id
    const char* archive;    // loaded with the run's stages
    const char* list;
};
constexpr BossMotionSource kBossMotions[] = {
    {"jill", "uEm84", "pawn\\em\\em84\\motion\\em84atk"},
    {"wesker", "uEm80", "pawn\\em\\em80\\motion\\em80"},
};
const char* const kHoldClass = "cPlAction_pl_act_test";
// A hit the game gives no reaction (its player hit dispatcher 0x00B7B730: the hit record at
// +0x129C, flag 0x40000000 at its +0x3C, with +0x2D7C bit 8 clear) starts setEventAct_wait (0x84),
// which ends itself at once. It cut Twin Fury's sweep twice in the mod's own runs (2026-11-05, no
// damage logged); a move in progress plays on through it.
const char* const kHitBlipClass = "cPlAction_pl_act_setEventAct_wait";
constexpr float kBossMotionBlend = 10.0f;    // frames, the bosses' own blend
// The body's tracks (bone ids under 64: spine, limbs, head) must reach the model's joints; the
// rest are clothing a costume may not have (Midnight Wesker: 141 of the dash's 200 tracks map,
// user playtest 2026-11-03), which the game skips for his own motions too.
constexpr float kBossMotionMinFit = 0.95f;
constexpr double kBossHoldWait = 0.4;        // seconds for the hold to start
constexpr double kBossHoldRetry = 0.05;      // seconds between its requests while it has not
constexpr int kBossBlipLimit = 3;            // no-reaction hits a boss move plays on through
constexpr double kBossMoveLimit = 8.0;       // seconds: a sequence never holds the player longer

struct BossStep {
    int index;    // into its list
    float speed;  // the motion's play rate
    const char* list = nullptr;  // its list (nullptr: the character's boss list, kBossMotions)
    int arm = -1;                // Uroboros: his arm's motion (kUroArmAtk) played with it, -1 none
    int form = 0;                // Uroboros: 1 his body put on as it begins, -1 his own back
    float lands = 0.0f;          // Uroboros: the share of the motion at which its hit lands (0: none)
    int fx = -1;                 // Uroboros: the boss's own effect for the action (effect\efl\em\em82\em82NN) as it begins
    int fx2 = -1;                // ... and a second one
};
// Uroboros Wesker's own parts (uEm82.arc, uEm8c.arc; research/re5-engine-map.md "Uroboros Wesker on the player"): his
// body (em8200: Wesker's rig without the right arm, its bone 237 at that shoulder), his arm (em8c00, the mass the boss
// attaches to his root as a unit of its own, uEm8c) and their motion lists. The boss's actions play them in pairs (their
// starts, static 2026-11-24): cEm82AtkArmAttack 0x204 on his body with cEm8cAtkArmAttack 0x208 on the arm, both 319
// frames; GroundHitStart 0x208 / 0x228 and GroundHitEnd 0x20A / 0x22A; Shield 0x201 / 0x201; ArmLoop 0x203 / 0x205;
// ArmReturn 0x207 / 0x20B; the arm's wait em8c_nml 0x00. What each looks like was checked on their skeletons offline
// (stick-figure sheets: the lash throws the mass ahead, the slam brings it down on the floor at its end).
constexpr const char* kUroArchiveBody = "uEm82";
constexpr const char* kUroArchiveArm = "uEm8c";
constexpr const char* kUroBodyModel = "pawn\\em\\em82\\model\\em8200";
constexpr const char* kUroArmModel = "pawn\\em\\em8c\\model\\em8c00";
constexpr const char* kUroBodyAtk = "pawn\\em\\em82\\motion\\em82atk";
constexpr const char* kUroArmAtk = "pawn\\em\\em8c\\motion\\em8c_atk";
constexpr const char* kUroArmNml = "pawn\\em\\em8c\\motion\\em8c_nml";
constexpr int kUroArmWait = 0x00;
// The arm's joints his body moves (uEm8c's start, 0x0094FED0, its table 0x0111C3A0: the arm's own bone id, his): its
// motions animate only the arm itself, so without them it stood at his feet (the user's run 2026-11-24 18:03: "uroboros
// limb is not attached").
constexpr engine::JointLink kUroArmLinks[] = {{1, 1}, {2, 2}, {5, 5}, {6, 237}, {10, 10}, {11, 11}, {12, 12}};
constexpr int kUroArmLinkCount = static_cast<int>(sizeof(kUroArmLinks) / sizeof(kUroArmLinks[0]));
alignas(16) unsigned char g_uroArmLinks[kUroArmLinkCount * 0x30] = {};
// The moves (the bosses' own motion ids, all in their first list: cEm84ActWideFire 0x0A ready,
// 0x0D the sweep). The boss Wesker's, from his actions' starts (0x00917D60.. 0x0091BC30): a shift
// (his high-speed move) begins with 0x1C and moves in 0x1B (cEm80ActAtkSH_F, _NeeSt,
// SH_Escape), stops with 0x20 (AtkSH_Stop); 0x24 is the knee out of a shift (AtkSH_Nee); his
// kicks are 0xC8, 0xC9, 0xCA (AtkKick) and 0xDE (AtkLowKick). 0x72 is cEm80ActHiza, a kneel, and
// 0x77 / 0x75 his stagger (Shrink): the lunge played the kneel (user playtest 2026-11-04: "falls
// on his knees"), and the dash 0x1B after he had already moved, which looked like its start.
// The mod's dash is instant, so it plays the shift's stop as he arrives; the lunge his knee.
const std::vector<BossStep>* BossSteps(const std::string& move) {
    static const std::vector<BossStep> sweep = {{0x0A, 2.0f}, {0x0D, 2.0f}};
    static const std::vector<BossStep> dash = {{0x20, 1.5f}};
    static const std::vector<BossStep> knee = {{0x24, 1.6f}};
    static const std::vector<BossStep> kick = {{0xC9, 1.6f}};
    // The transformation (the Uroboros Virus). Its second version (2026-11-24, the user: "I want him to transform into
    // uroboros wesker, have animations, actually work instead we have a crust"): the boss Wesker's kneel as himself
    // (cEm80ActHiza's 0x72), then his Uroboros body on (form 1) as the mass wraps him (Shield), the mass raised (ArmLoop)
    // and brought down (ArmReturn), where its blast lands: about 4 s at 60 frames a second. Its end: the mass folds in
    // (Shield) and his own body is back as he rises (cEm80ActHiza's 0x75). The strikes take turns: the lash (ArmAttack,
    // the mass thrown ahead; it lands at 42 percent), the slam (GroundHitStart, down on the floor at its end, then
    // GroundHitEnd) and the javelin (JavelinThrow, the mass speared far ahead at 55 percent). Without his body's archives in memory the first version plays: the kneel (0x72 down, 0x73 the
    // kneeling loop, 0x75 up), his stagger (cEm80ActShrink's 0x77) and recovery at its end, and his first kick (0xC8)
    // as the strike, his facing held (0xCA turned him round: "spins him 180 degrees").
    // Each with the effects the boss's own action starts (their starts, static 2026-11-24: cEm8cAtkArmUp em820E,
    // cEm8cAtkShield em820A (0x00950810 (10)), cEm8cAtkArmAttack em8212 (0x00950810 (0x12) in mode 1), cEm8cAtkArmReturn
    // em8233, cEm8cAtkGroundHitEnd em821F, cEm82AtkJavelinThrow em8226 (0x00924750 (0x26)) and em823D).
    static const std::vector<BossStep> transform = {{0x72, 2.0f},
                                                    {0x01, 1.8f, kUroBodyAtk, 0x01, 1, 0.0f, 0x0A},
                                                    {0x03, 3.0f, kUroBodyAtk, 0x05, 0, 0.0f, 0x0E},
                                                    {0x07, 1.8f, kUroBodyAtk, 0x0B, 0, 0.45f, 0x33}};
    static const std::vector<BossStep> revert = {{0x01, 1.8f, kUroBodyAtk, 0x01, 0, 0.0f, 0x0A}, {0x75, 1.4f, nullptr, -1, -1}};
    static const std::vector<BossStep> lash = {{0x04, 2.2f, kUroBodyAtk, 0x08, 0, 0.42f, 0x12}};
    static const std::vector<BossStep> slam = {{0x08, 2.4f, kUroBodyAtk, 0x28, 0, 0.93f}, {0x0A, 2.6f, kUroBodyAtk, 0x2A, 0, 0.0f, 0x1F}};
    static const std::vector<BossStep> javelin = {{0x00, 2.2f, kUroBodyAtk, 0x00, 0, 0.55f, 0x26, 0x3D}};
    static const std::vector<BossStep> transformPlain = {{0x72, 1.4f}, {0x73, 1.5f}, {0x75, 1.3f}};
    static const std::vector<BossStep> revertPlain = {{0x77, 1.6f}, {0x75, 1.4f}};
    static const std::vector<BossStep> strike = {{0xC8, 1.8f}};
    if (move == "transform") return &transform;
    if (move == "uroboros_revert") return &revert;
    if (move == "uroboros_lash") return &lash;
    if (move == "uroboros_slam") return &slam;
    if (move == "uroboros_javelin") return &javelin;
    if (move == "transform_plain") return &transformPlain;
    if (move == "uroboros_revert_plain") return &revertPlain;
    if (move == "uroboros_strike") return &strike;
    if (move == "dual_smg") return &sweep;
    if (move == "dash") return &dash;
    if (move == "lunge") return &knee;
    if (move == "burst") return &kick;
    return nullptr;
}
// The step of the sweep during which her shots land (dual_smg).
constexpr std::size_t kSweepFireStep = 1;

struct BossMove {
    std::string move;  // empty: none
    std::vector<BossStep> steps;
    std::size_t step = 0;
    std::vector<int> slots;             // each step's motion list slot
    std::vector<std::uintptr_t> lists;  // what each step's slot must still hold (the game may give it another list)
    bool landed = false;                // the step's hit has landed (BossStep::lands)
    bool playing = false;  // the hold is on and a step plays
    std::string from;      // the player's action when the hold was asked for
    int requests = 0;      // the hold's requests until it ran
    double requestedAt = 0.0;
    const char* retry = "not asked again yet";  // developer trace: the last retry
    double blipAt = 0.0;   // playing: when a no-reaction hit took the hold away (0: it has not)
    int blips = 0;
    double start = 0.0;
    double stepAt = 0.0;
    float lastFrame = 0.0f;
    float origin[3] = {};
};
BossMove g_boss;

const BossMotionSource* BossSourceFor(const std::string& character) {
    for (const BossMotionSource& s : kBossMotions) {
        if (character == s.character) return &s;
    }
    return nullptr;
}

// The boss archive the run's build plays moves from, if any (for the preloads): the run's, or
// before it starts (its first stage loads first) the build of the skin chosen in the menu.
const char* BossArchiveForRun() {
    rm::RunController& run = *g->run;
    const bool active = run.HasActiveRun();
    const rm::SkinDef* chosen = active ? nullptr : SelectedSkinDef(run);
    const BossMotionSource* source = BossSourceFor(active ? run.state().character_id : SelectedCharacterId(run));
    if (source == nullptr || (!active && chosen == nullptr)) return nullptr;
    const rm::SkinBuild& build = active ? run.state().character.build : chosen->build;
    for (int slot = 0; slot < 2; ++slot) {
        if (BossSteps(build.Special(slot).kind) != nullptr) return source->archive;
    }
    return nullptr;
}

bool BossMoveFiring() { return g_boss.playing && g_boss.step == kSweepFireStep && g_boss.move == "dual_smg"; }
bool BossMoveActive() { return !g_boss.move.empty(); }

// Clears the player's "action done" bit (+0x2D7C bit 28).
void ClearActionDone(std::uintptr_t local) {
    const auto flags = ReadOr<std::uint32_t>(local + re5::off::kPlayerActionFlags, 0);
    if (flags & re5::off::kActionDone) SafeStore<std::uint32_t>(local + re5::off::kPlayerActionFlags, flags & ~re5::off::kActionDone);
}

void EndBossMove(std::uintptr_t local, const char* why) {
    if (g_boss.move.empty()) return;
    std::string back = "left to the game";
    if (local && engine::CurrentActionName(local) == kHoldClass) {
        // The hold never ends by itself: relax, else wait, so the player is never left in it.
        if (engine::StartAction(local, re5::off::kPlActRelax, "cPlAction_pl_act_relax")) back = "back to relax";
        else if (engine::StartAction(local, 0, "cPlAction_pl_act_wait")) back = "relax refused, back to wait";
        else back = "relax and wait refused";
    }
    float drift = 0.0f;
    if (local) {
        const float at[3] = {ReadOr<float>(local + re5::off::kUnitPosition, 0.0f), 0.0f, ReadOr<float>(local + re5::off::kUnitPosition + 8, 0.0f)};
        drift = Horizontal(g_boss.origin, at);
    }
    RM_LOGI("special: boss move %s over (%s) after %.2f s, step %zu of %zu, %.1f m from where it began; %s", g_boss.move.c_str(),
            why, Now() - g_boss.start, std::min(g_boss.step + 1, g_boss.steps.size()), g_boss.steps.size(), drift / 100.0f,
            back.c_str());
    g_boss = {};
}

// Starts the borrowed version of `move` (true), or says why not (false: the caller's own way).
bool StartBossMove(std::uintptr_t local, const std::string& move, double now) {
    const std::vector<BossStep>* steps = BossSteps(move);
    const BossMotionSource* source = BossSourceFor(g->run->state().character_id);
    if (steps == nullptr || source == nullptr || !local) return false;
    auto refuse = [&](const std::string& why) {
        static std::map<std::string, int> said;
        if (said[move + why]++ < 2) RM_LOGI("special: no boss move for %s (%s)", move.c_str(), why.c_str());
        return false;
    };
    if (!engine::Caps().motions) return refuse("motion signatures missing");
    std::vector<int> slots;
    std::vector<std::uintptr_t> lists;
    bool formChanges = false;  // a step changes his model (Uroboros): the steps from it on play on the other one
    for (const BossStep& s : *steps) {
        formChanges = formChanges || s.form != 0;
        // Each step's list (the boss's, or Uroboros Wesker's body's), bound once.
        const char* path = s.list != nullptr ? s.list : source->list;
        const char* archive = s.list != nullptr ? kUroArchiveBody : source->archive;
        if (resources::Available() && !resources::ArchiveLoaded(archive)) return refuse(std::string(archive) + " not loaded");
        const std::uintptr_t list = engine::LoadedMotionList(path);
        if (!list) return refuse(std::string(path) + " not in memory");
        const int slot = engine::BindMotionList(local, list);
        engine::ReleaseResource(list);  // the slot holds its own reference now
        if (slot < 0) return refuse("no free motion list slot");
        slots.push_back(slot);
        lists.push_back(list);
        const auto fit = engine::CheckMotion(local, slot, s.index);
        if (!fit || fit->bodyTracks == 0) return refuse("motion " + std::to_string(s.index) + " missing");
        const float share = static_cast<float>(fit->bodyMapped) / static_cast<float>(fit->bodyTracks);
        static std::set<std::string> logged;
        if (logged.insert(move + std::to_string(s.index)).second) {
            RM_LOGI("special: boss motion %s %02X: %d of %d body tracks and %d of %d in all reach %s's joints, %.0f frames (slot %d)",
                    path, s.index, fit->bodyMapped, fit->bodyTracks, fit->mapped, fit->tracks,
                    engine::ClassName(local).c_str(), fit->frames, slot);
        }
        // Uroboros Wesker's own motions (s.list) also animate his arm's bones (7..9, 24..39), which his body leaves to the
        // arm unit (41 of 60 on em8200, the user's run 2026-11-24 18:03: every strike and his end were refused).
        if (share < kBossMotionMinFit && !formChanges && s.list == nullptr) {
            return refuse("motion " + std::to_string(s.index) + " does not fit the model");
        }
    }
    engine::EnsureHoldStartClearsDone(local);
    const std::string from = engine::CurrentActionName(local);
    const auto requestBefore = ReadOr<std::int32_t>(local + re5::off::kCharActionRequest, 0);
    const auto pendingBefore = ReadOr<std::uint8_t>(local + re5::off::kCharActionPending, 0);
    if (!engine::StartAction(local, re5::off::kPlActHold, kHoldClass)) {
        return refuse("the hold was refused (current action " + from + ")");
    }
    if (g->settings.developerMode) {
        RM_LOGI("special: the hold asked for from %s: request %d (pending %d) -> %d, previous %d, pending %d, now %s", from.c_str(),
                requestBefore, pendingBefore, ReadOr<std::int32_t>(local + re5::off::kCharActionRequest, 0),
                ReadOr<std::int32_t>(local + re5::off::kCharActionPrevRequest, 0),
                ReadOr<std::uint8_t>(local + re5::off::kCharActionPending, 0), engine::CurrentActionName(local).c_str());
    }
    // Standing still, her wait action is done (+0x2D7C bit 28) and the game asks for wait again every
    // frame (the mod's own runs, 2026-11-05: request 0, flags 10001000; the hold never started):
    // the bit is cleared until the hold runs.
    ClearActionDone(local);
    EndBossMove(0, "replaced");
    g_boss.move = move;
    g_boss.steps = *steps;
    g_boss.slots = slots;
    g_boss.lists = lists;
    g_boss.from = from;
    g_boss.requests = 1;
    g_boss.requestedAt = now;
    g_boss.start = now;
    g_boss.stepAt = now;
    for (int k = 0; k < 3; ++k) g_boss.origin[k] = ReadOr<float>(local + re5::off::kUnitPosition + k * 4, 0.0f);
    return true;
}

// Uroboros Wesker's part of a step (below): its form and arm as it begins, its hit as it lands.
void BossStepBegins(std::uintptr_t local, const BossStep& s, double now);
void BossStepLands(std::uintptr_t local, const BossStep& s, double now);

// Each tick: the hold starts the first step; a step that has ended starts the next; the player
// is back to relax after the last. A hit, a grab or a death (another action) ends it.
void StepBossMove(double now) {
    if (g_boss.move.empty()) return;
    const auto local = engine::LocalPlayer();
    if (!local) {
        g_boss = {};
        return;
    }
    const std::string action = engine::CurrentActionName(local);
    if (g_boss.playing && action == kHoldClass && g_boss.blipAt > 0.0) {
        RM_LOGI("special: the hold is back after a no-reaction hit, %.2f s", now - g_boss.blipAt);
        g_boss.blipAt = 0.0;
    }
    if (g_boss.playing && action != kHoldClass && (action == kHitBlipClass || (g_boss.blipAt > 0.0 && action == "cPlAction_pl_act_wait"))) {
        // A no-reaction hit (kHitBlipClass), or the wait it drops to: the hold is asked for again
        // for a little while and the step plays on (its motion is checked once the hold is back).
        if (g_boss.blipAt <= 0.0) {
            g_boss.blipAt = now;
            g_boss.requestedAt = 0.0;
            ++g_boss.blips;
            RM_LOGI("special: a no-reaction hit (%s) during %s step %zu; the hold is asked for again", action.c_str(),
                    g_boss.move.c_str(), g_boss.step + 1);
        }
        if (now - g_boss.blipAt <= kBossHoldWait && g_boss.blips <= kBossBlipLimit) {
            if (now - g_boss.requestedAt >= kBossHoldRetry && engine::StartAction(local, re5::off::kPlActHold, kHoldClass)) {
                g_boss.requestedAt = now;
            }
            ClearActionDone(local);
            return;
        }
    }
    if (action != kHoldClass) {
        // Until the hold runs, the bit that makes the game ask for wait again stays clear, and while
        // she is still in the action she was in (or the wait the game dropped her to), the hold is
        // asked for again every 0.05 s. The game took the request, started the hold and asked for
        // wait the same frame (2026-11-05: the hold in +0x10E4, nothing pending); the hold's start
        // now clears the done bit itself (engine::EnsureHoldStartClearsDone). Another action (a
        // hit) is never cut.
        if (!g_boss.playing) {
            ClearActionDone(local);
            g_boss.retry = "not asked this tick";
            if (now - g_boss.requestedAt >= kBossHoldRetry) {
                g_boss.requestedAt = now;
                if (action != g_boss.from && action != "cPlAction_pl_act_wait") {
                    g_boss.retry = "not asked again (another action)";
                } else if (engine::StartAction(local, re5::off::kPlActHold, kHoldClass)) {
                    ++g_boss.requests;
                    g_boss.retry = "asked again";
                    ClearActionDone(local);
                } else {
                    g_boss.retry = "asked again, refused";
                }
            }
        }
        if (!g_boss.playing && g->settings.developerMode) {
            // Developer: what stands in the hold's way (it never started in the mod's own runs,
            // 2026-11-05, while it did in the user's).
            // Every tick: a request the step took moves to the previous one and clears pending; one
            // written over before the step leaves both.
            RM_LOGI("special: waiting for the hold: action %s (asked from %s; %s), request %d, previous %d, pending %d, flags %08X, %.3f s",
                    action.c_str(), g_boss.from.c_str(), g_boss.retry, ReadOr<std::int32_t>(local + re5::off::kCharActionRequest, 0),
                    ReadOr<std::int32_t>(local + re5::off::kCharActionPrevRequest, 0),
                    ReadOr<std::uint8_t>(local + re5::off::kCharActionPending, 0),
                    ReadOr<std::uint32_t>(local + re5::off::kPlayerActionFlags, 0), now - g_boss.start);
        }
        if (g_boss.playing || now - g_boss.start > kBossHoldWait) {
            EndBossMove(local, g_boss.playing ? ("interrupted: " + action).c_str()
                                              : ("the hold never started: " + action + ", " + std::to_string(g_boss.requests) + " requests").c_str());
        }
        return;
    }
    if (now - g_boss.start > kBossMoveLimit) {
        EndBossMove(local, "time limit");
        return;
    }
    // The hold is never done by itself; a "done" bit left from the action before would let the
    // stick end it.
    ClearActionDone(local);
    const BossStep& s = g_boss.steps[g_boss.step];
    const int slot = g_boss.slots[g_boss.step];
    const unsigned id = static_cast<unsigned>(slot) << 8 | static_cast<unsigned>(s.index);
    if (ReadOr<std::uintptr_t>(local + re5::off::kMotionLists + static_cast<std::size_t>(slot) * 4, 0) != g_boss.lists[g_boss.step]) {
        EndBossMove(local, "its motion list slot was given another list");
        return;
    }
    if (!g_boss.playing) {
        BossStepBegins(local, s, now);
        if (!engine::PlayMotion(local, slot, s.index, kBossMotionBlend, s.speed)) {
            EndBossMove(local, "the motion was refused");
            return;
        }
        g_boss.playing = true;
        g_boss.stepAt = now;
        g_boss.lastFrame = 0.0f;
        if (g_boss.requests > 1) {
            RM_LOGI("special: the hold ran after %d requests, %.2f s", g_boss.requests, now - g_boss.start);
        }
        return;
    }
    const auto body = engine::ReadBodyMotion(local);
    if (!body || body->id != static_cast<int>(id)) {
        EndBossMove(local, "another motion took over");
        return;
    }
    // Its hit lands at its share of the motion (or as it ends).
    if (s.lands > 0.0f && !g_boss.landed && body->frames > 0.0f && body->frame >= s.lands * body->frames) {
        g_boss.landed = true;
        BossStepLands(local, s, now);
    }
    // Played once it holds its last frame; a frame going back means it started over: also done.
    const bool wrapped = body->frame + 1.0f < g_boss.lastFrame;
    g_boss.lastFrame = body->frame;
    if (!wrapped && body->frames > 0.0f && body->frame < body->frames - 1.0f) return;
    if (s.lands > 0.0f && !g_boss.landed) {
        g_boss.landed = true;
        BossStepLands(local, s, now);
    }
    static int timed = 0;
    if (timed++ < 12) {
        RM_LOGI("special: boss motion %02X done: %.0f frames in %.2f s at speed %.1f", s.index, body->frames, now - g_boss.stepAt, s.speed);
    }
    if (++g_boss.step >= g_boss.steps.size()) {
        EndBossMove(local, "done");
        return;
    }
    const BossStep& next = g_boss.steps[g_boss.step];
    BossStepBegins(local, next, now);
    if (!engine::PlayMotion(local, g_boss.slots[g_boss.step], next.index, kBossMotionBlend, next.speed)) {
        EndBossMove(local, "the next motion was refused");
        return;
    }
    g_boss.stepAt = now;
    g_boss.lastFrame = 0.0f;
    g_boss.landed = false;
}

void DeniedNotice(double now, const std::string& what, const rm::SpecialState& state) {
    if (now < g_specialDeniedUntil) return;
    g->notice = what + (state.arenas_left > 0 ? "   NOT THIS ARENA" : "   NOT READY");
    g->noticeUntil = now + 1.5;
    g_specialDeniedUntil = now + 1.0;
}

void StartDashMove(double now, const rm::SkinSpecial& sp, std::uintptr_t local, const char* source) {
    rm::RunController& run = *g->run;
    const float dashDistance = static_cast<float>(sp.power > 0.0 ? sp.power : 5.0) * 100.0f;
    const DashPlan plan = PlanDash(local, dashDistance);
    const rm::Status used = run.UseSpecial(now, plan.move == "lunge" ? kLungeCooldown : 1.0, 0);
    if (!used.ok()) {
        DeniedNotice(now, Upper(plan.move), run.Special(now, 0));
        return;
    }
    EndSpecialMove("replaced");
    g_move.kind = sp.kind;
    g_move.move = plan.move;
    g_move.start = now;
    for (int k = 0; k < 3; ++k) {
        g_move.origin[k] = ReadOr<float>(local + re5::off::kUnitPosition + k * 4, 0.0f);
        g_move.end[k] = plan.end[k];
    }
    float toward[3] = {plan.end[0], plan.end[1], plan.end[2]};
    if (plan.move == "lunge") {
        g_move.until = now + kLungeSeconds;
        g_move.victim = plan.target;
        g_move.victimStaggered = plan.staggered;
        for (int k = 0; k < 3; ++k) toward[k] = ReadOr<float>(plan.target + re5::off::kUnitPosition + k * 4, toward[k]);
        RM_LOGI("special: lunge %.1f m (%s) [%s]", plan.distance / 100.0f, plan.why.c_str(), source);
        // He faces it before his forward dodge, so he dashes in the way he looks.
        FacePoint(local, toward);
    } else {
        g_move.until = now + kDashSeconds;
        // Everyone on the line he runs through is hit as he passes.
        std::string results;
        const float len = Horizontal(g_move.origin, g_move.end);
        if (len > 1.0f) {
            const float ux = (g_move.end[0] - g_move.origin[0]) / len, uz = (g_move.end[2] - g_move.origin[2]) / len;
            for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
                if (e.hp <= 0) continue;
                const float ex = ReadOr<float>(e.object + re5::off::kUnitPosition, 0.0f) - g_move.origin[0];
                const float ey = ReadOr<float>(e.object + re5::off::kUnitPosition + 4, 0.0f) - g_move.origin[1];
                const float ez = ReadOr<float>(e.object + re5::off::kUnitPosition + 8, 0.0f) - g_move.origin[2];
                const float along = ex * ux + ez * uz;
                const float off = std::fabs(ex * uz - ez * ux);
                if (along < 0.0f || along > len + kDashHitRadius || off > kDashHitRadius || std::fabs(ey) > kMaxStep) continue;
                results += " " + StrikeEnemy(e.object, kDashDamage, re5::off::kEm10DmgYoroke, now);
            }
        } else {
            float fx = 0.0f, fz = 1.0f;
            PlayerFacing(local, fx, fz);
            toward[0] = g_move.origin[0] + fx * 300.0f;
            toward[2] = g_move.origin[2] + fz * 300.0f;
        }
        RM_LOGI("special: dash %.1f of %.1f m (%s)%s%s [%s]", plan.distance / 100.0f, dashDistance / 100.0f, plan.why.c_str(),
                results.empty() ? "" : ", hits:", results.c_str(), source);
    }
    // The boss Wesker's dash-strike; without it, his own forward dodge.
    g_move.borrowed = StartBossMove(local, plan.move, now);
    if (!g_move.borrowed) StartDodgeAnimation(local, toward);
    g->notice = Upper(plan.move);
    g->noticeUntil = now + 1.2;
}

void StartBurst(double now, const rm::SkinSpecial& sp, std::uintptr_t local, int slot, const char* source) {
    rm::RunController& run = *g->run;
    const rm::Status used = run.UseSpecial(now, 1.0, slot);
    if (!used.ok()) {
        DeniedNotice(now, Upper(Plain(sp.name)), run.Special(now, slot));
        return;
    }
    g_burstUntil = now + kBurstSeconds;
    const int damage = static_cast<int>(sp.power > 0.0 ? sp.power : kBurstDamage);
    const float py = ReadOr<float>(local + re5::off::kUnitPosition + 4, 0.0f);
    std::string results;
    for (const auto& [enemy, d] : EnemiesAround(local, kBurstRadius, -1.0f, 0.0f, 1.0f)) {
        (void)d;
        if (std::fabs(ReadOr<float>(enemy + re5::off::kUnitPosition + 4, 0.0f) - py) > kMaxStep) continue;
        results += " " + StrikeEnemy(enemy, damage, re5::off::kEm10DmgFlyoff, now);
    }
    RM_LOGI("special: burst:%s [%s]", results.empty() ? " nobody in reach" : results.c_str(), source);
    // The boss Wesker's kick plays it (none before: user playtest 2026-11-03).
    StartBossMove(local, "burst", now);
    g->notice = Upper(Plain(sp.name));
    g->noticeUntil = now + 1.2;
}

// Ada's flip (the Grapple Gun charm's special; the Perk Workshop, 2026-11-24: "a button combo that she can use to
// make a flip to evade and deal damage"): her own dodge (engine::StartDodge: the game's avoid move toward its
// threat point, here a point behind her, away from the nearest enemy), untouchable for its duration (the core),
// and the enemies within kFlipRadius of where she stood take its power and stagger.
constexpr float kFlipRadius = 250.0f;
constexpr float kFlipThreatRange = 900.0f;
constexpr float kFlipAway = 300.0f;
void StartFlip(double now, const rm::SkinSpecial& sp, std::uintptr_t local, int slot, const char* source) {
    rm::RunController& run = *g->run;
    const rm::Status used = run.UseSpecial(now, 1.0, slot);
    if (!used.ok()) {
        DeniedNotice(now, Upper(Plain(sp.name)), run.Special(now, slot));
        return;
    }
    float at[3];
    UnitPosition(local, at);
    float fx = 0.0f, fz = 1.0f;
    PlayerFacing(local, fx, fz);
    float away[2] = {-fx, -fz};  // nobody near: backwards
    std::uintptr_t threat = 0;
    for (const auto& [enemy, d] : EnemiesAround(local, kFlipThreatRange, -1.0f, 0.0f, 1.0f)) {
        (void)d;
        float e[3];
        UnitPosition(enemy, e);
        const float dx = at[0] - e[0], dz = at[2] - e[2];
        const float len = std::sqrt(dx * dx + dz * dz);
        if (len > 1.0f) {
            away[0] = dx / len;
            away[1] = dz / len;
        }
        threat = enemy;
        break;  // the nearest
    }
    const float toward[3] = {at[0] + away[0] * kFlipAway, at[1], at[2] + away[1] * kFlipAway};
    const bool dodged = engine::StartDodge(local, toward);
    const int damage = static_cast<int>(sp.power > 0.0 ? sp.power : 300.0);
    const float py = at[1];
    std::string results;
    for (const auto& [enemy, d] : EnemiesAround(local, kFlipRadius, -1.0f, 0.0f, 1.0f)) {
        (void)d;
        if (std::fabs(ReadOr<float>(enemy + re5::off::kUnitPosition + 4, 0.0f) - py) > kMaxStep) continue;
        results += " " + StrikeEnemy(enemy, damage, re5::off::kEm10DmgYoroke, now);
    }
    RM_LOGI("special: flip %s, away from %s:%s [%s]", dodged ? "dodged" : "no dodge", threat ? engine::ClassName(threat).c_str() : "nobody",
            results.empty() ? " nobody in reach" : results.c_str(), source);
    g->notice = Upper(Plain(sp.name));
    g->noticeUntil = now + 1.0;
}

// ---- Midnight Wesker's Uroboros (the Uroboros Virus's transformation, rm::CharmTransform; 2026-11-24) ----------
// The user: "at 30 if you have midnight wesker the burst button combo should transform you into uroboros wesker (with
// a camera while everyone else is not moving so you get to see the transformation) and for 12 seconds you are
// invulnerable (don't even flinch) and the other button combo lets you do some uroboros wesker attacks, with a high
// cooldown on the transformation (but lets you do burst in the meantime)". The core says when the burst button
// transforms (RunController::ActiveSpecial), keeps him untouchable, breaks his grabs and gives the other button the
// strike. Here: its scene (every enemy held still, HoldStill; the camera turning around him, areacams::SetSceneCamera)
// and Uroboros Wesker himself: as the boss Wesker's kneel ends his model becomes the boss's body (em8200, through the
// model set the game's own player copy uses) and the boss's arm (em8c00) goes on his root as a bare model unit whose
// motions play with his body's (BossStep::arm, the pairs the boss's actions play); the blast lands as the mass comes
// down; his guns are out of sight while it lasts; a hit has no reaction (the hit record cleared); his own model is back
// as it ends. The first version (the morning of 2026-11-24) laid the ice crust and a crimson tint on his own model and
// drew lashes over the picture; the user: "instead we have a crust, bad "lightning" effects over the screen and no
// transformation". Both are gone. Without the boss's archives in memory (the run had no virus when the stage loaded)
// the transformation keeps the first version's moves on his own model.
struct UroborosForm {
    std::uintptr_t player = 0;  // 0: none
    int seat = -1;
    double start = 0.0, sceneUntil = 0.0;
    bool scene = false;
    bool blasted = false;
    float yaw = 0.0f;  // his facing at the start: the camera begins on his front
    std::uintptr_t camera = 0;
    int power = 0;
    // His Uroboros (WearUroboros): his own model and the parts' models (references held), the arm and its lists' slots.
    bool tried = false, worn = false;
    double wornAt = 0.0;
    std::uintptr_t ownModel = 0, bodyModel = 0, armModel = 0;
    std::uintptr_t arm = 0;
    int armAtk = -1, armNml = -1;
    bool armLogged = false;
    std::vector<std::pair<std::uintptr_t, float>> hidden;  // his guns out of sight: each unit and its own scale
    double lastGunScan = -10.0;
    double revertAt = 0.0;  // its end began (0: not yet)
    // The strikes: the one playing (its boss move, "" none), what lands with its step, whose turn is next.
    std::string strike, landing;
    int strikes = 0, strikePower = 0;
    double strikeUntil = 0.0;
    float strikeYaw = 0.0f;  // his facing when the strike began, held while it plays
};
UroborosForm g_uro;
constexpr double kUroRevertSeconds = 2.2;   // the end begins this long before it is over (still untouchable)
constexpr double kUroRevertLongest = 3.2;   // ... and never holds him longer
constexpr double kUroWearFallback = 0.4;    // share of the scene: his body is on by then even when the kneel did not run
constexpr double kUroStrikeHold = 0.9;      // seconds his facing is held through the kick (the first version's strike)
constexpr double kUroStrikeLongest = 4.5;   // ... and through a lash or a slam
constexpr float kUroArmBlend = 10.0f;
constexpr float kUroBlastRadius = 600.0f;
constexpr float kUroSlamRadius = 650.0f;
constexpr float kUroStrikeReach = 750.0f;   // the lash: ahead of him this far (within kUroStrikeCos)...
constexpr float kUroStrikeAround = 250.0f;  // ... and anyone this close
constexpr float kUroStrikeCos = 0.5f;       // 60 degrees either side
constexpr int kUroStrikeMost = 8;
constexpr float kUroJavelinReach = 1500.0f;  // the javelin: a line far ahead (within kUroJavelinCos)
constexpr float kUroJavelinCos = 0.9f;       // 26 degrees either side
constexpr double kUroSlamWeight = 1.2, kUroJavelinWeight = 1.5;  // of the strike's power
// Weight when a hit lands (the user, 2026-11-24: "some attacks feel like it lacks oomph"): every enemy it reaches held
// in its pose a moment (HoldStill) and his own motion and the arm's nearly stopped a shorter one (a hit-stop), the hand
// grenade's blast look on the first ones a slam, javelin or blast reaches, and the pad's rumble.
constexpr double kUroEnemyStop = 0.14, kUroSelfStop = 0.08;
constexpr float kUroSelfStopSpeed = 0.05f;
constexpr const char* kUroBlastLook = "effect\\efl\\wp\\wp0a\\wp0a01|effect\\efl\\wp\\wp0a\\wp0a00|effect\\efl\\core\\cr0012";

// The pad's rumble (XInputSetState from the game's own xinput1_3.dll), `strength` 0..1 for `seconds`.
using XInputSetStateFn = DWORD(WINAPI*)(DWORD user, void* vibration);
double g_rumbleUntil = 0.0;
int g_rumblePad = -1;
void Rumble(int pad, float strength, double seconds, double now) {
    static XInputSetStateFn set = [] {
        HMODULE xinput = GetModuleHandleW(L"xinput1_3.dll");
        return xinput ? reinterpret_cast<XInputSetStateFn>(GetProcAddress(xinput, "XInputSetState")) : nullptr;
    }();
    if (!set || pad < 0 || pad > 3) return;
    const auto level = static_cast<WORD>(std::clamp(strength, 0.0f, 1.0f) * 65535.0f);
    WORD motors[2] = {level, static_cast<WORD>(level * 3 / 4)};
    set(static_cast<DWORD>(pad), motors);
    g_rumblePad = pad;
    g_rumbleUntil = std::max(g_rumbleUntil, now + seconds);
}
void StepRumble(double now) {
    if (g_rumblePad < 0 || now < g_rumbleUntil) return;
    static XInputSetStateFn set = [] {
        HMODULE xinput = GetModuleHandleW(L"xinput1_3.dll");
        return xinput ? reinterpret_cast<XInputSetStateFn>(GetProcAddress(xinput, "XInputSetState")) : nullptr;
    }();
    WORD off[2] = {0, 0};
    if (set) set(static_cast<DWORD>(g_rumblePad), off);
    g_rumblePad = -1;
}

// The hit-stop on his own motion and the arm's: layer 0 nearly stopped until g_uro.stopUntil, its speed put back after.
struct SelfStop {
    double until = 0.0;
    float body = 1.0f, arm = 1.0f;
    bool on = false;
};
SelfStop g_uroStop;
void StepSelfStop(double now) {
    const auto speedAt = [](std::uintptr_t unit) { return unit + re5::off::kMotionLayer0Speed; };
    if (g_uroStop.on && now >= g_uroStop.until) {
        if (g_uro.player && ReadOr<float>(speedAt(g_uro.player), 1.0f) == kUroSelfStopSpeed) SafeStore<float>(speedAt(g_uro.player), g_uroStop.body);
        if (g_uro.arm && engine::PropAttachedTo(g_uro.arm, g_uro.player) && ReadOr<float>(speedAt(g_uro.arm), 1.0f) == kUroSelfStopSpeed) {
            SafeStore<float>(speedAt(g_uro.arm), g_uroStop.arm);
        }
        g_uroStop.on = false;
        return;
    }
    if (!g_uroStop.on && now < g_uroStop.until && g_uro.player) {
        const float body = ReadOr<float>(speedAt(g_uro.player), 1.0f);
        g_uroStop.body = body > kUroSelfStopSpeed && body < 10.0f ? body : 1.0f;
        SafeStore<float>(speedAt(g_uro.player), kUroSelfStopSpeed);
        if (g_uro.arm && engine::PropAttachedTo(g_uro.arm, g_uro.player)) {
            const float arm = ReadOr<float>(speedAt(g_uro.arm), 1.0f);
            g_uroStop.arm = arm > kUroSelfStopSpeed && arm < 10.0f ? arm : 1.0f;
            SafeStore<float>(speedAt(g_uro.arm), kUroSelfStopSpeed);
        }
        g_uroStop.on = true;
    }
}

// A hit landing on `struck`: they hold a moment, he stops a shorter one, the pad rumbles; a big one (`blast`) shows the
// hand grenade's blast on the first two it reached.
void UroborosImpact(const std::vector<std::uintptr_t>& struck, bool blast, double now) {
    for (const std::uintptr_t enemy : struck) HoldStill(enemy, now + kUroEnemyStop, "Uroboros's hit");
    if (!struck.empty()) g_uroStop.until = std::max(g_uroStop.until, now + kUroSelfStop);
    if (blast) {
        for (std::size_t k = 0; k < struck.size() && k < 2; ++k) {
            for (const std::string& path : Alternatives(kUroBlastLook)) {
                if (engine::PlayEffect(path.c_str(), struck[k])) break;
            }
        }
    }
    Rumble(PadUserOfSeat(g->run->ActiveSeat()), blast ? 1.0f : (struck.empty() ? 0.35f : 0.7f), blast ? 0.35 : 0.2, now);
}
constexpr float kUroCameraDistance = 380.0f, kUroCameraHeight = 150.0f, kUroCameraTurn = 1.8f;

// The run may become Uroboros: its Midnight Wesker carries the virus (the boss's archives load with its stages).
bool UroborosFormPossible() {
    rm::RunController& run = *g->run;
    return run.HasActiveRun() && run.TransformCharm() != nullptr;
}

// His Uroboros can be worn: the model calls verified and both archives in memory.
bool UroborosPartsReady() {
    return engine::Caps().models &&
           (!resources::Available() || (resources::ArchiveLoaded(kUroArchiveBody) && resources::ArchiveLoaded(kUroArchiveArm)));
}

// While he is transformed: the hit he takes has nothing to react to (its damage is none already, the core's).
void ClearPendingHit(std::uintptr_t player) {
    if (const auto record = ReadOr<std::uintptr_t>(player + re5::off::kEnemyHitRecord, 0); record != 0 &&
        ReadOr<std::uint8_t>(record + re5::off::kHitRecordPending, 0) != 0) {
        SafeStore<std::uint8_t>(record + re5::off::kHitRecordPending, 0);
    }
}

// His guns out of sight while he wears the body: every weapon unit attached to him (its parent +0x18 him, its class a
// uWp) scaled to nothing (re5::off::kUnitScale, as the holstered flamethrower), its own scale kept to put back. Looked
// for again twice a second (a gun he takes out later). The flamethrower's own hiding keeps its tank (uWp21).
void HideHeldGuns(std::uintptr_t player, double now) {
    if (now - g_uro.lastGunScan < 0.5) return;
    g_uro.lastGunScan = now;
    for (std::size_t off = 0; off < 0x4000; off += 4) {
        const auto unit = ReadOr<std::uintptr_t>(player + off, 0);
        if (unit < 0x00400000 || unit > 0x7FFF0000 || (unit & 3) || ReadOr<std::uintptr_t>(unit + 0x18, 0) != player) continue;
        if (std::any_of(g_uro.hidden.begin(), g_uro.hidden.end(), [&](const auto& h) { return h.first == unit; })) continue;
        const std::string cls = engine::ClassName(unit);
        if (cls.rfind("uWp", 0) != 0 || cls.rfind("uWp21", 0) == 0) continue;
        const float own = ReadOr<float>(unit + re5::off::kUnitScale, 0.0f);
        if (!(own >= kOwnScaleMin && own <= kOwnScaleMax)) continue;
        for (int k = 0; k < 3; ++k) SafeStore<float>(unit + re5::off::kUnitScale + k * 4, kHiddenScale);
        g_uro.hidden.emplace_back(unit, own);
        RM_LOGI("uroboros: his %s out of sight (player +%zX)", cls.c_str(), off);
    }
}

void ShowHeldGuns(std::uintptr_t player) {
    for (const auto& [unit, own] : g_uro.hidden) {
        if (ReadOr<std::uintptr_t>(unit + 0x18, 0) != player || ReadOr<float>(unit + re5::off::kUnitScale, 1.0f) != kHiddenScale) continue;
        for (int k = 0; k < 3; ++k) SafeStore<float>(unit + re5::off::kUnitScale + k * 4, own);
    }
    g_uro.hidden.clear();
}

void ReleaseUroborosModels() {
    engine::ReleaseResource(g_uro.ownModel);
    engine::ReleaseResource(g_uro.bodyModel);
    engine::ReleaseResource(g_uro.armModel);
    g_uro.ownModel = g_uro.bodyModel = g_uro.armModel = 0;
}

// The arm's own list in its slot (-1: not bound).
int BindArmList(const char* path) {
    const std::uintptr_t list = engine::LoadedMotionList(path);
    if (!list) return -1;
    const int slot = engine::BindMotionList(g_uro.arm, list);
    engine::ReleaseResource(list);  // the slot holds its own reference
    return slot;
}

// Puts Uroboros Wesker on him once a transformation: his model becomes the boss's body, the boss's arm goes on his root
// playing its wait, his guns go out of sight. False when it could not (logged; he stays himself).
bool WearUroboros(std::uintptr_t player, double now) {
    if (g_uro.tried) return g_uro.worn;
    g_uro.tried = true;
    if (!UroborosPartsReady()) {
        RM_LOGI("uroboros: he stays himself (%s)", !engine::Caps().models ? "the model calls are not verified" : "uEm82 or uEm8c not loaded");
        return false;
    }
    g_uro.bodyModel = engine::LoadedModel(kUroBodyModel);
    g_uro.armModel = engine::LoadedModel(kUroArmModel);
    g_uro.ownModel = engine::HoldModel(player);
    const int jointsBefore = ReadOr<std::int32_t>(player + re5::off::kModelJointCount, 0);
    const int materialsBefore = ReadOr<std::int32_t>(player + kUnitMaterialCount, 0);
    if (!g_uro.bodyModel || !g_uro.ownModel || !engine::SetModel(player, g_uro.bodyModel)) {
        RM_LOGW("uroboros: his body is not put on (em8200 %08X, his own model %08X); he stays himself", static_cast<unsigned>(g_uro.bodyModel),
                static_cast<unsigned>(g_uro.ownModel));
        ReleaseUroborosModels();
        return false;
    }
    g_uro.worn = true;
    g_uro.wornAt = now;
    std::string arm = "no arm (em8c00 not in memory)";
    if (g_uro.armModel) {
        g_uro.arm = engine::CreateProp(g_uro.armModel, player, -1);
        if (g_uro.arm) {
            g_uro.armAtk = BindArmList(kUroArmAtk);
            g_uro.armNml = BindArmList(kUroArmNml);
            const int linked = engine::LinkJoints(g_uro.arm, player, kUroArmLinks, kUroArmLinkCount, g_uroArmLinks);
            const bool waits = g_uro.armNml >= 0 && engine::PlayLayerMotion(g_uro.arm, g_uro.armNml, kUroArmWait, 0.0f, 1.0f, true);
            char text[160];
            std::snprintf(text, sizeof(text), "the arm %08X on his root, %d of %d joints linked to his (lists in slots %d and %d, its wait %s)",
                          static_cast<unsigned>(g_uro.arm), linked, kUroArmLinkCount, g_uro.armAtk, g_uro.armNml, waits ? "playing" : "REFUSED");
            arm = text;
        } else {
            arm = "the arm not made";
        }
    }
    HideHeldGuns(player, now);
    RM_LOGI("uroboros: his body on (em8200): joints %d -> %d, materials %d -> %d; %s; %zu guns out of sight", jointsBefore,
            ReadOr<std::int32_t>(player + re5::off::kModelJointCount, 0), materialsBefore, ReadOr<std::int32_t>(player + kUnitMaterialCount, 0),
            arm.c_str(), g_uro.hidden.size());
    return true;
}

// His own model back (`player` still him; 0 when he is gone, his body and arm going with the stage), the arm taken
// away, his guns back, the references let go.
void ShedUroboros(std::uintptr_t player, const char* why) {
    if (g_uro.worn) {
        if (player != 0 && player == g_uro.player) {
            const bool back = g_uro.ownModel && engine::SetModel(player, g_uro.ownModel);
            ShowHeldGuns(player);
            const bool armThere = g_uro.arm && engine::PropAttachedTo(g_uro.arm, player);
            if (armThere) engine::UnlinkJoints(g_uro.arm, g_uroArmLinks, kUroArmLinkCount);
            const bool armGone = armThere && engine::DeleteUnit(g_uro.arm);
            RM_LOGI("uroboros: his own body back (%s): %s, joints %d; the arm %s", why, back ? "yes" : "NO",
                    ReadOr<std::int32_t>(player + re5::off::kModelJointCount, 0), armGone ? "taken away" : "not there");
        } else {
            RM_LOGI("uroboros: he is gone (%s); his Uroboros body and arm go with the stage", why);
        }
    }
    g_uro.worn = false;
    g_uro.arm = 0;
    g_uro.armAtk = g_uro.armNml = -1;
    g_uro.hidden.clear();
    ReleaseUroborosModels();
}

// The arm's wait while no step of his plays one of its motions (started again as it ends), its first second logged.
void StepUroborosArm(double now) {
    if (!g_uro.arm || g_uro.armNml < 0 || !engine::PropAttachedTo(g_uro.arm, g_uro.player)) return;
    const auto m = engine::ReadBodyMotion(g_uro.arm);
    if (!g_uro.armLogged && now - g_uro.wornAt >= 1.0) {
        g_uro.armLogged = true;
        RM_LOGI("uroboros: the arm after 1 s: motion %04X, frame %.0f of %.0f, joints %d", m ? m->id : 0xFFFF, m ? m->frame : 0.0f,
                m ? m->frames : 0.0f, ReadOr<std::int32_t>(g_uro.arm + re5::off::kModelJointCount, 0));
    }
    const bool stepPlaysArm = !g_boss.move.empty() && g_boss.step < g_boss.steps.size() && g_boss.steps[g_boss.step].arm >= 0;
    if (stepPlaysArm) return;
    const int wait = g_uro.armNml << 8 | kUroArmWait;
    if (!m || m->id != wait || (m->frames > 0.0f && m->frame >= m->frames - 1.0f)) {
        engine::PlayLayerMotion(g_uro.arm, g_uro.armNml, kUroArmWait, kUroArmBlend, 1.0f, true);
    }
}

// The boss's own effect `index` (effect\efl\em\em82\em82NN, in uEm82.arc) on the arm's root (his), as his actions start
// theirs on the arm (0x007723E0 with the arm, joint -1, no offset).
void UroborosEffect(int index) {
    if (index < 0 || !g_uro.worn) return;
    char path[64];
    std::snprintf(path, sizeof(path), "effect\\efl\\em\\em82\\em82%02x", index);
    const std::uintptr_t on = g_uro.arm && engine::PropAttachedTo(g_uro.arm, g_uro.player) ? g_uro.arm : g_uro.player;
    const std::uint32_t id = engine::StartEffect(path, on, -1, 1.0f);
    static int logged = 0;
    if (logged++ < 12) RM_LOGI("uroboros: the boss's effect %s %s", path, id ? "started" : "NOT started (not in memory?)");
}

void BossStepBegins(std::uintptr_t local, const BossStep& s, double now) {
    if (local == 0 || local != g_uro.player) return;
    if (s.form > 0) WearUroboros(local, now);
    if (s.form < 0) ShedUroboros(local, "its end");
    UroborosEffect(s.fx);
    UroborosEffect(s.fx2);
    if (s.arm >= 0 && g_uro.worn && g_uro.armAtk >= 0 && engine::PropAttachedTo(g_uro.arm, local)) {
        static int refused = 0;
        if (!engine::PlayLayerMotion(g_uro.arm, g_uro.armAtk, s.arm, kUroArmBlend, s.speed, false) && refused++ < 3) {
            RM_LOGW("uroboros: the arm's motion %02X was refused", s.arm);
        }
    }
}

// Its blast: everyone within kUroBlastRadius on his floor is thrown.
void UroborosBlast(std::uintptr_t local, double now) {
    float at[3];
    UnitPosition(local, at);
    std::string results;
    std::vector<std::uintptr_t> struck;
    for (const auto& [enemy, d] : EnemiesAround(local, kUroBlastRadius, -1.0f, 0.0f, 1.0f)) {
        (void)d;
        if (std::fabs(ReadOr<float>(enemy + re5::off::kUnitPosition + 4, 0.0f) - at[1]) > kMaxStep) continue;
        results += " " + StrikeEnemy(enemy, g_uro.power, re5::off::kEm10DmgFlyoff, now);
        struck.push_back(enemy);
    }
    UroborosImpact(struck, true, now);
    RM_LOGI("uroboros: the blast (%d):%s", g_uro.power, results.empty() ? " nobody in reach" : results.c_str());
}

// A strike landing: the lash and the kick throw everyone ahead of him within kUroStrikeReach (and anyone close), the
// slam everyone around within kUroSlamRadius (x1.2), the javelin everyone in a narrow line kUroJavelinReach ahead (x1.5).
void UroborosStrikeLands(std::uintptr_t local, const std::string& what, double now) {
    float at[3];
    UnitPosition(local, at);
    float fx = 0.0f, fz = 1.0f;
    PlayerFacing(local, fx, fz);
    const bool around = what == "slam";
    const bool javelin = what == "javelin";
    const double weight = around ? kUroSlamWeight : javelin ? kUroJavelinWeight : 1.0;
    const int damage = static_cast<int>((g_uro.strikePower > 0 ? g_uro.strikePower : 700) * weight);
    const float reach = around ? kUroSlamRadius : javelin ? kUroJavelinReach : kUroStrikeReach;
    const float cone = javelin ? kUroJavelinCos : kUroStrikeCos;
    std::string results;
    std::vector<std::uintptr_t> hit;
    int struck = 0;
    for (const auto& [enemy, d] : EnemiesAround(local, reach, -1.0f, 0.0f, 1.0f)) {
        float e[3];
        UnitPosition(enemy, e);
        if (std::fabs(e[1] - at[1]) > kMaxStep) continue;
        const float dx = e[0] - at[0], dz = e[2] - at[2];
        if (!around && d > kUroStrikeAround && (d < 1.0f || (dx * fx + dz * fz) / d < cone)) continue;
        results += " " + StrikeEnemy(enemy, damage, re5::off::kEm10DmgFlyoff, now);
        hit.push_back(enemy);
        if (++struck >= kUroStrikeMost) break;
    }
    UroborosImpact(hit, around || javelin, now);
    RM_LOGI("uroboros: the %s lands (%d):%s", what.c_str(), damage, results.empty() ? " nobody in reach" : results.c_str());
}

void BossStepLands(std::uintptr_t local, const BossStep& s, double now) {
    (void)s;
    if (local == 0 || local != g_uro.player || g_uro.landing.empty()) return;
    const std::string what = g_uro.landing;
    g_uro.landing.clear();
    if (what == "blast") {
        if (!g_uro.blasted) {
            g_uro.blasted = true;
            UroborosBlast(local, now);
        }
        return;
    }
    UroborosStrikeLands(local, what, now);
}

void StartTransformation(double now, const rm::SkinSpecial& sp, std::uintptr_t local, int slot, const char* source) {
    rm::RunController& run = *g->run;
    const int stacks = run.CharmStacks();
    const rm::Status used = run.UseSpecial(now, 1.0, slot);
    if (!used.ok()) {
        DeniedNotice(now, Upper(Plain(sp.name)), run.Special(now, slot));
        return;
    }
    const rm::CharmDef* charm = run.TransformCharm();
    const double scene = charm ? charm->transform.cinematic_seconds : 0.0;
    EndSpecialMove("transformed");
    ShedUroboros(local, "a new transformation");
    g_uro = {};
    g_uro.player = local;
    g_uro.seat = run.ActiveSeat();
    g_uro.start = now;
    g_uro.sceneUntil = now + scene;
    g_uro.scene = scene > 0.0;
    g_uro.power = static_cast<int>(sp.power > 0.0 ? sp.power : 600.0);
    float fx = 0.0f, fz = 1.0f;
    PlayerFacing(local, fx, fz);
    g_uro.yaw = std::atan2(fz, fx);
    int held = 0;
    if (g_uro.scene) {
        for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
            if (e.hp <= 0) continue;
            HoldStill(e.object, g_uro.sceneUntil, "Uroboros's scene");
            ++held;
        }
    }
    const bool parts = UroborosPartsReady();
    g_uro.landing = parts ? "blast" : "";
    const bool moved = StartBossMove(local, parts ? "transform" : "transform_plain", now);
    g->notice = "UROBOROS";
    g->noticeUntil = now + 2.5;
    RM_LOGI("uroboros: %s transforms at %d stacks for %.1f s [%s]: its scene %.1f s, %d enemies held, %s, %s, the camera %s",
            engine::ClassName(local).c_str(), stacks, run.TransformedLeft(now), source, scene, held,
            parts ? "his Uroboros body and arm ready" : "no Uroboros parts in memory", moved ? "the kneel" : "no boss move",
            engine::Caps().sceneCamera ? "turns around him" : "the game's (no view hook)");
}

void StepTransformation(double now) {
    if (g_uro.player == 0) return;
    rm::RunController& run = *g->run;
    if (run.ActiveSeat() != g_uro.seat) return;
    const auto local = engine::LocalPlayer();
    const bool on = local == g_uro.player && run.HasActiveRun() && run.Transformed(now) && g->match.inMatch;
    if (g_uro.scene && (!on || now >= g_uro.sceneUntil)) {
        areacams::ClearSceneCamera();
        g_uro.scene = false;
        RM_LOGI("uroboros: the scene over after %.1f s (the camera's view built %d times)", now - g_uro.start, areacams::SceneCameraViews());
        if (on && !g_uro.blasted) {
            g_uro.blasted = true;
            g_uro.landing.clear();
            UroborosBlast(local, now);
        }
    }
    if (!on) {
        ShedUroboros(local == g_uro.player ? local : 0, "it is over");
        RM_LOGI("uroboros: over after %.1f s", now - g_uro.start);
        if (local == g_uro.player && g->match.inMatch && g_uro.revertAt <= 0.0) {
            g->notice = "UROBOROS ENDS";
            g->noticeUntil = now + 1.5;
        }
        g_uro = {};
        return;
    }
    // His body on by now, even when the kneel's step did not put it on (the hold refused, the move cut short).
    if (!g_uro.tried && g_uro.revertAt <= 0.0 && g_boss.move != "transform" &&
        now >= g_uro.start + (g_uro.sceneUntil - g_uro.start) * kUroWearFallback) {
        WearUroboros(local, now);
    }
    if (g_uro.worn) {
        HideHeldGuns(local, now);
        StepUroborosArm(now);
    }
    StepSelfStop(now);
    // Its end, still untouchable: the mass folds in and he is himself again as he rises.
    if (g_uro.revertAt <= 0.0 && !g_uro.scene && run.TransformedLeft(now) <= kUroRevertSeconds) {
        g_uro.revertAt = now;
        g_uro.strike.clear();
        g_uro.landing.clear();
        const bool worn = g_uro.worn;
        const bool moved = StartBossMove(local, worn ? "uroboros_revert" : "uroboros_revert_plain", now);
        if (!moved && worn) ShedUroboros(local, "its end, no boss move");
        g->notice = "UROBOROS ENDS";
        g->noticeUntil = now + 1.5;
        RM_LOGI("uroboros: the virus leaves him (%s)", moved ? (worn ? "the mass folds in, he rises" : "his stagger and recovery") : "no boss move");
    }
    if (g_uro.revertAt > 0.0 && now - g_uro.revertAt > kUroRevertLongest && g_boss.move.rfind("uroboros_revert", 0) == 0) {
        EndBossMove(local, "its time");
    }
    // A strike keeps him facing the way he struck (the boss's motions turn their own way).
    if (!g_uro.strike.empty()) {
        if (g_boss.move != g_uro.strike || now >= g_uro.strikeUntil) {
            g_uro.strike.clear();
        } else {
            engine::TurnTo(local, g_uro.strikeYaw, 0);
        }
    }
    if (g_uro.scene && engine::Caps().sceneCamera) {
        if (!g_uro.camera) {
            engine::CameraView view;
            if (engine::ReadCameraView(view)) g_uro.camera = view.camera;
        }
        if (g_uro.camera) {
            float at[3];
            UnitPosition(local, at);
            const double length = std::max(0.1, g_uro.sceneUntil - g_uro.start);
            const float t = static_cast<float>(std::clamp((now - g_uro.start) / length, 0.0, 1.0));
            const float a = g_uro.yaw + kUroCameraTurn * (t - 0.5f);
            const float closer = kUroCameraDistance * (1.0f - 0.25f * t);
            const float eye[3] = {at[0] + std::cos(a) * closer, at[1] + kUroCameraHeight, at[2] + std::sin(a) * closer};
            const float target[3] = {at[0], at[1] + 120.0f, at[2]};
            areacams::SetSceneCamera(g_uro.camera, eye, target);
        }
    }
    ClearPendingHit(local);
}

// The strike (the other button while transformed): in his body the lash, the slam and the javelin by turns, each
// landing with its motion; without it the boss Wesker's kick, landing at once. Not while the scene, its end or another strike plays (no
// use spent).
void StartUroborosStrike(double now, const rm::SkinSpecial& sp, std::uintptr_t local, int slot, const char* source) {
    rm::RunController& run = *g->run;
    if (local == g_uro.player && (g_uro.scene || g_uro.revertAt > 0.0 || g_boss.move == "transform" || g_boss.move == "transform_plain" ||
                                  (!g_uro.strike.empty() && g_boss.move == g_uro.strike))) {
        return;
    }
    const rm::Status used = run.UseSpecial(now, 1.0, slot);
    if (!used.ok()) {
        DeniedNotice(now, Upper(Plain(sp.name)), run.Special(now, slot));
        return;
    }
    float fx = 0.0f, fz = 1.0f;
    PlayerFacing(local, fx, fz);
    g_uro.strikePower = static_cast<int>(sp.power > 0.0 ? sp.power : 700.0);
    g_uro.strikeYaw = std::atan2(fx, fz);
    g->notice = Upper(Plain(sp.name));
    g->noticeUntil = now + 0.8;
    if (g_uro.worn && local == g_uro.player) {
        static const char* const kTurns[] = {"lash", "slam", "javelin"};
        const std::string what = kTurns[g_uro.strikes % 3];
        const std::string move = "uroboros_" + what;
        if (StartBossMove(local, move, now)) {
            ++g_uro.strikes;
            g_uro.strike = move;
            g_uro.landing = what;
            g_uro.strikeUntil = now + kUroStrikeLongest;
            RM_LOGI("uroboros: strike %d, the %s (%d) [%s]", g_uro.strikes, g_uro.landing.c_str(), g_uro.strikePower, source);
            return;
        }
    }
    UroborosStrikeLands(local, "kick", now);
    const bool moved = StartBossMove(local, "uroboros_strike", now);
    g_uro.strike = moved ? "uroboros_strike" : "";
    g_uro.strikeUntil = now + kUroStrikeHold;
    RM_LOGI("uroboros: strike, the kick (%d%s) [%s]", g_uro.strikePower, moved ? "" : ", no boss move", source);
}

// ---- U-8's grab and the grenade (2026-11-24, the user: "characters that are not chris or sheva can't throw grenades into
// U-8 that's a bug") ------------------------------------------------------------------------------------------------
// What the game does is known in part (static): U-8 holding a player (cEm43ActCatch, then CatchKill) asks the held
// player's side whether a grenade goes into its mouth (its vtable +0x230, 0x008CC050: a third argument of 0 starts
// cEm43ActGrenadDamageStart on it and cEm43GrenadDamageStart_Pl on the player, which plays U-8's own em43pm list
// on Chris and em43pf on anyone else). Where the player's side decides is not found yet, so every change of U-8's
// action and of the local player's, with what is in the player's hands, is logged while a U-8 lives (up to 120 lines
// a match): the next run with Jill or Wesker shows where it stops.
struct U8Watch {
    int generation = -1;
    std::string boss, player;
    int lines = 0;
};
U8Watch g_u8;
std::uint32_t HeldItemId(std::uintptr_t player) {
    if (!player || !engine::Caps().inventory) return 0;
    const auto inv = player + re5::off::kPlayerInventory;
    for (int i = 0; i < re5::off::kInventorySlots; ++i) {
        const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1 || ReadOr<std::int32_t>(slot + re5::off::kSlotEquipped, 0) != 1) continue;
        return ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0);
    }
    return 0;
}
void WatchU8() {
    if (g_u8.generation != g->matchGeneration) g_u8 = {g->matchGeneration};
    if (!g->match.inMatch || g_u8.lines >= 120) return;
    std::uintptr_t u8 = 0;
    for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
        if (e.hp > 0 && engine::ClassName(e.object) == "uEm43") u8 = e.object;
    }
    if (!u8) return;
    const auto local = engine::LocalPlayer();
    const std::string boss = engine::CurrentActionName(u8);
    const std::string player = local ? engine::CurrentActionName(local) : std::string();
    if (boss == g_u8.boss && player == g_u8.player) return;
    g_u8.boss = boss;
    g_u8.player = player;
    ++g_u8.lines;
    RM_LOGI("u8 watch: U-8 in %s; %s in %s holding %04X", boss.c_str(), local ? engine::ClassName(local).c_str() : "nobody",
            player.c_str(), static_cast<unsigned>(HeldItemId(local)));
}

// ---- Jump downs (2026-11-24, the user of the Drilling Facilities' boat: "it is why people get stuck sometime by
// pressing jump down or not let them jump down or something?") ---------------------------------------------------
// The game's jump down (cPlAction_pl_act_jump_down) started within one of the map's no_jump_down places is refused: the
// player waits again where they stood before it. One that holds a player for kJumpStuckSeconds (no way out of where it
// went) puts them at the arena's start. Each jump down is logged with where it began (up to 24 a match), so a place
// that traps players shows in the logs.
constexpr double kJumpStuckSeconds = 6.0;
struct JumpWatch {
    std::uintptr_t player = 0;
    bool jumping = false;
    double since = 0.0;
    float before[3] = {};  // where the player stood before it
    int generation = -1;
    int logged = 0;
};
std::array<JumpWatch, 4> g_jumps;

void DriveJumpDown(double now) {
    rm::RunController& run = *g->run;
    const int seat = std::clamp(run.ActiveSeat(), 0, 3);
    JumpWatch& w = g_jumps[static_cast<std::size_t>(seat)];
    const auto local = engine::LocalPlayer();
    if (!local || !g->match.inMatch || !run.HasActiveRun() || run.phase() != rm::Phase::ArenaActive) {
        w.jumping = false;
        return;
    }
    if (w.generation != g->matchGeneration || w.player != local) {
        w = {};
        w.generation = g->matchGeneration;
        w.player = local;
    }
    float at[3];
    UnitPosition(local, at);
    const std::string action = engine::CurrentActionName(local);
    if (action.rfind("cPlAction_pl_act_jump_down", 0) != 0) {
        w.jumping = false;
        for (int k = 0; k < 3; ++k) w.before[k] = at[k];
        return;
    }
    const rm::MapDef* map = CurrentMap();
    if (!w.jumping) {
        w.jumping = true;
        w.since = now;
        if (w.logged++ < 24) {
            RM_LOGI("jump down: player %d from %.0f %.0f %.0f on %s", seat + 1, w.before[0], w.before[1], w.before[2], map ? map->id.c_str() : "?");
        }
        for (const auto& b : map ? map->no_jump_down : std::vector<rm::MapDef::JumpBlock>{}) {
            const double dx = w.before[0] - b.at[0], dz = w.before[2] - b.at[2];
            if (std::sqrt(dx * dx + dz * dz) > b.radius) continue;
            const bool waits = engine::StartAction(local, 0, "cPlAction_pl_act_wait");
            engine::WarpUnit(local, w.before);
            w.jumping = false;
            g->notice = "NO WAY DOWN HERE";
            g->noticeUntil = now + 2.0;
            RM_LOGI("jump down: refused within %.0f m of %.0f %.0f (the map's no_jump_down), %s", b.radius / 100.0, b.at[0], b.at[2],
                    waits ? "back to wait" : "the wait refused");
            return;
        }
        return;
    }
    if (now - w.since < kJumpStuckSeconds) return;
    // Held in it: out to the arena's start (else where it began).
    float to[3] = {w.before[0], w.before[1], w.before[2]};
    if (map && map->start) {
        for (int k = 0; k < 3; ++k) to[k] = static_cast<float>((*map->start)[static_cast<std::size_t>(k)]);
    }
    engine::StartAction(local, 0, "cPlAction_pl_act_wait");
    engine::WarpUnit(local, to);
    w.jumping = false;
    g->notice = "BACK ON YOUR FEET";
    g->noticeUntil = now + 2.0;
    RM_LOGI("jump down: player %d held %.1f s in it at %.0f %.0f %.0f (from %.0f %.0f %.0f); moved to %.0f %.0f %.0f", seat + 1,
            now - w.since, at[0], at[1], at[2], w.before[0], w.before[1], w.before[2], to[0], to[1], to[2]);
}

// Classic Jill's Perfect Dodge (the user's pick, 2026-11-24: RE3's dodge, in place of her three elements on every gun).
// Pressed as an enemy within kDodgeThreatRange swings at her (its action an attack), she dodges clear of it (her own
// avoid move, away from it), untouchable without a reaction while it lasts (the core: duration_seconds), every enemy
// within kPerfectHoldRadius is held still for kPerfectHoldSeconds and her next shots are sure to crit (sp.power of
// them). With no blow coming it is her plain dodge.
constexpr float kDodgeThreatRange = 300.0f;
constexpr float kPerfectHoldRadius = 450.0f;
constexpr double kPerfectHoldSeconds = 1.5;
constexpr float kDodgeAway = 300.0f;
bool AttackAction(const std::string& action) {
    return action.find("Atk") != std::string::npos || action.find("Attack") != std::string::npos;
}

void StartPerfectDodge(double now, const rm::SkinSpecial& sp, std::uintptr_t local, int slot, const char* source) {
    rm::RunController& run = *g->run;
    std::uintptr_t attacker = 0;
    float nearest = kDodgeThreatRange + 1.0f;
    std::string blow;
    for (const auto& [enemy, d] : EnemiesAround(local, kDodgeThreatRange, -1.0f, 0.0f, 1.0f)) {
        const std::string action = engine::CurrentActionName(enemy);
        if (d < nearest && AttackAction(action)) {
            nearest = d;
            attacker = enemy;
            blow = action;
        }
    }
    const rm::Status used = run.UseSpecial(now, 1.0, slot);
    if (!used.ok()) {
        DeniedNotice(now, Upper(Plain(sp.name)), run.Special(now, slot));
        return;
    }
    float at[3];
    UnitPosition(local, at);
    float fx = 0.0f, fz = 1.0f;
    PlayerFacing(local, fx, fz);
    float away[2] = {-fx, -fz};  // no blow: backwards
    if (attacker) {
        float e[3];
        UnitPosition(attacker, e);
        const float dx = at[0] - e[0], dz = at[2] - e[2];
        const float len = std::sqrt(dx * dx + dz * dz);
        if (len > 1.0f) {
            away[0] = dx / len;
            away[1] = dz / len;
        }
    }
    const float toward[3] = {at[0] + away[0] * kDodgeAway, at[1], at[2] + away[1] * kDodgeAway};
    const bool dodged = engine::StartDodge(local, toward);
    int held = 0;
    const int crits = static_cast<int>(sp.power > 0.0 ? sp.power : 3.0);
    if (attacker) {
        for (const auto& [enemy, d] : EnemiesAround(local, kPerfectHoldRadius, -1.0f, 0.0f, 1.0f)) {
            (void)d;
            if (enemy == g->boss.unit) continue;
            HoldStill(enemy, now + kPerfectHoldSeconds, "a perfect dodge");
            ++held;
        }
        run.GrantSureCrits(crits);
        g->notice = "PERFECT DODGE   " + std::to_string(crits) + " SURE CRITS";
        g->noticeUntil = now + 1.8;
    } else {
        g->notice = "DODGE";
        g->noticeUntil = now + 0.8;
    }
    RM_LOGI("special: %s (%s) %s, %d held, %d sure crits [%s]", attacker ? "perfect dodge" : "dodge",
            attacker ? (engine::ClassName(attacker) + " in " + blow).c_str() : "no blow coming", dodged ? "dodged" : "no dodge", held,
            attacker ? crits : 0, source);
}

void StartSpecial(double now, int slot, const char* source) {
    rm::RunController& run = *g->run;
    const rm::SpecialState state = run.Special(now, slot);
    if (state.kind.empty()) return;
    const auto local = engine::LocalPlayer();
    if (!local) return;
    // The button's special now: its own, the transformation while it is ready, the strike while transformed.
    const rm::SkinSpecial& sp = run.ActiveSpecial(now, slot);
    if (sp.kind == "transform") {
        StartTransformation(now, sp, local, slot, source);
        return;
    }
    if (sp.kind == "uroboros_strike") {
        StartUroborosStrike(now, sp, local, slot, source);
        return;
    }
    if (sp.kind == "element_pick") {
        // The tester's: its element screen, opened after the tick (matchui::Open takes the lock).
        g->elementPickRequested = true;
        RM_LOGI("special: element_pick [%s]", source);
        return;
    }
    if (sp.kind == "dash") {
        StartDashMove(now, sp, local, source);
        return;
    }
    if (sp.kind == "burst") {
        StartBurst(now, sp, local, slot, source);
        return;
    }
    if (sp.kind == "flip") {
        StartFlip(now, sp, local, slot, source);
        return;
    }
    if (sp.kind == "perfect_dodge") {
        StartPerfectDodge(now, sp, local, slot, source);
        return;
    }
    const rm::Status used = run.UseSpecial(now, 1.0, slot);
    if (!used.ok()) {
        DeniedNotice(now, Upper(Plain(state.name)), state);
        return;
    }
    EndSpecialMove("replaced");
    g_move.kind = sp.kind;
    g_move.start = now;
    for (int k = 0; k < 3; ++k) g_move.origin[k] = ReadOr<float>(local + re5::off::kUnitPosition + k * 4, 0.0f);
    PlayerFacing(local, g_move.dirX, g_move.dirZ);
    if (sp.kind == "dual_smg") {
        g_move.damage = static_cast<int>(sp.power > 0.0 ? sp.power : 90.0);
        g_move.seconds = sp.duration_seconds > 0.0 ? sp.duration_seconds : 1.5;
        g_move.until = now + g_move.seconds;
        g_move.nextPulse = now;
        // The boss Jill's WideFire: she readies, then sweeps; the shots land while she sweeps, for
        // as long as it plays (the move ends with it).
        g_move.borrowed = StartBossMove(local, "dual_smg", now);
        if (g_move.borrowed) g_move.until = now + kBossMoveLimit;
        // Her two SMGs in her hands for it (they fire while the shots land), once the hold runs.
        g_move.twinWanted = g_twinGunsInSpecial;
    } else if (sp.kind == "backup") {
        // Sheva comes as a computer partner for the arena: the game's own partner, who follows,
        // shoots, reloads and heals herself (E22, seen in game 2026-11-03 with a Chris partner).
        // Without her (not loaded, no free slot): covering fire on the nearest enemy instead.
        if (AddPartner(kBackupAlly.character, kBackupAlly.costume, "backup")) {
            g_move = {};
            g->notice = "SHEVA JOINS YOU";
            g->noticeUntil = now + 2.5;
            RM_LOGI("special: backup used: %s joins for the arena [%s]", kBackupAlly.cls, source);
            return;
        }
        g_move.damage = static_cast<int>(sp.power > 0.0 ? sp.power : kBackupDamage);
        g_move.until = now + 1.0e9;
        g_move.nextPulse = now + 0.5;
    }
    g->notice = Upper(Plain(sp.name));
    g->noticeUntil = now + 2.0;
    RM_LOGI("special: %s used at %.0f %.0f %.0f facing %.2f %.2f [%s]", sp.kind.c_str(), g_move.origin[0], g_move.origin[1],
            g_move.origin[2], g_move.dirX, g_move.dirZ, source);
}

void StepSpecial(double now) {
    if (g_move.kind.empty()) return;
    const auto local = engine::LocalPlayer();
    if (!local) {
        EndSpecialMove("no player");
        return;
    }
    if (g_move.kind == "dash") {
        const double seconds = g_move.move == "lunge" ? kLungeSeconds : kDashSeconds;
        const float t = static_cast<float>(std::min(1.0, (now - g_move.start) / seconds));
        if (Horizontal(g_move.origin, g_move.end) > 1.0f) {
            float to[3];
            for (int k = 0; k < 3; ++k) to[k] = g_move.origin[k] + (g_move.end[k] - g_move.origin[k]) * t;
            engine::WarpUnit(local, to);
        }
        if (t < 1.0f) return;
        if (g_move.move == "lunge" && g_move.victim) {
            float at[3];
            for (int k = 0; k < 3; ++k) at[k] = ReadOr<float>(g_move.victim + re5::off::kUnitPosition + k * 4, 0.0f);
            const bool facing = FacePoint(local, at);
            const auto hp = engine::ReadHp(g_move.victim);
            const bool reeling = hp && hp->hp > 0 && Staggered(g_move.victim);
            if (facing && reeling) {
                // In front of it, facing it, while it reels: the game's own melee prompt is up and his
                // own melee move finishes it (his ranged melee: the lunge, then the melee button). The
                // boss move's hold would keep the prompt from him: he is let go.
                EndBossMove(local, "arrived: the game's melee");
                RM_LOGI("special: lunge reached %s (%s), facing it: the game's melee finishes it",
                        engine::ClassName(g_move.victim).c_str(), engine::CurrentActionName(g_move.victim).c_str());
                g->notice = "MELEE";
                g->noticeUntil = now + 1.5;
            } else {
                // Not facing it (the turn did not hold): a staggered one takes a heavy blow instead (a
                // Majini blown away). Else it is left reeling from a head hit, the state the game's
                // melee prompt follows.
                const bool heavy = g_move.victimStaggered && !facing;
                const std::string result = StrikeEnemy(g_move.victim, heavy ? kLungeDamageStaggered : kLungeDamage,
                                                       heavy ? re5::off::kEm10DmgFlyoff : re5::off::kEm10DmgHead, now);
                RM_LOGI("special: lunge strikes %s%s (%s): %s", engine::ClassName(g_move.victim).c_str(),
                        g_move.victimStaggered ? " (was staggered)" : "", facing ? "facing it" : "not facing it", result.c_str());
                // The blow is the boss Wesker's knee, playing since the lunge began.
                if (!heavy && result != "killed" && result != "missed") {
                    g->notice = "MELEE";
                    g->noticeUntil = now + 1.5;
                }
            }
        }
        EndSpecialMove("done");
        return;
    }
    // Her two SMGs: made while the hold was asked for, they could stand in its way.
    if (g_move.twinWanted && !g_move.twinGuns && (!g_move.borrowed || g_boss.playing)) {
        g_move.twinWanted = false;
        g_move.twinGuns = ArmTwinGuns(local, "Twin Fury");
    }
    // Her borrowed sweep: no shots while she readies, and the move ends with the sweep. A sweep
    // cut short before it fired (a hit, the hold refused) still fires, without the animation.
    if (g_move.kind == "dual_smg" && g_move.borrowed) {
        if (!BossMoveActive()) {
            if (g_move.pulses > 0) {
                EndSpecialMove("the sweep is over");
                return;
            }
            g_move.borrowed = false;
            g_move.until = now + g_move.seconds;
            g_move.nextPulse = now;
            RM_LOGI("special: dual_smg fires without the boss move (it ended before the sweep)");
        } else if (!BossMoveFiring()) {
            return;
        }
    }
    if (now >= g_move.until) {
        EndSpecialMove("done");
        return;
    }
    // Her two SMGs fire as fast as the boss's (every few frames) while the shots land.
    if (g_move.kind == "dual_smg" && g_move.twinGuns && now >= g_move.nextTwinShot) {
        g_move.nextTwinShot = now + kTwinShotEvery;
        float tx = g_move.dirX, tz = g_move.dirZ;
        PlayerFacing(local, tx, tz);
        g_move.twinShots += FireTwinGunsOnce(local, tx, tz);
        // Each shot hits the first enemy in its line: a pulse's damage shared out over the shots that replace it
        // (two guns every kTwinShotEvery for one pulse every kSmgPulse), a little more for losing the cone.
        const int perShot = std::max(1, static_cast<int>(std::lround(g_move.damage * kTwinShotEvery / kSmgPulse * 0.6)));
        for (int n = 0; n < 2; ++n) {
            if (!g_twinFired[n]) continue;
            const TwinShotResult hit = TwinShotHit(g_twinMuzzle[n], g_twinDir[n], perShot, g_move.staggered, now);
            if (hit.enemy) {
                ++g_move.hits;
                static int logged = 0;
                if (logged < 6) {
                    ++logged;
                    RM_LOGI("twin guns: gun %d's shot hit %s for %d%s", n, engine::ClassName(hit.enemy).c_str(), perShot, hit.killed ? " (killed)" : "");
                }
            }
        }
    }
    if (now < g_move.nextPulse) return;
    if (g_move.kind == "dual_smg") {
        g_move.nextPulse = now + kSmgPulse;
        ++g_move.pulses;
        if (g_move.twinGuns) return;  // the guns' own shots hit (TwinShotHit); the cone is the fallback without them
        float fx = g_move.dirX, fz = g_move.dirZ;
        PlayerFacing(local, fx, fz);  // she turns while she fires
        // Health alone fell as if a ray hit them, and they dropped once their own action ended
        // (user playtest 2026-11-04). A Majini hit now staggers the first time, and the killing
        // shot blows it away before the damage lands (a dead one takes no action), so it falls
        // there and then.
        for (const auto& [enemy, d] : EnemiesAround(local, kSmgRange, kSmgCone, fx, fz)) {
            (void)d;
            const auto hp = engine::ReadHp(enemy);
            if (!hp || hp->hp <= 0) continue;
            const bool kills = g_move.damage >= hp->hp;
            const bool reacted = g_move.staggered.count(enemy) != 0;
            if (kills) engine::StartAction(enemy, re5::off::kEm10DmgFlyoff, ReactionClass(re5::off::kEm10DmgFlyoff));
            if (!director::Damage(enemy, g_move.damage)) continue;
            ++g_move.hits;
            g_specialVictims[enemy] = now;
            if (!kills && !reacted && engine::StartAction(enemy, re5::off::kEm10DmgYoroke, ReactionClass(re5::off::kEm10DmgYoroke))) {
                g_move.staggered.insert(enemy);
            }
        }
    } else if (g_move.kind == "backup") {
        g_move.nextPulse = now + kBackupPulse;
        ++g_move.pulses;
        auto targets = EnemiesAround(local, kBackupRange, -1.0f, 0.0f, 1.0f);
        if (!targets.empty()) {
            const auto nearest = std::min_element(targets.begin(), targets.end(),
                                                  [](const auto& a, const auto& b) { return a.second < b.second; });
            if (director::Damage(nearest->first, g_move.damage)) {
                ++g_move.hits;
                g_specialVictims[nearest->first] = now;
            }
        }
    }
}

// Grab immunity (a build's break_grabs: Chris's Iron Grip, Ada's Grapple Gun; dev "grabs break"):
// a grab ends at once because the grabber's own grab is ended (the user, 2026-11-23: "end the
// grabber's own action, which frees the player"). In a grab the player's action is the grabber's
// hold of him (a cEmNN..._PL class). How each family's hold lets him go, from its update (vtable
// slot +0x28, decompiled 2026-11-23):
//  - Majini (cEm10 NeckHang, BackHold, ...; 0x00C26FB0, grabber at +0xC): once the grabber leaves its
//    grab (seen in game with Iron Grip since 2026-11-04). It is thrown off with its own reaction.
//  - the big axe men (cEm20 AtkHanging 0x00873D90, AtkExecCatch 0x00875A90; grabber at +0xC): once the
//    grabber's action (+0x10E0) is no longer the grab (0x18, 0x30). Their AtkExecKill (0x00876420)
//    checks nothing: a kill under way is left to the game (the catch before it is broken).
//  - the chainsaw men (cEm22 AtkCutting 0x0087C5E0, AtkCutsDown 0x0087C9F0; grabber at +0xC): only once
//    the grabber is gone, then the hold starts the player's action 0. Here: the grabber's reaction,
//    then the player's action 0 as the hold would.
//  - the Village's creature (cEm0b AtkCatchHit 0x00853BD0; its grabber at +0x24, the player at +0x20):
//    once the grabber's +0x1B5C bit 10 is clear or it is gone, then the player's action 0x83. Here:
//    the grabber's reaction, then that action.
//  - the Uroboros (uEm40, uEm41) and Uroboros Wesker (cEm82 drill): their own escape (kLethalHolds).
// Any other hold (the Wesker bosses' blows, Jill's) is logged and left to the game.
constexpr std::size_t kHoldGrabber = 0x0C;
struct GrabFamily {
    const char* family;        // the hold's class prefix
    std::size_t grabberAt;     // where the hold keeps its grabber
    const char* reactions[3];  // the grabber's own reactions (its action table's classes), tried in turn
    int releaseAction;         // -1: the hold lets go itself; else the player's action its own release starts
};
constexpr GrabFamily kGrabFamilies[] = {
    {"cEm10", kHoldGrabber, {"cEm10ActDmgFlyoff", "cEm10ActDmgYoroke", nullptr}, -1},
    {"cEm20", kHoldGrabber, {"cEm20ActDmgKneelDown", "cEm20ActDmg", "cEm20ActDmgSpin"}, -1},
    {"cEm22", kHoldGrabber, {"cEm22ActDmgStaggers", "cEm22ActDmg", nullptr}, 0},
    {"cEm0b", 0x24, {"cEm0bActDmgBlown", "cEm0bActDmgS", nullptr}, 0x83},
};
std::uintptr_t g_grabBroken = 0;  // the hold action handled last (one try per grab)

// The grabber's first reaction of `f` that starts ("" when none did).
std::string StartGrabberReaction(std::uintptr_t grabber, const GrabFamily& f) {
    for (const char* cls : f.reactions) {
        if (cls == nullptr) break;
        const auto ids = engine::ActionIdsOf(grabber, cls);
        if (!ids.empty() && engine::StartAction(grabber, ids.front(), cls)) return cls;
    }
    return {};
}

// The player's action `id` started as a hold's own release does (by its class in his table).
bool StartPlayerAction(std::uintptr_t player, int id) {
    const auto names = engine::ActionNames(player);
    if (id < 0 || static_cast<std::size_t>(id) >= names.size() || names[static_cast<std::size_t>(id)].empty()) return false;
    return engine::StartAction(player, id, names[static_cast<std::size_t>(id)].c_str());
}

void DriveGrabBreak(double now) {
    rm::RunController& run = *g->run;
    if (!run.HasActiveRun() || run.phase() != rm::Phase::ArenaActive || (!run.BreaksGrabs(now) && !g->devBreakGrabs)) {
        return;
    }
    const auto local = engine::LocalPlayer();
    if (!local) return;
    const auto action = ReadOr<std::uintptr_t>(local + re5::off::kPlayerAction, 0);
    const std::string name = action ? engine::ClassName(action) : std::string();
    const bool hold = name.size() > 3 && name.compare(name.size() - 3, 3, "_PL") == 0 && name.find("Esc") == std::string::npos;
    if (!hold) {
        g_grabBroken = 0;
        return;
    }
    if (action == g_grabBroken) return;
    g_grabBroken = action;
    const std::string family = name.substr(0, 5);
    const auto freed = [&](const char* how) {
        g->notice = "GRAB BROKEN";
        g->noticeUntil = now + 1.2;
        RM_LOGI("grab immunity: %s %s", name.c_str(), how);
    };
    // Uroboros Wesker's drill (his hold keeps no grabber the mod knows): the arena's boss lets go
    // through its own release once its DrillWait holds him.
    if (family == "cEm82") {
        const std::uintptr_t boss = g->boss.unit;
        const BossHold* h = boss ? LethalHold(engine::CurrentActionName(boss)) : nullptr;
        if (h == nullptr) {
            g_grabBroken = 0;  // not yet holding him: asked again on the next frame
            return;
        }
        if (ReleaseHold(boss, *h)) {
            freed("let go (his release)");
        } else {
            RM_LOGI("grab immunity: %s kept (no release found)", name.c_str());
        }
        return;
    }
    const GrabFamily* f = nullptr;
    for (const GrabFamily& k : kGrabFamilies) {
        if (family == k.family) f = &k;
    }
    const auto grabber = ReadOr<std::uintptr_t>(action + (f ? f->grabberAt : kHoldGrabber), 0);
    const std::string cls = grabber ? engine::ClassName(grabber) : std::string();
    const auto hp = grabber ? engine::ReadHp(grabber) : std::nullopt;
    if (cls.rfind("uEm", 0) != 0 || !hp || hp->hp <= 0) {
        RM_LOGI("grab immunity: %s, no grabber found (%s); left to the game", name.c_str(), cls.empty() ? "none" : cls.c_str());
        return;
    }
    // A Uroboros' grab: let go through its own escape once it holds him (kLethalHolds); while it
    // still reaches for him, asked again on the next frame.
    if (cls == "uEm40" || cls == "uEm41") {
        const BossHold* h = LethalHold(engine::CurrentActionName(grabber));
        if (h == nullptr) {
            g_grabBroken = 0;
            return;
        }
        if (ReleaseHold(grabber, *h)) {
            freed(("by " + cls + ": let go (its escape)").c_str());
        } else {
            RM_LOGI("grab immunity: %s by %s kept its hold (no escape found)", name.c_str(), cls.c_str());
        }
        return;
    }
    if (f == nullptr) {
        RM_LOGI("grab immunity: %s by %s, a hold the mod does not know; left to the game", name.c_str(), cls.c_str());
        return;
    }
    if (name == "cEm20ActAtkExecKill_PL") {
        RM_LOGI("grab immunity: %s by %s, its kill already under way; left to the game", name.c_str(), cls.c_str());
        return;
    }
    const std::string reaction = StartGrabberReaction(grabber, *f);
    const bool released = f->releaseAction >= 0 && StartPlayerAction(local, f->releaseAction);
    if (reaction.empty() && !released) {
        RM_LOGI("grab immunity: %s by %s kept its grab (no reaction started, the player not released)", name.c_str(), cls.c_str());
        return;
    }
    std::string how = "by " + cls + ": " + (reaction.empty() ? std::string("no reaction") : "thrown off (" + reaction + ")");
    if (f->releaseAction >= 0) {
        how += released ? ", the player let go (his action " + std::to_string(f->releaseAction) + ")" : ", the player's release refused";
    }
    freed(how.c_str());
}

// Game tick: each special's combo starts it during an arena; the move runs its course. While a
// build with specials fights, their bindings are the mod's (hidden from the game).
void DriveSpecial(double now) {
    rm::RunController& run = *g->run;
    const bool arena = run.HasActiveRun() && run.phase() == rm::Phase::ArenaActive && g->match.inMatch;
    const rm::SkinBuild& build = run.state().character.build;
    std::vector<OwnedInput> owned;
    if (arena) {
        for (int slot = 0; slot < 2; ++slot) {
            if (build.Special(slot).Any()) owned.push_back(OwnedFor(slot));
        }
    }
    // The map editor's L3 + R3 (the game never sees them together in a match).
    if (g->match.inMatch && mapeditor::PadCombo() != 0) owned.push_back(OwnedInput{-1, mapeditor::PadCombo(), 0});
    if (run.ActiveSeat() == 0) {
        SetOwnedInputs(owned);
        if (run.SeatCount() < 2) {
            for (int user = 0; user < 4; ++user) SetOwnedPadInputs(user, {});
        }
    } else {
        std::vector<unsigned short> combos;
        for (const OwnedInput& o : owned) {
            if (o.xinput) combos.push_back(o.xinput);
        }
        SetOwnedPadInputs(PadUserOfSeat(run.ActiveSeat()), combos);
    }
    WatchDodge(now);
    StepBossMove(now);
    StepTransformation(now);
    StepRumble(now);
    WatchU8();
    if (!arena) {
        EndBossMove(engine::LocalPlayer(), "arena over");
        EndSpecialMove("arena over");
        g_specialVictims.clear();
        for (int slot = 0; slot < 2; ++slot) g_comboHeld[slot] = SpecialComboDown(slot);
        return;
    }
    const auto me = engine::LocalPlayer();
    const std::string blocked = SpecialBlocked(me);
    for (int slot = 0; slot < 2; ++slot) {
        if (!build.Special(slot).Any()) continue;
        const char* source = "?";
        const bool down = SpecialComboDown(slot, &source);
        if (down && !g_comboHeld[slot]) {
            if (blocked.empty()) {
                StartSpecial(now, slot, source);
            } else {
                static double loggedAt = -10.0;
                if (now - loggedAt > 2.0) {
                    loggedAt = now;
                    RM_LOGI("special: slot %d pressed while %s; not used", slot, blocked.c_str());
                }
            }
        }
        g_comboHeld[slot] = down;
    }
    // A move in progress stops when he is grabbed, hit or down (not while it plays its own dodge,
    // a boss move's hold, or a hit the game gives no reaction).
    if (!g_move.kind.empty() && !blocked.empty() && blocked.rfind("cPlAction_pl_act_avoid", 0) != 0 && blocked != kHoldClass &&
        blocked != kHitBlipClass) {
        EndSpecialMove(("interrupted: " + blocked).c_str());
    }
    StepSpecial(now);
    // A dash special's ring shows the move the button would make (checked 10 times a second).
    const rm::SkinSpecial& sp = build.special;
    if (sp.kind == "dash" && g_move.kind.empty() && now - g_armedAt >= 0.1) {
        g_armedAt = now;
        if (const auto local = engine::LocalPlayer()) {
            g_armedMove = PlanDash(local, static_cast<float>(sp.power > 0.0 ? sp.power : 5.0) * 100.0f).move;
        }
    }
}

// A special's HUD ring (bottom left, the 1280x720 canvas mapped like the menu icons; the second
// special to the right of the first): its icon in a ring, a dark sweep over it while it recovers
// with the seconds left, gold when ready, green while it acts; its name and binding under it.
void DrawSpecialWidget(int slot) {
    rm::RunController& run = *g->run;
    const double now = Now();
    const rm::SpecialState st = run.Special(now, slot);
    if (st.kind.empty()) return;
    IDirect3DDevice9* device = overlay::FrameDevice();
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float k = std::min(display.x / 1280.0f, display.y / 720.0f);
    const float ox = (display.x - 1280.0f * k) * 0.5f;
    const float oy = (display.y - 720.0f * k) * 0.5f;
    const ImVec2 c(ox + (96.0f + 104.0f * static_cast<float>(slot)) * k, oy + (596.0f + g_drawShiftY) * k);
    const float r = 38.0f * k;
    ImDrawList* list = ImGui::GetBackgroundDrawList();
    const bool acting = slot == 1 ? now < g_burstUntil : !g_move.kind.empty() && g_move.kind != "dash";
    const bool ready = st.ready;
    // Wesker's dash shows the move the button would make now.
    std::string icon = st.icon, name = Upper(Plain(st.name));
    if (st.kind == "dash" && !g_armedMove.empty()) {
        icon = g_armedMove == "lunge" ? "lunge" : "dash";
        name = Upper(g_armedMove);
    }
    list->AddCircleFilled(c, r, IM_COL32(0, 0, 0, 150), 48);
    if (device) {
        if (const auto texture = icons::Texture(device, icon)) {
            const float half = 26.0f * k;
            const int tint = ready || acting ? 255 : 120;
            list->AddImage(static_cast<ImTextureID>(texture), ImVec2(c.x - half, c.y - half), ImVec2(c.x + half, c.y + half),
                           ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), IM_COL32(tint, tint, tint, 255));
        }
    }
    if (st.cooldown_left > 0.0 && st.cooldown_total > 0.0) {
        const float fraction = static_cast<float>(std::min(1.0, st.cooldown_left / st.cooldown_total));
        const float a0 = -IM_PI * 0.5f;
        list->PathLineTo(c);
        list->PathArcTo(c, r - 2.0f * k, a0, a0 + fraction * 2.0f * IM_PI, 48);
        list->PathFillConvex(IM_COL32(0, 0, 0, 170));
    }
    const float pulse = 0.6f + 0.4f * static_cast<float>(std::sin(now * 4.0));
    const ImU32 ring = acting  ? IM_COL32(120, 230, 120, 255)
                       : ready ? IM_COL32(255, 210, 127, static_cast<int>(255 * pulse))
                               : IM_COL32(150, 150, 150, 200);
    list->AddCircle(c, r, ring, 48, (ready || acting ? 3.0f : 2.0f) * k);
    ImFont* font = ImGui::GetFont();
    auto centred = [&](const std::string& text, float size, float y, ImU32 color) {
        const ImVec2 sz = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str());
        const ImVec2 at(c.x - sz.x * 0.5f, y);
        list->AddText(font, size, ImVec2(at.x + 1.0f, at.y + 1.0f), IM_COL32(0, 0, 0, 200), text.c_str());
        list->AddText(font, size, at, color, text.c_str());
    };
    std::string middle;
    if (acting) middle = "ACTIVE";
    else if (st.arenas_left > 0) middle = st.arenas_left == 1 ? "NEXT ARENA" : std::to_string(st.arenas_left) + " ARENAS";
    else if (st.cooldown_left > 0.0) middle = std::to_string(static_cast<int>(std::ceil(st.cooldown_left)));
    if (!middle.empty()) centred(middle, (middle.size() > 3 ? 13.0f : 26.0f) * k, c.y - (middle.size() > 3 ? 7.0f : 14.0f) * k, IM_COL32(255, 255, 255, 255));
    centred(name, 15.0f * k, c.y + r + 4.0f * k, ready ? IM_COL32(255, 210, 127, 255) : IM_COL32(220, 220, 220, 230));
    centred(SpecialBindingText(slot), 12.0f * k, c.y + r + 20.0f * k, IM_COL32(200, 200, 200, 200));
}

// The equipped gun's card (M8, user playtest 2026-11-03: no way to tell a weapon's stats): its
// name, rarity, level and what they add, for a few seconds after a switch (bottom right, above
// the game's own weapon panel).
std::string g_cardWeapon;
double g_cardUntil = -1.0;

void WatchEquippedWeapon(double now) {
    rm::RunController& run = *g->run;
    if (!run.HasActiveRun() || run.phase() != rm::Phase::ArenaActive || !g->match.inMatch) {
        g_cardWeapon.clear();
        return;
    }
    const auto id = EquippedWeaponBaseId();
    const std::string base = id ? *id : std::string();
    if (base != g_cardWeapon) {
        g_cardWeapon = base;
        g_cardUntil = base.empty() ? -1.0 : now + 4.0;
    }
}

void DrawWeaponCard() {
    rm::RunController& run = *g->run;
    const double now = Now();
    if (g_cardWeapon.empty() || now > g_cardUntil || !run.HasActiveRun() || !g->match.inMatch || matchui::IsOpen()) return;
    const rm::RunSnapshot s = run.Snapshot(now);
    const rm::WeaponView* w = nullptr;
    for (const rm::WeaponView& v : s.weapons) {
        if (v.base_id == g_cardWeapon) w = &v;
    }
    if (w == nullptr) return;
    std::vector<std::pair<std::string, ImU32>> lines;
    const std::uint32_t rarity = RarityColour(w->rarity);
    const ImU32 head = rarity ? IM_COL32((rarity >> 16) & 0xFF, (rarity >> 8) & 0xFF, rarity & 0xFF, 255) : IM_COL32(240, 240, 240, 255);
    lines.emplace_back(Upper(Plain(w->name)) + "   LV " + std::to_string(w->level), head);
    char text[96];
    std::snprintf(text, sizeof(text), "%s   DAMAGE x%.2f, LEVEL +%d PERCENT", Upper(w->rarity).c_str(), w->base_mult,
                  static_cast<int>(std::lround(w->level_bonus * 100.0)));
    lines.emplace_back(text, IM_COL32(220, 220, 220, 235));
    for (std::size_t i = 0; i < w->affixes.size() && i < 8; ++i) lines.emplace_back(Upper(Plain(w->affixes[i])), IM_COL32(200, 230, 200, 235));
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float k = std::min(display.x / 1280.0f, display.y / 720.0f);
    const float ox = (display.x - 1280.0f * k) * 0.5f;
    const float oy = (display.y - 720.0f * k) * 0.5f;
    ImDrawList* list = ImGui::GetBackgroundDrawList();
    ImFont* font = ImGui::GetFont();
    const float size = 15.0f * k, gap = 18.0f * k;
    float width = 0.0f;
    for (const auto& [line, color] : lines) width = std::max(width, font->CalcTextSizeA(size, FLT_MAX, 0.0f, line.c_str()).x);
    const float right = ox + 1250.0f * k, bottom = oy + (548.0f + g_drawShiftY) * k;
    const float top = bottom - gap * static_cast<float>(lines.size()) - 12.0f * k;
    const float fade = static_cast<float>(std::min(1.0, (g_cardUntil - now) / 0.5));
    list->AddRectFilled(ImVec2(right - width - 20.0f * k, top), ImVec2(right, bottom), IM_COL32(0, 0, 0, static_cast<int>(150 * fade)), 6.0f * k);
    float y = top + 6.0f * k;
    for (const auto& [line, color] : lines) {
        const float w2 = font->CalcTextSizeA(size, FLT_MAX, 0.0f, line.c_str()).x;
        const ImVec2 at(right - 10.0f * k - w2, y);
        const int alpha = static_cast<int>(((color >> IM_COL32_A_SHIFT) & 0xFF) * fade);
        list->AddText(font, size, ImVec2(at.x + 1.0f, at.y + 1.0f), IM_COL32(0, 0, 0, alpha), line.c_str());
        list->AddText(font, size, at, (color & ~IM_COL32_A_MASK) | (static_cast<ImU32>(alpha) << IM_COL32_A_SHIFT), line.c_str());
        y += gap;
    }
}

// What enemies do just after the player hits them (the stagger states the lunge looks for): one
// line per class and state in a session.
struct HitSample {
    std::uintptr_t enemy = 0;
    double at = 0.0;
};
std::vector<HitSample> g_hitSamples;
std::set<std::string> g_hitStatesSeen;

void SampleHitStates(double now) {
    for (auto it = g_hitSamples.begin(); it != g_hitSamples.end();) {
        if (now < it->at) {
            ++it;
            continue;
        }
        const std::string state = engine::CurrentActionName(it->enemy);
        const std::string key = engine::ClassName(it->enemy) + " " + state;
        if (!state.empty() && g_hitStatesSeen.size() < 80 && g_hitStatesSeen.insert(key).second) {
            RM_LOGI("enemy states: %s after a hit%s", key.c_str(), Staggered(it->enemy) ? " (a lunge's stagger)" : "");
        }
        it = g_hitSamples.erase(it);
    }
}

// Speed (a run stat: Excella's melee kills; a cryo elite's chill takes it away). True speed since
// 2026-11-23 (the user's item 8; it was a warp along each step): while the player walks, runs or
// backs up, his body's motions (layers 0..2, re5_layout kMotionLayer0Speed) play that much faster,
// and their root tracks carry him that much further, walls and floors the game's own. A layer's
// speed the game set (a new motion) is its base; the base comes back when he stops moving. Each
// arena logs the ground he covered while running, for the playtest's numbers.
struct SpeedTrack {
    std::uintptr_t player = 0;
    float base[3] = {};
    float wrote[3] = {};
    bool active = false;
    // The run's ground speed this arena (units a second): measured from his position each tick.
    float last[3] = {};
    bool haveLast = false;
    double lastAt = -1.0, runSeconds = 0.0, runUnits = 0.0;
    int arena = -1;
    bool logged = false;
};
SpeedTrack g_speed;
constexpr int kSpeedLayers = 3;
constexpr double kSpeedMultMin = 0.3, kSpeedMultMax = 2.0;
constexpr double kSpeedLogAfter = 8.0;  // seconds of running before the arena's line

std::uintptr_t LayerSpeedAt(std::uintptr_t player, int layer) {
    return player + re5::off::kMotionLayer0Speed + static_cast<std::size_t>(layer) * re5::off::kMotionLayerStride;
}

void RestoreLayerSpeeds() {
    if (!g_speed.active) return;
    g_speed.active = false;
    if (!g_speed.player) return;
    for (int n = 0; n < kSpeedLayers; ++n) {
        const std::uintptr_t at = LayerSpeedAt(g_speed.player, n);
        if (ReadOr<float>(at, -1.0f) == g_speed.wrote[n]) SafeStore(at, g_speed.base[n]);  // still ours: back to the game's
    }
}

void ApplyMoveSpeed() {
    rm::RunController& run = *g->run;
    const double now = Now();
    // The build's speed, less a cryo elite's chill (its hits; the user's elites, 2026-11-23).
    const double bonus = (run.HasActiveRun() ? run.state().stats.move_speed + run.CharmStats().move_speed : 0.0) - EliteChill(g_adapterSeat, now);
    const double mult = std::clamp(1.0 + bonus, kSpeedMultMin, kSpeedMultMax);
    const auto local = engine::LocalPlayer();
    const bool arena = local && run.HasActiveRun() && run.phase() == rm::Phase::ArenaActive && g->match.inMatch;
    const std::string action = arena ? engine::CurrentActionName(local) : std::string();
    const bool running = action.rfind("cPlAction_pl_act_run", 0) == 0;
    const bool moving = running || action.rfind("cPlAction_pl_act_walk", 0) == 0 || action.rfind("cPlAction_pl_act_back", 0) == 0;
    const bool still = !arena || GamePaused() || ItemScreenOpen();

    // The arena's run speed (measured whatever the speed: the line without a bonus is the baseline).
    if (arena && run.state().arena_index != g_speed.arena) {
        g_speed.arena = run.state().arena_index;
        g_speed.runSeconds = g_speed.runUnits = 0.0;
        g_speed.logged = false;
        g_speed.haveLast = false;
    }
    if (arena) {
        float pos[3];
        for (int k = 0; k < 3; ++k) pos[k] = ReadOr<float>(local + re5::off::kUnitPosition + k * 4, 0.0f);
        if (g_speed.haveLast && g_speed.player == local && running && !still && g_speed.lastAt >= 0.0) {
            const double dt = now - g_speed.lastAt;
            const float dx = pos[0] - g_speed.last[0], dz = pos[2] - g_speed.last[2];
            const double step = std::sqrt(dx * dx + dz * dz);
            if (dt > 0.0 && dt < 0.25 && step < 200.0) {  // a longer gap or jump is not running (a warp, a load)
                g_speed.runSeconds += dt;
                g_speed.runUnits += step;
            }
        }
        for (int k = 0; k < 3; ++k) g_speed.last[k] = pos[k];
        g_speed.haveLast = true;
        g_speed.lastAt = now;
        if (!g_speed.logged && g_speed.runSeconds >= kSpeedLogAfter) {
            g_speed.logged = true;
            RM_LOGI("move speed: arena %d, x%.2f (bonus %+.3f), running %.0f units/s over %.1f s", g_speed.arena, mult, bonus,
                    g_speed.runUnits / g_speed.runSeconds, g_speed.runSeconds);
        }
    }

    if (local != g_speed.player) {
        RestoreLayerSpeeds();
        g_speed.player = local;
        g_speed.haveLast = false;
    }
    if (!moving || still || mult == 1.0 || !g_move.kind.empty()) {
        RestoreLayerSpeeds();
        return;
    }
    for (int n = 0; n < kSpeedLayers; ++n) {
        const std::uintptr_t at = LayerSpeedAt(local, n);
        const float s = ReadOr<float>(at, -1.0f);
        if (!(s > 0.0f && s < 10.0f)) {  // no motion there, or not a speed
            g_speed.wrote[n] = -1.0f;
            continue;
        }
        if (!g_speed.active || s != g_speed.wrote[n]) g_speed.base[n] = s;  // the game's own (a new motion)
        const float want = static_cast<float>(g_speed.base[n] * mult);
        g_speed.wrote[n] = SafeStore(at, want) ? want : -1.0f;
    }
    g_speed.active = true;
}

// ---- M10: each player's specials, moves, weapon card and flamethrower --------------------------
// The active seat's are the live globals; the others wait here (SwapLateSeat, from SeatTurn).
struct LateSeat {
    SpecialMove move;
    bool comboHeld[2] = {false, false};
    double specialDeniedUntil = 0.0;
    double burstUntil = -1.0;
    std::string armedMove;
    double armedAt = -1.0;
    std::uintptr_t twinGuns[2] = {0, 0};
    int twinGunsGeneration = -1;
    double dodgeAt = -1.0;
    bool dodgeSeen = false;
    BossMove boss;
    std::uintptr_t grabBroken = 0;
    std::string cardWeapon;
    double cardUntil = -1.0;
    SpeedTrack speed;
    std::uintptr_t flameUnit = 0;
    FlameHideState flameHide;
    RefuelState refuel;
    std::string flameStreamPath, flameStreamCompanion;
    bool flameStreamLoops = false;
    rm::Element flameStreamElement = rm::Element::Incendiary;
    FlameStreamState flameStream;
};
std::array<LateSeat, 2> g_lateSeats;

void SwapLateSeat(int index) {
    if (index < 0 || index >= static_cast<int>(g_lateSeats.size())) return;
    LateSeat& s = g_lateSeats[static_cast<std::size_t>(index)];
    using std::swap;
    swap(g_move, s.move);
    swap(g_comboHeld, s.comboHeld);
    swap(g_specialDeniedUntil, s.specialDeniedUntil);
    swap(g_burstUntil, s.burstUntil);
    swap(g_armedMove, s.armedMove);
    swap(g_armedAt, s.armedAt);
    swap(g_twinGuns, s.twinGuns);
    swap(g_twinGunsGeneration, s.twinGunsGeneration);
    swap(g_dodgeAt, s.dodgeAt);
    swap(g_dodgeSeen, s.dodgeSeen);
    swap(g_boss, s.boss);
    swap(g_grabBroken, s.grabBroken);
    swap(g_cardWeapon, s.cardWeapon);
    swap(g_cardUntil, s.cardUntil);
    swap(g_speed, s.speed);
    swap(g_flameUnit, s.flameUnit);
    swap(g_flameHide, s.flameHide);
    swap(g_refuel, s.refuel);
    swap(g_flameStreamPath, s.flameStreamPath);
    swap(g_flameStreamCompanion, s.flameStreamCompanion);
    swap(g_flameStreamLoops, s.flameStreamLoops);
    swap(g_flameStreamElement, s.flameStreamElement);
    swap(g_flameStreamState, s.flameStream);
}

// M10: whose pad is whose, read in the split-screen lobby: player 2 joins with START on their pad,
// player 1 readies with A (or Enter on the keyboard). A run's pads are those of its first match.
std::array<double, 4> g_padStartAt{-10.0, -10.0, -10.0, -10.0};
std::array<double, 4> g_padReadyAt{-10.0, -10.0, -10.0, -10.0};

void WatchLobbyPads(double now) {
    for (int user = 0; user < 4; ++user) {
        const unsigned short b = RawXInputButtonsOf(user);
        if (b & 0x0010) g_padStartAt[static_cast<std::size_t>(user)] = now;
        if (b & 0x1010) g_padReadyAt[static_cast<std::size_t>(user)] = now;  // A or START
    }
    static int lastJoin = -1, lastReady = -1;
    const bool lobby = (g->coopPlayers == 2 && !g->run->HasActiveRun()) || g->coopLobbyNeeded;
    if (!lobby) {
        lastJoin = lastReady = -1;
        return;
    }
    const auto gw = ReadOr<std::uintptr_t>(ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0) + re5::off::kGameWork, 0);
    const int join = gw ? ReadOr<std::int32_t>(gw + 0x624, -1) : -1;    // player 2: 0 out, 1 in, 2 ready
    const int ready = gw ? ReadOr<std::int32_t>(gw + 0x620, -1) : -1;   // player 1: 1 in, 2 ready
    const auto latest = [&](const std::array<double, 4>& at, int skip) {
        int best = -1;
        for (int user = 0; user < 4; ++user) {
            if (user == skip || now - at[static_cast<std::size_t>(user)] > 1.5) continue;
            if (best < 0 || at[static_cast<std::size_t>(user)] > at[static_cast<std::size_t>(best)]) best = user;
        }
        return best;
    };
    if (lastJoin == 0 && join == 1) {
        const int user = latest(g_padStartAt, -1);
        if (user >= 0) g->p2Pad = user;
        RM_LOGI("co-op: player 2 joined the lobby with %s", user >= 0 ? ("XInput user " + std::to_string(user)).c_str() : "a pad not seen");
    }
    if (lastReady == 1 && ready == 2) {
        g->p1Pad = latest(g_padReadyAt, g->p2Pad);  // -1: the keyboard
        RM_LOGI("co-op: player 1 readied with %s", g->p1Pad >= 0 ? ("XInput user " + std::to_string(g->p1Pad)).c_str() : "the keyboard");
    }
    lastJoin = join;
    lastReady = ready;
}

// M10: the enemies-left label on player 2's half of the split screen (the game's text routine draws
// only in the top view), under the counter the game draws there, 360 lines lower than the top's.
matchui::Hud g_splitHud;

void DrawSplitHud() {
    if (!g_splitHud.split || matchui::IsOpen()) return;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float k = std::min(display.x / 1280.0f, display.y / 720.0f);
    const float ox = (display.x - 1280.0f * k) * 0.5f;
    const float oy = (display.y - 720.0f * k) * 0.5f;
    ImDrawList* list = ImGui::GetBackgroundDrawList();
    ImFont* font = ImGui::GetFont();
    const auto text = [&](const std::string& s, float x, float y, float size, ImU32 colour) {
        if (s.empty()) return;
        const ImVec2 sz = font->CalcTextSizeA(size * k, FLT_MAX, 0.0f, s.c_str());
        const ImVec2 at(ox + x * k - sz.x * 0.5f, oy + (y + kSplitHalfLines) * k - sz.y * 0.5f);
        list->AddText(font, size * k, ImVec2(at.x + 1.0f, at.y + 1.0f), IM_COL32(0, 0, 0, 200), s.c_str());
        list->AddText(font, size * k, at, colour, s.c_str());
    };
    // The arena, supplies, keys and notices are the players' together: shown once, at the top of
    // the screen as in solo (the user, 2026-11-18: "if they both have the same ... why couldn't we
    // just have it once like the SP has?"). Only the counter's label stays, under the counter the
    // game itself draws in each half.
    // The counter's label just under the game's small counter at the top of player 2's half (the
    // user, 2026-11-21: "player 2 still has enemies left in the middle"; match_ui's kSplitCenterY).
    text(g_splitHud.center, 640.0f, 70.0f, 15.0f, IM_COL32(220, 220, 220, 200));
}

// ---- Developer: the UI lab (the user, 2026-11-21: "make tests with everything you find") ----------
// The ways the mod can show UI, each tried with a change: the game's text routine (uilab text), a
// loaded texture rewritten (uilab tex), a layout element moved (uilab layout / move), the overlay
// (uilab imgui). "uilab off" puts everything back.
std::atomic<bool> g_labImgui{false};
struct LabMove {
    std::uintptr_t element = 0;
    float x = 0.0f, y = 0.0f;  // where it was
};
std::vector<LabMove> g_labMoves;

std::uintptr_t LabScreen(const std::string& token) {
    if (token == "ck0" || token == "ck1") return CockpitObject(token[2] - '0');
    return static_cast<std::uintptr_t>(std::strtoul(token.c_str(), nullptr, 16));
}

void LabTextShowcase(bool on) {
    std::vector<matchui::LabText> t;
    if (on) {
        t.push_back({9, "UI LAB   THE GAME'S OWN TEXT", 640, 24, 0.5f, 0xFFFFFFFFu});
        const float scales[] = {0.3f, 0.45f, 0.65f, 0.9f};
        for (int i = 0; i < 4; ++i) t.push_back({3, "SCALE", 200, 76 + i * 46 + i * i * 6, scales[i], 0xFFFFFFFFu});
        const std::uint32_t colours[] = {0xFFFFFFFFu, 0xFF6CE06Cu, 0xFF5AA8FFu, 0xFFC07CFFu, 0xFFFFA040u, 0xFFFF5050u};
        for (int i = 0; i < 6; ++i) t.push_back({4, "COLOUR", 520, 72 + i * 34, 0.45f, colours[i]});
        const std::uint32_t alphas[] = {0xFF, 0xC0, 0x80, 0x40};
        for (int i = 0; i < 4; ++i) t.push_back({5, "FADING", 820, 76 + i * 40, 0.5f, (alphas[i] << 24) | 0xFFD27Fu});
        t.push_back({6, "TWO LINES\nIN ONE TEXT", 1080, 100, 0.42f, 0xFFFFFFFFu});
        t.push_back({7, "ANYWHERE", 110, 330, 0.4f, 0xFF60FF60u});
        t.push_back({7, "ANYWHERE", 1170, 330, 0.4f, 0xFF60FF60u});
        t.push_back({7, "ANYWHERE", 1080, 250, 0.7f, 0x90FFFFFFu});
    }
    matchui::SetLabTexts(std::move(t));
}

void LabCommand(const std::string& args) {
    std::istringstream words(args);
    std::string what;
    words >> what;
    if (what == "text") {
        LabTextShowcase(true);
        RM_LOGW("ui lab: the game's text showcase on");
    } else if (what == "tex") {
        // "uilab tex <path part> <x> <y> <png file>"
        std::string part, file;
        int x = 0, y = 0;
        words >> part >> x >> y;
        std::getline(words, file);
        if (!file.empty() && file[0] == ' ') file.erase(0, 1);
        hudnames::LabPut(part, x, y, std::filesystem::path(file));
        RM_LOGW("ui lab: %s at %d,%d from %s queued", part.c_str(), x, y, file.c_str());
    } else if (what == "texback") {
        hudnames::LabRestore();
    } else if (what == "layout" || what == "move") {
        // "uilab layout <screen|ck0|ck1> <element>": its fields; "uilab move ... <dx> <dy>": moved.
        std::string screenText, name;
        float dx = 0.0f, dy = 0.0f;
        words >> screenText >> name >> dx >> dy;
        const std::uintptr_t screen = LabScreen(screenText);
        const std::uintptr_t element = screen ? nativemenu::LayoutElementOf(screen, name.c_str()) : 0;
        RM_LOGW("ui lab: %s of %08X (%s, layer %d): element %08X", name.c_str(), static_cast<unsigned>(screen), engine::ClassName(screen).c_str(),
                ReadOr<std::int32_t>(screen + 0x18, -1), static_cast<unsigned>(element));
        if (!element) return;
        for (int row = 0; row < 8; ++row) {
            float f[4] = {};
            std::uint32_t u[4] = {};
            for (int k = 0; k < 4; ++k) {
                u[k] = ReadOr<std::uint32_t>(element + (row * 4 + k) * 4, 0);
                std::memcpy(&f[k], &u[k], 4);
            }
            RM_LOGW("ui lab:   +%02X: %08X %08X %08X %08X | %.1f %.1f %.1f %.1f", row * 16, u[0], u[1], u[2], u[3], f[0], f[1], f[2], f[3]);
        }
        if (what == "move") {
            const float x = ReadOr<float>(element + 0x50, 0.0f), y = ReadOr<float>(element + re5::addr::kLayoutElementY, 0.0f);
            g_labMoves.push_back({element, x, y});
            SafeStore<float>(element + 0x50, x + dx);
            SafeStore<float>(element + re5::addr::kLayoutElementY, y + dy);
            RM_LOGW("ui lab: %s moved from %.1f, %.1f by %.1f, %.1f", name.c_str(), x, y, dx, dy);
        }
    } else if (what == "find") {
        // "uilab find <element>": the layout layers that have an element of that name.
        std::string name;
        words >> name;
        int hits = 0;
        for (int layer = 0; layer < 0x5C; ++layer) {
            if (const std::uintptr_t e = nativemenu::LayoutElementOnLayer(layer, name.c_str())) {
                RM_LOGW("ui lab: %s on layer %d: element %08X (x %.1f, y %.1f)", name.c_str(), layer, static_cast<unsigned>(e),
                        ReadOr<float>(e + 0x50, 0.0f), ReadOr<float>(e + re5::addr::kLayoutElementY, 0.0f));
                ++hits;
            }
        }
        RM_LOGW("ui lab: %s on %d layers", name.c_str(), hits);
    } else if (what == "moveon") {
        // "uilab moveon <layer> <element> <dx> <dy>": moved (put back by "uilab off").
        int layer = -1;
        std::string name;
        float dx = 0.0f, dy = 0.0f;
        words >> layer >> name >> dx >> dy;
        const std::uintptr_t element = nativemenu::LayoutElementOnLayer(layer, name.c_str());
        if (!element) {
            RM_LOGW("ui lab: no %s on layer %d", name.c_str(), layer);
            return;
        }
        const float x = ReadOr<float>(element + 0x50, 0.0f), y = ReadOr<float>(element + re5::addr::kLayoutElementY, 0.0f);
        g_labMoves.push_back({element, x, y});
        SafeStore<float>(element + 0x50, x + dx);
        SafeStore<float>(element + re5::addr::kLayoutElementY, y + dy);
        RM_LOGW("ui lab: %s on layer %d moved from %.1f, %.1f by %.1f, %.1f", name.c_str(), layer, x, y, dx, dy);
    } else if (what == "imgui") {
        g_labImgui = !g_labImgui.load();
        RM_LOGW("ui lab: the overlay showcase %s", g_labImgui.load() ? "on" : "off");
    } else if (what == "off") {
        LabTextShowcase(false);
        hudnames::LabRestore();
        for (auto it = g_labMoves.rbegin(); it != g_labMoves.rend(); ++it) {
            SafeStore<float>(it->element + 0x50, it->x);
            SafeStore<float>(it->element + re5::addr::kLayoutElementY, it->y);
        }
        g_labMoves.clear();
        g_labImgui = false;
        RM_LOGW("ui lab: everything put back");
    } else {
        RM_LOGW("ui lab: text | tex <path> <x> <y> <png> | texback | layout <screen> <element> | move <screen> <element> <dx> <dy> | imgui | off");
    }
}

// The overlay's showcase: a panel in the mod's serif with the mod's icons, a bust, bars and a ring.
void DrawLabImgui() {
    if (!g_labImgui.load()) return;
    IDirect3DDevice9* device = overlay::FrameDevice();
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float k = std::min(display.x / 1280.0f, display.y / 720.0f);
    const float ox = (display.x - 1280.0f * k) * 0.5f;
    const float oy = (display.y - 720.0f * k) * 0.5f;
    const auto at = [&](float x, float y) { return ImVec2(ox + x * k, oy + y * k); };
    ImDrawList* list = ImGui::GetForegroundDrawList();
    ImFont* serif = overlay::MenuFont();
    ImFont* font = serif ? serif : ImGui::GetFont();
    const auto text = [&](const char* s, float x, float y, float size, ImU32 c) {
        list->AddText(font, size * k, ImVec2(at(x, y).x + 1, at(x, y).y + 1), IM_COL32(0, 0, 0, 200), s);
        list->AddText(font, size * k, at(x, y), c, s);
    };
    // The panel.
    list->AddRectFilled(at(860, 380), at(1250, 700), IM_COL32(12, 10, 8, 215), 8.0f * k);
    list->AddRect(at(860, 380), at(1250, 700), IM_COL32(255, 210, 127, 200), 8.0f * k, 0, 2.0f);
    text("OVERLAY PANEL", 880, 390, 22.0f, IM_COL32(255, 210, 127, 255));
    text("Any font, any picture, anywhere, both halves", 880, 418, 13.0f, IM_COL32(220, 220, 220, 230));
    // Icons (configs\icons) in boxes.
    const char* icons[] = {"handgun", "grenade", "herb", "medkit", "key", "crown"};
    for (int i = 0; i < 6; ++i) {
        const ImVec2 a = at(880.0f + i * 60.0f, 445.0f), b = at(930.0f + i * 60.0f, 495.0f);
        list->AddRectFilled(a, b, IM_COL32(40, 36, 30, 230), 4.0f * k);
        list->AddRect(a, b, i == 2 ? IM_COL32(255, 210, 127, 255) : IM_COL32(255, 255, 255, 60), 4.0f * k, 0, i == 2 ? 2.0f : 1.0f);
        if (const auto tex = device ? icons::Texture(device, icons[i]) : 0) {
            list->AddImage(static_cast<ImTextureID>(tex), ImVec2(a.x + 5 * k, a.y + 5 * k), ImVec2(b.x - 5 * k, b.y - 5 * k));
        }
    }
    // A bust (the game's own portrait art, costume slot 0).
    if (const portraits::Portrait p = device ? portraits::Get(device, 0) : portraits::Portrait{}; p.texture) {
        const float h = 170.0f, w = h * static_cast<float>(p.width) / std::max(1, p.height);
        list->AddImage(static_cast<ImTextureID>(p.texture), at(880, 510), at(880 + w, 510 + h));
    }
    // Bars and a ring.
    const float t = static_cast<float>(std::fmod(Now(), 4.0) / 4.0);
    for (int i = 0; i < 3; ++i) {
        const float y = 520.0f + i * 34.0f;
        const float fill = i == 0 ? 0.8f : i == 1 ? 0.45f : t;
        const ImU32 colours[] = {IM_COL32(90, 220, 90, 255), IM_COL32(240, 200, 70, 255), IM_COL32(90, 160, 255, 255)};
        list->AddRectFilled(at(1010, y), at(1230, y + 14), IM_COL32(30, 30, 30, 220), 3.0f * k);
        list->AddRectFilledMultiColor(at(1010, y), at(1010 + 220 * fill, y + 14), colours[i], colours[i], IM_COL32(20, 20, 20, 255),
                                      IM_COL32(20, 20, 20, 255));
        list->AddRect(at(1010, y), at(1230, y + 14), IM_COL32(255, 255, 255, 70), 3.0f * k);
    }
    const ImVec2 c = at(1120, 650);
    list->PathArcTo(c, 34.0f * k, -1.5708f, -1.5708f + 6.2832f * t, 40);
    list->PathStroke(IM_COL32(255, 210, 127, 255), 0, 6.0f * k);
    list->AddCircle(c, 40.0f * k, IM_COL32(255, 255, 255, 80), 48, 1.5f);
    text("RING", 1104, 640, 15.0f, IM_COL32(255, 255, 255, 230));
}

// M10: a player's own between-arena screen on their half of the split screen, where the game's text
// routine cannot draw (player 2's) or draws rows only (a grid): in the game screens' layout and
// colours, over a dark band so it reads over the paused world. Takes no mod lock (match_ui's own).
void DrawSplitMenus() {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float k = std::min(display.x / 1280.0f, display.y / 720.0f);
    const float ox = (display.x - 1280.0f * k) * 0.5f;
    const float oy = (display.y - 720.0f * k) * 0.5f;
    ImDrawList* list = ImGui::GetBackgroundDrawList();
    ImFont* serif = overlay::MenuFont();
    ImFont* font = serif ? serif : ImGui::GetFont();
    // The game font's scale as an overlay text size: the width of the game's own lines (Georgia; the
    // HUD label's 15 lines for scale 0.36 with the overlay's own font).
    const float kTextPerScale = serif ? 32.0f : 15.0f / 0.36f;
    const auto colour = [](std::uint32_t argb) {
        return IM_COL32((argb >> 16) & 0xFF, (argb >> 8) & 0xFF, argb & 0xFF, (argb >> 24) & 0xFF);
    };
    for (int seat = 0; seat < 2; ++seat) {
        matchui::View v;
        if (!matchui::SplitView(seat, v)) continue;
        const float top = seat == 0 ? 0.0f : kSplitHalfLines;
        const auto at = [&](float x, float y) { return ImVec2(ox + x * k, oy + (top + y) * k); };
        const auto text = [&](const std::string& s, float x, float y, float scale, ImU32 c) {
            if (s.empty()) return;
            const float size = scale * kTextPerScale * k;
            const ImVec2 sz = font->CalcTextSizeA(size, FLT_MAX, 0.0f, s.c_str());
            const ImVec2 p(at(x, y).x - sz.x * 0.5f, at(x, y).y - sz.y * 0.5f);
            list->AddText(font, size, ImVec2(p.x + 1.0f, p.y + 1.0f), IM_COL32(0, 0, 0, 220), s.c_str());
            list->AddText(font, size, p, c, s.c_str());
        };
        list->AddRectFilled(at(0.0f, 0.0f), at(1280.0f, kSplitHalfLines), IM_COL32(0, 0, 0, 110));
        text(v.header, 640.0f, static_cast<float>(v.headerY), v.headerScale, IM_COL32(255, 255, 255, 255));
        for (const matchui::ViewRow& row : v.rows) {
            if (row.cell) {
                // A cell of the item grid: a box, brighter on the cursor.
                const ImVec2 a = at(static_cast<float>(row.x) - 190.0f, static_cast<float>(row.y) - 17.0f);
                const ImVec2 b = at(static_cast<float>(row.x) + 190.0f, static_cast<float>(row.y) + 17.0f);
                list->AddRectFilled(a, b, row.selected ? IM_COL32(60, 50, 20, 200) : IM_COL32(20, 20, 20, 170), 3.0f * k);
                list->AddRect(a, b, row.selected ? IM_COL32(255, 210, 127, 255) : IM_COL32(255, 255, 255, 70), 3.0f * k, 0,
                              row.selected ? 2.0f : 1.0f);
            }
            text(row.label, static_cast<float>(row.x), static_cast<float>(row.y), row.scale, colour(row.argb));
        }
        std::istringstream lines(v.help);
        float y = static_cast<float>(v.helpY);
        for (std::string line; std::getline(lines, line); y += v.helpScale * kTextPerScale * 1.15f) {
            text(line, 640.0f, y, v.helpScale, IM_COL32(255, 255, 255, 255));
        }
    }
}

void DrawSpecialWidgets() {
    rm::RunController& run = *g->run;
    if (!run.HasActiveRun() || run.phase() != rm::Phase::ArenaActive || !g->match.inMatch || matchui::IsOpen()) return;
    if (run.SeatCount() > 1) {
        // M10: each player's rings on their half of the split screen (player 1 on top).
        ForEachSeatTurn([&] {
            g_drawShiftY = run.ActiveSeat() == 0 ? -kSplitHalfLines : 0.0f;
            DrawSpecialWidget(0);
            DrawSpecialWidget(1);
        });
        g_drawShiftY = 0.0f;
        return;
    }
    DrawSpecialWidget(0);
    DrawSpecialWidget(1);
}

// One line in the game's font during a match; the native screens close when nothing is
// left to choose (run over, match gone).
void UpdateMatchStatus() {
    rm::RunController& run = *g->run;
    const rm::Phase phase = run.phase();
    const bool between = phase == rm::Phase::ArenaResults || phase == rm::Phase::RewardSelection ||
                         phase == rm::Phase::Shop || phase == rm::Phase::RouteSelection ||
                         phase == rm::Phase::RunComplete;
    // The tester's element screen is opened in the fight (the user, 2026-11-22: "special menu instantly
    // closes itself": this rule closed it the next frame).
    if (!matchui::IsOpen()) g->elementPickOpen = false;
    const bool elementPick = g->elementPickOpen && phase == rm::Phase::ArenaActive;
    if (matchui::IsOpen() && (!run.HasActiveRun() || (!between && !elementPick) || !g->match.inMatch)) matchui::Close();
    matchui::Hud hud;
    int counter = -1;
    if (g->settings.nativeMatchUi && run.HasActiveRun() && g->match.inMatch) {
        // What the HUD shows, read straight from the run (a full Snapshot each tick cost 80 us).
        struct {
            int remaining, arena, arena_count, keys;
            std::int64_t supplies;
            bool keys_needed;
        } s{run.RemainingEnemies(), run.state().arena_index, run.state().arena_count, run.state().keys,
            run.state().supplies.balance(),
            g->content->economy().keys.enabled && !run.state().character.build.chest_keys_exempt};
        if (phase == rm::Phase::ArenaActive) {
            // With the game's clock hidden its big digits count the enemies left; otherwise
            // the number goes into the label.
            const bool digits = engine::Caps().mercHud && !g->settings.mercHud;
            counter = digits ? s.remaining : -1;
            hud.left = "ARENA " + std::to_string(s.arena) +
                       (run.EndlessRun() ? std::string() : " OF " + std::to_string(s.arena_count));  // endless: no last arena
            hud.center = (digits ? std::string() : std::to_string(s.remaining) + " ") +
                         (s.remaining == 1 ? "ENEMY LEFT" : "ENEMIES LEFT");
            // A boss arena (M6): the digits are the boss's health in percent, the label its name.
            const rm::MapDef* map = CurrentMap();
            if (map != nullptr && map->boss) {
                const auto hp = g->boss.unit ? engine::ReadHp(g->boss.unit) : std::nullopt;
                const int percent = hp && hp->max > 0 ? std::clamp((hp->hp * 100 + hp->max - 1) / hp->max, 0, 99)
                                                      : (g->boss.dead ? 0 : 99);
                counter = digits ? percent : -1;
                hud.center = (digits ? std::string() : std::to_string(percent) + " PERCENT ") + Upper(Plain(map->boss->name));
            }
            // The info panel shows the supplies and keys itself (the user, 2026-11-22: "make supplies and keys
            // appear inside the hud"); the top line keeps them where it does not show (co-op, turned off).
            if (!g->settings.infoPanel || run.SeatCount() > 1) {
                hud.right = std::to_string(s.supplies) + " SUPPLIES";
                if (s.keys_needed) hud.right += "   " + Upper(Plural(s.keys, "key"));
                if (const StackCounter c = CharmCounter(Now()); c.charm != nullptr) {
                    hud.right += c.transformed > 0.0 ? "   UROBOROS " + std::to_string(static_cast<int>(std::ceil(c.transformed))) + " SEC"
                                                     : "   VIRUS " + std::to_string(c.stacks) + " OF " + std::to_string(c.most);
                }
            }
            if (!g->noticeNext.empty() && Now() >= g->noticeUntil) {
                g->notice = std::move(g->noticeNext);
                g->noticeNext.clear();
                g->noticeUntil = Now() + 4.0;
            }
            if (Now() < g->noticeUntil) hud.notice = g->notice;
        } else if (phase == rm::Phase::RouteSelection && run.state().route_chosen) {
            hud.notice = "NEXT STAGE LOADING";
        }
    }
    hud.split = run.HasActiveRun() && run.SeatCount() > 1 && g->match.inMatch;
    matchui::SetPlayerPads(g->p1Pad, g->p2Pad);
    SetMercHudCounter(counter);
    g_splitHud = hud;
    matchui::SetHud(hud);
}

void SettleFinishedRun() {
    rm::RunController& run = *g->run;
    const rm::Phase phase = run.phase();
    if (phase == rm::Phase::RunComplete || phase == rm::Phase::RunFailed) {
        if (matchui::IsOpen()) return;  // the native RUN COMPLETE screen is still up
        // A completed run lets the match end (the game's own time-up path, once); a death is
        // ended by the game itself.
        if (phase == rm::Phase::RunComplete && g->match.inMatch && !g->arenaEndRequested) {
            RequestMercMatchEnd();
            g->arenaEndRequested = true;
            RM_LOGI("run over (%s): requested mercenaries time-up to end the match", std::string(rm::PhaseName(phase)).c_str());
        }
        const auto summary = run.EndRun();
        if (summary.ok()) {
            // Nothing of this run may leak into the next match.
            g->transition = {};
            g->matchUiOpenRequested = false;
            g_enemyTracks.clear();
            autopilot::Disarm("run over");
            RestoreBuildStacks();
            RestoreFireCurves();
            world::SetDropRules({});
            // M7.3: the last match's Mercenaries results are skipped (they would write a record
            // into the game's save) and the game goes back to its Play menu, where the mod menu
            // opens on the run's results.
            autopilot::ReturnToTitle(true);
            if (autopilot::ReturningToTitle()) nativemenu::OpenOnPlayMenu(nativemenu::ScreenId::RunResults);
            host::SetStageOverride(-1);  // plain Mercenaries loads its own stages again
            if (phase == rm::Phase::RunFailed) ClearMercMatchEnd();
            SetStatus("run ended (" + summary->end_reason + "): +" + std::to_string(summary->credits_banked) +
                      " credits banked");
            if (!g->settings.nativeMatchUi) overlay::SetFocused(true);
        } else {
            Report(summary.status(), "end run");
        }
    }
}

// Developer UI demo: walks the real RunController through one arena with
// synthetic kills so every panel can be captured without gameplay. Only runs
// with dev.ui_demo, on a sandbox profile, and labels its kills "demo_".
void DriveUiDemo(double now) {
    rm::RunController& run = *g->run;
    if (g->demoStart < 0) g->demoStart = now;
    const double t = now - g->demoStart;
    auto step = [&](int index, double at, auto&& action) {
        if (g->demoStep == index && t >= at) {
            action();
            ++g->demoStep;
        }
    };
    step(0, 2.0, [&] {
        run.SetArenaPool(RotationMaps(), CurrentMapKey());
        Report(run.StartRun("chris", 42), "demo start run");
        Report(run.BeginArena(now), "demo begin arena");
        overlay::SetFocused(true);
    });
    step(1, 5.0, [&] {
        // Leave three enemies so the HUD shows an arena in progress.
        for (int i = 0; i + 3 < run.RemainingEnemies() + i && run.RemainingEnemies() > 3; ++i) {
            rm::KillEvent kill;
            kill.now = now;
            kill.by_player = true;
            kill.enemy_id = "demo_" + std::to_string(i);
            run.OnEnemyKilled(kill);
        }
        overlay::SetFocused(false);
    });
    step(2, 9.0, [&] {
        for (int i = 0; run.RemainingEnemies() > 0 && i < 500; ++i) {
            rm::KillEvent kill;
            kill.now = now;
            kill.by_player = true;
            kill.enemy_id = "demo_b" + std::to_string(i);
            run.OnEnemyKilled(kill);
        }
    });
    step(3, 13.0, [&] { Report(run.ContinueToRewards(), "demo continue"); });
    step(4, 17.0, [&] { Report(run.ChooseReward(0), "demo choose reward"); });
    step(5, 21.0, [&] { Report(run.LeaveShop(), "demo leave shop"); });
    step(6, 25.0, [&] { Report(run.ChooseRoute(run.RouteChoices().size() > 1 ? 1 : 0), "demo choose route"); });
}

// M7.1: the game's Organize/Buy screen (uIdItemBox00) in a match, created as the match's phase 3
// does (re5_layout.h kFnItemBoxCreate); its archive (ShopResource) must be loaded. The screen
// edits the campaign save, so the save data ([kSaveData], plain in memory) is copied when it opens
// and put back byte for byte when it closes; what it changed is logged first.
std::uintptr_t g_itemBox = 0;

constexpr std::size_t kSaveSnapshotBytes = 0x30000;  // covers slot 0's inventories, storage and stage
std::vector<char> g_saveSnapshot;
std::uintptr_t g_saveSnapshotBase = 0;

bool CopySave(std::uintptr_t base, std::vector<char>& out) {
    out.resize(kSaveSnapshotBytes);
    for (std::size_t at = 0; at < out.size(); at += 0x1000) {
        if (!SafeCopy(out.data() + at, base + at, std::min<std::size_t>(0x1000, out.size() - at))) return false;
    }
    return true;
}

void SnapshotSave() {
    g_saveSnapshotBase = ReadOr<std::uintptr_t>(re5::addr::kSaveData, 0);
    if (!g_saveSnapshotBase || !CopySave(g_saveSnapshotBase, g_saveSnapshot)) {
        g_saveSnapshot.clear();
        RM_LOGE("itembox: could not copy the save data");
    }
}

// Research: the ranges where `now` differs from `from`, with their bytes (old>new) when short.
void LogSaveDiff(const char* label, const std::vector<char>& from, const std::vector<char>& now) {
    std::string ranges;
    int count = 0;
    for (std::size_t i = 0; i < now.size() && i < from.size();) {
        if (now[i] == from[i]) {
            ++i;
            continue;
        }
        std::size_t j = i;
        while (j < now.size() && (now[j] != from[j] || (j + 1 < now.size() && now[j + 1] != from[j + 1]))) ++j;
        if (count++ < 60) {
            char buf[48];
            std::snprintf(buf, sizeof(buf), " +%zX:", i);
            ranges += buf;
            for (std::size_t k = i; k < j && k < i + 12; ++k) {
                std::snprintf(buf, sizeof(buf), "%02X>%02X,", static_cast<std::uint8_t>(from[k]), static_cast<std::uint8_t>(now[k]));
                ranges += buf;
            }
        }
        i = j;
    }
    RM_LOGW("itembox: %s: %d ranges:%s", label, count, ranges.c_str());
}
std::vector<char> g_saveSwappedIn;  // developer mode: the save data right after the run went in

// Logs the changed ranges, then writes the copy back.
void RestoreSave() {
    if (g_saveSnapshot.empty() || !g_saveSnapshotBase) return;
    std::vector<char> now;
    if (CopySave(g_saveSnapshotBase, now)) {
        std::string ranges;
        int count = 0;
        for (std::size_t i = 0; i < now.size();) {
            if (now[i] == g_saveSnapshot[i]) {
                ++i;
                continue;
            }
            std::size_t j = i;
            while (j < now.size() && (now[j] != g_saveSnapshot[j] || (j + 1 < now.size() && now[j + 1] != g_saveSnapshot[j + 1]))) ++j;
            if (count++ < 40) {
                char buf[48];
                std::snprintf(buf, sizeof(buf), " +%zX..%zX", i, j);
                ranges += buf;
            }
            i = j;
        }
        RM_LOGW("itembox: the screen changed %d ranges of the save data:%s", count, ranges.c_str());
    }
    bool ok = true;
    for (std::size_t at = 0; at < g_saveSnapshot.size(); at += 0x1000) {
        ok &= SafeWrite(g_saveSnapshotBase + at, g_saveSnapshot.data() + at, std::min<std::size_t>(0x1000, g_saveSnapshot.size() - at));
    }
    RM_LOGW("itembox: save data restored: %s", ok ? "yes" : "NO");
    g_saveSnapshot.clear();
}

std::uintptr_t CreateItemBox() {
    __try {
        const std::uintptr_t obj = reinterpret_cast<std::uintptr_t(__cdecl*)()>(re5::addr::kFnItemBoxCreate)();
        if (!obj) return 0;
        *reinterpret_cast<std::uint32_t*>(obj + 4) |= 0x2000;
        const auto manager = *reinterpret_cast<std::uintptr_t*>(re5::addr::kUnitManager);
        reinterpret_cast<bool(__thiscall*)(std::uintptr_t, int, std::uintptr_t)>(re5::addr::kFnUnitRegister)(manager, 0x1A, obj);
        if (const auto flow = *reinterpret_cast<std::uintptr_t*>(re5::addr::kGameFlow)) {
            *reinterpret_cast<std::uintptr_t*>(flow + re5::off::kGameFlowItemBox) = obj;
        }
        return obj;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool DeleteItemBox(std::uintptr_t obj) {
    __try {
        if (const auto flow = *reinterpret_cast<std::uintptr_t*>(re5::addr::kGameFlow)) {
            *reinterpret_cast<std::uintptr_t*>(flow + re5::off::kGameFlowItemBox) = 0;
        }
        *reinterpret_cast<std::uint32_t*>(obj + 4) &= ~0x2000u;
        const auto vtable = *reinterpret_cast<std::uintptr_t*>(obj);
        reinterpret_cast<void(__thiscall*)(std::uintptr_t)>(*reinterpret_cast<std::uintptr_t*>(vtable + 0x30))(obj);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// M7.1: the run inside the screen. While it is open the save data holds the run: Chris's grid is
// the match inventory, Sheva's grid, the storage and the treasures are empty, and the gold is the
// run's supplies (x kGoldPerSupply: the game's prices are in hundreds). When it closes the match
// inventory follows Chris's grid, the supplies follow the gold, and the copy taken before is
// written back (research/re5-engine-map.md "Save data").
constexpr std::size_t kSaveGold = 0x1C0;
// The inventories keep each slot as the match has it (re5_layout.h kSlot*): 0x2C bytes of the
// 0x30-byte inventory slot, the pointer at +0x00 being the screen's.
constexpr std::size_t kSaveGridChris = 0x2344C;  // the inventory block the screen edits
constexpr std::size_t kSaveGridSheva = kSaveGridChris + 0x420;
// The screen fills the block it edits from one of the other two when it opens: all three get the run.
constexpr std::size_t kSaveGridBlocks[] = {0x2344C, 0x249DC, 0x2761C};
constexpr std::size_t kSaveRecordSize = 0x2C;
constexpr std::size_t kSaveRecordItem = re5::off::kSlotItemId, kSaveRecordCount = re5::off::kSlotCount,
                      kSaveRecordMax = re5::off::kSlotMax, kSaveRecordCell = kSlotCell,
                      kSaveRecordUpgrades = re5::off::kSlotUpgrades;
constexpr int kSaveGridRecords = 10;  // cells 0..8 and the knife (9)
// 12-byte records (u16 item, u16 count, ...); a purchase lands in the first (+0x3878), what is
// before it is other data.
constexpr std::size_t kSaveStorageFrom = 0x3878, kSaveStorageTo = 0x3B00;
constexpr std::size_t kSaveTreasuresFrom = 0x3B00, kSaveTreasuresTo = 0x3C00;
constexpr std::int64_t kGoldPerSupply = 100;

struct RunInBox {
    bool active = false;
    bool checked = false;   // the screen's first frames showed the run's grid
    std::int64_t gold = 0;  // what the screen started with
    std::int64_t remainder = 0;  // gold short of a whole supply, kept for the next visit (same run)
    std::string runId;
    // The run's stash: the storage records (12 bytes: u16 item, u16 count, upgrade bytes) the
    // player left there (bought, or moved out of the grid); back in the storage next visit.
    std::vector<std::array<std::uint8_t, 12>> stash;
    std::array<std::uint32_t, kGridCells> cells{};  // the grid written
    std::vector<std::int64_t> restockBefore;  // restocking guns held when the screen opened
    std::int64_t worth = 0;  // what the grid and the stash sold for when the screen opened (SaleWorth)
};
RunInBox g_runInBox;

// What the records (item, count) sell for in supplies (RunController::SaleValue: half the shop price;
// a gun once, whatever its rounds).
std::int64_t SaleWorth(const std::vector<std::pair<std::uint32_t, int>>& records) {
    std::int64_t total = 0;
    for (const auto& [id, count] : records) total += g->run->SaleValue(MakeItemId(RecordItemId(id)), std::max(0, count));
    return total;
}

void AppendStash(std::vector<std::pair<std::uint32_t, int>>& records) {
    for (const auto& r : g_runInBox.stash) records.emplace_back(static_cast<std::uint32_t>(r[0] | (r[1] << 8)), r[2] | (r[3] << 8));
}

bool RunStashHolds(std::uint32_t recordId) {
    if (g_runInBox.runId != g->run->state().run_id) return false;
    for (const auto& r : g_runInBox.stash) {
        if (RecordItemId(static_cast<std::uint32_t>(r[0] | (r[1] << 8))) == recordId) return true;
    }
    return false;
}
bool RunInItemBox() { return g_itemBox != 0 && g_runInBox.active; }

// An item the match cannot take now (a full grid, a gun whose model is not loaded here) goes to
// the run's storage, the one the ORGANIZE screen shows, instead of being lost: the player takes
// it out at a later shop, on any stage of the run. Stacks join an earlier record of the same item
// up to its stack size; a gun's count is its rounds. Returns how many it kept (the storage holds
// 54 records).
constexpr std::size_t kStashRecords = (kSaveStorageTo - kSaveStorageFrom) / 12;

int KeepInRunStash(std::uint32_t id, int count, const char* why) {
    if (id == 0 || count <= 0) return 0;
    if (g_runInBox.runId != g->run->state().run_id) {
        g_runInBox.runId = g->run->state().run_id;
        g_runInBox.remainder = 0;
        g_runInBox.stash.clear();
    }
    const int total = count;
    if (!IsWeaponItem(id)) {
        const int stackMax = std::max(1, ItemStackMax(id));
        for (auto& record : g_runInBox.stash) {
            if (count <= 0) break;
            if ((record[0] | (record[1] << 8)) != static_cast<int>(id)) continue;
            const int have = record[2] | (record[3] << 8);
            const int add = std::min(count, stackMax - have);
            if (add <= 0) continue;
            record[2] = static_cast<std::uint8_t>((have + add) & 0xFF);
            record[3] = static_cast<std::uint8_t>(((have + add) >> 8) & 0xFF);
            count -= add;
        }
    }
    while (count > 0) {
        if (g_runInBox.stash.size() >= kStashRecords) {
            RM_LOGW("inventory: %04X x%d %s; the run's storage is full", id, count, why);
            break;
        }
        const int put = IsWeaponItem(id) ? count : std::min(count, std::max(1, ItemStackMax(id)));
        std::array<std::uint8_t, 12> record{};
        record[0] = static_cast<std::uint8_t>(id & 0xFF);
        record[1] = static_cast<std::uint8_t>(id >> 8);
        record[2] = static_cast<std::uint8_t>(put & 0xFF);
        record[3] = static_cast<std::uint8_t>((put >> 8) & 0xFF);
        g_runInBox.stash.push_back(record);
        count -= put;
    }
    const int kept = total - count;
    if (kept <= 0) return 0;
    RM_LOGW("inventory: %04X x%d %s; kept in the run's storage (ORGANIZE)", id, kept, why);
    g->toasts.Push(GridItemName(id) + " is in the storage (ORGANIZE)");
    g_stashNote = Upper(Plain(GridItemName(id))) + " IN STORAGE";
    g_stashNoteAt = Now();
    if (IsWeaponItem(id)) {
        auto& guns = StashGuns();
        const std::string name = Upper(Plain(GridItemName(id)));
        guns.erase(std::remove(guns.begin(), guns.end(), name), guns.end());
        guns.push_back(name);
    }
    return kept;
}

// ---- The mod's ORGANIZE screen's storage and selling (declared above the menus) ----------------
std::vector<std::pair<std::uint32_t, int>> StashRecords() {
    std::vector<std::pair<std::uint32_t, int>> out;
    if (g_runInBox.runId != g->run->state().run_id) return out;
    AppendStash(out);
    return out;
}

std::vector<OrganizeRow> OrganizeRows(int pick, int stashCount) {
    std::vector<OrganizeRow> rows;
    for (int cell = 0; cell < kGridCells; ++cell) rows.push_back({OrganizeRow::Cell, cell});
    for (int i = 0; i < stashCount; ++i) rows.push_back({OrganizeRow::Stash, i});
    if (pick >= 0 && pick < kGridCells) rows.push_back({OrganizeRow::ToStorage, 0});
    if (pick >= 0) rows.push_back({OrganizeRow::Sell, 0});
    return rows;
}

// A storage record into the active player's grid (wherever there is room).
bool TakeFromStash(int index, std::string& why) {
    if (g_runInBox.runId != g->run->state().run_id || index < 0 || index >= static_cast<int>(g_runInBox.stash.size())) return false;
    auto& record = g_runInBox.stash[static_cast<std::size_t>(index)];
    const auto id = static_cast<std::uint32_t>(record[0] | (record[1] << 8));
    const int count = record[2] | (record[3] << 8);
    const auto local = engine::LocalPlayer();
    // A gun is one record: a second of one in the hands would not be made (and was lost here).
    if (IsWeaponItem(id) && local && FindRecord(local, id)) {
        why = "You have one already";
        return false;
    }
    const int placed = GiveItem("storage", MakeItemId(id), std::max(1, count));
    if (placed <= 0) {
        why = "No room in your grid";
        return false;
    }
    // A gun comes with a full magazine: it gets back the rounds (the fuel) it went in with.
    if (IsWeaponItem(id) && local) {
        if (const auto made = FindRecord(local, id)) SafeStore<std::int32_t>(made + re5::off::kSlotCount, std::max(0, count));
    }
    if (IsWeaponItem(id) || placed >= count) {
        g_runInBox.stash.erase(g_runInBox.stash.begin() + index);
    } else {
        record[2] = static_cast<std::uint8_t>((count - placed) & 0xFF);
        record[3] = static_cast<std::uint8_t>(((count - placed) >> 8) & 0xFF);
    }
    RM_LOGI("organize: player %d took %04X x%d out of the storage", g->run->ActiveSeat() + 1, id, placed);
    return true;
}

// A grid cell of the active player into the run's storage.
bool PutCellInStash(int cell, std::string& why) {
    const auto grid = ReadGrid();
    if (cell < 0 || cell >= kGridCells || !grid[static_cast<std::size_t>(cell)].record) return false;
    const GridCell& c = grid[static_cast<std::size_t>(cell)];
    if (c.id == re5::addr::kItemKnife || c.id == re5::addr::kItemUnarmed) return false;
    const int kept = KeepInRunStash(c.id, std::max(1, c.count), "moved to the storage");
    if (kept <= 0) {
        why = "The storage is full";
        return false;
    }
    StashGunsSeen();  // put there by the player in ORGANIZE: no "IN STORAGE" note for it
    if (IsWeaponItem(c.id) || kept >= c.count) {
        ClearSlot(c.record);
    } else {
        SafeStore<std::int32_t>(c.record + re5::off::kSlotCount, c.count - kept);
    }
    why.clear();
    RM_LOGI("organize: player %d put %04X x%d in the storage", g->run->ActiveSeat() + 1, c.id, kept);
    return true;
}

// What a sale pays: the run's shop's value (half its price), credited to the shared supplies; a
// sold gun leaves the run.
std::int64_t PaySale(std::uint32_t id, int count) {
    const std::int64_t value = g->run->SaleValue(MakeItemId(RecordItemId(id)), std::max(0, count));
    if (IsWeaponItem(id)) Report(g->run->DropWeapon(MakeItemId(RecordItemId(id)), "sold"), "gun sold");
    if (value > 0) Report(g->run->AdjustSupplies(value, "sold"), "sale");
    RM_LOGI("organize: player %d sold %04X x%d for %lld", g->run->ActiveSeat() + 1, id, count, static_cast<long long>(value));
    return value;
}

std::int64_t SellCell(int cell) {
    const auto grid = ReadGrid();
    if (cell < 0 || cell >= kGridCells || !grid[static_cast<std::size_t>(cell)].record) return 0;
    const GridCell c = grid[static_cast<std::size_t>(cell)];
    if (c.id == re5::addr::kItemKnife || c.id == re5::addr::kItemUnarmed) return 0;
    ClearSlot(c.record);
    return std::max<std::int64_t>(1, PaySale(c.id, c.count));
}

std::int64_t SellStash(int index) {
    if (g_runInBox.runId != g->run->state().run_id || index < 0 || index >= static_cast<int>(g_runInBox.stash.size())) return 0;
    const auto record = g_runInBox.stash[static_cast<std::size_t>(index)];
    g_runInBox.stash.erase(g_runInBox.stash.begin() + index);
    return std::max<std::int64_t>(1, PaySale(static_cast<std::uint32_t>(record[0] | (record[1] << 8)), record[2] | (record[3] << 8)));
}

// The adapter's part of a run's resume point (rm::RunController::SaveResumePoint), taken at a
// stage change after the inventory snapshot: what the next arena starts with (the carried items,
// their grid cells, health) plus the run's storage, the gold short of a supply and the guns' levels.
std::string AdapterResumeState() {
    nlohmann::json j;
    nlohmann::json carry = nlohmann::json::array();
    for (const auto& [id, count] : g->transition.carry) carry.push_back({id, count});
    j["carry"] = std::move(carry);
    j["cells"] = g->transition.cells;
    j["counts"] = g->transition.counts;
    j["hp"] = g->transition.hp;
    nlohmann::json stash = nlohmann::json::array();
    for (const auto& record : g_runInBox.stash) {
        std::string hex;
        for (const std::uint8_t b : record) {
            char buf[3];
            std::snprintf(buf, sizeof(buf), "%02X", b);
            hex += buf;
        }
        stash.push_back(hex);
    }
    j["stash"] = std::move(stash);
    j["remainder"] = g_runInBox.runId == g->run->state().run_id ? g_runInBox.remainder : 0;
    nlohmann::json levels = nlohmann::json::object();
    for (const auto& [id, l] : RunLevels()) levels[std::to_string(id)] = {l[0], l[1]};
    j["levels"] = std::move(levels);
    j["level_steps"] = g_weaponLevels.shopSteps;
    // M10: player 2's (a co-op run): their carried inventory and health, and the costume they wore.
    if (g->run->SeatCount() > 1) {
        const AdapterSeat& two = g_adapterSeat == 1 ? AdapterSeat{g->transition.carry, g->transition.cells, g->transition.counts, g->transition.hp, {}}
                                                    : g_adapterSeats[1];
        nlohmann::json carry2 = nlohmann::json::array();
        for (const auto& [id, count] : two.carry) carry2.push_back({id, count});
        j["seat2"] = {{"carry", std::move(carry2)}, {"cells", two.cells}, {"counts", two.counts}, {"hp", two.hp}};
        j["p2_costume"] = g->p2Costume;
    }
    return j.dump();
}

bool RestoreAdapterResumeState(const std::string& text) {
    const nlohmann::json j = nlohmann::json::parse(text, nullptr, false);
    if (!j.is_object()) return false;
    try {
        g->transition = {};
        for (const auto& e : j.value("carry", nlohmann::json::array())) {
            g->transition.carry.emplace_back(e.at(0).get<std::uint32_t>(), e.at(1).get<int>());
        }
        if (j.contains("cells")) g->transition.cells = j.at("cells").get<std::array<std::uint32_t, 9>>();
        if (j.contains("counts")) g->transition.counts = j.at("counts").get<std::array<int, 9>>();
        g->transition.hp = j.value("hp", -1);
        g_runInBox.runId = g->run->state().run_id;
        g_runInBox.remainder = j.value("remainder", std::int64_t{0});
        g_runInBox.stash.clear();
        for (const auto& hexValue : j.value("stash", nlohmann::json::array())) {
            const std::string hex = hexValue.get<std::string>();
            std::array<std::uint8_t, 12> record{};
            for (std::size_t i = 0; i < record.size() && i * 2 + 1 < hex.size(); ++i) {
                record[i] = static_cast<std::uint8_t>(std::strtoul(hex.substr(i * 2, 2).c_str(), nullptr, 16));
            }
            g_runInBox.stash.push_back(record);
        }
        RunLevels().clear();
        const nlohmann::json levels = j.value("levels", nlohmann::json::object());  // kept: items() of a temporary dangles
        for (const auto& [key, l] : levels.items()) {
            RunLevels()[static_cast<std::uint32_t>(std::stoul(key))] = {l.at(0).get<std::uint32_t>(), l.at(1).get<std::uint32_t>()};
        }
        g_weaponLevels.shopSteps.clear();
        if (j.contains("level_steps")) g_weaponLevels.shopSteps = j.at("level_steps").get<std::map<std::uint32_t, int>>();
        // M10: player 2's (the adapter's seat 0 is active here: no SeatTurn outside a tick).
        g_adapterSeats[1] = {};
        if (j.contains("seat2")) {
            const nlohmann::json& s = j.at("seat2");
            AdapterSeat& two = g_adapterSeats[1];
            for (const auto& e : s.value("carry", nlohmann::json::array())) two.carry.emplace_back(e.at(0).get<std::uint32_t>(), e.at(1).get<int>());
            if (s.contains("cells")) two.cells = s.at("cells").get<std::array<std::uint32_t, 9>>();
            if (s.contains("counts")) two.counts = s.at("counts").get<std::array<int, 9>>();
            two.hp = s.value("hp", -1);
            RM_LOGI("resume: player 2: %zu carried records, health %d", two.carry.size(), two.hp);
        }
        g->p2Costume = j.value("p2_costume", -1);
    } catch (const std::exception& e) {
        RM_LOGW("resume: the adapter's state could not be read (%s)", e.what());
        return false;
    }
    RM_LOGI("resume: %zu carried records, %zu in the storage, health %d", g->transition.carry.size(), g_runInBox.stash.size(),
            g->transition.hp);
    return true;
}

void LogRunMap();

// CONTINUE RUN: the profile's run again, before the arena it was saved before. The game's flow
// then starts that arena's match on the run map's next map, and TryBeginArena begins it with the
// carried inventory as after any stage change.
bool ContinueRun() {
    rm::RunController& run = *g->run;
    const auto resumed = run.ResumeRun();
    if (!resumed.ok()) {
        RM_LOGW("resume: %s", resumed.status().message.c_str());
        g->toasts.Push("The run cannot go on: " + resumed.status().message);
        return false;
    }
    if (!RestoreAdapterResumeState(*resumed)) RM_LOGW("resume: going on without the carried inventory");
    g->coopLobbyNeeded = run.SeatCount() > 1 && engine::Caps().splitScreen;
    if (g->coopLobbyNeeded) {
        g->p1Pad = -2;  // learned again in the lobby (WatchLobbyPads)
        g->p2Pad = -1;
    }
    const int costume = static_cast<int>(std::max<std::int64_t>(0, run.state().character.costume_index));
    const int planned = run.PlannedMapKey();
    const int stage = planned >= 0 ? planned : PickMap(-1);
    if (g->settings.directStart && autopilot::Available() && !autopilot::Armed()) ArmMap(stage, costume);
    g->transition.pending = true;
    g->transition.generation = g->matchGeneration;
    g->transition.startedAt = Now();
    LogRunMap();
    RM_LOGI("resume: run %s goes on at arena %d on stage %d (costume slot %d)", run.state().run_id.c_str(),
            run.state().arena_index + 1, stage, costume);
    return true;
}


void WriteSaveGrid(std::uintptr_t block, const std::array<GridCell, kGridCells>* grid) {
    for (int r = 0; r < kSaveGridRecords; ++r) {
        const auto rec = block + static_cast<std::size_t>(r) * kSaveRecordSize;
        if (ReadOr<std::int32_t>(rec + kSaveRecordCell, -1) == 9) continue;  // the knife stays
        const GridCell* c = grid != nullptr && r < kGridCells ? &(*grid)[static_cast<std::size_t>(r)] : nullptr;
        const bool item = c != nullptr && c->record != 0;
        SafeStore<std::uint32_t>(rec + kSaveRecordItem, item ? c->id : 0);
        SafeStore<std::int32_t>(rec + kSaveRecordCount, item ? c->count : 0);
        SafeStore<std::int32_t>(rec + kSaveRecordMax, item ? ItemStackMax(c->id) : 0);
        SafeStore<std::int32_t>(rec + kSaveRecordCell, r);
        // The rest of the campaign's slot (two words before the cell, the equipped mark) goes;
        // the weapon keeps the levels it has in the match.
        for (const std::size_t field : {std::size_t{0x10}, std::size_t{0x14}, re5::off::kSlotEquipped}) {
            SafeStore<std::int32_t>(rec + field, 0);
        }
        for (const std::size_t word : {std::size_t{0}, std::size_t{4}}) {
            // Without the infinite mark (KeepInfiniteGuns puts it back once the grid is the match's again).
            const std::uint32_t keep = word == 0 ? ~kInfiniteLevelBit : ~0u;
            SafeStore<std::uint32_t>(rec + kSaveRecordUpgrades + word,
                                     item ? ReadOr<std::uint32_t>(c->record + re5::off::kSlotUpgrades + word, 0) & keep : 0);
        }
    }
}

// The run goes into the save data (after its copy is taken).
void PutRunInSave(std::uintptr_t save) {
    const auto grid = ReadGrid();
    for (const std::size_t block : kSaveGridBlocks) {
        WriteSaveGrid(save + block, &grid);
        WriteSaveGrid(save + block + 0x420, nullptr);  // Sheva
    }
    for (int c = 0; c < kGridCells; ++c) {
        g_runInBox.cells[static_cast<std::size_t>(c)] = grid[static_cast<std::size_t>(c)].record ? grid[static_cast<std::size_t>(c)].id : 0;
    }
    g_runInBox.checked = false;
    for (std::size_t at = kSaveStorageFrom; at < kSaveStorageTo; ++at) SafeStore<std::uint8_t>(save + at, 0);
    for (std::size_t at = kSaveTreasuresFrom; at < kSaveTreasuresTo; ++at) SafeStore<std::uint8_t>(save + at, 0);
    if (g_runInBox.runId != g->run->state().run_id) {
        g_runInBox.runId = g->run->state().run_id;
        g_runInBox.remainder = 0;
        g_runInBox.stash.clear();
    }
    // The run's stash in the storage (as many records as fit).
    std::size_t at = kSaveStorageFrom;
    for (const auto& record : g_runInBox.stash) {
        if (at + 12 > kSaveStorageTo) break;
        SafeWrite(save + at, record.data(), record.size());
        at += 12;
    }
    g_runInBox.restockBefore.clear();
    for (const std::int64_t item : g->run->RestockWeaponItems()) {
        const std::uint32_t record = RecordItemId(static_cast<std::uint32_t>(item));
        const bool inGrid = std::any_of(grid.begin(), grid.end(), [record](const GridCell& c) { return c.record && c.id == record; });
        if (inGrid || RunStashHolds(record)) g_runInBox.restockBefore.push_back(item);
    }
    g_runInBox.remainder = 0;  // a sale pays the run's own worth (TakeRunFromSave), never part of the gold
    g_runInBox.gold = g->run->Snapshot(Now()).supplies * kGoldPerSupply;
    SafeStore<std::uint32_t>(save + kSaveGold, static_cast<std::uint32_t>(g_runInBox.gold));
    {
        std::vector<std::pair<std::uint32_t, int>> records;
        for (const GridCell& c : grid) {
            if (c.record) records.emplace_back(c.id, c.count);
        }
        AppendStash(records);
        g_runInBox.worth = SaleWorth(records);
    }
    g_runInBox.active = true;
    std::string text;
    for (int c = 0; c < kGridCells; ++c) {
        if (!grid[static_cast<std::size_t>(c)].record) continue;
        char buf[24];
        std::snprintf(buf, sizeof(buf), " %d:%04Xx%d", c, grid[static_cast<std::size_t>(c)].id, grid[static_cast<std::size_t>(c)].count);
        text += buf;
    }
    RM_LOGI("itembox: the run is in the screen (gold %lld; grid%s)", static_cast<long long>(g_runInBox.gold), text.c_str());
}

// The screen closed: the match inventory follows Chris's grid, the supplies follow the gold
// (before the save data is restored).
void TakeRunFromSave(std::uintptr_t save) {
    if (!g_runInBox.active) return;
    g_runInBox.active = false;
    if (!g_runInBox.checked) {
        // The screen never showed the run: what it holds is not the run's (campaign items).
        RM_LOGE("itembox: the screen did not show the run's grid; its result is ignored");
        return;
    }
    g->transition.carry.clear();
    g->transition.cells = {};
    g->transition.counts = {};
    // What is not in the nine cells (the knife, unarmed) stays as it is.
    if (const auto player = engine::LocalPlayer()) {
        const auto inv = player + re5::off::kPlayerInventory;
        for (int i = 0; i < re5::off::kInventorySlots; ++i) {
            const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
            if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1) continue;
            const int cell = ReadOr<std::int32_t>(slot + kSlotCell, -1);
            if (cell >= 0 && cell < kGridCells) continue;
            g->transition.carry.emplace_back(SlotItemId(slot), ReadOr<std::int32_t>(slot + re5::off::kSlotCount, 0));
        }
    }
    std::string text;
    for (int r = 0; r < kSaveGridRecords; ++r) {
        const auto rec = save + kSaveGridChris + static_cast<std::size_t>(r) * kSaveRecordSize;
        const auto id = ReadOr<std::uint32_t>(rec + kSaveRecordItem, 0);
        const int count = ReadOr<std::int32_t>(rec + kSaveRecordCount, 0);
        const int cell = ReadOr<std::int32_t>(rec + kSaveRecordCell, -1);
        if (id == 0 || cell < 0 || cell >= kGridCells || (id != re5::addr::kItemKnife && count <= 0 && ItemStackMax(id) > 0)) continue;
        g->transition.carry.emplace_back(id, count);
        g->transition.cells[static_cast<std::size_t>(cell)] = id;
        g->transition.counts[static_cast<std::size_t>(cell)] = count;
        char buf[64];
        std::snprintf(buf, sizeof(buf), " %d:%04Xx%d", cell, id, count);
        text += buf;
        if (ItemStackMax(id) == 0) {  // a weapon: its levels as the screen left them
            WeaponLevels levels = WithoutInfinite(SlotLevels(rec));
            // Out of the storage with none (a gun the stage change could not place goes there
            // without its levels): the run's levels for it stay, they never go down in a run.
            const auto known = RunLevels().find(id);
            if (levels == WeaponLevels{} && known != RunLevels().end()) levels = known->second;
            RunLevels()[id] = levels;
            std::snprintf(buf, sizeof(buf), "[%08X %08X]", levels[0], levels[1]);
            text += buf;
        }
    }
    RM_LOGI("itembox: the run's grid from the screen:%s", text.c_str());
    // The storage becomes the run's stash.
    g_runInBox.stash.clear();
    std::string stashed;
    for (std::size_t at = kSaveStorageFrom; at + 12 <= kSaveStorageTo; at += 12) {
        std::array<std::uint8_t, 12> record{};
        if (!SafeCopy(record.data(), save + at, record.size())) continue;
        const std::uint16_t id = static_cast<std::uint16_t>(record[0] | (record[1] << 8));
        if (id == 0) continue;
        g_runInBox.stash.push_back(record);
        char buf[64];
        std::snprintf(buf, sizeof(buf), " %04X x%u @+%zX [%02X%02X%02X%02X %02X%02X%02X%02X]", id, static_cast<unsigned>(record[2] | (record[3] << 8)),
                      at, record[4], record[5], record[6], record[7], record[8], record[9], record[10], record[11]);
        stashed += buf;
    }
    // Items given to the partner ("Dar"): a solo run has none, so they go to the stash too.
    for (int r = 0; r < kSaveGridRecords; ++r) {
        const auto rec = save + kSaveGridSheva + static_cast<std::size_t>(r) * kSaveRecordSize;
        const auto id = ReadOr<std::uint32_t>(rec + kSaveRecordItem, 0);
        const int count = ReadOr<std::int32_t>(rec + kSaveRecordCount, 0);
        if (id == 0 || id == re5::addr::kItemKnife || ReadOr<std::int32_t>(rec + kSaveRecordCell, -1) >= kGridCells) continue;
        std::array<std::uint8_t, 12> record{};
        record[0] = static_cast<std::uint8_t>(id & 0xFF);
        record[1] = static_cast<std::uint8_t>(id >> 8);
        record[2] = static_cast<std::uint8_t>(count & 0xFF);
        record[3] = static_cast<std::uint8_t>((count >> 8) & 0xFF);
        g_runInBox.stash.push_back(record);
        char buf[40];
        std::snprintf(buf, sizeof(buf), " %04X x%d (from the partner)", id, count);
        stashed += buf;
    }
    RM_LOGI("itembox: stash (%zu):%s", g_runInBox.stash.size(), stashed.c_str());
    // A restocking gun that went in the screen was sold: given up for good, or it would come back
    // to be sold again every arena.
    for (const std::int64_t item : g_runInBox.restockBefore) {
        const std::uint32_t record = RecordItemId(static_cast<std::uint32_t>(item));
        const auto& cells = g->transition.cells;
        const bool kept = std::any_of(cells.begin(), cells.end(), [record](std::uint32_t id) { return id != 0 && RecordItemId(id) == record; }) ||
                          RunStashHolds(record);
        if (kept) continue;
        Report(g->run->DropWeapon(item, "sold"), "restocking gun sold");
        RM_LOGI("restock: %04X left in the screen (sold); it no longer comes back", static_cast<unsigned>(item));
    }
    g_runInBox.restockBefore.clear();
    // A sale pays what the run's shop says the item is worth (RunController::SaleValue, half its price),
    // never the game's gold: the game paid 11200 gold (112 supplies) for the run's free M92F, and more
    // for a gun than the shop had asked (the user, 2026-11-11: a friend's marathon bought every gun and
    // upgrade with supplies to spare). The pay is what the grid and the storage lost in worth, at most
    // what the game paid, so moving or combining items pays nothing. (Before the layout clears the cells.)
    std::vector<std::pair<std::uint32_t, int>> after;
    for (std::size_t c = 0; c < g->transition.cells.size(); ++c) {
        if (g->transition.cells[c] != 0) after.emplace_back(g->transition.cells[c], g->transition.counts[c]);
    }
    AppendStash(after);
    const std::int64_t worth = SaleWorth(after);
    // What the match cannot take (a gun whose model is not loaded here) goes to the stash.
    ApplyCarriedInventory();
    const auto gold = static_cast<std::int64_t>(ReadOr<std::uint32_t>(save + kSaveGold, 0));
    std::int64_t delta = 0;
    if (gold > g_runInBox.gold) {
        delta = std::clamp<std::int64_t>(g_runInBox.worth - worth, 0, (gold - g_runInBox.gold) / kGoldPerSupply);
    } else if (gold < g_runInBox.gold) {
        delta = gold / kGoldPerSupply - g->run->Snapshot(Now()).supplies;  // spent there (its Buy and Upgrade are off)
    }
    if (delta != 0) Report(g->run->AdjustSupplies(delta, "native_shop"), "native shop supplies");
    RM_LOGI("itembox: gold %lld -> %lld, worth %lld -> %lld: supplies %+lld", static_cast<long long>(g_runInBox.gold),
            static_cast<long long>(gold), static_cast<long long>(g_runInBox.worth), static_cast<long long>(worth),
            static_cast<long long>(delta));
    if (delta > 0) g->toasts.Push("Sold for " + std::to_string(delta) + (delta == 1 ? " supply" : " supplies") + " (half the shop's price)");
}

void OpenItemBox(const std::vector<std::pair<std::size_t, std::uint32_t>>& pokes = {}, bool withRun = false) {
    if (!engine::Caps().itemBox) {
        RM_LOGW("itembox: signatures missing");
    } else if (g_itemBox) {
        RM_LOGW("itembox: already open (%08X)", static_cast<unsigned>(g_itemBox));
    } else if (!resources::ArchiveLoaded("ShopResource")) {
        RM_LOGW("itembox: ShopResource is not loaded (dev uipreload ShopResource, then a new match)");
    } else {
        SnapshotSave();
        if (g_saveSnapshot.empty()) return;  // no screen that could change the save without its copy
        // Research: values written into the save data after the copy (so the restore undoes them).
        for (const auto& [offset, value] : pokes) {
            if (offset + 4 <= kSaveSnapshotBytes) SafeStore(g_saveSnapshotBase + offset, value);
            RM_LOGW("itembox: save +%zX = %u", offset, value);
        }
        if (withRun && g->run->HasActiveRun()) {
            PutRunInSave(g_saveSnapshotBase);
            // The first grid is the character's (its id is the short name the game uses: chris,
            // wesker), the second (a partner's) stays empty.
            std::string name = g->run->state().character_id;
            if (!name.empty()) name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
            if (!name.empty() && !nativemenu::SetItemBoxLabels(name, "")) RM_LOGW("itembox: grid labels unchanged");
        }
        if (!g->settings.developerMode || !CopySave(g_saveSnapshotBase, g_saveSwappedIn)) g_saveSwappedIn.clear();
        g_itemBox = CreateItemBox();
        RM_LOGW("itembox: created %08X", static_cast<unsigned>(g_itemBox));
        if (!g_itemBox) {  // no screen: the run leaves the save data at once
            g_runInBox.active = false;
            RestoreSave();
            nativemenu::RestoreItemBoxLabels();
        }
    }
}

// The SHOP's organize row opens the game's screen when it can here: its signatures, its archive
// loaded with this stage, and a run between arenas.
bool NativeItemBoxReady() {
    return g->settings.nativeItemBox && engine::Caps().itemBox && g->match.inMatch && g->run->phase() == rm::Phase::Shop &&
           !g_itemBox && resources::ArchiveLoaded("ShopResource");
}

// Every frame: once the screen reports it is done (obj+0x3C), it goes, as in phase 3.
void PollItemBoxNow();

// M10: the screen opens with, and gives back, the grid of the player whose shop asked for it.
void PollItemBox() {
    SeatTurn turn(g->itemBoxSeat);
    PollItemBoxNow();
}

void PollItemBoxNow() {
    static double openedAt = 0.0;
    static bool paused = false;
    if (g->itemBoxRequested && !matchui::IsOpen()) {
        g->itemBoxRequested = false;
        OpenItemBox({}, true);
        if (!g_itemBox) {
            g->shopUiRequested = true;  // it did not open: back to the shop
        } else {
            // The world stands still while it is open, as under the mod's own screens.
            matchui::SetWorldPause(true);
            paused = true;
            openedAt = Now();
        }
    }
    // With the run in the screen, Buy and Upgrade are the SHOP's and its guns have pictures (user
    // playtest 2026-11-03); set before the screen's first frame, cleared the tick after it goes.
    itemboxguard::SetGuard(g_itemBox != 0 && g_runInBox.active);
    if (!g_itemBox) return;
    // The world stays paused while it is up: coming back to the game window cleared the pause, and
    // the player walked about under the screen (the user, 2026-11-11: "if I tab out ... I can move").
    if (paused) matchui::HoldWorldPause("the Organize screen");
    // Never stuck in it: after 90 s the screen goes (the save data is restored all the same).
    if (paused && Now() - openedAt > 90.0 && ReadOr<std::uint8_t>(g_itemBox + 0x3C, 0) == 0) {
        RM_LOGE("itembox: no answer after 90 s; closing it");
        DeleteItemBox(g_itemBox);
        g_itemBox = 0;
        g_runInBox.active = false;
        RestoreSave();
        nativemenu::RestoreItemBoxLabels();
        matchui::SetWorldPause(false);
        paused = false;
        if (g->run->phase() == rm::Phase::Shop) g->shopUiRequested = true;
        return;
    }
    if (!g->match.inMatch) {
        g_itemBox = 0;  // gone with the match
        g_runInBox.active = false;
        RestoreSave();
        nativemenu::RestoreItemBoxLabels();
        return;
    }
    // Once, while it is open: does the block the screen edits hold the run's grid?
    if (g_runInBox.active && !g_runInBox.checked && g_saveSnapshotBase && ReadOr<std::uint8_t>(g_itemBox + 0x3C, 0) == 0) {
        static int frames = 0;
        if (++frames >= 30) {
            frames = 0;
            bool same = true;
            for (int c = 0; c < kGridCells && same; ++c) {
                const auto rec = g_saveSnapshotBase + kSaveGridChris + static_cast<std::size_t>(c) * kSaveRecordSize;
                same = ReadOr<std::uint32_t>(rec + kSaveRecordItem, 0) == g_runInBox.cells[static_cast<std::size_t>(c)];
            }
            g_runInBox.checked = same;
            RM_LOGW("itembox: the screen shows %s", same ? "the run's grid" : "another grid (not the run's)");
            if (!same) g_runInBox.active = false;
        }
    }
    if (ReadOr<std::uint8_t>(g_itemBox + 0x3C, 0) == 0) return;
    RM_LOGW("itembox: closed (+0x3E %u, +0x5B6C %u, +0x5B6D %u); deleted: %s", ReadOr<std::uint8_t>(g_itemBox + 0x3E, 0),
            ReadOr<std::uint8_t>(g_itemBox + 0x5B6C, 0), ReadOr<std::uint8_t>(g_itemBox + 0x5B6D, 0),
            DeleteItemBox(g_itemBox) ? "yes" : "no");
    g_itemBox = 0;
    if (std::vector<char> now; !g_saveSwappedIn.empty() && CopySave(g_saveSnapshotBase, now)) {
        LogSaveDiff("the screen's own changes", g_saveSwappedIn, now);
    }
    TakeRunFromSave(g_saveSnapshotBase);
    RestoreSave();
    nativemenu::RestoreItemBoxLabels();
    // Unpaused here, before the SHOP screen (opened after this tick) asks for its own pause.
    if (paused) {
        matchui::SetWorldPause(false);
        paused = false;
    }
    if (g->run->phase() == rm::Phase::Shop) g->shopUiRequested = true;
}

// E16 research (developer commands, research/re5-engine-map.md "Twin guns"): "twinguns" puts the
// boss Jill's two SMGs in the player's hands (ArmTwinGuns), "twinguns off" deletes them; "twinfire
// [n] [at] [attack=<hex>]" fires each n times along her facing or at the nearest enemy and follows
// the shots, "twinstream <s> [attack=<hex>]" fires both every 0.1 s for a while.
std::vector<std::uintptr_t> g_twinShots;
double g_twinTraceUntil = 0.0;

void TwinGunsCommand(const std::string& command) {
    const auto local = engine::LocalPlayer();
    if (command == "twinguns off") {
        DisarmTwinGuns("dev");
        return;
    }
    if (!engine::Caps().twinGuns || !local) {
        RM_LOGW("dev twinguns: %s", local ? "signatures missing" : "no player");
        return;
    }
    if (command == "twinguns") {
        RM_LOGW("dev twinguns: %s", ArmTwinGuns(local, "dev") ? "in her hands" : "not made (see the line above)");
        return;
    }
    // "twinfire [n] [at]": from in front of her hands along her facing, or with "at" from 0.8 m in
    // front of the nearest enemy at it (does a shot hurt one at all?); the hit log names who scored.
    int shots = 1;
    std::sscanf(command.c_str() + 8, "%d", &shots);
    shots = std::clamp(shots, 1, 20);
    const bool at = command.find(" at") != std::string::npos;
    float fx = 0.0f, fz = 1.0f;
    PlayerFacing(local, fx, fz);
    float base[3] = {ReadOr<float>(local + re5::off::kUnitPosition, 0.0f), ReadOr<float>(local + re5::off::kUnitPosition + 4, 0.0f),
                     ReadOr<float>(local + re5::off::kUnitPosition + 8, 0.0f)};
    float ahead = 120.0f;
    if (at) {
        std::uintptr_t nearest = 0;
        float best = 2500.0f;
        for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
            if (e.hp <= 0) continue;
            const float ex = ReadOr<float>(e.object + re5::off::kUnitPosition, 0.0f) - base[0];
            const float ez = ReadOr<float>(e.object + re5::off::kUnitPosition + 8, 0.0f) - base[2];
            const float d = std::sqrt(ex * ex + ez * ez);
            if (d < best && d > 1.0f) {
                best = d;
                nearest = e.object;
                fx = ex / d;
                fz = ez / d;
            }
        }
        if (!nearest) {
            RM_LOGW("dev twinfire: no enemy within 25 m");
            return;
        }
        ahead = best - 80.0f;
        RM_LOGW("dev twinfire: at %s %08X, %.1f m away (hp %d)", engine::ClassName(nearest).c_str(), static_cast<unsigned>(nearest),
                best / 100.0f, engine::ReadHp(nearest) ? engine::ReadHp(nearest)->hp : -1);
    }
    const float dir[3] = {fx, 0.0f, fz};
    world::WatchCreated("uWp86");
    int fired = 0;
    for (int n = 0; n < 2; ++n) {
        if (!g_twinGuns[n]) continue;
        const float side = n == 0 ? 25.0f : -25.0f;  // right and left of her
        const float muzzle[3] = {base[0] + fx * ahead + fz * side, base[1] + 130.0f, base[2] + fz * ahead - fx * side};
        const std::uintptr_t gun = g_twinGuns[n];
        RM_LOGW("dev twinfire: gun %d at %.0f %.0f %.0f; +0x90 %.2f %.2f %.2f +0xA0 %.2f %.2f %.2f +0xB0 %.2f %.2f %.2f +0xC0 %.2f %.2f %.2f",
                n, ReadOr<float>(gun + 0x30, 0.0f), ReadOr<float>(gun + 0x34, 0.0f), ReadOr<float>(gun + 0x38, 0.0f),
                ReadOr<float>(gun + 0x90, 0.0f), ReadOr<float>(gun + 0x94, 0.0f), ReadOr<float>(gun + 0x98, 0.0f),
                ReadOr<float>(gun + 0xA0, 0.0f), ReadOr<float>(gun + 0xA4, 0.0f), ReadOr<float>(gun + 0xA8, 0.0f),
                ReadOr<float>(gun + 0xB0, 0.0f), ReadOr<float>(gun + 0xB4, 0.0f), ReadOr<float>(gun + 0xB8, 0.0f),
                ReadOr<float>(gun + 0xC0, 0.0f), ReadOr<float>(gun + 0xC4, 0.0f), ReadOr<float>(gun + 0xC8, 0.0f));
        for (int s = 0; s < shots; ++s) fired += engine::FireTwinGun(gun, muzzle, dir) ? 1 : 0;
    }
    // The shots made (the uWp86 units sItem created meanwhile) are followed for a moment.
    g_twinShots = world::TakeCreated();
    world::WatchCreated("");
    // "attack=<hex>": the shots' attack id (+0x1CA0, read every frame by the shell's update
    // 0x00BB9570; the boss's gun gives 0x190003, the shell factories 0x10018, 0x10021, 0x16000E ...).
    if (const auto pos = command.find("attack="); pos != std::string::npos) {
        const auto attack = static_cast<std::uint32_t>(std::strtoul(command.c_str() + pos + 7, nullptr, 16));
        for (const std::uintptr_t s : g_twinShots) SafeStore<std::uint32_t>(s + 0x1CA0, attack);
        RM_LOGW("dev twinfire: the shots' attack id set to %X", attack);
    }
    g_twinTraceUntil = Now() + 1.5;
    RM_LOGW("dev twinfire %d: %d shots fired (guns %08X %08X) facing %.2f %.2f; %zu shot units found", shots, fired,
            static_cast<unsigned>(g_twinGuns[0]), static_cast<unsigned>(g_twinGuns[1]), fx, fz, g_twinShots.size());
}

// "twinstream <seconds> [attack=<hex>]": both guns fire every 0.1 s along her facing for that long
// (to see the shots: flashes, tracers), the shots' attack id set (FFFFFFFF: none, the shell's
// update skips its attack, so they hurt nobody).
double g_twinStreamUntil = 0.0;
double g_twinStreamNext = 0.0;
std::uint32_t g_twinStreamAttack = 0xFFFFFFFFu;
int g_twinStreamShots = 0;

void StreamTwinShots(double now) {
    const auto local = engine::LocalPlayer();
    if (now > g_twinStreamUntil || now < g_twinStreamNext || !local) {
        if (g_twinStreamShots > 0 && now > g_twinStreamUntil) {
            RM_LOGW("dev twinstream: %d shots fired, attack %X", g_twinStreamShots, g_twinStreamAttack);
            g_twinStreamShots = 0;
        }
        return;
    }
    g_twinStreamNext = now + 0.1;
    float fx = 0.0f, fz = 1.0f;
    PlayerFacing(local, fx, fz);
    const float dir[3] = {fx, 0.0f, fz};
    world::WatchCreated("uWp86");
    for (int n = 0; n < 2; ++n) {
        if (!g_twinGuns[n]) continue;
        const float side = n == 0 ? 25.0f : -25.0f;
        const float muzzle[3] = {ReadOr<float>(local + re5::off::kUnitPosition, 0.0f) + fx * 60.0f + fz * side,
                                 ReadOr<float>(local + re5::off::kUnitPosition + 4, 0.0f) + 130.0f,
                                 ReadOr<float>(local + re5::off::kUnitPosition + 8, 0.0f) + fz * 60.0f - fx * side};
        g_twinStreamShots += engine::FireTwinGun(g_twinGuns[n], muzzle, dir) ? 1 : 0;
    }
    for (const std::uintptr_t s : world::TakeCreated()) SafeStore<std::uint32_t>(s + 0x1CA0, g_twinStreamAttack);
    world::WatchCreated("");
}

// Each tick after a twinfire: where its shots are, how they move (velocity in their own space at
// +0x1CE0, in the world at +0x1CF0, their time factor +0xFD4) and their attack ids (+0x1CA0/4).
void TraceTwinShots(double now) {
    StreamTwinShots(now);
    static double nextAt = 0.0;
    if (g_twinShots.empty() || now > g_twinTraceUntil || now < nextAt) return;
    nextAt = now + 0.15;
    for (std::size_t i = 0; i < g_twinShots.size() && i < 4; ++i) {
        const std::uintptr_t s = g_twinShots[i];
        if (engine::ClassName(s) != "uWp86") {
            RM_LOGW("twin shot %zu %08X: gone", i, static_cast<unsigned>(s));
            continue;
        }
        RM_LOGW("twin shot %zu %08X at %.0f %.0f %.0f; local v %.1f %.1f %.1f, world v %.1f %.1f %.1f, time %.2f, attack %X %X, owner %08X",
                i, static_cast<unsigned>(s), ReadOr<float>(s + 0x30, 0.0f), ReadOr<float>(s + 0x34, 0.0f), ReadOr<float>(s + 0x38, 0.0f),
                ReadOr<float>(s + 0x1CE0, 0.0f), ReadOr<float>(s + 0x1CE4, 0.0f), ReadOr<float>(s + 0x1CE8, 0.0f),
                ReadOr<float>(s + 0x1CF0, 0.0f), ReadOr<float>(s + 0x1CF4, 0.0f), ReadOr<float>(s + 0x1CF8, 0.0f),
                ReadOr<float>(s + 0xFD4, 0.0f), ReadOr<std::uint32_t>(s + 0x1CA0, 0), ReadOr<std::uint32_t>(s + 0x1CA4, 0),
                ReadOr<std::uint32_t>(s + 0xFDC, 0));
    }
}

// Developer mode: where the mod's time goes, by section (logged every 10 s, the largest first).
struct ProfileAccum {
    double us = 0.0;
    long calls = 0;
};
std::map<std::string, ProfileAccum> g_profile;
double g_profileLoggedAt = 0.0;

class ProfileScope {
public:
    explicit ProfileScope(const char* name) : name_(g->settings.developerMode ? name : nullptr) {
        if (name_) QueryPerformanceCounter(&start_);
    }
    ~ProfileScope() {
        if (!name_) return;
        static const double usPerTick = [] {
            LARGE_INTEGER f{};
            QueryPerformanceFrequency(&f);
            return 1.0e6 / static_cast<double>(f.QuadPart);
        }();
        LARGE_INTEGER end{};
        QueryPerformanceCounter(&end);
        ProfileAccum& a = g_profile[name_];
        a.us += static_cast<double>(end.QuadPart - start_.QuadPart) * usPerTick;
        ++a.calls;
    }
    ProfileScope(const ProfileScope&) = delete;
    ProfileScope& operator=(const ProfileScope&) = delete;

private:
    const char* name_;
    LARGE_INTEGER start_{};
};

void LogProfile(double now) {
    if (!g->settings.developerMode || now - g_profileLoggedAt < 10.0) return;
    const double span = now - g_profileLoggedAt;
    g_profileLoggedAt = now;
    std::vector<std::pair<std::string, ProfileAccum>> rows(g_profile.begin(), g_profile.end());
    g_profile.clear();
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.second.us > b.second.us; });
    std::string line;
    for (std::size_t i = 0; i < rows.size() && i < 10; ++i) {
        char part[96];
        std::snprintf(part, sizeof(part), " | %s %.0f us/s (%.1f us x %ld)", rows[i].first.c_str(), rows[i].second.us / span,
                      rows[i].second.us / std::max(1L, rows[i].second.calls), rows[i].second.calls);
        line += part;
    }
    if (!line.empty()) RM_LOGI("profile:%s", line.c_str());
}

// Developer automation: <data>\dev.command holds one command per file drop.
// Only in developer mode; every command is logged.
void PollDevCommand(double now) {
    static double lastCheck = 0.0;
    if (!g->settings.developerMode || now - lastCheck < 0.5) return;
    lastCheck = now;
    const auto file = g->paths.dataDir / L"dev.command";
    std::error_code ec;
    if (!std::filesystem::exists(file, ec)) return;
    std::string command;
    {
        std::ifstream in(file);
        std::getline(in, command);
    }
    std::filesystem::remove(file, ec);
    rm::RunController& run = *g->run;
    // "seat <n> <command>": the command as seat n's player (M10: their run seat, unit and the
    // adapter's state for them, as in their SeatTurn).
    std::optional<SeatTurn> seatTurn;
    if (command.rfind("seat ", 0) == 0 && command.size() > 7 && run.HasActiveRun()) {
        const int seat = command[5] - '0';
        command = command.substr(7);
        seatTurn.emplace(seat);
        RM_LOGW("dev: as seat %d: %s", seat, command.c_str());
    }
    if (command == "force_complete" && run.phase() == rm::Phase::ArenaActive) {
        const int remaining = run.RemainingEnemies();
        for (int i = 0; i < remaining; ++i) {
            rm::KillEvent kill;
            kill.now = now;
            kill.by_player = true;
            kill.enemy_id = "devcmd_" + std::to_string(i) + "_" + std::to_string(static_cast<long long>(now * 1000));
            run.OnEnemyKilled(kill);
        }
        RM_LOGW("dev command force_complete: %d synthetic kills", remaining);
    } else if (command.rfind("poke ", 0) == 0 || command.rfind("peek ", 0) == 0) {
        // "poke <hex address> <hex dword>" / "peek <hex address>": raw dword access for
        // reverse-engineering experiments (developer mode only, logged).
        std::istringstream words(command.substr(5));
        std::string addressText, valueText;
        words >> addressText >> valueText;
        const auto address = static_cast<std::uintptr_t>(std::strtoul(addressText.c_str(), nullptr, 16));
        if (command[1] == 'o' && !valueText.empty()) {
            const auto value = static_cast<std::uint32_t>(std::strtoul(valueText.c_str(), nullptr, 16));
            RM_LOGW("dev poke %08X = %08X -> %s", static_cast<unsigned>(address), value,
                    SafeStore(address, value) ? "ok" : "failed");
        } else {
            std::uint32_t value = 0;
            const bool ok = SafeRead(address, value);
            RM_LOGW("dev peek %08X = %08X (%s)", static_cast<unsigned>(address), value, ok ? "ok" : "unreadable");
        }
    } else if (command.rfind("dump ", 0) == 0) {
        // "dump <hex address> <dword count>": logs dwords and the object's DTI class.
        std::istringstream words(command.substr(5));
        std::string addressText;
        int count = 16;
        words >> addressText >> count;
        const auto address = static_cast<std::uintptr_t>(std::strtoul(addressText.c_str(), nullptr, 16));
        RM_LOGW("dev dump %08X class=%s", static_cast<unsigned>(address), engine::ClassName(address).c_str());
        for (int i = 0; i < count && i < 256; i += 4) {
            std::uint32_t v[4]{};
            for (int k = 0; k < 4; ++k) SafeRead(address + (i + k) * 4, v[k]);
            RM_LOGW("  +%03X: %08X %08X %08X %08X", i * 4, v[0], v[1], v[2], v[3]);
        }
    } else if (command.rfind("find ", 0) == 0) {
        // "find <hex bytes>": scans committed readable memory for a byte pattern.
        std::vector<unsigned char> pattern;
        std::istringstream words(command.substr(5));
        std::string byte;
        while (words >> byte) pattern.push_back(static_cast<unsigned char>(std::strtoul(byte.c_str(), nullptr, 16)));
        int hits = 0;
        MEMORY_BASIC_INFORMATION mbi;
        for (std::uintptr_t a = 0x10000; !pattern.empty() && a < 0x7FFE0000 && hits < 24; a += mbi.RegionSize) {
            if (!VirtualQuery(reinterpret_cast<void*>(a), &mbi, sizeof(mbi))) break;
            const DWORD readable = PAGE_READONLY | PAGE_READWRITE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE |
                                   PAGE_WRITECOPY;
            if (mbi.State != MEM_COMMIT || !(mbi.Protect & readable) || (mbi.Protect & PAGE_GUARD)) continue;
            // Fixed-size chunks (overlapping by the pattern length): regions can be
            // hundreds of MB, more than a 32-bit process can allocate at once.
            constexpr std::size_t kChunk = 1 << 20;
            static std::vector<unsigned char> buffer(kChunk + 256);
            const auto base = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress);
            for (std::size_t offset = 0; offset < mbi.RegionSize && hits < 24; offset += kChunk) {
                const std::size_t size = std::min<std::size_t>(mbi.RegionSize - offset, kChunk + pattern.size() - 1);
                if (size < pattern.size() || !SafeCopy(buffer.data(), base + offset, size)) continue;
                for (std::size_t i = 0; i + pattern.size() <= size && hits < 24; ++i) {
                    if (buffer[i] == pattern[0] && std::memcmp(buffer.data() + i, pattern.data(), pattern.size()) == 0) {
                        RM_LOGW("dev find hit %08X", static_cast<unsigned>(base + offset + i));
                        ++hits;
                    }
                }
            }
        }
        RM_LOGW("dev find: %d hits for %zu bytes", hits, pattern.size());
    } else if (command.rfind("patch_ret ", 0) == 0 || command.rfind("unpatch ", 0) == 0) {
        // "patch_ret <hex addr>" makes a function return at once (its first byte
        // is kept and put back by "unpatch <hex addr>"): finds which draw routine
        // paints what. Developer mode only, logged.
        // "patch_ret <addr> [bytes]" writes `ret <bytes>` (3 bytes; plain ret with 0).
        static std::vector<std::pair<std::uintptr_t, std::array<unsigned char, 3>>> saved;
        const bool patch = command[0] == 'p';
        std::istringstream words(command.substr(patch ? 10 : 8));
        std::string addressText;
        unsigned popBytes = 0;
        words >> addressText >> popBytes;
        const auto address = static_cast<std::uintptr_t>(std::strtoul(addressText.c_str(), nullptr, 16));
        auto* p = reinterpret_cast<unsigned char*>(address);
        DWORD old = 0;
        if (address < re5::kImageBase || !VirtualProtect(p, 3, PAGE_EXECUTE_READWRITE, &old)) {
            RM_LOGW("dev %s %08X: not writable", patch ? "patch_ret" : "unpatch", static_cast<unsigned>(address));
        } else {
            if (patch) {
                saved.emplace_back(address, std::array<unsigned char, 3>{p[0], p[1], p[2]});
                if (popBytes == 0) {
                    p[0] = 0xC3;
                } else {
                    p[0] = 0xC2;
                    p[1] = static_cast<unsigned char>(popBytes & 0xFF);
                    p[2] = static_cast<unsigned char>(popBytes >> 8);
                }
            } else {
                for (auto it = saved.begin(); it != saved.end(); ++it) {
                    if (it->first != address) continue;
                    std::memcpy(p, it->second.data(), 3);
                    saved.erase(it);
                    break;
                }
            }
            VirtualProtect(p, 3, old, &old);
            FlushInstructionCache(GetCurrentProcess(), p, 3);
            RM_LOGW("dev %s %08X -> %02X %02X %02X", patch ? "patch_ret" : "unpatch", static_cast<unsigned>(address), p[0], p[1], p[2]);
        }
    } else if (command.rfind("snap ", 0) == 0 || command == "diff" || command == "snapclear") {
        // "snap <where>[+hex offset] <bytes>" keeps a copy under that name (gw, app, p0, p1, cam,
        // splayer, devent, pad, or a hex address); "diff" logs, for every copy, the dwords that
        // changed since (60 at most each) and keeps the new values; "snapclear" drops them all.
        struct Snap {
            std::uintptr_t address = 0;
            std::vector<std::uint32_t> data;
        };
        static std::map<std::string, Snap> snaps;
        if (command == "snapclear") {
            snaps.clear();
            RM_LOGW("dev snapclear");
        } else if (command[0] == 's') {
            std::istringstream words(command.substr(5));
            std::string where, sizeText;
            words >> where >> sizeText;
            std::string token = where;
            std::uintptr_t offset = 0;
            if (const auto plus = where.find('+'); plus != std::string::npos) {
                token = where.substr(0, plus);
                offset = static_cast<std::uintptr_t>(std::strtoul(where.c_str() + plus + 1, nullptr, 16));
            }
            const auto app = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
            std::uintptr_t address = 0;
            if (token == "gw") address = app ? ReadOr<std::uintptr_t>(app + re5::off::kGameWork, 0) : 0;
            else if (token == "app") address = app;
            else if (token == "p0" || token == "p1") address = engine::HumanPlayerInSlot(token[1] - '0');
            else if (token == "cam") address = areacams::LastCamera();
            else if (token == "splayer") address = ReadOr<std::uintptr_t>(0x011B27DC, 0);
            else if (token == "devent") address = ReadOr<std::uintptr_t>(0x0123457C, 0);
            else if (token == "pad") address = ReadOr<std::uintptr_t>(re5::addr::kPadInstance, 0);
            else if (token == "ck0" || token == "ck1") address = CockpitObject(token[2] - '0');
            else address = static_cast<std::uintptr_t>(std::strtoul(token.c_str(), nullptr, 16));
            if (address) address += offset;
            const auto bytes = std::min<std::size_t>(std::strtoul(sizeText.c_str(), nullptr, 0), 1 << 20);
            Snap snap;
            snap.address = address;
            snap.data.assign(bytes / 4, 0);
            const bool ok = address && !snap.data.empty() && SafeCopy(snap.data.data(), address, snap.data.size() * 4);
            RM_LOGW("dev snap %s %08X %zu bytes -> %s", where.c_str(), static_cast<unsigned>(address), bytes, ok ? "ok" : "failed");
            if (ok) snaps[where] = std::move(snap);
        } else {
            if (snaps.empty()) RM_LOGW("dev diff: no snapshot");
            for (auto& [name, snap] : snaps) {
                std::vector<std::uint32_t> current(snap.data.size());
                if (!SafeCopy(current.data(), snap.address, current.size() * 4)) {
                    RM_LOGW("dev diff %s: unreadable", name.c_str());
                    continue;
                }
                int changes = 0;
                for (std::size_t k = 0; k < current.size(); ++k) {
                    if (current[k] == snap.data[k]) continue;
                    if (changes < 60) {
                        RM_LOGW("dev diff %s +%05X: %08X -> %08X", name.c_str(), static_cast<unsigned>(k * 4), snap.data[k], current[k]);
                    }
                    ++changes;
                }
                RM_LOGW("dev diff %s %08X: %d dwords changed", name.c_str(), static_cast<unsigned>(snap.address), changes);
                snap.data = std::move(current);
            }
        }
    } else if (command.rfind("scene ", 0) == 0) {
        // "scene <hex id> [hex arg]": a scene request through the scene manager, as the
        // title-flow script makes it (0xB = Mercenaries menu, 0xD = Mercenaries match).
        std::istringstream words(command.substr(6));
        std::string idText, argText;
        words >> idText >> argText;
        const auto scene = ReadOr<std::uintptr_t>(re5::addr::kSceneManager, 0);
        const auto id = static_cast<std::uint32_t>(std::strtoul(idText.c_str(), nullptr, 16));
        const auto arg = static_cast<std::uint32_t>(std::strtoul(argText.c_str(), nullptr, 16));
        const bool ok = scene && SafeStore(scene + re5::off::kSceneRequest, id) &&
                        SafeStore(scene + re5::off::kSceneRequestArg, arg);
        RM_LOGW("dev scene request %X arg %X -> %s", id, arg, ok ? "written" : "failed");
    } else if (command.rfind("pause ", 0) == 0) {
        matchui::SetWorldPause(command[6] == '1');
    } else if (command.rfind("buy ", 0) == 0 && run.phase() == rm::Phase::Shop) {
        // "buy <kind>": purchases the first shop offer of that kind (heal, reroll, upgrade, weapon, item).
        const std::string kind = command.substr(4);
        const rm::RunSnapshot s = run.Snapshot(now);
        bool found = false;
        for (std::size_t i = 0; i < s.shop_offers.size() && !found; ++i) {
            if (s.shop_offers[i].kind != kind || s.shop_offers[i].purchased) continue;
            found = true;
            const rm::Status st = run.Purchase(i);
            RM_LOGW("dev buy %s (%s) -> %s", kind.c_str(), s.shop_offers[i].title.c_str(), st.ok() ? "ok" : st.message.c_str());
        }
        if (!found) RM_LOGW("dev buy %s: no such offer", kind.c_str());
    } else if (command.rfind("placechest", 0) == 0) {
        // "placechest [distance] [seconds]": a time-bonus statue (chest) in front of the player.
        float distance = 250.0f;
        int seconds = 30;
        std::istringstream(command.size() > 10 ? command.substr(11) : std::string()) >> distance >> seconds;
        const auto player = engine::LocalPlayer();
        if (player) {
            const float qx = ReadOr<float>(player + re5::off::kUnitRotation, 0.0f), qy = ReadOr<float>(player + re5::off::kUnitRotation + 4, 0.0f);
            const float qz = ReadOr<float>(player + re5::off::kUnitRotation + 8, 0.0f), qw = ReadOr<float>(player + re5::off::kUnitRotation + 12, 1.0f);
            // +Z forward rotated by the player's quaternion.
            const float fx = 2.0f * (qx * qz + qw * qy), fz = 1.0f - 2.0f * (qx * qx + qy * qy);
            const float len = std::max(0.001f, std::sqrt(fx * fx + fz * fz));
            const float pos[3] = {ReadOr<float>(player + re5::off::kUnitPosition, 0.0f) + fx / len * distance,
                                  ReadOr<float>(player + re5::off::kUnitPosition + 4, 0.0f),
                                  ReadOr<float>(player + re5::off::kUnitPosition + 8, 0.0f) + fz / len * distance};
            world::PlaceChest(pos, seconds);
        }
    } else if (command == "setdump") {
        // Every set record of the stage, and where the player stands.
        if (const auto local = engine::LocalPlayer()) {
            RM_LOGW("setdump: player at %.1f %.1f %.1f", ReadOr<float>(local + re5::off::kUnitPosition, 0.0f),
                    ReadOr<float>(local + re5::off::kUnitPosition + 4, 0.0f), ReadOr<float>(local + re5::off::kUnitPosition + 8, 0.0f));
        }
        world::DumpSetRecords();
    } else if (command == "fataltest") {
        // The game's own fatal error handler (shows its message box and exits the game).
        using FatalFn = void(__cdecl*)(void* context, const char* format, ...);
        RM_LOGW("dev fataltest: calling the game's fatal error handler");
        reinterpret_cast<FatalFn>(re5::addr::kFnGameFatalError)(reinterpret_cast<void*>(0x011AF634), "dev fataltest %d", 42);
    } else if (command.rfind("nextmap ", 0) == 0) {
        // "nextmap <key>": the run's next map pick (Mercenaries index 0..7 or a campaign stage number).
        g_forcedNextMap = std::atoi(command.c_str() + 8);
        RM_LOGW("dev next map %d (rotation of %zu maps)", g_forcedNextMap, RotationMaps().size());
    } else if (command.rfind("stage ", 0) == 0) {
        // "stage <n>": the next Mercenaries matches load stage number n (campaign s1xx..s6xx,
        // Mercenaries 400..407); "stage -1" goes back to the chosen Mercenaries stage.
        host::SetStageOverride(std::atoi(command.c_str() + 6));
        RM_LOGW("dev stage override %d (saved stage now %d)", host::StageOverride(), host::SavedStage());
    } else if (command.rfind("cell ", 0) == 0) {
        // "cell <from> <to>": moves an inventory grid cell (1..9) like ORGANIZE does.
        int from = 0, to = 0;
        std::istringstream(command.substr(5)) >> from >> to;
        RM_LOGW("dev cell %d -> %d: %s", from, to, SwapGridCells(from - 1, to - 1) ? "moved" : "nothing moved");
    } else if (command.rfind("supplies ", 0) == 0) {
        // "supplies <n>": credits n supplies to the active run.
        Report(run.DevGrantSupplies(std::atoll(command.c_str() + 9)), "dev supplies");
    } else if (command == "chest" && run.phase() == rm::Phase::ArenaActive) {
        SimulateTimeBonusPickup();  // goes through the same path as a real pickup
        RM_LOGW("dev chest: pickup simulated");
    } else if (command.rfind("layoutclasses", 0) == 0) {
        // "layoutclasses uOm08f0 ...": the filed campaign layouts also build these classes (next loads).
        std::istringstream words(command.substr(13));
        std::vector<std::string> names;
        for (std::string w; words >> w;) names.push_back(w);
        world::SetLayoutClasses(names);
        RM_LOGW("dev layoutclasses: %zu classes (next loads)", names.size());
    } else if (command.rfind("hidemodels", 0) == 0) {
        // "hidemodels om020eL om020f ...": set records named so are not built on the next loads
        // ("hidemodels map" or "hidemodels" alone: none). Research only: a model's collision can
        // stay in the stage (the Spencer Mansion's doors still block with their models gone).
        std::istringstream words(command.substr(10));
        std::vector<std::string> names;
        for (std::string w; words >> w;) names.push_back(w);
        if (names.size() == 1 && names[0] == "map") names.clear();
        if (names.empty()) {
            g_devHiddenModels.reset();
        } else {
            g_devHiddenModels = names;
        }
        world::SetHiddenModels(names);
        RM_LOGW("dev hidemodels: %zu names (next loads)", names.size());
    } else if (command.rfind("spawnat ", 0) == 0) {
        // "spawnat <x> <y> <z> <class> [weapon hex]": one unit at a map position (does a spawn point
        // reach the player?).
        std::istringstream words(command.substr(8));
        float at[3] = {};
        std::string cls, weaponText;
        words >> at[0] >> at[1] >> at[2] >> cls >> weaponText;
        if (cls.empty() || (resources::Available() && !resources::ArchiveLoaded(cls))) {
            RM_LOGW("dev spawnat: no class, or %s is not loaded on this stage", cls.c_str());
            return;
        }
        director::SpawnSpec spec;
        spec.unitClass = cls;
        std::memcpy(spec.pos, at, sizeof(spec.pos));
        spec.weapon = weaponText.empty() ? -1 : static_cast<int>(std::strtoul(weaponText.c_str(), nullptr, 16));
        const std::uintptr_t unit = director::Spawn(spec);
        RM_LOGW("dev spawnat %s at %.0f %.0f %.0f -> %08X", cls.c_str(), at[0], at[1], at[2], static_cast<unsigned>(unit));
    } else if (command.rfind("spawn ", 0) == 0) {
        // "spawn <class> [weapon hex] [count] [distance] [field=value ...]": e.g. "spawn uEm10 70100 3"
        // next to the player; the fields are a map profile's (maps.json "fields": "attribute=32768").
        std::istringstream words(command.substr(6));
        std::string cls, weaponText;
        int count = 1;
        float distance = 150.0f;
        words >> cls >> weaponText >> count >> distance;
        std::vector<std::pair<std::string, double>> fields;
        for (std::string token; words >> token;) {
            const auto eq = token.find('=');
            if (eq != std::string::npos && eq > 0) fields.emplace_back(token.substr(0, eq), std::atof(token.c_str() + eq + 1));
        }
        const int weapon = weaponText.empty() ? -1 : static_cast<int>(std::strtoul(weaponText.c_str(), nullptr, 16));
        // A class whose archive this stage never loaded makes the game look for its model on disk
        // and stop with "Failed open file ... emXXXX_low.mod" (as the director, never spawn it).
        if (resources::Available() && !resources::ArchiveLoaded(cls)) {
            RM_LOGW("dev spawn %s refused: its archive is not loaded on this stage (dev preload, then a new stage)", cls.c_str());
            return;
        }
        const auto player = engine::LocalPlayer();
        const float pos[3] = {ReadOr<float>(player + re5::off::kUnitPosition, 0.0f), ReadOr<float>(player + re5::off::kUnitPosition + 4, 0.0f),
                              ReadOr<float>(player + re5::off::kUnitPosition + 8, 0.0f)};
        // In front of the player (uCoord quaternion, +Z forward); along +X when the rotation is unreadable.
        const float qx = ReadOr<float>(player + re5::off::kUnitRotation, 0.0f), qy = ReadOr<float>(player + re5::off::kUnitRotation + 4, 0.0f);
        const float qz = ReadOr<float>(player + re5::off::kUnitRotation + 8, 0.0f), qw = ReadOr<float>(player + re5::off::kUnitRotation + 12, 0.0f);
        const float norm = qx * qx + qy * qy + qz * qz + qw * qw;
        float fx = 1.0f, fz = 0.0f;
        if (norm > 0.9f && norm < 1.1f) {
            fx = 2.0f * (qx * qz + qw * qy);
            fz = 1.0f - 2.0f * (qx * qx + qy * qy);
            const float len = std::sqrt(fx * fx + fz * fz);
            if (len > 0.01f) {
                fx /= len;
                fz /= len;
            }
        }
        RM_LOGW("dev spawn: player rotation %.3f %.3f %.3f %.3f (norm %.3f) -> forward %.2f %.2f", qx, qy, qz, qw, norm, fx, fz);
        for (int i = 0; i < std::clamp(count, 1, 20); ++i) {
            const float side = 80.0f * static_cast<float>(i);  // further units step sideways
            const float spawnAt[3] = {pos[0] + fx * distance - fz * side, pos[1], pos[2] + fz * distance + fx * side};
            director::SpawnSpec spec;
            spec.unitClass = cls;
            std::memcpy(spec.pos, spawnAt, sizeof(spec.pos));
            spec.facing = std::atan2(-fx, -fz);  // facing the player
            spec.weapon = weapon;
            spec.fields = fields;
            const std::uintptr_t unit = player ? director::Spawn(spec) : 0;
            RM_LOGW("dev spawn %s (weapon %X) at %.0f %.0f %.0f -> %08X %s", cls.c_str(), weapon, spawnAt[0], spawnAt[1], spawnAt[2],
                    static_cast<unsigned>(unit), unit ? engine::ClassName(unit).c_str() : "failed");
        }
    } else if (command == "special" || command.rfind("special ", 0) == 0) {
        // "special [slot]": the build's special without any key or button (input ruled out).
        int slot = 0;
        std::sscanf(command.c_str() + 7, "%d", &slot);
        StartSpecial(now, std::clamp(slot, 0, 1), "dev");
        RM_LOGW("dev special %d: asked", slot);
    } else if (command == "twinguns special off" || command == "twinguns special on") {
        g_twinGunsInSpecial = command == "twinguns special on";
        RM_LOGW("dev twinguns: Twin Fury %s them", g_twinGunsInSpecial ? "uses" : "does without");
    } else if (command == "twinguns" || command == "twinguns off" || command.rfind("twinfire", 0) == 0) {
        TwinGunsCommand(command);
    } else if (command.rfind("twinstream", 0) == 0) {
        double seconds = 3.0;
        std::sscanf(command.c_str() + 10, "%lf", &seconds);
        g_twinStreamAttack = 0xFFFFFFFFu;
        if (const auto pos = command.find("attack="); pos != std::string::npos) {
            g_twinStreamAttack = static_cast<std::uint32_t>(std::strtoul(command.c_str() + pos + 7, nullptr, 16));
        }
        g_twinStreamUntil = now + std::clamp(seconds, 0.5, 10.0);
        g_twinStreamNext = now;
        RM_LOGW("dev twinstream %.1f s, attack %X", seconds, g_twinStreamAttack);
    } else if (command.rfind("partnerhp ", 0) == 0) {
        // "partnerhp <hp>": the partner's health (what does her death do to a run's match?).
        const int hp = std::atoi(command.c_str() + 10);
        const bool ok = g_partner.unit && SafeStore<std::int16_t>(g_partner.unit + re5::off::kHp, static_cast<std::int16_t>(hp));
        RM_LOGW("dev partnerhp %d: %s", hp, ok ? "ok" : "no partner");
    } else if (command == "partner" || command.rfind("partner ", 0) == 0) {
        // "partner <character> <costume>": a computer player beside the local one (E22 research).
        int character = 0, costume = 0;
        std::sscanf(command.c_str() + 7, "%d %d", &character, &costume);
        const std::uintptr_t unit = AddPartner(character, costume, "dev");
        RM_LOGW("dev partner %d %d -> %08X", character, costume, static_cast<unsigned>(unit));
    } else if (command.rfind("attachprobe ", 0) == 0) {
        // "attachprobe on|off": the joint and parent changes of what is attached to the local player.
        const bool on = command.substr(12) == "on";
        const bool ok = SetAttachProbe(on ? engine::LocalPlayer() : 0);
        RM_LOGW("dev attachprobe %s%s", on ? "on" : "off", ok ? "" : " (no hook: developer mode and the signature)");
    } else if (command.rfind("hitprobe ", 0) == 0) {
        // "hitprobe <class>|off": the enemy hit check's calls for the first enemy of the class
        // with a hit pending, logged with what it reads and answers.
        const std::string cls = command.substr(9);
        const std::uintptr_t unit = cls == "off" ? 0 : FirstEnemyOf(cls);
        SetHitProbe(unit);
        RM_LOGW("dev hitprobe %s -> %08X%s", cls.c_str(), static_cast<unsigned>(unit), engine::Caps().hitCheckProbe ? "" : " (no probe: signature)");
    } else if (command.rfind("coopwatch ", 0) == 0) {
        g_coopWatch = command.substr(10) == "on";
        g_coopGw.clear();
        g_coopPlayersLast.clear();
        g_coopViewsLast.clear();
        g_coopPadsLast.clear();
        g_coopNext = 0.0;
        RM_LOGW("dev coopwatch %s", g_coopWatch ? "on" : "off");
    } else if (command.rfind("pad ", 0) == 0) {
        // "pad <user> on|off", "pad <user> <A+B..> [ms]" (LT/RT pull a trigger), "pad <user> stick|rstick <x> <y> [ms]".
        std::istringstream words(command.substr(4));
        int user = -1;
        std::string what;
        words >> user >> what;
        if (user < 0 || user > 3) {
            RM_LOGW("dev pad: user 0..3");
        } else if (what == "on" || what == "off") {
            VirtualPad v;
            v.on = what == "on";
            SetVirtualPad(user, v);
            g_padRelease[user] = 0.0;
            RM_LOGW("dev pad %d %s", user, what.c_str());
        } else if (what == "stick" || what == "rstick") {
            int x = 0, y = 0, ms = 0;
            words >> x >> y >> ms;
            VirtualPad v = GetVirtualPad(user);
            v.on = true;
            (what == "stick" ? v.lx : v.rx) = static_cast<short>(std::clamp(x, -32768, 32767));
            (what == "stick" ? v.ly : v.ry) = static_cast<short>(std::clamp(y, -32768, 32767));
            SetVirtualPad(user, v);
            if (ms > 0) {
                g_padRelease[user] = now + ms / 1000.0;
                g_padReleaseSticks[user] = true;
            }
            RM_LOGW("dev pad %d %s %d %d for %d ms", user, what.c_str(), x, y, ms);
        } else {
            int ms = 150;
            words >> ms;
            int triggers = 0;
            const unsigned short bits = PadButtonBits(what, triggers);
            VirtualPad v = GetVirtualPad(user);
            v.on = true;
            v.buttons = static_cast<unsigned short>(v.buttons | bits);
            if (triggers & 1) v.lt = 255;
            if (triggers & 2) v.rt = 255;
            SetVirtualPad(user, v);
            g_padRelease[user] = now + std::max(ms, 30) / 1000.0;
            g_padReleaseButtons[user] = static_cast<unsigned short>(g_padReleaseButtons[user] | bits);
            RM_LOGW("dev pad %d press %s (%04X) for %d ms", user, what.c_str(), bits, ms);
        }
    } else if (command == "mercenaries solo" || command == "mercenaries duo" || command == "mercenaries split") {
        // MODE SELECT's rows: Solo 0, Duo (online) 1, Split screen 2.
        autopilot::SetDevMercenariesMode(command == "mercenaries split" ? 2 : command == "mercenaries duo" ? 1 : 0);
        nativemenu::DecideMercenariesOnPlayMenu();
        RM_LOGW("dev %s: the game's Mercenaries menu at the next Play menu (no run)", command.c_str());
    } else if (command.rfind("pact ", 0) == 0) {
        // "pact <seat> <action class name>": that human player's action by name (M10 fall tests:
        // a fallen player stood up again), with StartAction's checks (at zero health too).
        std::istringstream words(command.substr(5));
        int seat = 0;
        std::string wanted;
        words >> seat >> wanted;
        const auto unit = engine::HumanPlayerInSlot(seat);
        const auto names = unit ? engine::ActionNames(unit) : std::vector<std::string>{};
        int id = -1;
        for (int k = 0; k < static_cast<int>(names.size()); ++k) {
            if (names[static_cast<std::size_t>(k)] == wanted) {
                id = k;
                break;
            }
        }
        const bool started = id >= 0 && engine::StartAction(unit, id, wanted.c_str(), true);
        RM_LOGW("dev pact %d %s (id %d of %zu): %s", seat, wanted.c_str(), id, names.size(), started ? "started" : "refused");
    } else if (command == "deathevent pass" || command == "deathevent block") {
        SetDeathEventPass(command == "deathevent pass");
        RM_LOGW("dev %s", command.c_str());
    } else if (command.rfind("spritebits ", 0) == 0) {
        // "spritebits <hex cockpit>": the cockpit's sprites (0x291 at +0x12D0) drawn this frame, as
        // index ranges (M10: which ones the inventory grid uses).
        const auto cockpit = static_cast<std::uintptr_t>(std::strtoul(command.c_str() + 11, nullptr, 16));
        std::string ranges;
        int count = 0, runStart = -1;
        for (int i = 0; i <= 0x291; ++i) {
            const auto sprite = i < 0x291 ? ReadOr<std::uintptr_t>(cockpit + 0x12D0 + static_cast<std::uintptr_t>(i) * 4, 0) : 0;
            const bool on = sprite && ReadOr<std::uint8_t>(sprite + 8, 0) != 0;
            if (on) ++count;
            if (on && runStart < 0) runStart = i;
            if (!on && runStart >= 0) {
                char part[24];
                std::snprintf(part, sizeof(part), runStart == i - 1 ? "%X " : "%X-%X ", runStart, i - 1);
                ranges += part;
                runStart = -1;
            }
        }
        RM_LOGW("spritebits %08X: %d drawn: %s", static_cast<unsigned>(cockpit), count, ranges.c_str());
    } else if (command == "slots") {
        // "slots" (or "seat N slots"): every record of the player's 24-slot inventory: item, count,
        // maximum, grid cell, the valid byte and the hands (M10: a split screen's "FULL" pickups).
        const auto player = engine::LocalPlayer();
        const auto inv = player ? player + re5::off::kPlayerInventory : 0;
        std::string line;
        int valid = 0;
        for (int i = 0; inv && i < re5::off::kInventorySlots; ++i) {
            const auto slot = inv + re5::off::kInventoryFirstSlot + static_cast<std::uintptr_t>(i) * re5::off::kInventorySlotSize;
            const int v = ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0);
            const auto id = ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0);
            if (v == 0 && id == 0) continue;
            if (v == 1) ++valid;
            char part[96];
            std::snprintf(part, sizeof(part), " | %d:%04X x%d/%d c%d v%d%s", i, id, ReadOr<std::int32_t>(slot + re5::off::kSlotCount, 0),
                          ReadOr<std::int32_t>(slot + re5::off::kSlotMax, 0), ReadOr<std::int32_t>(slot + kSlotCell, -9), v,
                          ReadOr<std::int32_t>(slot + re5::off::kSlotEquipped, 0) == 1 ? " E" : "");
            line += part;
        }
        RM_LOGW("dev slots %08X: %d valid, inventory +0 %08X%s", static_cast<unsigned>(player), valid,
                inv ? ReadOr<std::uint32_t>(inv, 0) : 0u, line.c_str());
    } else if (command.rfind("maytake ", 0) == 0) {
        // "[seat N] maytake <hex item>": the game's own may-take-item check (0x00B65BF0, thiscall
        // (item, 0, 0)) for that player, when its bytes are the known ones (M10: a split screen's FULL).
        const auto item = static_cast<int>(std::strtoul(command.c_str() + 8, nullptr, 16));
        const auto player = engine::LocalPlayer();
        const bool known = BytesMatch(0x00B65BF0, "51 8B 44 24 08 3D FF FF 00 00 55 8B E9 75 07 B0 01 5D 59 C2 0C 00");
        int answer = -1;
        if (player && known) {
            answer = reinterpret_cast<bool(__fastcall*)(std::uintptr_t, void*, int, int, int)>(0x00B65BF0)(player, nullptr, item, 0, 0) ? 1 : 0;
        }
        RM_LOGW("dev maytake %04X for %08X: %d", item, static_cast<unsigned>(player), answer);
    } else if (command == "pickuppatch on" || command == "pickuppatch off") {
        RM_LOGW("dev %s: %s", command.c_str(), SetPickupPartnerPatch(command == "pickuppatch on") ? "done" : "refused");
    } else if (command == "invprobe") {
        // M10: the inventory grid's open check for each human player, the game's own answers:
        // 0x00C698B0 (stdcall (player)), its may-act part 0x00B6A820 (through the mod's hook) and its
        // flags part 0x00B5AB30 (thiscall); each called only when its bytes are the known ones.
        const bool canOpenOk = BytesMatch(0x00C698B0, "A1 A4 40 23 01 8B 80 38 04 01 00 A9 00 00 00 40 74 05 32 C0 C2 04 00 A9 00 00 00 20");
        const bool flagsOk = BytesMatch(0x00B5AB30, "8B 81 8C 2D 00 00 C1 E8 05 A8 01 74 03 32 C0 C3 8A 81 84 2D 00 00 F6 D0 24 01 C3");
        const bool mayActOk = engine::Caps().playerMayAct;
        const auto app = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
        const auto appFlags = app ? ReadOr<std::uint32_t>(app + re5::off::kAppFlags, 0) : 0u;
        for (int seat = 0; seat < 2; ++seat) {
            const auto unit = engine::HumanPlayerInSlot(seat);
            if (!unit) continue;
            const int canOpen = canOpenOk ? (reinterpret_cast<bool(__stdcall*)(std::uintptr_t)>(0x00C698B0)(unit) ? 1 : 0) : -1;
            const int mayAct = mayActOk ? (reinterpret_cast<bool(__fastcall*)(std::uintptr_t, void*)>(re5::addr::kFnPlayerMayAct)(unit, nullptr) ? 1 : 0) : -1;
            const int flags = flagsOk ? (reinterpret_cast<bool(__fastcall*)(std::uintptr_t, void*)>(0x00B5AB30)(unit, nullptr) ? 1 : 0) : -1;
            const auto action = ReadOr<std::uint32_t>(unit + re5::off::kPlayerActionFlags, 0);
            RM_LOGW("invprobe: player %d %08X: can open %d (may act %d, flags part %d, action bits 1/6/8 %u%u%u, app 0x60000000 %u) | "
                    "+2D8C %08X +2D84 %02X", seat, static_cast<unsigned>(unit), canOpen, mayAct, flags, (action >> 1) & 1u, (action >> 6) & 1u,
                    (action >> 8) & 1u, (appFlags & 0x60000000u) != 0 ? 1u : 0u, ReadOr<std::uint32_t>(unit + 0x2D8C, 0),
                    ReadOr<std::uint8_t>(unit + 0x2D84, 0));
        }
    } else if (command == "hudprobe") {
        // M10: what the cockpit HUD decides with (its move 0x009F8FC0): the view table of the object
        // at [0x0123457C] (+0x2F68, four player indexes; a cockpit whose player is not there draws no
        // rings), its +0x2FF8, each cockpit's player (+0x1A8), slot (+0x198, +0x19C) and flags (+0x18,
        // +0xC3), and the mode the cockpit compares with 0x6F ([0x011B2158]: +0x20 x 0x5940 + 0x273D8).
        const auto devent = ReadOr<std::uintptr_t>(0x0123457C, 0);
        const auto save = ReadOr<std::uintptr_t>(0x011B2158, 0);
        const auto app = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
        const int index = save ? ReadOr<std::int32_t>(save + 0x20, 0) : 0;
        const auto game = GameTask();
        const auto work = app ? ReadOr<std::uintptr_t>(app + re5::off::kGameWork, 0) : 0;
        const auto slotData = save ? save + static_cast<std::uintptr_t>(index) * 0x5940 : 0;
        RM_LOGW("hudprobe: aGame %08X off %d %d %d %d, +138 %u | stage %d, progress %X | work mode %d, +79C %u", static_cast<unsigned>(game),
                GamePlayerOff(0), GamePlayerOff(1), GamePlayerOff(2), GamePlayerOff(3), game ? ReadOr<std::uint8_t>(game + 0x138, 0) : 0u,
                slotData ? ReadOr<std::int32_t>(slotData + 0x273D8, -1) : -1, slotData ? ReadOr<std::uint32_t>(slotData + 0x273E0, 0) : 0u,
                work ? ReadOr<std::int32_t>(work + 0x58, -1) : -1, work ? ReadOr<std::uint8_t>(work + 0x79C, 0) : 0u);
        const int stage = slotData ? ReadOr<std::int32_t>(slotData + 0x273D8, -1) : -1;
        const auto progress = slotData ? ReadOr<std::uint32_t>(slotData + 0x273E0, 0) : 0u;
        const auto appFlags = app ? ReadOr<std::uint32_t>(app + re5::off::kAppFlags, 0) : 0u;
        const auto offBytes2 = game ? ReadOr<std::uintptr_t>(game + 0x34C, 0) : 0;
        for (int seat = 0; seat < 2; ++seat) {
            const auto unit = engine::HumanPlayerInSlot(seat);
            if (!unit) continue;
            const int number = ReadOr<std::uint8_t>(unit + re5::off::kPlayerNumber, 0xFF);
            RM_LOGW("hudprobe: player %d %08X (number %d): action flags %08X, hp %d, +1BCC %d, +2DA8 %d, +2D98 %08X | weapons held by the story %d,"
                    " item 9 held %d | inventory: stage gate %d, app gate %d, aGame bytes %d/%d",
                    seat, static_cast<unsigned>(unit), number, ReadOr<std::uint32_t>(unit + re5::off::kPlayerActionFlags, 0),
                    ReadOr<std::int16_t>(unit + 0x1364, 0), ReadOr<std::int8_t>(unit + 0x1BCC, 0), ReadOr<std::int32_t>(unit + 0x2DA8, 0),
                    ReadOr<std::uint32_t>(unit + 0x2D98, 0), stage >= 100 && progress < 0x488 ? 1 : 0, stage >= 100 && progress < 0x499 ? 1 : 0,
                    stage == 100 || stage == 109 || stage == 111 ? 1 : 0, (appFlags & 0x600u) != 0 || (appFlags & 0x08001000u) != 0 ? 1 : 0,
                    GamePlayerOff(number), offBytes2 && number < 4 ? ReadOr<std::uint8_t>(offBytes2 + static_cast<std::uintptr_t>(number), 0) : -1);
        }
        RM_LOGW("hudprobe: views %d %d %d %d, +2FF8 %u, mode %X, app flags %08X | words %08X %08X", devent ? ReadOr<std::int32_t>(devent + 0x2F68, -9) : -9,
                devent ? ReadOr<std::int32_t>(devent + 0x2F6C, -9) : -9, devent ? ReadOr<std::int32_t>(devent + 0x2F70, -9) : -9,
                devent ? ReadOr<std::int32_t>(devent + 0x2F74, -9) : -9, devent ? ReadOr<std::uint8_t>(devent + 0x2FF8, 0) : 0u,
                save ? ReadOr<std::uint32_t>(save + static_cast<std::uintptr_t>(index) * 0x5940 + 0x273D8, 0) : 0u,
                app ? ReadOr<std::uint32_t>(app + re5::off::kAppFlags, 0) : 0u, app ? ReadOr<std::uint32_t>(app + 0x1043C, 0) : 0u,
                app ? ReadOr<std::uint32_t>(app + 0x10440, 0) : 0u);
        for (int k = 0; k < 2; ++k) {
            const auto ck = CockpitObject(k);
            if (!ck) continue;
            RM_LOGW("hudprobe: cockpit %d %08X %s: player %u (%08X, partner %08X), slot %d / %d, +18 %u, +C3 %u, +230 %d, +344 %u", k,
                    static_cast<unsigned>(ck), engine::ClassName(ck).c_str(), ReadOr<std::uint8_t>(ck + 0x1A8, 0xFF),
                    ReadOr<std::uint32_t>(ck + re5::addr::kCockpitPlayer, 0), ReadOr<std::uint32_t>(ck + re5::addr::kCockpitPartner, 0),
                    ReadOr<std::int32_t>(ck + 0x198, -9), ReadOr<std::int32_t>(ck + 0x19C, -9), ReadOr<std::uint8_t>(ck + 0x18, 0),
                    ReadOr<std::uint8_t>(ck + re5::addr::kCockpitRingsOn, 0), ReadOr<std::int32_t>(ck + 0x230, -9),
                    ReadOr<std::uint8_t>(ck + 0x344, 0));
        }
    } else if (command.rfind("uilab", 0) == 0) {
        LabCommand(command.size() > 6 ? command.substr(6) : std::string());
    } else if (command.rfind("msgset ", 0) == 0) {
        // "msgset <id> [text]": a mes_system message's text for a test (no text: the game's).
        std::istringstream words(command.substr(7));
        int id = -1;
        words >> id;
        std::string text;
        std::getline(words, text);
        if (!text.empty() && text[0] == ' ') text.erase(0, 1);
        nativemenu::SetMessageText(id, text);
    } else if (command.rfind("msgfind ", 0) == 0) {
        nativemenu::LogMessagesWith(command.substr(8));
    } else if (command.rfind("texfrom ", 0) == 0) {
        // "texfrom <hex object>": every texture within reach of an object (its path).
        hudnames::ProbeFrom(static_cast<std::uintptr_t>(std::strtoul(command.c_str() + 8, nullptr, 16)));
    } else if (command == "hudnames") {
        // The HUD names' texture: the next search logs every texture it meets.
        hudnames::Probe();
    } else if (command == "coopprobe") {
        // One line of the co-op state (M10 fall tests): phase, flags, camera, both players.
        LogCoopState("probe");
    } else if (command.rfind("seathp ", 0) == 0) {
        // "seathp <seat> <hp>": a co-op player's health (M10 tests: a player down).
        int seat = 0, hp = 0;
        std::sscanf(command.c_str() + 7, "%d %d", &seat, &hp);
        const auto unit = engine::HumanPlayerInSlot(seat);
        RM_LOGW("dev seathp %d %d: %s", seat, hp, unit && engine::WriteHp(unit, hp) ? "ok" : "no such player");
    } else if (command == "organize" && run.phase() == rm::Phase::Shop) {
        // "organize": the SHOP's ORGANIZE INVENTORY row for the player whose turn it is (M10 tests):
        // the game's screen in solo, the mod's grid screen in co-op.
        g->itemBoxSeat = UiSeat(run);
        StashGunsSeen();
        matchui::Close();
        if (run.SeatCount() < 2) {
            g->itemBoxRequested = true;
        } else {
            g->organizePick = -1;
            g->organizeUiRequested = true;  // opened after the tick: the screen builds under the mutex itself
        }
        RM_LOGW("dev organize: player %d's grid", g->itemBoxSeat + 1);
    } else if (command.rfind("mortal ", 0) == 0) {
        int seat = 0;
        char what[8] = {};
        std::sscanf(command.c_str() + 7, "%d %7s", &seat, what);
        if (seat >= 0 && seat < 8) {
            if (std::string(what) == "on") g_devMortalSeats |= 1u << seat; else g_devMortalSeats &= ~(1u << seat);
        }
        RM_LOGW("dev mortal %d %s (mask %X)", seat, what, g_devMortalSeats);
    } else if (command.rfind("coop ", 0) == 0) {
        // "coop on [skin]" / "coop off": PLAYERS 2 (player 2's skin) or 1, as the Play menu sets them.
        std::istringstream words(command.substr(5));
        std::string what, skin;
        words >> what >> skin;
        g->coopPlayers = what == "on" ? 2 : 1;
        if (!skin.empty()) g->p2Skin = skin;
        RM_LOGW("dev coop: players %d, player 2 skin '%s'", g->coopPlayers, g->p2Skin.c_str());
    } else if (command == "saveguard on" || command == "saveguard off") {
        g_devSaveGuard = command == "saveguard on";
        RM_LOGW("dev %s", command.c_str());
    } else if (command.rfind("screenwatch ", 0) == 0) {
        g_screenWatch = command.substr(12) == "on";
        g_screenWatchLast.clear();
        RM_LOGW("dev screenwatch %s", g_screenWatch ? "on" : "off");
    } else if (command.rfind("areacams ", 0) == 0) {
        // "areacams auto|game|off": the camera zones of campaign areas (auto: off while a run
        // plays one; game: the game's own; off: always off).
        const std::string mode = command.substr(9);
        areacams::SetMode(mode == "game" ? areacams::Mode::Game : mode == "off" ? areacams::Mode::Off : areacams::Mode::Auto);
        RM_LOGW("dev areacams %s (now %s)", areacams::ModeName(areacams::GetMode()), areacams::Off() ? "off" : "the game's own");
    } else if (command.rfind("warp ", 0) == 0) {
        // "warp x y z": writes the local player's position (does a start position stick?).
        float pos[3] = {};
        const int n = std::sscanf(command.c_str() + 5, "%f %f %f", &pos[0], &pos[1], &pos[2]);
        const int written = n == 3 ? engine::WarpUnit(engine::LocalPlayer(), pos) : 0;
        RM_LOGW("dev warp %.0f %.0f %.0f -> %d copies written", pos[0], pos[1], pos[2], written);
    } else if (command == "plactions") {
        // Research (M8, E19): every pointer in the local player object (0x4000 bytes) to an
        // object whose class is a player action (cPlAction...), to find the current action.
        const auto local = engine::LocalPlayer();
        int found = 0;
        for (std::size_t off = 0; local && off < 0x4000; off += 4) {
            const auto p = ReadOr<std::uintptr_t>(local + off, 0);
            if (p < 0x00400000 || p > 0x7FFF0000 || (p & 3)) continue;
            const std::string name = engine::ClassName(p);
            if (name.rfind("cPl", 0) != 0 && name.rfind("cWp", 0) != 0) continue;
            RM_LOGW("dev plactions +%04zX -> %08X %s", off, static_cast<unsigned>(p), name.c_str());
            if (++found >= 64) break;
        }
        RM_LOGW("dev plactions: %d pointers", found);
    } else if (command == "where") {
        // The player's position and every other copy of it in the player object (the movement
        // code keeps its own: a warp must write them all).
        const auto local = engine::LocalPlayer();
        const float x = ReadOr<float>(local + re5::off::kUnitPosition, 0.0f);
        const float y = ReadOr<float>(local + re5::off::kUnitPosition + 4, 0.0f);
        const float z = ReadOr<float>(local + re5::off::kUnitPosition + 8, 0.0f);
        std::string copies;
        for (std::size_t off = 0; local && off < 0x4000; off += 4) {
            const float cx = ReadOr<float>(local + off, 0.0f), cy = ReadOr<float>(local + off + 4, 0.0f), cz = ReadOr<float>(local + off + 8, 0.0f);
            if (std::fabs(cx - x) < 1.0f && std::fabs(cy - y) < 1.0f && std::fabs(cz - z) < 1.0f) {
                char buf[16];
                std::snprintf(buf, sizeof(buf), " +%zX", off);
                copies += buf;
            }
        }
        RM_LOGW("dev where: player at %.1f %.1f %.1f; copies at%s", x, y, z, copies.c_str());
    } else if (command.rfind("uipreload ", 0) == 0) {
        // "uipreload ShopResource ...": screen archives (loader list 1) for the following loads.
        resources::Extras extras;
        std::istringstream in(command.substr(10));
        for (std::string word; in >> word;) extras.uiArchives.push_back(word);
        RM_LOGW("dev uipreload: %zu screen archives for the next loads", extras.uiArchives.size());
        resources::SetDevExtras(std::move(extras));
    } else if (command.rfind("itembox", 0) == 0) {
        // "itembox [poke <hex offset> <decimal value> ...]": opens the screen; pokes go into the
        // save data after its copy is taken (undone on close).
        std::vector<std::pair<std::size_t, std::uint32_t>> pokes;
        std::istringstream in(command.substr(7));
        std::string word, offset, value;
        bool withRun = false;
        while (in >> word) {
            if (word == "poke" && in >> offset >> value) {
                pokes.emplace_back(std::strtoul(offset.c_str(), nullptr, 16), static_cast<std::uint32_t>(std::strtoul(value.c_str(), nullptr, 10)));
            } else if (word == "run") {
                withRun = true;  // "itembox run": the run's inventory and supplies in the screen
            }
        }
        OpenItemBox(pokes, withRun);
    } else if (command.rfind("savedump", 0) == 0) {
        // "savedump [hex bytes]": the game's save data ([kSaveData], plain in memory; the file is
        // obfuscated) to <data>\savedump.bin, for offline study (M7.1: what the item box shows).
        const auto base = ReadOr<std::uintptr_t>(re5::addr::kSaveData, 0);
        std::size_t size = command.size() > 9 ? std::strtoul(command.c_str() + 9, nullptr, 16) : 0x30000;
        size = std::min<std::size_t>(size, 0x100000);
        std::vector<char> buffer(size);
        std::size_t copied = 0;
        while (base && copied < size && SafeCopy(buffer.data() + copied, base + copied, std::min<std::size_t>(0x1000, size - copied))) {
            copied += std::min<std::size_t>(0x1000, size - copied);
        }
        std::ofstream out(g->paths.dataDir / L"savedump.bin", std::ios::binary);
        out.write(buffer.data(), static_cast<std::streamsize>(copied));
        RM_LOGW("dev savedump: %zu bytes from %08X (slot %d)", copied, static_cast<unsigned>(base),
                base ? ReadOr<std::int32_t>(base + re5::off::kSaveSlot, -1) : -1);
    } else if (command.rfind("enemyhp ", 0) == 0) {
        // "enemyhp <n>": every live enemy's health down to n (a boss finished by gunfire in tests).
        const int hp = std::atoi(command.c_str() + 8);
        int changed = 0;
        for (const auto& e : engine::ReadEnemyStates()) {
            if (e.hp > 0 && hp > 0 && engine::WriteHp(e.object, hp)) ++changed;
        }
        RM_LOGW("dev enemyhp %d: %d enemies", hp, changed);
    } else if (command == "enemies") {
        const auto states = engine::ReadEnemyStates();
        int alive = 0;
        for (const auto& e : states) alive += e.hp > 0 ? 1 : 0;
        RM_LOGW("dev enemies: %zu listed, %d alive, %d native spawns refused", states.size(), alive, director::TakeBlockedAttempts());
        for (const auto& e : states) {
            if (e.hp <= 0) continue;
            RM_LOGW("  %08X %s hp %d/%d at %.0f %.0f %.0f", static_cast<unsigned>(e.object), engine::ClassName(e.object).c_str(), e.hp, e.max,
                    ReadOr<float>(e.object + re5::off::kUnitPosition, 0.0f), ReadOr<float>(e.object + re5::off::kUnitPosition + 4, 0.0f),
                    ReadOr<float>(e.object + re5::off::kUnitPosition + 8, 0.0f));
        }
    } else if (command.rfind("watch ", 0) == 0) {
        // "watch <class>|off": that enemy's action and health on every change.
        g_watch = {};
        if (command.substr(6) != "off") g_watch.cls = command.substr(6);
        RM_LOGW("dev watch %s", g_watch.cls.empty() ? "off" : g_watch.cls.c_str());
    } else if (command.rfind("openlog ", 0) == 0) {
        // "openlog on|off": every .arc the game opens, logged (a mod's files: when they load).
        fileredirect::SetLogOpens(command.substr(8) == "on");
        RM_LOGW("dev openlog %s", command.substr(8).c_str());
    } else if (command == "redirect clear") {
        fileredirect::SetRedirects({});
        g_devRedirects = false;
        g_modRedirectSkin = "-";
        RM_LOGW("dev redirect: none (mod skins set them again)");
    } else if (command.rfind("redirect ", 0) == 0) {
        // "redirect <path tail> <file>": the game's opens of a path ending in the tail read the file
        // instead ("redirect Image\Archive\uPl05ExcellaNormal.arc G:\mods\x.arc"; the file's path
        // may hold spaces, the tail may not).
        const std::string rest = command.substr(9);
        const auto space = rest.find(' ');
        auto redirects = fileredirect::Redirects();
        if (space != std::string::npos) {
            const std::string tail = rest.substr(0, space), target = rest.substr(space + 1);
            const std::filesystem::path targetPath(target);
            const bool exists = std::filesystem::is_regular_file(targetPath);
            redirects.push_back({std::wstring(tail.begin(), tail.end()), targetPath.wstring()});
            fileredirect::SetRedirects(redirects);
            g_devRedirects = true;  // mod skins leave them alone until "redirect clear"
            RM_LOGW("dev redirect %s -> %s%s (%zu in all)", tail.c_str(), target.c_str(), exists ? "" : " (NO SUCH FILE)", redirects.size());
        }
    } else if (command.rfind("wpwatch ", 0) == 0) {
        g_wpWatch = command.substr(8) == "on";
        g_wpWatchLast.clear();
        RM_LOGW("dev wpwatch %s", g_wpWatch ? "on" : "off");
    } else if (command.rfind("watchplayer ", 0) == 0) {
        g_watchPlayer = command.substr(12) == "on";
        g_watchPlayerAction.clear();
        RM_LOGW("dev watchplayer %s", g_watchPlayer ? "on" : "off");
    } else if (command.rfind("actions ", 0) == 0) {
        // "actions <class>": the action table of the first enemy of that class.
        const std::uintptr_t unit = FirstEnemyOf(command.substr(8));
        const auto names = engine::ActionNames(unit);
        RM_LOGW("dev actions %s %08X: %zu, now %d", command.substr(8).c_str(), static_cast<unsigned>(unit), names.size(),
                engine::CurrentActionId(unit));
        std::string line;
        for (std::size_t id = 0; id < names.size(); ++id) {
            if (names[id].empty()) continue;
            line += (line.empty() ? "" : ", ") + std::to_string(id) + " " + names[id];
            if (line.size() > 160) {
                RM_LOGW("  %s", line.c_str());
                line.clear();
            }
        }
        if (!line.empty()) RM_LOGW("  %s", line.c_str());
    } else if (command.rfind("bring ", 0) == 0) {
        // "bring <class> <distance> [side] [pin seconds] [away]": the first enemy of the class moved
        // that far straight ahead of the player as he faces now (aiming turns him to the camera),
        // `side` units to his right (negative: left): the aiming camera looks past his shoulder,
        // beside his facing. "away": while pinned it faces the way the player does (its back to him).
        std::istringstream args(command.substr(6));
        std::string cls, away;
        float distance = 500.0f, side = 0.0f, pin = 0.0f;
        args >> cls >> distance >> side >> pin >> away;
        const std::uintptr_t unit = FirstEnemyOf(cls);
        const auto player = engine::LocalPlayer();
        if (unit && player) {
            const float qx = ReadOr<float>(player + re5::off::kUnitRotation, 0.0f), qy = ReadOr<float>(player + re5::off::kUnitRotation + 4, 0.0f);
            const float qz = ReadOr<float>(player + re5::off::kUnitRotation + 8, 0.0f), qw = ReadOr<float>(player + re5::off::kUnitRotation + 12, 0.0f);
            float fx = 2.0f * (qx * qz + qw * qy), fz = 1.0f - 2.0f * (qx * qx + qy * qy);
            const float len = std::sqrt(fx * fx + fz * fz);
            if (len > 0.01f) {
                fx /= len;
                fz /= len;
            }
            // Right of the facing (fx, fz) on the ground plane: (-fz, fx) in this game's frame (a
            // guess the hit sweep tells: negative sides are the other way).
            const float rx = -fz, rz = fx;
            const float dest[3] = {ReadOr<float>(player + re5::off::kUnitPosition, 0.0f) + fx * distance + rx * side,
                                   ReadOr<float>(player + re5::off::kUnitPosition + 4, 0.0f),
                                   ReadOr<float>(player + re5::off::kUnitPosition + 8, 0.0f) + fz * distance + rz * side};
            const int copies = engine::WarpUnit(unit, dest);
            g_pin = {};
            if (pin > 0.0f) {
                g_pin.unit = unit;
                for (int k = 0; k < 3; ++k) g_pin.dest[k] = dest[k];
                g_pin.until = now + pin;
                g_pin.turn = away == "away";
                g_pin.yaw = std::atan2(fx, fz);
                if (g_pin.turn) engine::TurnTo(unit, g_pin.yaw, 0);
            }
            RM_LOGW("dev bring %s %.0f side %.0f: to %.0f %.0f %.0f (%d copies)%s", cls.c_str(), distance, side, dest[0], dest[1],
                    dest[2], copies, pin > 0.0f ? ", pinned" : "");
        } else {
            RM_LOGW("dev bring %s: no such enemy or no player", cls.c_str());
        }
    } else if (command.rfind("target ", 0) == 0) {
        // "target <class>": the first enemy of the class gets the player as its target (a boss
        // spawned outside its scenario may have none and stand still: the Uroboros did).
        const std::uintptr_t unit = FirstEnemyOf(command.substr(7));
        const auto local = engine::LocalPlayer();
        const auto before = unit ? ReadOr<std::uintptr_t>(unit + re5::off::kEnemyTarget, 0) : 0;
        const bool set = unit && local && SafeStore<std::uintptr_t>(unit + re5::off::kEnemyTarget, local);
        RM_LOGW("dev target %s %08X: was %08X, %s", command.substr(7).c_str(), static_cast<unsigned>(unit),
                static_cast<unsigned>(before), set ? "the player now" : "not set");
    } else if (command.rfind("act ", 0) == 0) {
        // "act <class> <id>": starts that action of the first enemy of the class (StartAction's checks).
        const auto space = command.find(' ', 4);
        const std::string cls = command.substr(4, space == std::string::npos ? std::string::npos : space - 4);
        const int id = space == std::string::npos ? -1 : std::atoi(command.c_str() + space + 1);
        const std::uintptr_t unit = FirstEnemyOf(cls);
        const auto names = engine::ActionNames(unit);
        const std::string name = id >= 0 && id < static_cast<int>(names.size()) ? names[static_cast<std::size_t>(id)] : std::string();
        const bool started = !name.empty() && engine::StartAction(unit, id, name.c_str(), true);
        RM_LOGW("dev act %s %d (%s): %s", cls.c_str(), id, name.c_str(), started ? "started" : "refused");
    } else if (command.rfind("level ", 0) == 0 && run.HasActiveRun()) {
        // "level <base|held> <n>": the run's gun of that base at level n (1 to the economy's maximum).
        std::istringstream words(command.substr(6));
        std::string base;
        int level = 0;
        words >> base >> level;
        if (base == "held") base = EquippedWeaponBaseId().value_or(std::string());
        const rm::Status st = run.DevSetWeaponLevel(base, level);
        RM_LOGW("dev level: %s at %d: %s", base.c_str(), level, st.ok() ? "done" : st.message.c_str());
        if (st.ok()) g->toasts.Push(base + " level " + std::to_string(level));
    } else if (command.rfind("gun ", 0) == 0 && run.HasActiveRun()) {
        // "gun <base|held> <rarity> [elements|-] [effects|-]": the run's gun of that base becomes
        // this one (comma lists of element names and unique affix ids; no regular bonuses).
        std::istringstream words(command.substr(4));
        std::string base, rarity, elements, effects;
        words >> base >> rarity >> elements >> effects;
        if (base == "held") base = EquippedWeaponBaseId().value_or(std::string());
        rm::WeaponInstance w = rm::MakeStartingWeapon(base, std::string());
        w.rarity = rm::ParseRarity(rarity).value_or(rm::Rarity::Common);
        const auto split = [](const std::string& list) {
            std::vector<std::string> out;
            std::istringstream parts(list);
            for (std::string part; std::getline(parts, part, ',');) {
                if (!part.empty() && part != "-") out.push_back(part);
            }
            return out;
        };
        for (const std::string& e : split(elements)) {
            if (const auto el = rm::ParseElement(e)) w.elements.push_back(*el);
        }
        for (const std::string& id : split(effects)) {
            if (const rm::UniqueAffixDef* u = g->content->FindUnique(id)) {
                w.affixes.push_back(rm::Affix{u->kind, u->value, u->threshold, u->id});
            }
        }
        for (const auto& existing : run.state().weapons) {
            if (existing.base_id == base) w.instance_id = existing.instance_id;
        }
        const rm::Status s = run.DevGrantWeapon(w);
        RM_LOGW("dev gun %s %s: %zu elements, %zu effects: %s", base.c_str(), rm::RarityName(w.rarity).data(), w.elements.size(),
                w.affixes.size(), s.ok() ? "held" : s.message.c_str());
    } else if (command.rfind("fx ", 0) == 0 || command == "gallery") {
        // "fx <path>": that effect list on the nearest enemy (if it is in memory); "gallery": the
        // effect gallery on or off (settings effect_gallery).
        if (command == "gallery") {
            g->settings.effectGallery = !g->settings.effectGallery;
            RM_LOGW("dev gallery: %s", g->settings.effectGallery ? "on" : "off");
        } else {
            const std::string path = command.substr(3);
            const auto player = engine::LocalPlayer();
            float p[3] = {};
            if (player) UnitPosition(player, p);
            const auto nearby = player ? EnemiesNear(p, 2000.0f, 0) : std::vector<std::pair<std::uintptr_t, float>>{};
            const bool played = !nearby.empty() && engine::PlayEffect(path.c_str(), nearby.front().first);
            RM_LOGW("dev fx %s: %s", path.c_str(), nearby.empty() ? "no enemy within 20 m" : played ? "played" : "not in memory");
        }
    } else if (command.rfind("effect ", 0) == 0) {
        // "effect <path> [load]": is that effect list cached (and with `load`, load it from its
        // file now; the reference is kept for the session).
        std::istringstream words(command.substr(7));
        std::string path, mode;
        words >> path >> mode;
        const bool cached = [&] {
            const std::uintptr_t r = engine::EffectList(path.c_str(), false);
            if (r) engine::ReleaseResource(r);
            return r != 0;
        }();
        const std::uintptr_t loaded = !cached && mode == "load" ? engine::EffectList(path.c_str(), true) : 0;
        RM_LOGW("dev effect %s: %s%s", path.c_str(), cached ? "cached" : "not cached",
                mode == "load" && !cached ? (loaded ? ", loaded now" : ", NOT loaded") : "");
    } else if (command.rfind("refine", 0) == 0 && run.HasActiveRun()) {
        // "refine [base]": that gun (else the one in hand) one tier up, as a reward would.
        std::string base = command.size() > 7 ? command.substr(7) : EquippedWeaponBaseId().value_or(std::string());
        const rm::Status s = run.DevRefineWeapon(base.empty() ? std::nullopt : std::optional<std::string>(base));
        std::string after;
        for (const auto& w : run.state().weapons) {
            if (w.base_id == base) after = std::string(rm::RarityName(w.rarity)) + ", " + std::to_string(w.elements.size()) + " elements";
        }
        RM_LOGW("dev refine %s: %s; now %s", base.c_str(), s.ok() ? "done" : s.message.c_str(), after.c_str());
    } else if (command.rfind("mag ", 0) == 0) {
        // "mag <n>": the rounds in the gun in hand (Last Word's last round).
        const std::uintptr_t slot = EquippedGunSlot();
        const int n = std::atoi(command.c_str() + 4);
        RM_LOGW("dev mag %d: %s", n, slot && SafeStore<std::int32_t>(slot + re5::off::kSlotCount, n) ? "set" : "no gun in hand");
    } else if (command.rfind("outgoing ", 0) == 0) {
        // "outgoing <x>": every player hit's damage times x (developer; adapter.json dev.outgoing_multiplier).
        g->settings.devOutgoingMultiplier = static_cast<float>(std::atof(command.c_str() + 9));
        RM_LOGW("dev outgoing x%.2f", g->settings.devOutgoingMultiplier);
    } else if (command.rfind("grabs ", 0) == 0) {
        // "grabs break|game": every Majini grab broken at once (as Iron Grip), or left to the game.
        g->devBreakGrabs = command.substr(6) == "break";
        RM_LOGW("dev grabs %s", g->devBreakGrabs ? "broken" : "left to the game");
    } else if (command == "bossdown") {
        // "bossdown": the arena's boss goes down as if its health were gone (its next phase).
        const bool down = BossGoesDown(g->boss.unit, now);
        RM_LOGW("dev bossdown: %s", down ? "down for its next phase" : "no boss, or no phase left");
    } else if (command == "abandon" && run.HasActiveRun()) {
        // Ends the run as the overlay's "Abandon run" does; the match goes on as plain Mercenaries.
        Report(run.AbandonRun(now), "dev abandon run");
    } else if (command == "killall") {
        // Real deaths (not the run's synthetic "kill <n>"): forces the game to refill its waves.
        int killed = 0;
        for (const auto& e : engine::ReadEnemyStates()) killed += e.hp > 0 && director::Kill(e.object) ? 1 : 0;
        RM_LOGW("dev killall: %d enemies killed", killed);
    } else if (command == "watchers") {
        // The rescue's sight test (AnyoneMaySee): each camera, then each director enemy, its
        // distance to the nearest standing player and whether a player may see it.
        const Watchers w = ReadWatchers();
        for (const auto& v : w.views) {
            RM_LOGW("dev watchers: view %d eye %.0f %.0f %.0f target %.0f %.0f %.0f fov %.1f aspect %.2f", v.viewport, v.eye[0], v.eye[1],
                    v.eye[2], v.target[0], v.target[1], v.target[2], v.fov, v.aspect);
        }
        for (const auto& [unit, id] : g->directorUnits) {
            const auto hp = engine::ReadHp(unit);
            if (!hp || hp->hp <= 0) continue;
            float pos[3];
            for (int k = 0; k < 3; ++k) pos[k] = ReadOr<float>(unit + re5::off::kUnitPosition + k * 4, 0.0f);
            const float body[3] = {pos[0], pos[1] + kBodyHeight, pos[2]};
            bool inView = false;
            for (const auto& v : w.views) inView = inView || InCameraView(v, body);
            RM_LOGW("dev watchers: %s %s %.1f m from the nearest player, %s, %s", id.c_str(), engine::ClassName(unit).c_str(),
                    w.players.empty() ? -1.0f : NearestWatcher(w, pos).second / 100.0f, inView ? "in a camera's view" : "out of view",
                    AnyoneMaySee(w, pos) ? "SEEN" : "unseen");
        }
    } else if (command.rfind("facept ", 0) == 0) {
        // "facept <x> <z>": the local player turns to a world point (a ladder, a door).
        float tx = 0.0f, tz = 0.0f;
        const auto local = engine::LocalPlayer();
        if (local && std::sscanf(command.c_str() + 7, "%f %f", &tx, &tz) == 2) {
            const float yaw = std::atan2(tx - ReadOr<float>(local + re5::off::kUnitPosition, 0.0f),
                                         tz - ReadOr<float>(local + re5::off::kUnitPosition + 8, 0.0f));
            const float q[4] = {0.0f, std::sin(yaw * 0.5f), 0.0f, std::cos(yaw * 0.5f)};
            for (int i = 0; i < 4; ++i) SafeStore<float>(local + re5::off::kUnitRotation + i * 4, q[i]);
            RM_LOGW("dev facept %.0f %.0f: %.0f degrees", tx, tz, yaw * 57.29578f);
        }
    } else if (command.rfind("face ", 0) == 0) {
        // "face <class>": the local player turns to the first live enemy of the class (screenshots:
        // aiming then puts the camera over the player's shoulder on it).
        const std::string cls = command.substr(5);
        const auto local = engine::LocalPlayer();
        bool done = false;
        for (const auto& e : engine::ReadEnemyStates()) {
            if (done || e.hp <= 0 || !local || engine::ClassName(e.object) != cls) continue;
            const float dx = ReadOr<float>(e.object + re5::off::kUnitPosition, 0.0f) - ReadOr<float>(local + re5::off::kUnitPosition, 0.0f);
            const float dz = ReadOr<float>(e.object + re5::off::kUnitPosition + 8, 0.0f) - ReadOr<float>(local + re5::off::kUnitPosition + 8, 0.0f);
            const float yaw = std::atan2(dx, dz);  // forward = (sin, cos), as the spawn code reads it
            const float q[4] = {0.0f, std::sin(yaw * 0.5f), 0.0f, std::cos(yaw * 0.5f)};
            for (int i = 0; i < 4; ++i) SafeStore<float>(local + re5::off::kUnitRotation + i * 4, q[i]);
            RM_LOGW("dev face %s: %.0f degrees, %.1f m away", cls.c_str(), yaw * 57.29578f, std::sqrt(dx * dx + dz * dz) / 100.0f);
            done = true;
        }
        if (!done) RM_LOGW("dev face %s: no such live enemy", cls.c_str());
    } else if (command.rfind("killclass ", 0) == 0) {
        // "killclass <class>": the first live enemy of that class, a real death (the game's own kill).
        const std::string cls = command.substr(10);
        const std::uintptr_t unit = FirstEnemyOf(cls);
        RM_LOGW("dev killclass %s: %s", cls.c_str(), unit && director::Kill(unit) ? "killed" : "none alive");
    } else if (command == "killone") {
        // One real death: the first live enemy (to bring an arena down to its last enemy).
        for (const auto& e : engine::ReadEnemyStates()) {
            if (e.hp > 0 && director::Kill(e.object)) {
                RM_LOGW("dev killone: %s killed, %d left", engine::ClassName(e.object).c_str(), run.RemainingEnemies() - 1);
                break;
            }
        }
    } else if (command.rfind("survey ", 0) == 0) {
        director::SetSurvey(command.substr(7) == "on");
        world::SetSurvey(command.substr(7) == "on");
        const auto work = engine::ReadGameWork();
        RM_LOGW("dev survey %s (stage %d)", command.substr(7).c_str(), work ? work->stage : -1);
    } else if (command.rfind("nativespawns ", 0) == 0) {
        // "nativespawns off|on": the game's own set spawns (Mercenaries waves, scripts).
        director::BlockNativeSpawns(command.substr(13) == "off");
        RM_LOGW("dev native spawns %s", director::NativeSpawnsBlocked() ? "blocked" : "allowed");
    } else if (command == "timeup") {
        RequestMercMatchEnd();
        RM_LOGW("dev timeup requested");
    } else if (command.rfind("merchud ", 0) == 0) {
        // "merchud on|off": the game's clock and score panels during a run.
        g->settings.mercHud = command.substr(8) == "on";
        RM_LOGW("dev merc hud %s", g->settings.mercHud ? "shown" : "hidden");
    } else if (command.rfind("preload ", 0) == 0) {
        // "preload uEm11 011A 70160 ...": class archives (with the enemies), item ids in hex
        // (with the player's items) and enemy weapon ids (category<<16 | id, with the enemies)
        // for every following Mercenaries load, on top of the run's; "preload clear".
        resources::Extras extras;
        std::istringstream in(command.substr(8));
        for (std::string word; in >> word;) {
            if (word == "clear") continue;
            const auto value = std::strtoul(word.c_str(), nullptr, 16);
            if (word.rfind("u", 0) == 0) extras.enemyClasses.push_back(word);
            else if (value > 0xFFFF) extras.enemyWeapons.push_back(static_cast<std::uint32_t>(value));
            else extras.playerItems.push_back(static_cast<std::uint16_t>(value));
        }
        RM_LOGW("dev preload: %zu classes, %zu enemy weapons, %zu player items for the next loads", extras.enemyClasses.size(),
                extras.enemyWeapons.size(), extras.playerItems.size());
        resources::SetDevExtras(std::move(extras));
    } else if (command.rfind("quiet ", 0) == 0) {
        // "quiet on|off": the director stops refilling and the game's own spawns stay off, so
        // after a killall the arena is empty (screenshots, weapon tests).
        g->devQuiet = command.substr(6) == "on";
        RM_LOGW("dev quiet %s", g->devQuiet ? "on" : "off");
    } else if (command == "loadlists") {
        resources::LogLists();
    } else if (command.rfind("archive ", 0) == 0) {
        const std::string name = command.substr(8);
        RM_LOGW("dev archive %s: %s", name.c_str(), resources::ArchiveLoaded(name) ? "loaded" : "not loaded");
    } else if (command.rfind("merckills ", 0) == 0) {
        // "merckills N": sets the game's Mercenaries kill counter (its cap ends a match).
        const auto work = ReadOr<std::uintptr_t>(ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0) + re5::off::kGameWork, 0);
        const int kills = std::atoi(command.c_str() + 10);
        if (work) SafeStore(work + re5::off::kMercKills, static_cast<std::int32_t>(kills));
        RM_LOGW("dev mercenaries kill counter set to %d", kills);
    } else if (command == "die" && run.phase() == rm::Phase::ArenaActive) {
        Report(run.OnPlayerDied(now), "dev die");
    } else if (command == "itemnames") {
        // Names of the item records (categories 1..3) from the mes_item message file, to map ids.
        const auto sMessage = ReadOr<std::uintptr_t>(re5::addr::kSMessageInstance, 0);
        std::uintptr_t table = 0;
        int count = 0;
        for (std::size_t off = 0; sMessage && off < 0x12000 && !table; off += 4) {
            const auto r = ReadOr<std::uintptr_t>(sMessage + off, 0);
            if (!r || ReadOr<std::uint32_t>(r + re5::off::kRMessageTypeCrc, 0) != 0x10C460E6u) continue;
            const std::string path = ReadCString(r + re5::off::kRMessagePath, 64);
            RM_LOGW("dev itemnames: message slot +%zX = %s", off, path.c_str());
            if (path.find("mes_item") == std::string::npos) continue;
            const auto data = ReadOr<std::uintptr_t>(r + re5::off::kRMessageData, 0);
            table = ReadOr<std::uintptr_t>(r + re5::off::kRMessageTable, 0);
            count = data ? ReadOr<std::uint16_t>(data + re5::off::kMsg2Count, 0) : 0;
        }
        if (!table) {
            RM_LOGW("dev itemnames: mes_item not loaded");
        } else {
            const auto glyph = [](std::uint16_t code) -> char {
                if (code >= 0x38 && code < 0x38 + 52 && (code % 2 == 0)) return static_cast<char>('A' + (code - 0x38) / 2);
                if (code >= 0x6C && code < 0x6C + 52 && (code % 2 == 0)) return static_cast<char>('a' + (code - 0x6C) / 2);
                if (code <= 18 && code % 2 == 0) return static_cast<char>('0' + code / 2);
                if (code == 0x1C) return ' ';
                if (code == 0x24) return ',';
                if (code == 0x26) return '.';
                if (code == 0x2E) return '-';
                return '?';
            };
            for (int cat = 1; cat <= 3; ++cat) {
                const auto base = ReadOr<std::uintptr_t>(re5::addr::kItemTableRoot + cat * 4, 0);
                for (int idx = 0; base && idx < 0x40; ++idx) {
                    const int msg = ReadOr<std::int32_t>(base + idx * 0x48 + 0x40, 0);
                    if (msg <= 0 || msg >= count) continue;
                    const auto entry = ReadOr<std::uintptr_t>(table + msg * 4, 0);
                    std::string name;
                    for (int k = 0; entry && k < 48; ++k) {
                        const auto code = ReadOr<std::uint16_t>(entry + k * 4, 0);
                        const auto width = ReadOr<std::uint16_t>(entry + k * 4 + 2, 0);
                        if (code == 0 && width == 0x0401) break;
                        if (code == 0 && width == 0x0403) { name += ' '; continue; }
                        name += glyph(code);
                    }
                    RM_LOGW("dev itemnames: %04X msg %d = %s", (cat << 8) | idx, msg, name.c_str());
                }
            }
        }
    } else if (command.rfind("sethp ", 0) == 0) {
        // "sethp <hp>": writes the local player's health (to test heals and the carry-over).
        const auto local = engine::LocalPlayer();
        const int hp = std::atoi(command.c_str() + 6);
        const bool ok = local && hp > 0 && engine::WriteHp(local, hp);
        RM_LOGW("dev sethp %d -> %s", hp, ok ? "ok" : "failed");
    } else if (command.rfind("fadein", 0) == 0) {
        // "fadein [frames]": the game's fader back to the scene.
        const int frames = std::max(1, std::atoi(command.c_str() + 6));
        const auto fader = ReadOr<std::uintptr_t>(re5::addr::kFadeInstance, 0);
        const auto vtable = fader ? ReadOr<std::uintptr_t>(fader, 0) : 0;
        const auto fn = vtable ? ReadOr<std::uintptr_t>(vtable + re5::off::kFadeVtableIn, 0) : 0;
        if (fn >= re5::kImageBase) {
            using FadeFn = void(__thiscall*)(std::uintptr_t self, float alpha, int frames);
            reinterpret_cast<FadeFn>(fn)(fader, 1.0f, frames);
        }
        RM_LOGW("dev fadein %d frames -> %s", frames, fn >= re5::kImageBase ? "called" : "no fader");
    } else if (command == "quitmatch") {
        // "quitmatch": the game's own request to leave a running match for the menus (app
        // request 0x10000: main state 2 turns it into its exit state 0xC), as a quit from the
        // pause menu leaves it (test of a run's suspend, scripts/test_resume.sh).
        const auto app = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
        if (!app || !engine::Caps().appRequest) {
            RM_LOGW("dev quitmatch: no application object or its request function");
        } else {
            using RequestFn = void(__thiscall*)(std::uintptr_t app, unsigned flags);
            reinterpret_cast<RequestFn>(re5::addr::kFnAppRequest)(app, 0x10000);
            RM_LOGW("dev quitmatch: the match is asked to leave for the menus");
        }
    } else if (command == "gomenu") {
        // "gomenu": leave the match for the Mercenaries menu scene the way the results
        // screen does (FUN_00794F30 on the game-flow object); the title-flow script then
        // runs again, and an armed autopilot answers it with the next stage.
        const auto flow = ReadOr<std::uintptr_t>(re5::addr::kGameFlow, 0);
        if (flow) {
            using ToMenuFn = void(__fastcall*)(std::uintptr_t self, void*);
            reinterpret_cast<ToMenuFn>(re5::addr::kFnFlowToMercMenu)(flow, nullptr);
            RM_LOGW("dev gomenu: flow %08X +1304 %08X +131C %02X", static_cast<unsigned>(flow),
                    ReadOr<std::uint32_t>(flow + 0x1304, 0), ReadOr<std::uint8_t>(flow + 0x131C, 0));
        } else {
            RM_LOGW("dev gomenu: no game-flow object");
        }
    } else if (command == "rogue") {
        // Opens the mod menu by itself as soon as the Play menu waits for input, so test scripts
        // never press keys on the Play menu's own rows (a stray Enter on row 0 starts the campaign,
        // and leaving it saves the game).
        nativemenu::OpenOnPlayMenu(nativemenu::ScreenId::Main);
        RM_LOGW("dev rogue: the mod menu opens at the next Play menu");
    } else if (command == "rogue skins" || command == "rogue characters") {
        // "rogue skins|characters": the mod menu opens on that screen at the next Play menu (the
        // selected character's skins: dev select first).
        nativemenu::OpenOnPlayMenu(command == "rogue skins" ? nativemenu::ScreenId::Skins : nativemenu::ScreenId::Characters);
        RM_LOGW("dev %s: opens at the next Play menu", command.c_str());
    } else if (command.rfind("select ", 0) == 0 && !run.HasActiveRun()) {
        // "select <skin id>": the character and skin the next START RUN plays, as the CHARACTERS
        // and SKINS screens choose them.
        const std::string skinId = command.substr(7);
        const auto characters = run.Characters();
        bool found = false;
        for (std::size_t i = 0; i < characters.size() && !found; ++i) {
            for (const auto& s : characters[i].skins) {
                if (s.id != skinId) continue;
                g->selectedCharacter = static_cast<int>(i);
                g->selectedSkin = s.id;
                found = true;
                break;
            }
        }
        RM_LOGW("dev select %s -> %s", skinId.c_str(), found ? "ok" : "unknown skin");
    } else if (command.rfind("arm ", 0) == 0) {
        // "arm <stage> <costume slot>": the next START RUN uses this plan.
        std::istringstream words(command.substr(4));
        autopilot::Plan plan;
        words >> plan.stage >> plan.costume;
        autopilot::Arm(plan);
        g->currentStage = plan.stage;  // the director's map follows the armed stage
    } else if (command == "dumpinv") {
        // The local player's inventory slots (item id, count, max).
        const auto player = engine::LocalPlayer();
        const auto inv = player ? player + re5::off::kPlayerInventory : 0;
        for (int i = 0; inv && i < re5::off::kInventorySlots; ++i) {
            const auto slot = inv + re5::off::kInventoryFirstSlot + i * re5::off::kInventorySlotSize;
            if (ReadOr<std::uint8_t>(slot + re5::off::kSlotValid, 0) != 1) continue;
            std::uint32_t raw[12]{};
            for (int k = 0; k < 12; ++k) SafeRead(slot + k * 4, raw[k]);
            RM_LOGW("dev inv slot %2d @%08X: item %04X count %d max %d | %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X",
                    i, static_cast<unsigned>(slot), ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0),
                    ReadOr<std::int32_t>(slot + re5::off::kSlotCount, 0), ReadOr<std::int32_t>(slot + re5::off::kSlotMax, 0),
                    raw[0], raw[1], raw[2], raw[3], raw[4], raw[5], raw[6], raw[7], raw[8], raw[9], raw[10], raw[11]);
        }
        if (!inv) RM_LOGW("dev inv: no local player");
    } else if (command.rfind("give ", 0) == 0 || command.rfind("ammo ", 0) == 0) {
        // "give <hex item> <count>" tops up an existing stack through the game's
        // own inventory helper; "ammo <hex item> <count>" uses the ammo one.
        std::istringstream words(command.substr(5));
        std::string idText;
        int count = 1;
        words >> idText >> count;
        const auto item = static_cast<int>(std::strtoul(idText.c_str(), nullptr, 16));
        const auto player = engine::LocalPlayer();
        if (!engine::Caps().inventory || !player) {
            RM_LOGW("dev %s: inventory not available", command.c_str());
        } else {
            using InventoryFn = int(__thiscall*)(std::uintptr_t inventory, int item, int count);
            const auto fn = reinterpret_cast<InventoryFn>(command[0] == 'g' ? re5::addr::kFnInventoryAddToStacks
                                                                            : re5::addr::kFnInventoryAddAmmo);
            const int left = fn(player + re5::off::kPlayerInventory, item, count);
            RM_LOGW("dev %s item %04X x%d -> %d not placed", command[0] == 'g' ? "give" : "ammo", item, count, left);
        }
    } else if (command.rfind("equip ", 0) == 0) {
        // "equip <hex item>": the hands take that item's grid cell (the game's own change of weapon).
        const auto local = engine::LocalPlayer();
        const auto id = static_cast<std::uint32_t>(std::strtoul(command.c_str() + 6, nullptr, 16));
        const auto record = local ? FindRecord(local, id) : 0;
        const int cell = record ? ReadOr<std::int32_t>(record + kSlotCell, -1) : -1;
        const bool ok = cell >= 0 && cell < kGridCells && engine::Caps().equipCell &&
                        SafeStore<std::int32_t>(local + re5::off::kPlayerWeaponCell, cell) && CallEquipCell(local, cell);
        RM_LOGW("dev equip %04X: cell %d, %s", id, cell + 1, ok ? "in hand" : "not equipped");
    } else if (command.rfind("obtain ", 0) == 0) {
        // "obtain <hex item> [count]": as a shop purchase or a reward hands it over (GiveOrStash:
        // the grid, a gun in a grid cell, what does not fit to the run's storage).
        std::istringstream words(command.substr(7));
        std::string idText;
        int count = 1;
        words >> idText >> count;
        const auto item = static_cast<std::int64_t>(std::strtoul(idText.c_str(), nullptr, 16));
        RM_LOGW("dev obtain %04X x%d -> %d", static_cast<unsigned>(item), count, GiveOrStash("dev obtain", item, count));
    } else if (command.rfind("create ", 0) == 0) {
        // "create <hex item> <count> [position] [hex flags]": a new inventory slot through the
        // game's own creator, as PickUpItem calls it (flags 0xD = find a free slot).
        std::istringstream words(command.substr(7));
        std::string idText, flagsText;
        int count = 1;
        int position = 0;
        words >> idText >> count >> position >> flagsText;
        const int flags = flagsText.empty() ? 0xD : static_cast<int>(std::strtoul(flagsText.c_str(), nullptr, 16));
        const auto item = static_cast<int>(std::strtoul(idText.c_str(), nullptr, 16));
        const auto player = engine::LocalPlayer();
        if (!engine::Caps().inventory || !player) {
            RM_LOGW("dev create: inventory not available");
        } else {
            using CreateFn = std::uintptr_t(__thiscall*)(std::uintptr_t inventory, int item, int count, int a, int b,
                                                         int c, int flags, int a1, int a2, int a3, int a4, int a5,
                                                         int a6, int a7, int a8, int a9, std::uintptr_t player,
                                                         int position, int zero);
            const auto fn = reinterpret_cast<CreateFn>(re5::addr::kFnInventoryCreate);
            const auto slot = fn(player + re5::off::kPlayerInventory, item, count, -1, -1, -1, flags, 0, 0, 0, 0, 0,
                                 0, 0, 0, 0, player, position, 0);
            RM_LOGW("dev create item %04X x%d position %d flags %X -> slot %08X", item, count, position, flags,
                    static_cast<unsigned>(slot));
        }
    } else if (command.rfind("notify ", 0) == 0) {
        // "notify <hex item>": the game's own "item acquired" notice, for the acting player. Its call is
        // (player number, item) as the game's pickup makes it (re5_layout kFnGameNotifyItem); the item
        // in the player's place crashed split screen (2026-11-21).
        std::istringstream words(command.substr(7));
        std::string idText;
        words >> idText;
        const auto item = static_cast<int>(std::strtoul(idText.c_str(), nullptr, 16));
        const auto game = GameTask();
        const auto local = engine::LocalPlayer();
        if (!engine::Caps().inventory || !game || !local) {
            RM_LOGW("dev notify: game object, player or signatures not available");
        } else {
            const int player = ReadOr<std::uint8_t>(local + re5::off::kPlayerNumber, 0);
            using NotifyFn = void(__thiscall*)(std::uintptr_t game, int player, int item);
            reinterpret_cast<NotifyFn>(re5::addr::kFnGameNotifyItem)(game, player, item);
            RM_LOGW("dev notify item %04X for player %d", item, player + 1);
        }
    } else if (command.rfind("pokeb ", 0) == 0) {
        // "pokeb <hex addr> <hex byte>"
        std::istringstream words(command.substr(6));
        std::string addressText, valueText;
        words >> addressText >> valueText;
        const auto address = static_cast<std::uintptr_t>(std::strtoul(addressText.c_str(), nullptr, 16));
        const auto value = static_cast<std::uint8_t>(std::strtoul(valueText.c_str(), nullptr, 16));
        RM_LOGW("dev pokeb %08X = %02X (%s)", static_cast<unsigned>(address), value, SafeStore(address, value) ? "ok" : "failed");
    } else if (command == "menu_snapshot") {
        menuprobe::Snapshot();
    } else if (command == "menu_diff") {
        menuprobe::Diff();
    } else if (command == "menu_list") {
        RM_LOGW("live menu screens: %s", menuprobe::Describe().c_str());
    } else if (command.rfind("unlock ", 0) == 0 && !run.HasActiveRun()) {
        // "unlock perk <id>" / "unlock weapon <id>": the same purchase path as the Unlocks panel.
        std::istringstream words(command.substr(7));
        std::string kind, id;
        words >> kind >> id;
        const auto receipt = run.PurchaseUnlock(kind == "weapon" ? rm::UnlockKind::Weapon : rm::UnlockKind::Perk, id);
        RM_LOGW("dev command %s -> %s", command.c_str(), receipt.ok() ? "ok" : receipt.status().message.c_str());
    } else if (command.rfind("grant ", 0) == 0 && run.HasActiveRun()) {
        // "grant <perk id>": adds the perk to the active run (eligibility still applies).
        const rm::Status status = run.DevGrantPerk(command.substr(6));
        RM_LOGW("dev command %s -> %s", command.c_str(), status.ok() ? "ok" : status.message.c_str());
    } else if (command.rfind("kill ", 0) == 0 && run.phase() == rm::Phase::ArenaActive) {
        // "kill <n>": n synthetic player kills, to exercise kill-triggered perks without fighting.
        const int wanted = std::clamp(std::atoi(command.c_str() + 5), 1, 500);
        const int count = std::min(wanted, run.RemainingEnemies());
        for (int i = 0; i < count; ++i) {
            rm::KillEvent kill;
            kill.now = now;
            kill.by_player = true;
            kill.enemy_id = "devkill_" + std::to_string(i) + "_" + std::to_string(static_cast<long long>(now * 1000));
            run.OnEnemyKilled(kill);
        }
        RM_LOGW("dev command kill: %d synthetic kills (%d remain)", count, run.RemainingEnemies());
    } else {
        RM_LOGW("dev command '%s' ignored in phase %s", command.c_str(), std::string(rm::PhaseName(run.phase())).c_str());
    }
}

class RogueSink final : public HookSink {
public:
    float OutgoingMultiplier(const OutgoingHit& hit) override {
        return Guarded("OutgoingMultiplier", 1.0f, [&] { return Outgoing(hit); });
    }
    void EnemyHitDone(const EnemyHitResult& r) override {
        Guarded("EnemyHitDone", 0, [&] { EnemyHit(r); return 0; });
    }
    IncomingDecision Incoming(const IncomingHit& hit) override {
        return Guarded("Incoming", IncomingDecision{}, [&] { return IncomingImpl(hit); });
    }
    void PlayerHitDone(const PlayerHitResult& r) override {
        Guarded("PlayerHitDone", 0, [&] { PlayerHit(r); return 0; });
    }
    void GameTick() override {
        Guarded("GameTick", 0, [&] { Tick(); return 0; });
    }
    bool BlockGameInput() override { return overlay::IsFocused(); }
    bool HoldGameButtons() override { return g_holdButtons.load(std::memory_order_relaxed); }

private:
    float Outgoing(const OutgoingHit& hit) {
        if (hit.enemy != 0) {
            std::lock_guard lock(g->mutex);
            if (BossIsDown(hit.enemy)) return 0.0f;  // down for its next phase (MapBoss phases)
            if (hit.enemy == g->boss.unit) {
                bool launcher = false;
                if (hit.attackerIsLocal && !engine::InMeleeAction(hit.attacker)) {
                    SeatTurn turn(SeatTurn::OfUnit(hit.attacker));
                    const auto base = EquippedWeaponBaseId();
                    const rm::WeaponBaseDef* w = base ? g->content->FindWeapon(*base) : nullptr;
                    launcher = w != nullptr && w->category == rm::WeaponCategory::Launcher;
                }
                g_bossLastHit = {Now(), !hit.attackerIsLocal || launcher};
            }
        }
        if (!hit.attackerIsLocal) {  // grenades, bombs and barrels: a Mine Layer's bombs hit harder (MineHit), a pouch's grenades (GrenadeHit)
            std::lock_guard lock(g->mutex);
            return static_cast<float>(MineHit(hit) * GrenadeHit(hit));
        }
        std::lock_guard lock(g->mutex);
        SeatTurn turn(SeatTurn::OfUnit(hit.attacker));
        rm::HitContext ctx;
        ctx.now = Now();
        ctx.weapon_id = EquippedWeaponBaseId();
        ctx.is_melee = engine::InMeleeAction(hit.attacker);
        ctx.base_damage = hit.damage;
        ctx.target_hp = hit.targetHp;
        ctx.target_hp_max = hit.targetMaxHp;
        if (g->match.localMaxHp > 0) {
            ctx.player_hp = g->match.localHp;
            ctx.player_hp_max = g->match.localMaxHp;
        }
        // The rarity remake: the target's statuses, the boss, the rounds left (Last Word).
        ctx.target_is_boss = hit.enemy != 0 && hit.enemy == g->boss.unit;
        ctx.target_frozen = StatusActive(hit.enemy, ctx.now, &ElementStatus::frozenUntil);
        ctx.target_poisoned = PoisonedNow(hit.enemy, ctx.now);
        if (const std::uintptr_t slot = EquippedGunSlot(); slot && !*ctx.is_melee) {
            ctx.magazine_left = ReadOr<std::int32_t>(slot + re5::off::kSlotCount, -1);
        }
        const auto result = g->run->ComputeOutgoingMultiplier(ctx);
        if (!result.procs.empty()) QueueProcs(hit.enemy, result.procs);
        // The levels of the guns the game gives none (the Gatling's ramp, a stunned target; the rest queued).
        const double levelMult = LevelPerksOnHit(hit, ctx, result.multiplier);
        // Which gun's hits carry which element, once a match each (2026-11-11, the user: "once the
        // flamethrower got an element my pistol also got it").
        {
            static int generation = -1;
            static std::set<std::string> told;
            if (generation != g->matchGeneration) {
                generation = g->matchGeneration;
                told.clear();
            }
            for (const rm::WeaponProc& p : result.procs) {
                const std::string gun = ctx.weapon_id ? *ctx.weapon_id : std::string("-");
                if (!p.element.empty() && told.insert(gun + "/" + p.element).second) {
                    RM_LOGI("elements: a %s hit carries %s (%s)", gun.c_str(), p.element.c_str(), p.source.c_str());
                }
            }
        }
        static int magazineLogged = 0;
        if (g->settings.probeHits && ctx.magazine_left && magazineLogged++ < 40) {
            RM_LOGI("hit: %s, magazine %d left, x%.2f, %zu procs%s", ctx.weapon_id ? ctx.weapon_id->c_str() : "-", *ctx.magazine_left,
                    result.multiplier, result.procs.size(), ctx.target_frozen ? ", frozen" : "");
        }
        if (g->settings.probeHits && g->run->phase() == rm::Phase::ArenaActive) {
            RM_LOGD("outgoing core=%.4f crit=%d perk=%+.3f streak=%+.3f build=%+.3f weapon=%+.3f (%s%s) target %d/%d dev=%.2f",
                    result.multiplier, result.crit, result.breakdown.perk_bonus, result.breakdown.kill_streak_bonus,
                    result.breakdown.build_bonus, result.breakdown.weapon_bonus, ctx.weapon_id ? ctx.weapon_id->c_str() : "-",
                    *ctx.is_melee ? ", melee" : "", hit.targetHp, hit.targetMaxHp, g->settings.devOutgoingMultiplier);
            // Research (M8, E19): the player's pointers to action objects at the hit, to tell a
            // melee hit (cPlAction_pl_act_attack_*) from a shot.
            std::string actions;
            const auto local = engine::LocalPlayer();
            for (std::size_t off = 0; local && off < 0x4000; off += 4) {
                const auto p = ReadOr<std::uintptr_t>(local + off, 0);
                if (p < 0x00400000 || p > 0x7FFF0000 || (p & 3)) continue;
                const std::string name = engine::ClassName(p);
                if (name.rfind("cPlAction", 0) != 0) continue;
                char part[96];
                std::snprintf(part, sizeof(part), " +%zX %s", off, name.c_str() + 9);
                actions += part;
            }
            RM_LOGD("outgoing actions:%s", actions.c_str());
        }
        return static_cast<float>(result.multiplier * levelMult) * g->settings.devOutgoingMultiplier;
    }

    void EnemyHit(const EnemyHitResult& r) {
        if (g->settings.probeHits || r.killed) {
            // The attacker's class when it is not the player: grenades, mines and barrels are
            // the player's too in a solo run, and these lines tell which classes they are.
            const std::string by = r.attackerIsLocal ? std::string() : " by=" + (r.attacker ? engine::ClassName(r.attacker) : std::string("-"));
            RM_LOGI("enemy_hit enemy=%08X class=%s player=%d local=%d hp %d->%d/%d raw=%d applied=%d killed=%d%s",
                    static_cast<unsigned>(r.enemy), engine::ClassName(r.enemy).c_str(), r.attackerIsPlayer,
                    r.attackerIsLocal, r.hpBefore, r.hpAfter, r.maxHp, r.rawDamage, r.appliedDamage, r.killed, by.c_str());
        }
        if (!r.killed) {
            if (r.attackerIsLocal) {
                std::lock_guard lock(g->mutex);
                if (g_hitSamples.size() < 64) g_hitSamples.push_back({r.enemy, Now() + 0.25});
                g_specialVictims[r.enemy] = Now();  // its death soon after is the player's (fire, a fall)
                PanelHit(r.appliedDamage, false, Now());
            }
            return;
        }
        std::lock_guard lock(g->mutex);
        if (r.attackerIsLocal) PanelHit(r.appliedDamage, true, Now());
        // A boss with a phase left goes down instead of dying (MapBoss phases), whatever took its last
        // health: a hit to 0 reported its death here and Uroboros Wesker never took his second form
        // (the user's fight, 2026-11-22: 438 -> 0, killed).
        if (r.enemy == g->boss.unit && BossGoesDown(r.enemy, Now())) return;
        // A proximity bomb's kill is the Mine Layer's (its supplies, its streak, its bomb every 8 kills): the first
        // player of the run whose build has the bombs' damage or blast; no gun in hand made it.
        int bombSeat = -1;
        if (!r.attackerIsLocal && r.attacker != 0 && engine::ClassName(r.attacker) == "uWp0a") {
            int seat = 0;
            ForEachSeatTurn([&] {
                const rm::SkinBuild& b = g->run->state().character.build;
                if (bombSeat < 0 && (b.mine_damage > 0.0 || b.mine_blast_m > 0.0)) bombSeat = seat;
                ++seat;
            });
        }
        SeatTurn turn(r.attackerIsLocal ? SeatTurn::OfUnit(r.attacker) : std::max(0, bombSeat));
        rm::KillEvent kill;
        kill.now = Now();
        kill.by_player = r.attackerIsLocal || bombSeat >= 0;
        if (r.attackerIsLocal) {
            kill.weapon_id = EquippedWeaponBaseId();
            kill.was_melee = engine::InMeleeAction(r.attacker);
        }
        kill.target_is_boss = r.enemy == g->boss.unit;  // before EnemyKillId forgets the boss
        kill.elite = g_elites.count(r.enemy) != 0;
        kill.target_hp_max = r.maxHp;
        kill.overkill = std::max(0, r.appliedDamage - r.hpBefore);
        kill.target_frozen = StatusActive(r.enemy, kill.now, &ElementStatus::frozenUntil);
        PlagueOnDeath(r.enemy, r.maxHp, kill.now);
        kill.enemy_id = EnemyKillId(r.enemy, r.maxHp);
        kill.enemy_class = engine::ClassName(r.enemy);
        const auto outcome = g->run->OnEnemyKilled(kill);
        if (!outcome.procs.empty()) QueueProcs(r.enemy, outcome.procs);
        RefillHeldGun(outcome.refill_fraction);
        if (outcome.counted) {
            RM_LOGI("kill counted: +%lld supplies, %d remaining%s", static_cast<long long>(outcome.supplies_awarded),
                    outcome.remaining, kill.was_melee.value_or(false) ? " (melee)" : "");
        }
        BuildKillNotice(outcome, kill.now);
    }

    // M8: a build's heals (Rebecca): the core scales the game's heal and may start buffs.
    int HealAmount(std::uintptr_t player, int amount) override {
        (void)player;
        return Guarded("heal", amount, [&] {
            std::lock_guard lock(g->mutex);
            if (!g->run->HasActiveRun()) return amount;
            SeatTurn turn(SeatTurn::OfUnit(player));
            const auto hp = engine::ReadHp(engine::LocalPlayer());
            rm::HealContext ctx;
            ctx.now = Now();
            ctx.amount = amount;
            ctx.hp = hp ? hp->hp : 0;
            ctx.hp_max = hp ? hp->max : 0;
            const rm::HealOutcome out = g->run->OnPlayerHealed(ctx);
            const int applied = static_cast<int>(std::lround(out.amount));
            if (applied != amount || out.high_tier) {
                RM_LOGI("build heal: %d -> %d%s", amount, applied, out.high_tier ? " (big heal: buffs)" : "");
            }
            if (out.high_tier) {
                const auto& build = g->run->state().character.build;
                g->notice = Upper(Plain(build.name.empty() ? std::string("Big heal") : build.name)) + "   UNTOUCHABLE " +
                            std::to_string(static_cast<int>(out.invulnerable_seconds)) + " SEC";
                g->noticeUntil = ctx.now + 3.0;
            }
            return applied;
        });
    }

    IncomingDecision IncomingImpl(const IncomingHit& hit) {
        std::lock_guard lock(g->mutex);
        SeatTurn turn(SeatTurn::OfUnit(hit.player));
        rm::IncomingContext ctx;
        ctx.now = Now();
        ctx.amount = hit.damage;
        ctx.hp = hit.hp;
        ctx.hp_max = hit.maxHp;
        const auto result = g->run->ComputeIncoming(ctx);
        IncomingDecision decision;
        const bool invulnerable =
            (g->settings.devInvulnerable || mapeditor::Invulnerable()) && (g_devMortalSeats & (1u << turn.seat())) == 0;
        decision.multiplier = invulnerable
                                  ? 0.0f
                                  : static_cast<float>(result.multiplier) * g->settings.devIncomingMultiplier;
        if (g->settings.probeHits && g->run->phase() == rm::Phase::ArenaActive) {
            RM_LOGD("incoming core=%.4f (raw %.4f) prevent_death=%d dev=%.2f", result.multiplier,
                    result.raw_multiplier, result.prevent_death, g->settings.devIncomingMultiplier);
        }
        if (hit.attacker != 0) EliteHitPlayer(hit.attacker, turn.seat(), ctx.now);  // incendiary burns, cryo slows
        // An explosion (a hit by no character: a bomb, a grenade, a barrel, a rocket, dynamite) on a build that takes
        // less of it (Safari Chris: the user, 2026-11-23, "he should also get less damage from explosions").
        if (hit.attacker != 0 && g->run->HasActiveRun()) {
            const std::string by = engine::ClassName(hit.attacker);
            const bool blast = by.rfind("uWp", 0) == 0 || by.rfind("uOm", 0) == 0;
            static std::set<std::string> seen;  // each maker once in the log: which classes hit the player
            if (seen.insert(by).second) RM_LOGI("incoming: a hit by %s (%s)", by.c_str(), blast ? "an explosion or a thrown thing" : "a character");
            const double cut = g->run->state().character.build.explosion_damage_mult;
            if (blast && cut < 1.0 && !invulnerable) {
                decision.multiplier = static_cast<float>(decision.multiplier * cut);
                if (LevelLog("explosion_cut")) RM_LOGI("incoming: %s's hit %d x%.2f (the build's explosions)", by.c_str(), hit.damage, cut);
            }
        }
        decision.preventDeath = result.prevent_death;
        decision.leaveHp = std::max(1, static_cast<int>(std::lround(result.leave_hp)));
        decision.noReaction = result.no_reaction;  // transformed: not even a flinch
        return decision;
    }

    void PlayerHit(const PlayerHitResult& r) {
        RM_LOGD("player_hit raw=%d applied=%d hp %d->%d/%d", r.rawDamage, r.appliedDamage, r.hpBefore, r.hpAfter,
                r.maxHp);
        if (r.appliedDamage <= 0) return;  // absorbed (developer invulnerability)
        std::lock_guard lock(g->mutex);
        SeatTurn turn(SeatTurn::OfUnit(r.player));
        rm::DamageEvent damage;
        damage.now = Now();
        damage.amount = std::max(0, r.hpBefore - r.hpAfter);
        damage.hp_before = r.hpBefore;
        damage.hp_after = r.hpAfter;
        damage.hp_max = r.maxHp;
        g->run->OnPlayerDamaged(damage);
    }

    void Tick() {
        probe::OnGameTick();
        if (g->settings.devMenuProbe) menuprobe::OnGameTick();
        TickLocked();
        if (g->matchUiOpenRequested) {
            g->matchUiOpenRequested = false;
            matchui::Open(nativemenu::ScreenId::MatchResults);  // builds the screen under the mutex itself
        }
        if (g->shopUiRequested) {
            g->shopUiRequested = false;
            matchui::Open(nativemenu::ScreenId::MatchShop);
        }
        if (g->organizeUiRequested) {
            g->organizeUiRequested = false;
            matchui::Open(nativemenu::ScreenId::MatchOrganize);
        }
        if (g->elementPickRequested) {
            g->elementPickRequested = false;
            if (!matchui::IsOpen()) {
                g->elementPickOpen = true;
                matchui::Open(nativemenu::ScreenId::MatchTester);
            }
        }
    }

    void TickLocked() {
        std::lock_guard lock(g->mutex);
        const double now = Now();
        { ProfileScope p("tick:ObserveMatch"); ObserveMatch(now); }
        if (g->match.inMatch && g->run->HasActiveRun() && g_startMovedGeneration != g->matchGeneration &&
            MoveToMapStart("match start")) {
            g_startMovedGeneration = g->matchGeneration;
        }
        nativemenu::OnGameTick();
        autopilot::OnGameTick();
        if (g->settings.uiDemo) {
            DriveUiDemo(now);
        } else {
            { ProfileScope p("tick:HandleNativeMenu"); HandleNativeMenu(now); }
            { ProfileScope p("tick:WatchArenaMatch"); WatchArenaMatch(now); }
            { ProfileScope p("tick:TryBeginArena"); TryBeginArena(now); }
            { ProfileScope p("tick:WatchStageChange"); WatchStageChange(now); }
        }
        { ProfileScope p("tick:UpdateInventoryHold"); UpdateInventoryHold(now); }
        { ProfileScope p("tick:SkipMercIntro"); SkipMercIntro(g->run->HasActiveRun()); }  // a run's match starts without the announcer's intro
        { ProfileScope p("tick:DriveDirector"); DriveDirector(now); }
        { ProfileScope p("tick:DriveBossFall"); DriveBossFall(now);
        ClearDeadBossFlags(now); }
        { ProfileScope p("tick:DriveBossDown"); DriveBossDown(now); DriveAddFalls(now); TameAddDeaths(now); DriveBossTuning(now); DriveBossFlinch(now); }
        { ProfileScope p("tick:TameBossKills"); TameBossKills(); }
        { ProfileScope p("tick:ReleaseBossHolds"); ReleaseBossHolds(now); }
        { ProfileScope p("tick:WatchEventCamera"); WatchEventCamera(now); }
        { ProfileScope p("tick:DriveArena"); DriveArena(now); }
        { ProfileScope p("tick:DetectEnemyDeaths"); DetectEnemyDeaths(now); }
        { ProfileScope p("tick:DriveZeroHealth"); DriveZeroHealth(now); }
        { ProfileScope p("tick:DriveHeadBursts"); DriveHeadBursts(now); }
        { ProfileScope p("tick:DriveFlashPouch"); DriveFlashPouch(now); }
        { ProfileScope p("tick:DriveEmptyAmmo"); DriveEmptyAmmo(now); }
        { ProfileScope p("tick:SettleStartingGunSwaps"); SettleStartingGunSwaps(now); }
        { ProfileScope p("tick:OpenChests"); OpenChests(now); }
        // M10: player 1's pad is the mod's primary one; each player's own turn below.
        SetPrimaryPadUser(g->run->HasActiveRun() && g->run->SeatCount() > 1 ? PadUserOfSeat(0) : 0);
        WatchLobbyPads(now);
        { ProfileScope playersScope("tick:players");
        ForEachSeatTurn([&] {
            ApplyHeals();
            DriveSpecial(now);
            DriveGrabBreak(now);
            DriveJumpDown(now);
            WatchEquippedWeapon(now);
            ApplyMoveSpeed();
            RefuelFlamethrower(now);
            SyncBuildStackSlots();
            HideHolsteredFlamethrower(now);
            UpdateFlameStreamLook(now);
            DriveFlameStream(now);
            DriveGunLevelPerks(now);
        }); }
        { ProfileScope p("tick:DriveElements"); DriveElements(now); }
        { ProfileScope p("tick:DriveHeld"); DriveHeld(now); }
        { ProfileScope p("tick:DriveLevelHits"); DriveLevelHits(now); }
        { ProfileScope p("tick:DriveElites"); DriveElites(now); }
        { ProfileScope p("tick:DriveEnemyTints"); DriveEnemyTints(now); }
        {
            // The game's pause (its menu, a paused world) stops the arena's clock (the user, 2026-11-22:
            // "timer continues in pause menu").
            static double lastAt = 0.0;
            const double dt = now - lastAt;
            lastAt = now;
            static bool wasPaused = false;
            const bool paused = g->match.inMatch && g->run->phase() == rm::Phase::ArenaActive && GamePaused();
            if (paused && wasPaused && dt > 0.0 && dt < 1.0) g->run->PauseArenaClock(dt);
            wasPaused = paused;
        }
        { ProfileScope p("tick:DriveEffectGallery"); DriveEffectGallery(now); }
        {
            music::Context mc;
            mc.enabled = g->settings.musicRotation;
            mc.inRun = g->run->HasActiveRun();
            mc.inMatch = g->match.inMatch;
            mc.dataDir = g->paths.dataDir;
            mc.now = now;
            music::Tick(mc);
        }
        { ProfileScope p("tick:UpdateModRedirects"); UpdateModRedirects(); }
        { ProfileScope p("tick:TraceTwinShots"); TraceTwinShots(now); }
        { ProfileScope p("tick:DrivePartner"); DrivePartner(now); }
        { ProfileScope p("tick:SampleHitStates"); SampleHitStates(now); }
        // A run's campaign area keeps the player camera: its camera zones and scripted zone
        // cameras are off (user playtest 2026-11-08, the Volcano).
        areacams::SetRunWantsOff(g->run->HasActiveRun() && CurrentMapKey() >= kFirstCampaignStage);
        {
            // From the moment a run's start is armed until that run is over (a start the autopilot
            // gave up on lets go after 90 s): stage 100's story checks are off (stage_fixes.h).
            static double runStartArmedAt = -1.0e9;
            if (autopilot::Armed()) runStartArmedAt = now;
            const bool runWanted = g->run->HasActiveRun() || now - runStartArmedAt < 90.0;
            stagefix::SetInRun(g->run->HasActiveRun(), runWanted, g->match.inMatch);
        }
        // The run's boss takes gunfire where its own check would refuse it (Uroboros Wesker).
        SetBossTakesGunfire(g->boss.unit);
        // With a phase left, and while down, he keeps his last health point (the game's own death would
        // mark him dead).
        SetBossKeepsLastHealth(g->boss.unit && !g->boss.dead && (g->run->BossPhasesLeft() > 0 || BossIsDown(g->boss.unit)) ? g->boss.unit
                                                                                                                         : 0);
        {
            // Mkono's refill lifted too, alive or dying: only the adds that are bosses themselves (the
            // hook holds 8; with every add listed Mkono was past its 4 and kept its refill, 2026-11-22).
            std::vector<std::uintptr_t> adds;
            auto bossLike = [](std::uintptr_t unit) {
                const std::string cls = engine::ClassName(unit);
                return std::any_of(std::begin(kScriptedFalls), std::end(kScriptedFalls), [&](const ScriptedFall& f) { return cls == f.cls; });
            };
            for (const std::uintptr_t unit : g_bossAddUnits) {
                if (bossLike(unit)) adds.push_back(unit);
            }
            for (const auto& [unit, at] : g_deadBossAdds) adds.push_back(unit);
            SetBossAddUnits(adds);
        }
        // A match a run played in stays a run's match until it is gone, so quitting it writes no
        // save even if the run is settled first.
        static bool runMatch = false;
        if (!g->match.inMatch) runMatch = false;
        else if (g->run->HasActiveRun()) runMatch = true;
        autopilot::SetRunMatch(runMatch);
        SetRunMatchHooks(runMatch);
        // The game's save file is never written in a run's match nor for a while after it (a
        // pause menu quit wrote it with no quit state on the way); a run waiting at the menus
        // holds nothing back (the campaign saves as ever).
        static double runMatchSeenAt = -1.0e9;
        if (runMatch) runMatchSeenAt = now;
        autopilot::SetSaveGuard(g_devSaveGuard || now - runMatchSeenAt < kSaveGuardAfterMatch);
        LogProfile(now);
        SetCoopDeathHold(g->run->HasActiveRun() && g->run->SeatCount() > 1);
        SetCoopMatchEndWanted(g->arenaEndRequested || g->transition.pending || g->run->phase() != rm::Phase::ArenaActive);
        {
            // M10: who stands, for the game's own death checks (hooks_combat HiddenFall).
            std::uintptr_t standing[2] = {0, 0};
            if (g->match.inMatch && g->run->HasActiveRun() && g->run->SeatCount() > 1) {
                for (int seat = 0; seat < 2; ++seat) {
                    const auto unit = engine::HumanPlayerInSlot(seat);
                    const auto hp = unit ? engine::ReadHp(unit) : std::nullopt;
                    // Alive and without the game's death mark (bit 1 of the action flags).
                    if (hp && hp->hp > 0 && (ReadOr<std::uint32_t>(unit + re5::off::kPlayerActionFlags, 0) & 0x2u) == 0) standing[seat] = unit;
                }
            }
            SetCoopStanding(standing[0], standing[1]);
        }
        WatchCoopFall(now);
        UpdateHudNames(now);
        UpdateGunLooks(now);
        UpdateCharms(now);
        ForEachSeatTurn([&] {
            if (g->run->phase() == rm::Phase::ArenaActive && g->match.inMatch) ApplyBuildHealth();  // gains mid-arena
            // Items earned by perks, rewards and the shop wait until the player is in a match.
            if (g->match.inMatch && engine::LocalPlayer() && g->run->phase() != rm::Phase::Idle && ReadMercTimer().recent) {
                ApplyItemGrants();
                DriveTesterPick(now);
                DriveOnlyBuildWeapons(now);
                DriveWeaponLevels(now);
                KeepInfiniteGuns();
            }
        });
        { ProfileScope p("tick:DriveScope"); ForEachSeatTurn([&] { DriveScope(now); }); ApplyScopes(); }
        if (g->settings.developerMode) ProbeScene();
        PollDevCommand(now);
        mapeditor::Tick({g->run.get(), CurrentMapKey(), g->match.inMatch});
        if (const int travel = mapeditor::TakeTravelRequest(); travel >= 0) {
            // The editor's jump: this arena is taken back and played again on that map, through the
            // same stage change a chosen route makes.
            const bool canChange = g->settings.stagePerArena && autopilot::CanChangeStage() && engine::Caps().inventory;
            const rm::Status taken = canChange ? g->run->EditorRestartArena()
                                               : rm::Status::Error(rm::ErrorCode::WrongPhase, "the stage cannot change now");
            if (taken.ok()) {
                g_forcedNextMap = travel;
                RM_LOGI("map editor: arena %d starts again on map %d", g->run->state().arena_index + 1, travel);
                StartStageTransition(now);
            } else {
                RM_LOGW("map editor: no jump to map %d: %s", travel, taken.message.c_str());
                g->toasts.Push("Map editor: " + taken.message);
            }
        }
        { ProfileScope p("tick:PollItemBox"); PollItemBox(); }
        { ProfileScope p("tick:SettleFinishedRun"); SettleFinishedRun(); }
        { ProfileScope p("tick:UpdateTimerPolicy"); UpdateTimerPolicy(); }
        { ProfileScope p("tick:UpdatePreloads"); UpdatePreloads(); }
        { ProfileScope p("tick:PlaceArenaChests"); PlaceArenaChests(); }
        { ProfileScope p("tick:UpdateMatchStatus"); UpdateMatchStatus(); }
        const rm::Phase phase = g->run->phase();
        if (phase != g->lastPhase) {
            RM_LOGI("phase %s -> %s", std::string(rm::PhaseName(g->lastPhase)).c_str(),
                    std::string(rm::PhaseName(phase)).c_str());
            if (phase == rm::Phase::ArenaResults) {
                if (g->settings.nativeMatchUi && g->match.inMatch && matchui::IsOpen() == false) {
                    g->matchUiOpenRequested = true;  // opened after the tick releases the mutex
                } else if (!g->settings.nativeMatchUi) {
                    overlay::SetFocused(true);
                }
            }
            if (phase == rm::Phase::ArenaActive) overlay::SetFocused(false);
            g->lastPhase = phase;
        }
    }
};

RogueSink g_sink;

// --- UI (render thread; same thread as the game tick on this build) -----------------

ImVec4 RarityColor(const std::string& rarity) {
    if (rarity == "uncommon") return ImVec4(0.45f, 0.85f, 0.45f, 1.0f);
    if (rarity == "rare") return ImVec4(0.40f, 0.65f, 1.00f, 1.0f);
    if (rarity == "epic") return ImVec4(0.75f, 0.45f, 1.00f, 1.0f);
    if (rarity == "legendary") return ImVec4(1.00f, 0.65f, 0.15f, 1.0f);
    if (rarity == "exotic") return ImVec4(0.30f, 0.94f, 0.90f, 1.0f);
    return ImVec4(0.85f, 0.85f, 0.85f, 1.0f);
}

// Menu hotkeys pressed this frame (overlay::TakeHotkeys bits).
unsigned g_hotkeys = 0;
bool DigitPressed(std::size_t index) { return index < 9 && (g_hotkeys & (1u << (index + 1))) != 0; }
bool EnterPressed() { return (g_hotkeys & overlay::kHotkeyEnter) != 0; }

// Draws offer cards; returns the clicked index or -1. Digit N picks card N.
int OfferCards(const std::vector<rm::OfferView>& offers, const char* buttonLabel, bool showPrice) {
    int clicked = -1;
    for (std::size_t i = 0; i < offers.size(); ++i) {
        const auto& o = offers[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::BeginGroup();
        ImGui::TextColored(RarityColor(o.rarity), "%s", o.title.c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("[%s%s%s]", o.kind.c_str(), o.rarity.empty() ? "" : ", ", o.rarity.c_str());
        ImGui::TextWrapped("%s", o.detail.c_str());
        if (showPrice) {
            ImGui::Text("Price: %lld supplies", static_cast<long long>(o.price));
        }
        ImGui::BeginDisabled(o.purchased);
        char label[64];
        std::snprintf(label, sizeof(label), "[%zu] %s", i + 1, o.purchased ? "Bought" : buttonLabel);
        if (ImGui::Button(label) || (!o.purchased && DigitPressed(i))) clicked = static_cast<int>(i);
        ImGui::EndDisabled();
        ImGui::EndGroup();
        ImGui::Separator();
        ImGui::PopID();
    }
    return clicked;
}

void DrawHud(const rm::RunSnapshot& s) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Size.x - 12.0f, 12.0f), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.55f);
    ImGui::Begin("##rm_hud", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
    if (s.run_active) {
        ImGui::Text("ROGUE MERCENARIES  %s", s.character_id.c_str());
        ImGui::Text("Arena %d/%d  %s", s.arena, s.arena_count, s.phase_name.c_str());
        if (s.phase == rm::Phase::ArenaActive) {
            ImGui::Text("Enemies left: %d  (%d/%d)", s.remaining, s.kills, s.budget);
        }
        ImGui::Text("Supplies: %lld   Credits: +%lld", static_cast<long long>(s.supplies),
                    static_cast<long long>(s.credits_pending));
        if (s.kill_streak_bonus > 0.0) {
            ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.2f, 1.0f), "Streak +%.0f%% (%d)", s.kill_streak_bonus * 100.0,
                               s.kill_streak_kills);
        }
        if (!s.loadout.empty()) ImGui::TextWrapped("Loadout: %s", s.loadout.c_str());
        if (s.cheat_death_remaining > 0) ImGui::Text("Second wind: %d", s.cheat_death_remaining);
        if (!s.perks.empty()) {
            std::string line = "Perks:";
            for (const auto& p : s.perks) {
                line += " " + p.name + (p.stacks > 1 ? " x" + std::to_string(p.stacks) : "");
            }
            ImGui::TextWrapped("%s", line.c_str());
        }
        if (s.phase != rm::Phase::ArenaActive) {
            ImGui::TextDisabled("F7: open run menu");
        }
    } else if (g->rogueModePending) {
        ImGui::TextColored(ImVec4(0.95f, 0.85f, 0.4f, 1.0f), "ROGUE MERCENARIES");
        ImGui::TextDisabled(autopilot::Armed() ? "Starting: Solo, random stage, your character"
                                               : "Solo, any stage, your character - the run starts with the match");
    } else if (!(g->settings.developerMode && g->settings.devHideLabel)) {
        ImGui::TextDisabled(g->settings.everythingUnlocked ? "Rogue Mercenaries (everything unlocked) - Play menu or F7" : "Rogue Mercenaries - Play menu or F7");
    }
    for (const auto& toast : g->toasts.Active()) {
        ImGui::TextColored(ImVec4(0.95f, 0.85f, 0.4f, 1.0f), "%s", toast.text.c_str());
    }
    ImGui::End();
}

// Permanent progression: perks and weapons that need Credits before they can
// appear in runs. Only content the adapter can actually support is listed.
void DrawUnlocks() {
    rm::RunController& run = *g->run;
    const rm::Profile& profile = run.profile();
    const auto& caps = run.capabilities();
    struct Entry {
        rm::UnlockKind kind;
        std::string id;
        std::string name;
        std::string detail;
        std::int64_t cost;
    };
    std::vector<Entry> entries;
    for (const auto& perk : run.content().perks()) {
        if (!perk.enabled || perk.unlock_cost_credits <= 0 || profile.unlocked_perks.count(perk.id) ||
            !caps.HasAll(perk.requires_capabilities)) {
            continue;
        }
        entries.push_back({rm::UnlockKind::Perk, perk.id, perk.name, perk.description, perk.unlock_cost_credits});
    }
    for (const auto& weapon : run.content().weapons()) {
        if (!weapon.enabled || weapon.unlock_cost_credits <= 0 || profile.unlocked_weapons.count(weapon.id)) continue;
        entries.push_back({rm::UnlockKind::Weapon, weapon.id, weapon.name, "weapon", weapon.unlock_cost_credits});
    }
    if (entries.empty()) return;
    if (!ImGui::CollapsingHeader("Unlocks (Credits)")) return;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const auto& e = entries[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::BeginDisabled(profile.credits.balance() < e.cost);
        if (ImGui::SmallButton(("Unlock " + std::to_string(e.cost)).c_str())) {
            const auto receipt = run.PurchaseUnlock(e.kind, e.id);
            Report(receipt.ok() ? rm::Status::Success() : receipt.status(), ("unlock " + e.id).c_str());
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::TextWrapped("%s - %s", e.name.c_str(), e.detail.c_str());
        ImGui::PopID();
    }
}

void DrawIdle(const rm::RunSnapshot& s) {
    rm::RunController& run = *g->run;
    ImGui::Text("Credits: %lld", static_cast<long long>(s.credits));
    if (const auto& summary = run.last_summary()) {
        ImGui::Text("Last run %s: %s, %d/%d arenas, %lld kills, +%lld credits", summary->run_id.c_str(),
                    summary->end_reason.c_str(), summary->arenas_cleared, summary->arena_count,
                    static_cast<long long>(summary->total_kills), static_cast<long long>(summary->credits_banked));
    }
    ImGui::SeparatorText("Character");
    const auto characters = run.Characters();
    if (!g->match.localCharacter.empty()) {
        for (std::size_t i = 0; i < characters.size(); ++i) {
            if (characters[i].id == g->match.localCharacter) g->selectedCharacter = static_cast<int>(i);
        }
        ImGui::TextDisabled("In game: %s", g->match.localCharacter.c_str());
    }
    for (std::size_t i = 0; i < characters.size(); ++i) {
        const auto& c = characters[i];
        ImGui::PushID(static_cast<int>(i));
        const bool available = c.gate == rm::CharacterGate::Selectable;
        ImGui::BeginDisabled(!available);
        char label[96];
        std::snprintf(label, sizeof(label), "[%zu] %s", i + 1, c.name.c_str());
        ImGui::RadioButton(label, &g->selectedCharacter, static_cast<int>(i));
        if (available && DigitPressed(i)) g->selectedCharacter = static_cast<int>(i);
        ImGui::EndDisabled();
        if (c.gate == rm::CharacterGate::Locked) {
            ImGui::SameLine();
            if (ImGui::SmallButton(("Unlock (" + std::to_string(c.unlock_cost_credits) + ")").c_str())) {
                const auto receipt = run.PurchaseUnlock(rm::UnlockKind::Character, c.id);
                Report(receipt.ok() ? rm::Status::Success() : receipt.status(), "unlock character");
            }
        } else if (!available) {
            ImGui::SameLine();
            ImGui::TextDisabled("(not available yet)");
        }
        ImGui::PopID();
    }
    DrawUnlocks();
    ImGui::SeparatorText("Run");
    ImGui::TextWrapped(
        "Easiest: choose ROGUE MERCENARIES in the game's Play menu - the run starts with your first match. "
        "Or start a run here, then pick the same character in The Mercenaries. Each match is one arena: defeat "
        "the required enemies, pick a reward, shop and choose the next route.");
    static char seedText[24] = "";
    ImGui::SetNextItemWidth(200.0f);
    ImGui::InputTextWithHint("Seed (optional)", "random", seedText, sizeof(seedText),
                             ImGuiInputTextFlags_CharsDecimal);
    if ((ImGui::Button("[Enter] Start run") || EnterPressed()) &&
        g->selectedCharacter < static_cast<int>(characters.size())) {
        std::uint64_t seed = std::strtoull(seedText, nullptr, 10);
        if (seed == 0) {
            LARGE_INTEGER counter;
            QueryPerformanceCounter(&counter);
            seed = static_cast<std::uint64_t>(counter.QuadPart) ^ 0x9E3779B97F4A7C15ull;
        }
        run.SetArenaPool(RotationMaps(), CurrentMapKey());
        Report(run.StartRun(characters[g->selectedCharacter].id, seed), "start run");
        for (const auto& perk : g->settings.devGrantPerks) {
            Report(run.DevGrantPerk(perk), ("dev grant " + perk).c_str());
        }
        if (run.HasActiveRun()) overlay::SetFocused(false);
    }
}

void DrawRunPanel(const rm::RunSnapshot& s) {
    rm::RunController& run = *g->run;
    ImGui::Text("%s  seed %llu  character %s", s.run_id.c_str(), static_cast<unsigned long long>(run.state().seed),
                s.character_id.c_str());
    ImGui::Text("Arena %d/%d  phase %s  route %s", s.arena, s.arena_count, s.phase_name.c_str(), s.route_name.c_str());
    ImGui::Text("Supplies %lld  pending credits %lld  rerolls %d", static_cast<long long>(s.supplies),
                static_cast<long long>(s.credits_pending), s.reroll_tokens);

    switch (s.phase) {
        case rm::Phase::Idle:
        case rm::Phase::ArenaActive:
            if (s.phase == rm::Phase::Idle) {
                ImGui::TextColored(ImVec4(0.6f, 0.9f, 1.0f, 1.0f),
                                   g->match.inMatch ? "Starting..." : "Start a Mercenaries match to begin arena 1.");
                // Lets testers without The Mercenaries unlocked exercise the
                // combat hooks in story mode (no countdown there).
                if (g->settings.developerMode && ImGui::Button("Begin arena now (dev, any mode)")) {
                    Report(run.BeginArena(Now()), "begin arena");
                    if (run.phase() == rm::Phase::ArenaActive) overlay::SetFocused(false);
                }
            } else {
                ImGui::Text("Enemies left: %d (%d/%d)", s.remaining, s.kills, s.budget);
            }
            break;
        case rm::Phase::ArenaResults:
            if (s.last_result) {
                const auto& r = *s.last_result;
                ImGui::SeparatorText("Arena cleared");
                ImGui::Text("Rating %s   time %.1f s   kills %d   damage taken %.0f%s", std::string(rm::RatingName(r.rating)).c_str(),
                            r.time_seconds, r.kills, r.damage_taken, r.no_damage ? "  (no damage!)" : "");
                ImGui::Text("Supplies +%lld   credits +%lld", static_cast<long long>(r.supplies_awarded),
                            static_cast<long long>(r.credits_accrued));
            }
            if (ImGui::Button("[Enter] Continue to rewards") || EnterPressed()) {
                Report(run.ContinueToRewards(), "continue");
            }
            break;
        case rm::Phase::RewardSelection: {
            ImGui::SeparatorText("Choose one reward");
            const int pick = OfferCards(s.reward_offers, "Take", false);
            if (pick >= 0) Report(run.ChooseReward(static_cast<std::size_t>(pick)), "choose reward");
            if (s.reroll_tokens > 0 && ImGui::Button("Reroll offer")) Report(run.RerollReward(), "reroll");
            break;
        }
        case rm::Phase::Shop: {
            ImGui::SeparatorText("Shop");
            const int pick = OfferCards(s.shop_offers, "Buy", true);
            if (pick >= 0) Report(run.Purchase(static_cast<std::size_t>(pick)), "purchase");
            if (ImGui::Button("[Enter] Leave shop") || EnterPressed()) Report(run.LeaveShop(), "leave shop");
            break;
        }
        case rm::Phase::RouteSelection: {
            if (!run.state().route_chosen) {
                ImGui::SeparatorText("Choose the next route");
                const int pick = OfferCards(s.route_offers, "Take route", false);
                if (pick >= 0) {
                    const rm::Status status = run.ChooseRoute(static_cast<std::size_t>(pick));
                    Report(status, "choose route");
                    if (status.ok()) {
                        // Hand input back so the player can press Retry.
                        overlay::SetFocused(false);
                        g->toasts.Push("Press Retry to start arena " + std::to_string(s.arena + 1));
                    }
                }
            } else {
                ImGui::TextColored(ImVec4(0.6f, 0.9f, 1.0f, 1.0f),
                                   "Route set. Press Retry (or start a new match) to begin arena %d.", s.arena + 1);
                if (g->settings.developerMode && ImGui::Button("Begin arena now (dev)")) {
                    Report(run.BeginArena(Now()), "begin arena");
                }
            }
            break;
        }
        default:
            break;
    }

    if (!s.perks.empty()) {
        ImGui::SeparatorText("Perks");
        for (const auto& p : s.perks) {
            ImGui::TextColored(RarityColor(p.rarity), "%s", p.name.c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("%s x%d", p.category.c_str(), p.stacks);
        }
    }
    if (!s.weapons.empty()) {
        ImGui::SeparatorText("Weapons");
        for (const auto& w : s.weapons) {
            ImGui::TextColored(RarityColor(w.rarity), "%s Lv%d", w.name.c_str(), w.level);
            for (const auto& a : w.affixes) ImGui::BulletText("%s", a.c_str());
        }
    }
    ImGui::Separator();
    // Two clicks within 3 s: a stray click must never end a run.
    static double armedAt = -10.0;
    const bool armed = Now() - armedAt < 3.0;
    if (ImGui::Button(armed ? "Click again to abandon the run" : "Abandon run")) {
        if (armed) {
            Report(run.AbandonRun(Now()), "abandon run");
            armedAt = -10.0;
        } else {
            armedAt = Now();
        }
    }
}

void DrawDeveloper(const rm::RunSnapshot& s) {
    if (!ImGui::CollapsingHeader("Developer")) return;
    probe::DrawDeveloperPanel();
    ImGui::Text("capabilities: %s", g->run->capabilities().ToString().c_str());
    ImGui::Text("match: in=%d mode=%d stage=%d timer=%.1f local=%s hp=%d/%d", g->match.inMatch, g->match.mode,
                g->match.stage, g->match.timer, g->match.localClass.c_str(), g->match.localHp, g->match.localMaxHp);
    if (s.phase == rm::Phase::ArenaActive && ImGui::Button("Force arena complete")) {
        // Feeds synthetic player kills so the normal completion path runs.
        for (int i = 0; i < s.remaining; ++i) {
            rm::KillEvent kill;
            kill.now = Now();
            kill.by_player = true;
            kill.enemy_id = "dev_" + std::to_string(i) + "_" + std::to_string(static_cast<long long>(Now() * 1000));
            g->run->OnEnemyKilled(kill);
        }
    }
    if (ImGui::Button("Export diagnostics")) {
        const auto zip = g->paths.dataDir / L"rogue-mercenaries-diagnostics.zip";
        std::string summary = std::string("mod ") + kModVersion + " adapter " + kAdapterVersion +
                              "\ncapabilities " + g->run->capabilities().ToString() + "\n";
        const auto report = rm::ExportDiagnostics(zip, g->paths.logDir, g->paths.configDir, {}, summary);
        g->diagnosticsResult = report.status.ok() ? ("written " + rm::PathText(zip)) : report.status.message;
    }
    if (!g->diagnosticsResult.empty()) ImGui::TextWrapped("%s", g->diagnosticsResult.c_str());
}

}  // namespace

std::vector<std::pair<std::string, std::string>> RunEnvironment(const Paths& paths, const Settings& settings);

void ModInit(const Paths& paths, const Settings& settings) {
    g = new ModState();
    g->paths = paths;
    g->settings = settings;
    if (settings.customEffects) effectspack::Start(paths);

    auto loaded = rm::Content::LoadFromDirectory(paths.configDir);
    icons::SetDirectory(paths.configDir / L"icons");
    hudnames::SetDirectory(paths.configDir / L"hud_names");
    gunlooks::SetDirectory(paths.configDir);
    SetFlameStreamSound(settings.flameStreamSound);
    gunlooks::SetOptions({settings.gunPictures, settings.gunModels, settings.gunPictureTint, settings.gunModelTint, settings.gunEvolvedExtra});
    portraits::SetGameDirectory(paths.gameDir);
    LoadJoypadMapping();
    for (const auto& w : loaded.warnings) RM_LOGW("content: %s", w.c_str());
    for (const auto& e : loaded.errors) RM_LOGE("content: %s", e.c_str());
    g->contentErrors = loaded.errors;

    rm::JsonlOptions jsonl;
    jsonl.directory = paths.logDir;
    jsonl.mod_version = kModVersion;  // the release's (the core's own is its library version)
    jsonl.max_level = settings.logLevel == "debug" ? rm::EventLevel::Debug : rm::EventLevel::Info;
    g->jsonl = std::make_unique<rm::JsonlSink>(jsonl);
    g->fanout = std::make_unique<rm::FanoutSink>();
    g->fanout->AddSink(g->jsonl.get());
    g->fanout->AddSink(&g->toasts);

    if (!loaded.ok()) {
        RM_LOGE("content invalid; roguelite disabled (diagnostics only)");
        return;
    }
    g->content = loaded.content;
    auto profilePath = paths.dataDir / std::string(rm::ProfileFileName(settings.everythingUnlocked));
    if (settings.uiDemo) {
        // Fresh throwaway profile; the player's real profile is never touched.
        const auto sandbox = paths.dataDir / L"dev-sandbox";
        std::error_code ec;
        std::filesystem::remove_all(sandbox, ec);
        std::filesystem::create_directories(sandbox, ec);
        profilePath = sandbox / L"profile.json";
        RM_LOGW("dev: UI demo mode on sandbox profile %s", rm::PathText(profilePath).c_str());
    }
    g->store = std::make_unique<rm::ProfileStore>(profilePath, g->fanout.get());
    auto profile = g->store->Load();
    // A run's saves are written on the store's own thread (the user's item 12: no frame waits on the
    // disk); a purchase's still waits for its file. WM_CLOSE and the shutdown flush it (ModFlush).
    g->store->SetBackground(true);
    if (settings.everythingUnlocked) {
        rm::UnlockEverything(profile.profile, *g->content);
        RM_LOGI("profile: everything unlocked, on its own file (%s); the normal progress is not used", rm::PathText(profilePath).c_str());
    }
    RM_LOGI("profile loaded from %s (credits=%lld)", std::string(rm::ProfileSourceName(profile.source)).c_str(),
            static_cast<long long>(profile.profile.credits.balance()));
    rm::RunControllerOptions options;
    options.sink = g->fanout.get();
    options.store = g->store.get();
    g->run = std::make_unique<rm::RunController>(g->content, std::move(profile.profile), options);
    g->run->SetTesterCharacters(settings.testCharacter);
    g->run->SetEnvironment(RunEnvironment(paths, settings));
    if (settings.testCharacter) RM_LOGI("the tester's characters are listed (adapter.json test_character)");
    if (g->run->CanResumeRun()) {
        // A run with a point to go on from waits for CONTINUE RUN (START RUN settles it instead).
        RM_LOGI("interrupted run %s kept: CONTINUE RUN goes on with it", g->run->interrupted_run()->run_id.c_str());
    } else if (g->run->interrupted_run()) {
        const auto recovered = g->run->RecoverInterruptedRun();
        RM_LOGI("interrupted run settled: %s", recovered.ok() ? recovered->run_id.c_str() : "failed");
    }
    // The map editor's changes play on any install that has the file; the editor itself only
    // with adapter.json "map_editor".
    mapeditor::Load(g->paths.dataDir, *g->run);
    mapeditor::SetEnabled(g->settings.mapEditor);
}

// Where this game runs, for every run_started event (the M9 test matrix, the user's item 9,
// 2026-11-24: "every character x host type x a full run"; scripts/test_matrix.py reads it back):
// host windows or proton (Wine's ntdll has wine_get_version), the loader (the game's dinput8.dll
// or another loader's plugin, as dllmain.cpp tells them apart), the plugins it loaded, unlocked.
std::vector<std::pair<std::string, std::string>> RunEnvironment(const Paths& paths, const Settings& settings) {
    std::vector<std::pair<std::string, std::string>> tags;
    using WineVersionFn = const char*(__cdecl*)();
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    const auto wine = ntdll ? reinterpret_cast<WineVersionFn>(GetProcAddress(ntdll, "wine_get_version")) : nullptr;
    tags.emplace_back("host", wine ? "proton" : "windows");
    if (wine) {
        const char* v = wine();
        tags.emplace_back("host_version", v ? v : "");
    }
    HMODULE self = nullptr;
    wchar_t file[MAX_PATH] = {};
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&RunEnvironment), &self)) {
        GetModuleFileNameW(self, file, MAX_PATH);
    }
    const std::filesystem::path me(file);
    const bool proxy = me.parent_path() == paths.gameDir && _wcsicmp(me.filename().c_str(), L"dinput8.dll") == 0;
    tags.emplace_back("loader", proxy ? "dinput8" : "plugin");
    std::string loaded;
    for (const plugins::Entry& e : plugins::Entries()) {
        if (!e.loaded) continue;
        if (!loaded.empty()) loaded += ",";
        loaded += rm::PathText(std::filesystem::path(e.path).filename());
    }
    tags.emplace_back("plugins", loaded.empty() ? "none" : loaded);
    tags.emplace_back("unlocked", settings.everythingUnlocked ? "true" : "false");
    RM_LOGI("environment: %s, loader %s, plugins %s", wine ? (std::string("proton ") + wine()).c_str() : "windows",
            proxy ? "dinput8" : "plugin", loaded.empty() ? "none" : loaded.c_str());
    return tags;
}

void ModCapabilitiesReady() {
    if (!g || !g->run) return;
    std::lock_guard lock(g->mutex);
    g->run->SetCapabilities(VerifiedCapabilities());
    g->run->SetInventory(&g_inventoryBridge);
    RM_LOGI("core capabilities: %s", g->run->capabilities().ToString().c_str());
    ScanModSkins();
}

void ModShutdown() { ModFlush(); }

void ModFlush() {
    if (g && g->store) g->store->Flush();
    if (g && g->jsonl) g->jsonl->Flush();
}

HookSink* ModSink() { return g && g->run ? static_cast<HookSink*>(&g_sink) : nullptr; }

void DrawDisabled() {
    ImGui::Begin("Rogue Mercenaries - disabled", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::TextUnformatted("The mod stopped itself after an internal error; the game is unmodified now.");
    ImGui::TextWrapped("%s", g->disabledReason.c_str());
    ImGui::TextDisabled("See %s", rm::PathText((g->paths.logDir / L"adapter.log")).c_str());
    ImGui::End();
}

// The icons of the Play menu's mod rows, left of each label: drawn over the finished frame in the
// label's colour and alpha. The game fits its 1280x720 canvas into the back buffer at one scale,
// centred (3440x1440: x 2.0 from 440, rows centred on x 1720).
// A label's width in layout units: nativemenu::kGlyphUnit and kGlyphSpacing. Labels are centred on
// their x and y.
using nativemenu::kGlyphSpacing;
using nativemenu::kGlyphUnit;
constexpr float kIconSize = 34.0f;  // layout units at scale 1
constexpr float kIconGap = 10.0f;

void DrawMenuIcons() {
    IDirect3DDevice9* device = overlay::FrameDevice();
    const auto rows = nativemenu::VisibleRowIcons();
    if (!device || rows.empty()) return;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float k = std::min(display.x / 1280.0f, display.y / 720.0f);
    const float ox = (display.x - 1280.0f * k) * 0.5f;
    const float oy = (display.y - 720.0f * k) * 0.5f;
    ImDrawList* list = ImGui::GetBackgroundDrawList();
    for (const nativemenu::RowIcon& r : rows) {
        const auto texture = icons::Texture(device, r.icon);
        if (!texture) continue;
        const float half = (static_cast<float>(r.textWidth) * kGlyphUnit + static_cast<float>(r.glyphs) * kGlyphSpacing) * r.scale * 0.5f;
        const float size = kIconSize * r.scale;
        const float right = static_cast<float>(r.x) - half - kIconGap * r.scale;
        const float top = static_cast<float>(r.y) - size * 0.5f;
        const std::uint32_t a = r.argb >> 24, red = (r.argb >> 16) & 0xFF, green = (r.argb >> 8) & 0xFF, blue = r.argb & 0xFF;
        list->AddImage(static_cast<ImTextureID>(texture), ImVec2(ox + (right - size) * k, oy + top * k), ImVec2(ox + right * k, oy + (top + size) * k),
                       ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), IM_COL32(red, green, blue, a));
    }
}

// The bust that goes with the cursor row, on the left of the Play menu as on the game's own
// character select: same canvas mapping as the icons, the cut-off bottom faded out.
constexpr float kPortraitLeft = -40.0f;  // canvas units
constexpr float kPortraitTop = 96.0f;
constexpr float kPortraitHeight = 440.0f;
constexpr float kPortraitFade = 0.3f;    // of the height, at the bottom

void DrawMenuPortrait() {
    IDirect3DDevice9* device = overlay::FrameDevice();
    const int costume = nativemenu::CursorPortrait();
    if (!device || costume < 0) return;
    const portraits::Portrait p = portraits::Get(device, costume);
    if (!p.texture || p.height <= 0) return;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float k = std::min(display.x / 1280.0f, display.y / 720.0f);
    const float ox = (display.x - 1280.0f * k) * 0.5f;
    const float oy = (display.y - 720.0f * k) * 0.5f;
    const float w = kPortraitHeight * static_cast<float>(p.width) / static_cast<float>(p.height);
    const float x0 = ox + kPortraitLeft * k, x1 = ox + (kPortraitLeft + w) * k;
    const float y0 = oy + kPortraitTop * k, y2 = oy + (kPortraitTop + kPortraitHeight) * k;
    const float y1 = y0 + (y2 - y0) * (1.0f - kPortraitFade);
    const float v1 = 1.0f - kPortraitFade;
    ImDrawList* list = ImGui::GetBackgroundDrawList();
    list->PushTextureID(static_cast<ImTextureID>(p.texture));
    list->PrimReserve(12, 8);
    const ImU32 solid = IM_COL32(255, 255, 255, 255), clear = IM_COL32(255, 255, 255, 0);
    // Two quads: the upper part opaque, the lower part from opaque to clear.
    const struct { float ya, yb, va, vb; ImU32 ca, cb; } parts[] = {{y0, y1, 0.0f, v1, solid, solid}, {y1, y2, v1, 1.0f, solid, clear}};
    for (const auto& q : parts) {
        const auto base = static_cast<ImDrawIdx>(list->_VtxCurrentIdx);
        list->PrimWriteVtx(ImVec2(x0, q.ya), ImVec2(0.0f, q.va), q.ca);
        list->PrimWriteVtx(ImVec2(x1, q.ya), ImVec2(1.0f, q.va), q.ca);
        list->PrimWriteVtx(ImVec2(x1, q.yb), ImVec2(1.0f, q.vb), q.cb);
        list->PrimWriteVtx(ImVec2(x0, q.yb), ImVec2(0.0f, q.vb), q.cb);
        for (const int i : {0, 1, 2, 0, 2, 3}) list->PrimWriteIdx(static_cast<ImDrawIdx>(base + i));
    }
    list->PopTextureID();
}

void DrawUnguarded();

void ModDraw() {
    if (!g) return;
    if (g->disabled.load()) {
        DrawDisabled();
        return;
    }
    ImGuiErrorRecoveryState recovery;
    ImGui::ErrorRecoveryStoreState(&recovery);
    const bool ok = Guarded("ModDraw", false, [] {
        DrawUnguarded();
        return true;
    });
    if (!ok) {
        ImGui::ErrorRecoveryTryToRecoverState(&recovery);
    }
}

// Each arc over the picture: its two ends where the game's camera shows them (rm::screenfx, the
// game's own maths), a jagged path between them that changes every 50 ms, a wide faint glow and a
// thin bright core, fading out at its end. Once a match the camera is logged as read.
void DrawElementArcsIn(const engine::CameraView& cam, float x0, float y0, float width, float height, double now);

// The arcs in every view: one in solo, each player's on their half of a split screen (M10).
void DrawElementArcs() {
    if (g_arcs.empty()) return;
    const double now = Now();
    std::erase_if(g_arcs, [now](const ElementArc& a) { return now >= a.until; });
    if (g_arcs.empty() || !g->match.inMatch) {
        g_arcs.clear();
        return;
    }
    static int loggedGeneration = -1;
    const auto views = engine::ReadCameraViews();
    if (views.empty()) {
        if (loggedGeneration != g->matchGeneration) {
            loggedGeneration = g->matchGeneration;
            RM_LOGW("arcs: no camera to draw them with (sCamera's viewports); not drawn");
        }
        return;
    }
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImDrawList* list = ImGui::GetBackgroundDrawList();
    for (const engine::CameraView& cam : views) {
        // A viewport's region (x0 y0 x1 y1 in screen pixels; none: the whole screen).
        const bool region = cam.region[2] > cam.region[0] && cam.region[3] > cam.region[1];
        const float x0 = region ? static_cast<float>(cam.region[0]) : 0.0f;
        const float y0 = region ? static_cast<float>(cam.region[1]) : 0.0f;
        const float w = region ? static_cast<float>(cam.region[2] - cam.region[0]) : display.x;
        const float h = region ? static_cast<float>(cam.region[3] - cam.region[1]) : display.y;
        if (views.size() > 1 && !region) continue;
        list->PushClipRect(ImVec2(x0, y0), ImVec2(x0 + w, y0 + h), true);
        DrawElementArcsIn(cam, x0, y0, w, h, now);
        list->PopClipRect();
    }
    if (loggedGeneration != g->matchGeneration) {
        loggedGeneration = g->matchGeneration;
        RM_LOGI("arcs: drawn in %zu view(s)", views.size());
    }
}

void DrawElementArcsIn(const engine::CameraView& cam, float x0, float y0, float width, float height, double now) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    static int loggedViews = 0;
    if (loggedViews < 4) {
        ++loggedViews;
        RM_LOGI("arcs: camera %s %08X (viewport %d, region %d %d %d %d): eye %.0f %.0f %.0f, target %.0f %.0f %.0f, up %.2f %.2f %.2f, "
                "fov %.1f, aspect %.3f, near %.1f, far %.0f; screen %.0f x %.0f",
                engine::ClassName(cam.camera).c_str(), static_cast<unsigned>(cam.camera), cam.viewport, cam.region[0], cam.region[1],
                cam.region[2], cam.region[3], cam.eye[0], cam.eye[1], cam.eye[2], cam.target[0], cam.target[1], cam.target[2], cam.up[0],
                cam.up[1], cam.up[2], cam.fov, cam.aspect, cam.nearPlane, cam.farPlane, display.x, display.y);
    }
    const rm::screenfx::Mat4 viewProj =
        rm::screenfx::Multiply(rm::screenfx::LookAtRH(cam.eye, cam.target, cam.up),
                               rm::screenfx::PerspectiveFovRH(cam.fov, cam.aspect, cam.nearPlane, cam.farPlane));
    const auto player = engine::LocalPlayer();
    ImDrawList* list = ImGui::GetBackgroundDrawList();
    static int drawnLogs = 0;
    for (const ElementArc& arc : g_arcs) {
        float a[3], b[3];
        if (arc.from) {
            if (engine::ReadHp(arc.from)) UnitPosition(arc.from, a);
            else std::copy(std::begin(arc.a), std::end(arc.a), a);
            a[1] += kArcHeight;
        } else {
            // The player's gun: chest high, half a metre ahead.
            const std::uintptr_t owner = arc.gunOwner ? arc.gunOwner : player;
            if (!owner) continue;
            UnitPosition(owner, a);
            float fx = 0.0f, fz = 1.0f;
            PlayerFacing(owner, fx, fz);
            a[0] += fx * 50.0f;
            a[2] += fz * 50.0f;
            a[1] += kArcHeight + 10.0f;
        }
        if (engine::ReadHp(arc.to)) UnitPosition(arc.to, b);
        else std::copy(std::begin(arc.b), std::end(arc.b), b);
        b[1] += kArcHeight;
        auto pa = rm::screenfx::Project(viewProj, a, width, height);
        auto pb = rm::screenfx::Project(viewProj, b, width, height);
        if (!pa || !pb) continue;
        pa->x += x0;
        pa->y += y0;
        pb->x += x0;
        pb->y += y0;
        if (drawnLogs < 3) {
            ++drawnLogs;
            RM_LOGI("arcs: %s -> %s at %.0f %.0f -> %.0f %.0f on the screen", arc.from ? engine::ClassName(arc.from).c_str() : "the gun",
                    engine::ClassName(arc.to).c_str(), pa->x, pa->y, pb->x, pb->y);
        }
        const float life = static_cast<float>((arc.until - now) / std::max(0.01, arc.until - arc.born));
        const auto alpha = [life](float a0) { return static_cast<int>(std::clamp(a0 * std::min(1.0f, life * 2.0f), 0.0f, 255.0f)); };
        const std::uint32_t flicker = static_cast<std::uint32_t>(now * 20.0);  // a new shape every 50 ms
        const float length = std::hypot(pb->x - pa->x, pb->y - pa->y);
        const int segments = std::clamp(static_cast<int>(length / 18.0f), 4, 24);
        const float closest = std::min(pa->depth, pb->depth), thick = std::clamp(900.0f / std::max(closest, 1.0f), 1.5f, 6.0f);
        const auto path = rm::screenfx::BoltPath(pa->x, pa->y, pb->x, pb->y, segments, 0.12f, arc.seed ^ (flicker * 2654435761u));
        std::vector<ImVec2> points;
        points.reserve(path.size());
        for (const auto& [x, y] : path) points.emplace_back(x, y);
        list->AddPolyline(points.data(), static_cast<int>(points.size()), IM_COL32(120, 90, 255, alpha(70.0f)), 0, thick * 4.0f);
        list->AddPolyline(points.data(), static_cast<int>(points.size()), IM_COL32(170, 150, 255, alpha(140.0f)), 0, thick * 1.8f);
        list->AddPolyline(points.data(), static_cast<int>(points.size()), IM_COL32(235, 235, 255, alpha(255.0f)), 0, thick * 0.6f);
        // A short fork from a third of the way along.
        const std::size_t at = points.size() / 3;
        if (at > 0 && at + 1 < points.size()) {
            const ImVec2 o = points[at];
            const float dx = points[at + 1].x - o.x, dy = points[at + 1].y - o.y;
            const auto fork = rm::screenfx::BoltPath(o.x, o.y, o.x + dx * 2.5f - dy * 1.2f, o.y + dy * 2.5f + dx * 1.2f, 4, 0.2f,
                                                     arc.seed ^ flicker ^ 0x5bd1e995u);
            std::vector<ImVec2> branch;
            for (const auto& [x, y] : fork) branch.emplace_back(x, y);
            list->AddPolyline(branch.data(), static_cast<int>(branch.size()), IM_COL32(170, 150, 255, alpha(110.0f)), 0, thick * 0.9f);
        }
    }
}

void DrawUnguarded() {
    if (!g->run) {
        ImGui::Begin("Rogue Mercenaries - disabled");
        ImGui::TextUnformatted("Content failed to load:");
        for (const auto& e : g->contentErrors) ImGui::BulletText("%s", e.c_str());
        ImGui::End();
        return;
    }
    menumouse::OnDraw();  // the mouse on the mod's screens: this frame's pointer
    DrawMenuPortrait();
    DrawMenuIcons();
    DrawSplitMenus();  // M10: match_ui's own lock, not the mod's
    DrawLabImgui();    // developer: the UI lab's overlay showcase
    hudnames::OnDraw(overlay::FrameDevice());  // the HUD's names (its own lock)
    gunlooks::OnDraw(overlay::FrameDevice());  // the element guns' pictures and models (its own lock)
    std::lock_guard lock(g->mutex);
    { ProfileScope p("draw:DrawElementArcs"); DrawElementArcs(); }
    mapeditor::Draw({g->run.get(), CurrentMapKey(), g->match.inMatch});
    { ProfileScope p("draw:DrawSplitHud"); DrawSplitHud(); }
    { ProfileScope p("draw:DrawSpecialWidgets"); DrawSpecialWidgets(); }
    { ProfileScope p("draw:DrawInfoPanel"); DrawInfoPanel(g->run->Snapshot(Now()), Now()); }
    if (g->run->SeatCount() > 1) {
        ForEachSeatTurn([] {  // M10: each player's card on their half
            g_drawShiftY = g->run->ActiveSeat() == 0 ? -kSplitHalfLines : 0.0f;
            DrawWeaponCard();
        });
        g_drawShiftY = 0.0f;
    } else {
        DrawWeaponCard();
    }
    ProfileScope snapScope("draw:snapshot");
    // The run's snapshot only when the overlay draws with it: its own HUD (no native one) or its window.
    const bool overlayHud = !(g->settings.nativeMatchUi && g->match.inMatch && g->run->HasActiveRun());
    if (!overlayHud && !overlay::IsFocused()) return;
    const rm::RunSnapshot snapshot = g->run->Snapshot(Now());
    if (overlayHud) DrawHud(snapshot);
    if (!overlay::IsFocused()) return;
    if (mapeditor::Open()) return;  // the editor's window stands in for this one
    g_hotkeys = overlay::TakeHotkeys();

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    // Re-centred every frame: the window auto-sizes as panels change.
    ImGui::SetNextWindowPos(ImVec2(vp->Size.x * 0.5f, vp->Size.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(560.0f, 0.0f), ImVec2(720.0f, vp->Size.y * 0.85f));
    ImGui::Begin("Rogue Mercenaries", nullptr,
                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize);
    if (snapshot.run_active) {
        DrawRunPanel(snapshot);
    } else {
        DrawIdle(snapshot);
    }
    if (!g->lastStatus.empty()) {
        ImGui::Separator();
        ImGui::TextDisabled("%s", g->lastStatus.c_str());
    }
    if (g->settings.developerMode) DrawDeveloper(snapshot);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("Keys: 1-9 pick, Enter confirms, arrows/Space navigate, F7 closes. The game gets no input "
                       "while this menu is open.");
    ImGui::PopStyleColor();
    ImGui::End();
}

}  // namespace rmre5
