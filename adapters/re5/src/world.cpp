// World objects. See world.h.

#include "hook_create.h"
#include "world.h"

#include <windows.h>
#include <intrin.h>

#include <MinHook.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

#include "engine.h"
#include "ground_item.h"
#include "log.h"
#include "memory.h"
#include "re5_layout.h"
#include "resources.h"
#include "round_bet.h"

namespace rmre5::world {
namespace {

using SetSpawnFn = std::uintptr_t(__thiscall*)(std::uintptr_t self, int group, int id);
using CreateFn = std::uintptr_t(__thiscall*)(std::uintptr_t self, std::uintptr_t dti, int group, int mode, int flag);
using RecordFn = std::uintptr_t(__thiscall*)(std::uintptr_t setManager, int group, int id);
using CountFn = int(__thiscall*)(std::uintptr_t setManager, int group);
using LookupFn = std::uintptr_t(__cdecl*)(const char* name, std::uintptr_t baseDti);
using NewFn = std::uintptr_t(__thiscall*)(std::uintptr_t dti);
using ApplyFn = void(__thiscall*)(std::uintptr_t info, std::uintptr_t unit);
using LinkFn = void(__thiscall*)(std::uintptr_t linker, std::uintptr_t unit);

// The game's own time-bonus statues (survey 2026-11-02, The Mines: 8 x uOm0100 from set group
// 61): cSetInfoInsModel dwords from +0x04 (+0x0C stays the constructor's), position +0x20,
// rotation +0x30, scale +0x40, bonus seconds +0x64, +0x74 = 0x8020.
constexpr std::uint32_t kStatueDescriptor[32] = {
    0, 0, 0, 0, 0, 0, 0, 0,                                         // +0x00..+0x1C (+0, +0xC skipped)
    0, 0, 0, 0, 0, 0, 0, 0,                                         // +0x20 position, +0x30 rotation
    0x3F800000, 0x3F800000, 0x3F800000, 0, 4, 0, 0, 0,              // +0x40 scale, +0x50 4
    1, 30, 0, 0, 0, 0x8020, 0, 0,                                   // +0x60 1, +0x64 seconds, +0x74
};
constexpr std::size_t kStatuePosition = 0x20;
constexpr std::size_t kStatueSeconds = 0x64;
constexpr int kObjectGroup = 12;  // what the set spawn passes to sObjModel::Create for statues

// Two set managers place the stage's objects: sObjModel (map objects) and sItem (items).
constexpr const char* kManagerNames[] = {"sObjModel", "sItem"};
SetSpawnFn g_origSetSpawn[2] = {};
CreateFn g_origCreate[2] = {};
std::atomic<bool> g_available{false};
std::atomic<bool> g_survey{false};
std::atomic<bool> g_blockChests{false};
std::atomic<int> g_blockedChests{0};
constexpr const char* kChestClass = "uOm0100";

std::string DtiName(std::uintptr_t dti) {
    const auto name = dti ? ReadOr<std::uintptr_t>(dti + 4, 0) : 0;
    return name ? ReadCString(name, 64) : std::string("?");
}

std::uintptr_t Record(std::uintptr_t manager, int group, int id) {
    __try {
        return reinterpret_cast<RecordFn>(re5::addr::kFnSetRecord)(manager, group, id);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// Survey line (one per object) and the descriptor's dwords 0x00..0x7F.
void LogObject(int m, std::uintptr_t manager, int group, int id, std::uintptr_t unit) {
    const std::uintptr_t record = Record(manager, group, id);
    const auto descriptor = record ? ReadOr<std::uintptr_t>(record + 0x10, 0) : 0;
    RM_LOGI("world survey: %s (%s) set %d id %d at %.1f %.1f %.1f | +6 %u +20 %u +120 %d +124 %d +128 %d +D78 %d +FAC %u +1364 %d | %s",
            engine::ClassName(unit).c_str(), kManagerNames[m], group, id, ReadOr<float>(unit + re5::off::kUnitPosition, 0.0f),
            ReadOr<float>(unit + re5::off::kUnitPosition + 4, 0.0f), ReadOr<float>(unit + re5::off::kUnitPosition + 8, 0.0f),
            ReadOr<std::uint8_t>(unit + 6, 0), ReadOr<std::uint16_t>(unit + 0x20, 0), ReadOr<std::int32_t>(unit + 0x120, 0),
            ReadOr<std::int32_t>(unit + 0x124, 0), ReadOr<std::int32_t>(unit + 0x128, 0), ReadOr<std::int32_t>(unit + 0xD78, 0),
            ReadOr<std::uint8_t>(unit + 0xFAC, 0), ReadOr<std::int16_t>(unit + 0x1364, 0),
            descriptor ? engine::ClassName(descriptor).c_str() : "no descriptor");
    if (!descriptor) return;
    std::string dump;
    for (std::size_t off = 0; off < 0x80; off += 4) {
        char buf[12];
        std::snprintf(buf, sizeof(buf), " %08X", ReadOr<std::uint32_t>(descriptor + off, 0));
        dump += buf;
    }
    RM_LOGI("world descriptor %s:%s", engine::ClassName(unit).c_str(), dump.c_str());
}

std::uintptr_t PlaceNative(const float* pos, int seconds) {
    __try {
        const auto lookup = reinterpret_cast<LookupFn>(re5::addr::kFnClassLookup);
        const std::uintptr_t unitDti = lookup(kChestClass, re5::addr::kDtiLookupUnitBase);
        const std::uintptr_t infoDti = lookup("cSetInfoInsModel", re5::addr::kDtiSetInfoPawn);
        const auto manager = *reinterpret_cast<std::uintptr_t*>(re5::addr::kObjModelManager);
        if (!unitDti || !infoDti || !manager) return 0;
        const auto newInstance = *reinterpret_cast<std::uintptr_t*>(*reinterpret_cast<std::uintptr_t*>(infoDti) + 4);
        const std::uintptr_t info = reinterpret_cast<NewFn>(newInstance)(infoDti);
        if (!info) return 0;
        for (std::size_t i = 1; i < 32; ++i) {
            if (i == 3) continue;
            *reinterpret_cast<std::uint32_t*>(info + i * 4) = kStatueDescriptor[i];
        }
        for (int k = 0; k < 3; ++k) *reinterpret_cast<float*>(info + kStatuePosition + k * 4) = pos[k];
        *reinterpret_cast<std::int32_t*>(info + kStatueSeconds) = seconds;
        const auto create = *reinterpret_cast<std::uintptr_t*>(*reinterpret_cast<std::uintptr_t*>(manager) + 11 * 4);
        const std::uintptr_t unit = reinterpret_cast<CreateFn>(create)(manager, unitDti, kObjectGroup, 1, 1);
        if (!unit) return 0;
        *reinterpret_cast<std::int32_t*>(unit + re5::off::kEnemySetGroup) = 0;
        *reinterpret_cast<std::int32_t*>(unit + re5::off::kEnemySetId) = -1;
        const auto apply = *reinterpret_cast<std::uintptr_t*>(*reinterpret_cast<std::uintptr_t*>(info) + re5::off::kSetInfoVtableApply);
        reinterpret_cast<ApplyFn>(apply)(info, unit);
        // What the set spawn writes after the descriptor (0x007E28FA..0x007E294C), with the
        // values the game's own statues end up with.
        *reinterpret_cast<std::int32_t*>(unit + 0xD78) = 1;
        if (*reinterpret_cast<std::uint8_t*>(unit + 0xFAC) == 0) {
            *reinterpret_cast<std::uint32_t*>(unit + 0x120) = 0x8020;
            *reinterpret_cast<std::uint8_t*>(unit + 0xFAC) = 1;
        }
        *reinterpret_cast<std::uint8_t*>(unit + 6) = 13;
        *reinterpret_cast<std::int32_t*>(unit + 0x124) = 3;
        *reinterpret_cast<std::int32_t*>(unit + 0x128) = 1;
        *reinterpret_cast<std::uint16_t*>(unit + 0x20) = 4;
        const auto linker = *reinterpret_cast<std::uintptr_t*>(*reinterpret_cast<std::uintptr_t*>(re5::addr::kLinkUnitRoot) + re5::off::kLinkUnitManager);
        if (linker) reinterpret_cast<LinkFn>(re5::addr::kFnLinkUnits)(linker, unit);
        return unit;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

int RecordCount(std::uintptr_t manager, int group) {
    __try {
        return reinterpret_cast<CountFn>(re5::addr::kFnSetRecordCount)(manager, group);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// The class a set record names (record +0xC holds the name at +8).
std::string RecordClass(std::uintptr_t manager, int group, int id) {
    const std::uintptr_t record = Record(manager, group, id);
    const auto holder = record ? ReadOr<std::uintptr_t>(record + 0xC, 0) : 0;
    return holder ? ReadCString(holder + 8, 64) : std::string();
}

// A campaign area's own object layouts (2026-11-18, a player on the ship deck s500: "i cant use
// any of the ladders"): in a Mercenaries match the area load's layout pass files only the
// `scr\` and `soft\merce\` layouts (re5_layout.h kFnStageLayouts), so a campaign area hosted
// there had no ladder objects, and the parts of it only ladders reach (container tops, decks)
// were cut off for the player and for the enemies. The run's map names the layouts holding its
// ladders (maps.json "layouts"); the pass files them too, before the area load queues the
// archives of every record's class (list 4), and the set spawn builds only the ladders of them:
// the same layouts can hold use-item spots, co-op jumps, models of the story.
using StageLayoutsFn = void(__thiscall*)(std::uintptr_t self, std::uintptr_t archive);
using RegisterLayoutFn = void(__stdcall*)(std::uintptr_t layout);
using ExtensionFn = const char*(__thiscall*)(std::uintptr_t resource);
StageLayoutsFn g_origStageLayouts = nullptr;
std::mutex g_layoutMutex;
std::vector<std::string> g_stageLayouts;  // lower case, as `s500_idf01_ins`
struct AddedLayout {
    int group;
    std::uintptr_t layout;
};
std::vector<AddedLayout> g_addedLayouts;
std::atomic<int> g_refusedRecords{0};
constexpr const char* kLadderClasses[] = {"uOmf200", "uOmf201"};  // cSetInfoOmLadderV units
constexpr std::size_t kArchiveResources = 0x60;                  // resource pointers
constexpr std::size_t kArchiveResourceCount = 0x64;
constexpr std::size_t kSetManagerGroups = 0x6C;      // layout per group
constexpr std::size_t kSetManagerGroupCount = 0x60;  // size of that array

// More classes those layouts build (developer "layoutclasses"; tried for s114's uOm08f0).
std::vector<std::string> g_layoutClasses;

bool IsLadderClass(const std::string& cls) {
    for (const char* ladder : kLadderClasses) {
        if (cls == ladder) return true;
    }
    std::lock_guard<std::mutex> lock(g_layoutMutex);
    return std::find(g_layoutClasses.begin(), g_layoutClasses.end(), cls) != g_layoutClasses.end();
}

// The resource's extension ("lot" for a layout), or nullptr.
const char* ResourceExtension(std::uintptr_t resource) {
    __try {
        const auto vtable = *reinterpret_cast<std::uintptr_t*>(resource);
        return reinterpret_cast<ExtensionFn>(*reinterpret_cast<std::uintptr_t*>(vtable + 0x18))(resource);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool RegisterLayout(std::uintptr_t layout) {
    __try {
        reinterpret_cast<RegisterLayoutFn>(re5::addr::kFnRegisterLayout)(layout);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The object group sObjModel filed `layout` at, or -1.
int ObjectGroupOf(std::uintptr_t manager, std::uintptr_t layout) {
    const auto groups = manager ? ReadOr<std::uintptr_t>(manager + kSetManagerGroups, 0) : 0;
    const int count = groups ? std::min(ReadOr<std::int32_t>(manager + kSetManagerGroupCount, 0), 256) : 0;
    for (int g = 0; g < count; ++g) {
        if (ReadOr<std::uintptr_t>(groups + g * 4, 0) == layout) return g;
    }
    return -1;
}

std::string LowerName(const std::string& path) {
    const auto slash = path.find_last_of("\\/");
    std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return name;
}

void __fastcall StageLayoutsDetour(std::uintptr_t self, void*, std::uintptr_t archive) {
    g_origStageLayouts(self, archive);
    std::vector<std::string> wanted;
    {
        std::lock_guard<std::mutex> lock(g_layoutMutex);
        wanted = g_stageLayouts;
    }
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kObjModelManager, 0);
    if (wanted.empty() || !archive || !manager) return;
    const auto list = ReadOr<std::uintptr_t>(archive + kArchiveResources, 0);
    const int count = list ? std::min(ReadOr<std::int32_t>(archive + kArchiveResourceCount, 0), 8192) : 0;
    for (int i = 0; i < count; ++i) {
        const auto resource = ReadOr<std::uintptr_t>(list + i * 4, 0);
        if (!resource) continue;
        const std::string name = LowerName(ReadCString(resource + 4, 128));
        if (std::find(wanted.begin(), wanted.end(), name) == wanted.end()) continue;
        const char* extension = ResourceExtension(resource);
        if (extension == nullptr || ReadCString(reinterpret_cast<std::uintptr_t>(extension), 8) != "lot") continue;
        if (ObjectGroupOf(manager, resource) >= 0) continue;  // filed already (the campaign's own load)
        if (!RegisterLayout(resource)) {
            RM_LOGE("world: campaign layout %s could not be filed", name.c_str());
            continue;
        }
        const int group = ObjectGroupOf(manager, resource);
        RM_LOGI("world: campaign layout %s filed as object set %d (%d records; only its ladders are built)", name.c_str(), group,
                group >= 0 ? RecordCount(manager, group) : 0);
        if (group < 0) continue;
        std::lock_guard<std::mutex> lock(g_layoutMutex);
        g_addedLayouts.erase(std::remove_if(g_addedLayouts.begin(), g_addedLayouts.end(),
                                            [&](const AddedLayout& a) { return a.group == group; }),
                             g_addedLayouts.end());
        g_addedLayouts.push_back({group, resource});
    }
}

// A set record's own name (cSetInfo +0x04 mName, an MtString: its text at +8), as
// `om020eL_IDo00_U006` (an instance model: its model, its layout, its number).
std::string RecordName(std::uintptr_t manager, int group, int id) {
    const std::uintptr_t record = Record(manager, group, id);
    const auto descriptor = record ? ReadOr<std::uintptr_t>(record + 0x10, 0) : 0;
    const auto name = descriptor ? ReadOr<std::uintptr_t>(descriptor + 0x04, 0) : 0;
    return name ? ReadCString(name + 8, 64) : std::string();
}

// Models not built (developer "hidemodels", name prefixes in lower case). Research only: hiding
// the Spencer Mansion's doors (om020x, om0210) removed their models but not their collision (the
// player and the Majini still stop at the doorways, 2026-11-18).
std::vector<std::string> g_hiddenModels;
std::atomic<int> g_hiddenRecords{0};

bool IsHiddenModel(std::uintptr_t manager, int group, int id) {
    std::vector<std::string> hidden;
    {
        std::lock_guard<std::mutex> lock(g_layoutMutex);
        if (g_hiddenModels.empty()) return false;
        hidden = g_hiddenModels;
    }
    std::string name = RecordName(manager, group, id);
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (const std::string& prefix : hidden) {
        if (!name.empty() && name.rfind(prefix, 0) == 0) return true;
    }
    return false;
}

// Whether the object set `group` is one the mod filed (and still holds that layout).
bool IsAddedGroup(std::uintptr_t manager, int group) {
    const auto groups = ReadOr<std::uintptr_t>(manager + kSetManagerGroups, 0);
    const auto current = groups && group >= 0 && group < 256 ? ReadOr<std::uintptr_t>(groups + group * 4, 0) : 0;
    std::lock_guard<std::mutex> lock(g_layoutMutex);
    for (const AddedLayout& a : g_addedLayouts) {
        if (a.group == group) return current != 0 && current == a.layout;
    }
    return false;
}

template <int M>
std::uintptr_t __fastcall SetSpawnDetour(std::uintptr_t self, void*, int group, int id) {
    if constexpr (M == 0) {
        if (g_blockChests.load() && RecordClass(self, group, id) == kChestClass) {
            if (g_blockedChests.fetch_add(1) < 2) RM_LOGI("world: the stage's own time bonus (set %d id %d) not created", group, id);
            return 0;
        }
        if (IsHiddenModel(self, group, id)) {
            if (g_hiddenRecords.fetch_add(1) < 64) {
                RM_LOGI("world: %s (set %d id %d) not built: the map hides it", RecordName(self, group, id).c_str(), group, id);
            }
            return 0;
        }
        if (IsAddedGroup(self, group)) {
            const std::string cls = RecordClass(self, group, id);
            if (!IsLadderClass(cls)) {
                if (g_refusedRecords.fetch_add(1) < 8) {
                    RM_LOGI("world: %s (campaign layout, set %d id %d) not built: only its ladders are", cls.c_str(), group, id);
                }
                return 0;
            }
        }
    }
    const std::uintptr_t unit = g_origSetSpawn[M](self, group, id);
    if (unit && g_survey.load()) LogObject(M, self, group, id, unit);
    return unit;
}

// Developer: units of one class sItem creates are collected (the twin guns spike's shots).
std::mutex g_watchMutex;
std::string g_watchClass;
std::vector<std::uintptr_t> g_watched;

template <int M>
std::uintptr_t __fastcall CreateDetour(std::uintptr_t self, void*, std::uintptr_t dti, int group, int mode, int flag) {
    const std::uintptr_t unit = g_origCreate[M](self, dti, group, mode, flag);
    if constexpr (M == 1) {
        if (unit) {
            std::lock_guard<std::mutex> lock(g_watchMutex);
            if (!g_watchClass.empty() && g_watched.size() < 256 && DtiName(dti) == g_watchClass) g_watched.push_back(unit);
        }
    }
    if (g_survey.load()) {
        RM_LOGI("world create: %s (%s) group %d mode %d flag %d -> %08X", DtiName(dti).c_str(), kManagerNames[M], group,
                mode, flag, static_cast<unsigned>(unit));
    }
    return unit;
}

// A build's drops (M8, Safari Chris: mines; style perks): what the player picks up from the
// ground is changed before the game's own pickup takes it (DropRules).
using PickUpFn = int(__thiscall*)(std::uintptr_t self, std::uintptr_t player, int handle);
using ItemFromHandleFn = std::uintptr_t(__thiscall*)(std::uintptr_t itemManager, int handle);
PickUpFn g_origPickUp = nullptr;
std::mutex g_dropMutex;
DropRules g_drops;
constexpr std::size_t kGroundItemId = ground_item::kId;        // uint16
constexpr std::size_t kGroundItemCount = ground_item::kCount;  // int32 (-1: the item record's pickup amount)
constexpr std::size_t kGroundItemPart = ground_item::kPart;    // what kFnItemFromHandle answers is its unit's +0x1A80 (0x007BEA20)
static_assert(ground_item::kParent == re5::off::kUnitAttachParent && ground_item::kPlace == re5::off::kUnitPosition);
constexpr auto ReadItem = [](std::uintptr_t address, auto& value) { return SafeRead(address, value); };

std::uintptr_t GroundItem(int handle) {
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kItemManager, 0);
    if (!manager) return 0;
    __try {
        return reinterpret_cast<ItemFromHandleFn>(re5::addr::kFnItemFromHandle)(manager, handle);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// Items the copy of the other PC's player takes into its bag (kFnPickUpItem needs room for them): ammo, recovery items and the
// throwables (hand, incendiary and flash grenades, the mine). Treasures, Bonus Time and the like never need room; a gun on a
// rack may stay where it is for the player who took it too.
bool NeedsRoom(std::uint16_t id) {
    const int category = id >> 8;
    return category == 2 || category == 3 || (id >= 0x0106 && id <= 0x0108) || id == 0x010A;
}

bool TakeItemOff(int handle) {
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kItemManager, 0);
    if (!manager) return false;
    __try {
        reinterpret_cast<void(__thiscall*)(std::uintptr_t, int, bool)>(re5::addr::kFnItemTakeOff)(manager, handle, true);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Whether `unit` still holds network slot `net` of sItem's table: 0x007F3A80, the item's way out, frees it (re5_layout.h
// kFnItemTakeOff), while kFnItemFromHandle goes on finding the item until the manager's next pass.
bool HoldsNetSlot(std::uintptr_t unit, std::uint32_t net) {
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kItemManager, 0);
    const auto table = manager ? ReadOr<std::uintptr_t>(manager + re5::off::kItemNetTable, 0) : 0;
    if (!table || !net || net >= ReadOr<std::uint32_t>(manager + re5::off::kItemNetCount, 0)) return false;
    return ReadOr<std::uintptr_t>(table + net * re5::off::kItemNetSlot + re5::off::kItemNetSlotUnit, 0) == unit;
}

std::atomic<int> g_partnerTakesCleared{0};

std::atomic<int> g_bonusItem{-1};
std::mutex g_bonusMutex;
std::vector<BonusPickup> g_bonusPickups;
int g_bonusHandle = -1;
DWORD g_bonusAt = 0;
int g_bonusPlaceGuessed = 0;

int __fastcall PickUpDetour(std::uintptr_t self, void*, std::uintptr_t player, int handle) {
    // Bonus Time picked up (its id before a rule could change it; one pickup of a handle within a second counts once).
    if (const int watched = g_bonusItem.load(); watched >= 0 && player) {
        if (const std::uintptr_t item = GroundItem(handle); item && ReadOr<std::uint16_t>(item + kGroundItemId, 0xFFFF) == watched) {
            std::lock_guard<std::mutex> lock(g_bonusMutex);
            const DWORD tick = GetTickCount();
            if (handle != g_bonusHandle || tick - g_bonusAt > 1000) {
                g_bonusHandle = handle;
                g_bonusAt = tick;
                BonusPickup taken{player};
                // The item's unit's place, not its ground part's (ground_item.h): online, the place says which one was taken.
                bool own = false;
                taken.at = ground_item::PickedFrom(item, player, ReadItem, &own);
                if (!own && ++g_bonusPlaceGuessed <= 20) {
                    RM_LOGW("world: the Bonus Time item %08X taken by %08X has no place to read; the player's taken for it (%.0f %.0f %.0f)",
                            static_cast<unsigned>(ground_item::Unit(item)), static_cast<unsigned>(player), taken.at[0], taken.at[1], taken.at[2]);
                }
                if (g_bonusPickups.size() < 8) g_bonusPickups.push_back(taken);
            }
        }
    }
    DropRules rules;
    {
        std::lock_guard<std::mutex> lock(g_dropMutex);
        rules = g_drops;
    }
    const bool any = rules.all >= 0 || rules.heldAmmo != nullptr || !rules.swaps.empty() || rules.ownAmmo != nullptr;
    if (any && player && player == engine::LocalPlayer()) {
        if (const std::uintptr_t item = GroundItem(handle)) {
            const std::uint16_t id = ReadOr<std::uint16_t>(item + kGroundItemId, 0xFFFF);
            const int category = id >> 8;
            int to = -1;
            int count = -1;  // the new item's own pickup amount
            const char* why = "";
            for (const auto& [from, swapped] : rules.swaps) {
                if (from == id) {
                    to = swapped;
                    why = "a perk's swap";
                }
            }
            if (to < 0 && rules.all >= 0 && id != 0xFFFF && id != rules.all &&
                (category == 2 || category == 3 || (id >= 0x0106 && id <= 0x0108))) {
                to = rules.all;
                count = 1;
                why = "the build's drops";
            }
            if (to < 0 && rules.heldAmmo != nullptr && id != 0xFFFF && (category == 2 || category == 3)) {
                const std::uint32_t ammo = rules.heldAmmo();
                if (ammo != 0 && ammo != id) {
                    to = static_cast<int>(ammo);
                    why = "ammo for the gun in hand";
                }
            }
            if (to < 0 && rules.ownAmmo != nullptr && id != 0xFFFF && category == 2) {
                const std::uint32_t ammo = rules.ownAmmo(id);
                if (ammo != 0 && ammo != id) {
                    to = static_cast<int>(ammo);
                    why = "the partner's ammo, as ammo for the player's guns";
                }
            }
            if (to >= 0 && SafeStore<std::uint16_t>(item + kGroundItemId, static_cast<std::uint16_t>(to))) {
                SafeStore<std::int32_t>(item + kGroundItemCount, count);
                RM_LOGI("world: picked up %04X, given as %04X (%s)", id, static_cast<unsigned>(to), why);
            }
        }
    }
    // Online the partner's pickup on their PC comes here as their copy's (control 2) through this same call (re5_layout.h
    // kFnItemTakeOff). The game takes the item off this PC's ground only when the copy's bag here has room for it, and that bag
    // follows the partner's own a moment late: a herb they took with 9 cells full a second before (one of them given away or
    // swapped) stayed on this PC's ground, and nobody here could take it (2026-12-22, MrPatriot). An item the copy took none of
    // (it still holds its network slot, its count as before) is taken away: the partner has it. A part taken is left as the
    // game leaves it.
    std::uint16_t partnerTook = 0xFFFF;
    std::uintptr_t partnerUnit = 0;
    std::uint32_t partnerNet = 0;
    std::int32_t partnerCount = 0;
    if (rules.clearPartnerTakes && player && player != engine::LocalPlayer() && engine::Caps().itemTakeOff &&
        ReadOr<std::int32_t>(player + re5::off::kPlayerControl, -1) == 2) {
        if (const std::uintptr_t item = GroundItem(handle)) {
            partnerTook = ReadOr<std::uint16_t>(item + kGroundItemId, 0xFFFF);
            partnerUnit = item - kGroundItemPart;
            partnerNet = ReadOr<std::uint32_t>(partnerUnit + re5::off::kItemNetId, 0);
            partnerCount = ReadOr<std::int32_t>(item + kGroundItemCount, -1);
            if (!HoldsNetSlot(partnerUnit, partnerNet)) partnerTook = 0xFFFF;  // no slot to tell by: left to the game
        }
    }
    const int result = g_origPickUp(self, player, handle);
    if (partnerTook != 0xFFFF && NeedsRoom(partnerTook) && HoldsNetSlot(partnerUnit, partnerNet) &&
        ReadOr<std::int32_t>(partnerUnit + kGroundItemPart + kGroundItemCount, -2) == partnerCount) {
        const bool off = TakeItemOff(handle);
        if (++g_partnerTakesCleared <= 40) {
            RM_LOGI("world: the partner took %04X on their PC; their copy here had no room for any of it, so the game left it on this PC's "
                    "ground: %s",
                    partnerTook, off && !HoldsNetSlot(partnerUnit, partnerNet) ? "taken away" : "not taken away (refused)");
        }
    }
    return result;
}

// The Quartermaster's Bet (round_bet.h): sItem's ground item from a descriptor (re5::addr::kFnItemFromDesc, every ground item
// the game makes) answers 0 for ammo or healing items while the bet's drops are off. Every caller takes a 0 as "none made";
// the player's own discard (its call returns to kItemDiscardReturn, its slot already emptied) is never left out.
using ItemFromDescFn = std::uintptr_t(__thiscall*)(std::uintptr_t self, std::uintptr_t desc, int a, int b, int c, int d, int e);
ItemFromDescFn g_origItemFromDesc = nullptr;
std::atomic<bool> g_blockAmmo{false};
std::atomic<bool> g_blockHealing{false};
std::atomic<int> g_blockedDrops{0};
std::atomic<int> g_teamDrops{0};
constexpr std::size_t kDescItemId = 0x76;  // uint16, as a ground item's (kGroundItemId)
constexpr std::size_t kDescItemCount = 0x78;  // int32, as a ground item's (kGroundItemCount; -1: the record's own amount)
constexpr std::size_t kDescPosition = 0x10;
constexpr std::size_t kSetInfoItemDesc = 0x70;  // cSetInfoItem: its item part, the descriptor

// What the stage's maker put on its floor and in its crates (floor_pickups.h): the records are read anew for each item asked
// about, so nothing is kept between two stages; a map has at most a few hundred.
std::mutex g_floorMutex;
floorpickups::Rule g_floorRule;
floorpickups::Plan g_floorPlan;  // the last one said in the log
std::atomic<int> g_floorOut{0};

std::vector<floorpickups::Pickup> SetItems(std::uintptr_t manager) {
    std::vector<floorpickups::Pickup> items;
    const int count = std::clamp(RecordCount(manager, 0), 0, 2048);
    items.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        floorpickups::Pickup p;
        p.id = 0xFFFF;  // a record that is no item: neither counted nor left out
        const std::uintptr_t record = Record(manager, 0, i);
        if (const std::uintptr_t info = record ? ReadOr<std::uintptr_t>(record + 0x10, 0) : 0) {
            const std::uintptr_t desc = info + kSetInfoItemDesc;
            p.id = ReadOr<std::uint16_t>(desc + kDescItemId, 0xFFFF);
            for (std::size_t k = 0; k < 3; ++k) p.pos[k] = ReadOr<float>(desc + kDescPosition + 4 * k, 0.0f);
        }
        items.push_back(p);
    }
    return items;
}

// Whether the stage's own pickup `id`, its record's number `record`, is left out.
bool FloorLeavesOut(std::uintptr_t manager, std::uint16_t id, int record) {
    std::lock_guard<std::mutex> lock(g_floorMutex);
    if (!g_floorRule.Any() || id == 0xFFFF) return false;
    if (!g_floorRule.Capped()) return floorpickups::KindOf(id) == floorpickups::Kind::Gun;
    const floorpickups::Plan plan = floorpickups::PlanOf(SetItems(manager), g_floorRule);
    if (!(plan == g_floorPlan)) {
        g_floorPlan = plan;
        RM_LOGI("world: this map's own pickups: %d of its %d grenades and %d of its %d herbs stay; its %d guns, %d ammo boxes and %d sprays do not",
                plan.grenadesKept, plan.grenades, plan.herbsKept, plan.herbs, plan.guns, plan.ammo, plan.sprays);
    }
    return plan.Out(record);
}

std::uintptr_t __fastcall ItemFromDescDetour(std::uintptr_t self, void*, std::uintptr_t desc, int a, int b, int c, int d, int e) {
    const auto caller = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    if (desc && engine::Caps().itemSets && (caller == re5::addr::kItemSetSpawnReturn || caller == re5::addr::kItemOfUnitReturn)) {
        const std::uint16_t id = ReadOr<std::uint16_t>(desc + kDescItemId, 0xFFFF);
        if (FloorLeavesOut(self, id, d)) {
            const int n = ++g_floorOut;
            if (n <= 40) {
                RM_LOGI("world: the map's own %04X (%s, record %d) left out", id,
                        caller == re5::addr::kItemSetSpawnReturn ? "on the floor" : "in a crate", d);
            }
            return 0;
        }
    }
    const bool ammo = g_blockAmmo.load(), healing = g_blockHealing.load();
    if ((ammo || healing) && desc && caller != re5::addr::kItemDiscardReturn) {
        const std::uint16_t id = ReadOr<std::uint16_t>(desc + kDescItemId, 0xFFFF);
        if (roundbet::Blocks(ammo, healing, id)) {
            const int n = ++g_blockedDrops;
            if (n <= 40) RM_LOGI("world: a drop of %04X left out (the Quartermaster's Bet: no %s drops)", id, (id >> 8) == 2 ? "ammo" : "herb");
            return 0;
        }
    }
    // The game's own drops (an enemy's, the drop roll's, Uroboros Aheri's slime's): ammo no gun of the team takes is made as
    // theirs (DropRules::dropAmmo). Their descriptors are on their callers' stacks; its id and amount are put back all the same
    // once the item is made (the item keeps its own copy).
    std::uint32_t (*dropAmmo)(std::uint32_t) = nullptr;
    if (desc && engine::Caps().teamDrops &&
        (caller == re5::addr::kEnemyDropReturn || caller == re5::addr::kDropRollReturn || caller == re5::addr::kSlimeDropReturn)) {
        std::lock_guard<std::mutex> lock(g_dropMutex);
        dropAmmo = g_drops.dropAmmo;
    }
    if (dropAmmo != nullptr) {
        const std::uint16_t id = ReadOr<std::uint16_t>(desc + kDescItemId, 0xFFFF);
        const std::int32_t count = ReadOr<std::int32_t>(desc + kDescItemCount, -1);
        const std::uint32_t to = (id >> 8) == 2 && id != 0xFFFF ? dropAmmo(id) : 0;
        if (to != 0 && to != id && (to >> 8) == 2 && SafeStore<std::uint16_t>(desc + kDescItemId, static_cast<std::uint16_t>(to))) {
            SafeStore<std::int32_t>(desc + kDescItemCount, -1);
            const std::uintptr_t made = g_origItemFromDesc(self, desc, a, b, c, d, e);
            SafeStore<std::uint16_t>(desc + kDescItemId, id);
            SafeStore<std::int32_t>(desc + kDescItemCount, count);
            if (++g_teamDrops <= 40) {
                RM_LOGI("world: %s of %04X x%d made as %04X in its own amount (no gun of the team takes %04X)%s",
                        caller == re5::addr::kEnemyDropReturn ? "an enemy's drop" : caller == re5::addr::kDropRollReturn ? "a drop" : "a slime's drop",
                        id, count, static_cast<unsigned>(to), id, made ? "" : "; the game made none");
            }
            return made;
        }
    }
    return g_origItemFromDesc(self, desc, a, b, c, d, e);
}

using CtorFn = std::uintptr_t(__thiscall*)(std::uintptr_t self);
CtorFn g_origHourGlassCtor = nullptr;

// Survey: who constructs a time-bonus statue (code addresses found on the stack above us).
std::uintptr_t __fastcall HourGlassCtorDetour(std::uintptr_t self, void*) {
    const std::uintptr_t result = g_origHourGlassCtor(self);
    if (g_survey.load()) {
        const auto* frame = reinterpret_cast<const std::uintptr_t*>(_AddressOfReturnAddress());
        std::string callers;
        int found = 0;
        for (int i = 0; i < 96 && found < 10; ++i) {
            std::uintptr_t value = 0;
            if (!SafeRead(reinterpret_cast<std::uintptr_t>(frame + i), value)) break;
            if (value >= 0x00401000 && value < 0x00F4A000) {
                char buf[12];
                std::snprintf(buf, sizeof(buf), " %08X", static_cast<unsigned>(value));
                callers += buf;
                ++found;
            }
        }
        RM_LOGI("world survey: uOmHourGlass constructed at %08X; stack code addresses:%s", static_cast<unsigned>(self),
                callers.c_str());
    }
    return result;
}

bool Queue(std::uintptr_t address, void* detour, void** original, const char* what) {
    auto* target = reinterpret_cast<void*>(address);
    MH_STATUS status = CreateHookWaiting(target, detour, original);
    if (status == MH_OK) status = MH_QueueEnableHook(target);
    if (status != MH_OK) {
        RM_LOGE("world: hook %s at 0x%08X failed: %s", what, static_cast<unsigned>(address), MH_StatusToString(status));
        return false;
    }
    return true;
}

}  // namespace

bool Install() {
    if (!engine::Caps().worldObjects) {
        RM_LOGW("world: object manager signatures missing; no object hooks");
        return false;
    }
    const bool ok = Queue(re5::addr::kFnObjSetSpawn, reinterpret_cast<void*>(&SetSpawnDetour<0>),
                          reinterpret_cast<void**>(&g_origSetSpawn[0]), "sObjModel set spawn") &&
                    Queue(re5::addr::kFnObjCreate, reinterpret_cast<void*>(&CreateDetour<0>),
                          reinterpret_cast<void**>(&g_origCreate[0]), "sObjModel::Create") &&
                    Queue(re5::addr::kFnItemSetSpawn, reinterpret_cast<void*>(&SetSpawnDetour<1>),
                          reinterpret_cast<void**>(&g_origSetSpawn[1]), "sItem set spawn") &&
                    Queue(re5::addr::kFnItemCreate, reinterpret_cast<void*>(&CreateDetour<1>),
                          reinterpret_cast<void**>(&g_origCreate[1]), "sItem::Create") &&
                    Queue(re5::addr::kFnHourGlassCtor, reinterpret_cast<void*>(&HourGlassCtorDetour),
                          reinterpret_cast<void**>(&g_origHourGlassCtor), "uOmHourGlass constructor");
    g_available = ok;
    if (g_available) RM_LOGI("world: hooks on the set spawns and creates of sObjModel and sItem queued");
    // A campaign area's ladders: only with the set spawn's filter (the layouts hold more than ladders).
    if (ok && engine::Caps().stageLayouts &&
        Queue(re5::addr::kFnStageLayouts, reinterpret_cast<void*>(&StageLayoutsDetour),
              reinterpret_cast<void**>(&g_origStageLayouts), "the area load's layout pass")) {
        RM_LOGI("world: hook on the area load's layout pass queued (campaign ladders)");
    }
    if (engine::Caps().pickupItem && Queue(re5::addr::kFnPickUpItem, reinterpret_cast<void*>(&PickUpDetour),
                                           reinterpret_cast<void**>(&g_origPickUp), "item pickup")) {
        RM_LOGI("world: hook on the item pickup queued (a build's drops)");
    }
    if (engine::Caps().itemDrops && Queue(re5::addr::kFnItemFromDesc, reinterpret_cast<void*>(&ItemFromDescDetour),
                                          reinterpret_cast<void**>(&g_origItemFromDesc), "ground items from a descriptor")) {
        RM_LOGI("world: hook on the ground items' make queued (the Quartermaster's Bet's drops)");
    } else if (!engine::Caps().itemDrops) {
        RM_LOGW("world: ground item make signatures missing; the Quartermaster's Bet cannot turn drops off");
    }
    return g_available;
}

void SetDropBlock(bool ammo, bool healing) {
    const bool was = g_blockAmmo.exchange(ammo), wasHealing = g_blockHealing.exchange(healing);
    if (was == ammo && wasHealing == healing) return;
    if (!ammo && !healing) {
        RM_LOGI("world: drops back to the game's own (%d left out while off)", g_blockedDrops.exchange(0));
        return;
    }
    g_blockedDrops = 0;
    RM_LOGI("world: no %s drops from now (the Quartermaster's Bet)%s", ammo && healing ? "ammo or herb" : ammo ? "ammo" : "herb",
            g_origItemFromDesc ? "" : "; the hook is not in, they still drop");
}

int BlockedDrops() { return g_blockedDrops.load(); }

void SetFloorRule(const floorpickups::Rule& rule) {
    std::lock_guard<std::mutex> lock(g_floorMutex);
    if (rule == g_floorRule) return;
    g_floorRule = rule;
    g_floorPlan = {};
    g_floorOut = 0;
    const char* off = !g_origItemFromDesc || !engine::Caps().itemSets ? "; the hook is not in, they stay" : "";
    if (!rule.Any()) {
        RM_LOGI("world: the maps' own pickups are the game's again%s", off);
    } else if (!rule.Capped()) {
        RM_LOGI("world: no guns on the maps' floors or in their crates from the next load%s", off);
    } else {
        RM_LOGI("world: a fan-made map next: no guns, ammo or sprays of its own, at most %d grenades and %d herbs%s", rule.grenades, rule.herbs, off);
    }
}

bool Available() { return g_available.load(); }

void SetDropRules(const DropRules& rules) {
    std::lock_guard<std::mutex> lock(g_dropMutex);
    const bool changed = rules.all != g_drops.all || rules.heldAmmo != g_drops.heldAmmo || rules.swaps != g_drops.swaps ||
                         rules.ownAmmo != g_drops.ownAmmo || rules.dropAmmo != g_drops.dropAmmo ||
                         rules.clearPartnerTakes != g_drops.clearPartnerTakes;
    g_drops = rules;
    if (!changed) return;
    std::string swaps;
    for (const auto& [from, to] : rules.swaps) {
        char buf[24];
        std::snprintf(buf, sizeof(buf), " %04X->%04X", from, to);
        swaps += buf;
    }
    RM_LOGI("world: drops: %s%s%s%s%s%s", rules.all >= 0 ? ("every one item " + std::to_string(rules.all)).c_str() : "the game's own",
            rules.heldAmmo != nullptr ? ", ammo and recovery items as ammo for the gun in hand" : "",
            swaps.empty() ? "" : (", swaps" + swaps).c_str(),
            rules.ownAmmo != nullptr ? ", while a partner is out or online ammo no gun of the player's takes as theirs" : "",
            rules.dropAmmo == nullptr ? ""
            : !engine::Caps().teamDrops ? "; the game's own ammo drops as they come (their calls not found)"
                                         : "; while a partner is out or online (made by the host), the game's own ammo drops only for the team's guns",
            !rules.clearPartnerTakes ? ""
            : engine::Caps().itemTakeOff ? "; what the partner takes leaves this PC's ground"
                                         : "; what the partner takes may stay on this PC's ground (the call is not found)");
}

void SetSurvey(bool on) { g_survey = on; }

void SetLayoutClasses(const std::vector<std::string>& classes) {
    std::lock_guard<std::mutex> lock(g_layoutMutex);
    if (classes == g_layoutClasses) return;
    g_layoutClasses = classes;
    std::string line;
    for (const std::string& n : g_layoutClasses) line += " " + n;
    RM_LOGI("world: campaign layouts also build:%s", line.empty() ? " nothing more" : line.c_str());
}

void SetHiddenModels(const std::vector<std::string>& prefixes) {
    std::vector<std::string> lower;
    for (std::string p : prefixes) {
        std::transform(p.begin(), p.end(), p.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (!p.empty()) lower.push_back(p);
    }
    std::lock_guard<std::mutex> lock(g_layoutMutex);
    if (lower == g_hiddenModels) return;
    g_hiddenModels = std::move(lower);
    g_hiddenRecords = 0;
    std::string line;
    for (const std::string& n : g_hiddenModels) line += " " + n;
    RM_LOGI("world: models hidden on the next loads:%s", line.empty() ? " none" : line.c_str());
}

void SetStageLayouts(const std::vector<std::string>& names) {
    std::vector<std::string> lower;
    for (const std::string& n : names) lower.push_back(LowerName(n));
    std::lock_guard<std::mutex> lock(g_layoutMutex);
    if (lower == g_stageLayouts) return;
    g_stageLayouts = std::move(lower);
    g_addedLayouts.clear();
    g_refusedRecords = 0;
    std::string line;
    for (const std::string& n : g_stageLayouts) line += " " + n;
    RM_LOGI("world: campaign layouts for the next loads:%s", line.empty() ? " none" : line.c_str());
}

void WatchCreated(const std::string& cls) {
    std::lock_guard<std::mutex> lock(g_watchMutex);
    g_watchClass = cls;
    g_watched.clear();
}

std::vector<std::uintptr_t> TakeCreated() {
    std::lock_guard<std::mutex> lock(g_watchMutex);
    std::vector<std::uintptr_t> out;
    out.swap(g_watched);
    return out;
}

int DumpSetRecords() {
    if (!g_available.load()) return 0;
    struct Manager {
        const char* name;
        std::uintptr_t instance;
    };
    const Manager managers[] = {{"sEnemy", re5::addr::kSEnemyInstance}, {"sObjModel", re5::addr::kObjModelManager},
                                {"sItem", re5::addr::kItemManager}};
    int logged = 0;
    for (const Manager& m : managers) {
        const auto manager = ReadOr<std::uintptr_t>(m.instance, 0);
        const int groups = manager ? std::min(ReadOr<std::int32_t>(manager + 0x60, 0), 256) : 0;
        for (int group = 0; group < groups; ++group) {
            const int count = std::min(RecordCount(manager, group), 2048);
            for (int id = 0; id < count; ++id) {
                const std::uintptr_t record = Record(manager, group, id);
                if (!record) continue;
                const auto holder = ReadOr<std::uintptr_t>(record + 0xC, 0);
                const auto descriptor = ReadOr<std::uintptr_t>(record + 0x10, 0);
                RM_LOGI("setdump: %s set %d id %d %s %s (%s) at %.1f %.1f %.1f", m.name, group, id,
                        holder ? ReadCString(holder + 8, 64).c_str() : "?", RecordName(manager, group, id).c_str(),
                        descriptor ? engine::ClassName(descriptor).c_str() : "no descriptor",
                        descriptor ? ReadOr<float>(descriptor + re5::off::kSetInfoPosition, 0.0f) : 0.0f,
                        descriptor ? ReadOr<float>(descriptor + re5::off::kSetInfoPosition + 4, 0.0f) : 0.0f,
                        descriptor ? ReadOr<float>(descriptor + re5::off::kSetInfoPosition + 8, 0.0f) : 0.0f);
                ++logged;
            }
        }
    }
    RM_LOGI("setdump: %d records", logged);
    return logged;
}

std::vector<NearObject> ObjectsNear(const float pos[3], float radius, std::size_t max) {
    std::vector<NearObject> out;
    if (!g_available.load()) return out;
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kObjModelManager, 0);
    const int groups = manager ? std::min(ReadOr<std::int32_t>(manager + kSetManagerGroupCount, 0), 256) : 0;
    for (int group = 0; group < groups; ++group) {
        const int count = std::min(RecordCount(manager, group), 2048);
        for (int id = 0; id < count; ++id) {
            const std::uintptr_t record = Record(manager, group, id);
            const auto descriptor = record ? ReadOr<std::uintptr_t>(record + 0x10, 0) : 0;
            if (!descriptor) continue;
            NearObject o;
            o.name = RecordName(manager, group, id);
            if (o.name.empty()) continue;
            for (int k = 0; k < 3; ++k) o.pos[k] = ReadOr<float>(descriptor + re5::off::kSetInfoPosition + 4 * k, 0.0f);
            const float dx = o.pos[0] - pos[0], dy = o.pos[1] - pos[1], dz = o.pos[2] - pos[2];
            o.distance = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (o.distance > radius) continue;
            o.infoClass = engine::ClassName(descriptor);
            out.push_back(std::move(o));
        }
    }
    std::sort(out.begin(), out.end(), [](const NearObject& a, const NearObject& b) { return a.distance < b.distance; });
    if (out.size() > max) out.resize(max);
    return out;
}

void WatchBonusItem(int id) { g_bonusItem.store(id); }

std::vector<BonusPickup> TakeBonusPickups() {
    std::lock_guard<std::mutex> lock(g_bonusMutex);
    return std::exchange(g_bonusPickups, {});
}

void BlockNativeChests(bool blocked) {
    if (g_blockChests.exchange(blocked) != blocked) {
        RM_LOGI("world: the stage's own time bonuses %s", blocked ? "blocked" : "allowed");
        if (!blocked) g_blockedChests = 0;
    }
}

std::uintptr_t PlaceChest(const float pos[3], int seconds) {
    if (!g_available.load()) return 0;
    // Creating a class whose models the stage did not load hangs the game.
    if (resources::Available() && !resources::ArchiveLoaded(kChestClass)) {
        RM_LOGW("world: %s is not loaded on this stage; chest not placed", kChestClass);
        return 0;
    }
    const std::uintptr_t unit = PlaceNative(pos, seconds);
    if (unit) {
        RM_LOGI("world: chest %s %08X at %.0f %.0f %.0f | +6 %u +20 %u +120 %d +124 %d +128 %d +D78 %d +FAC %u +1364 %d",
                engine::ClassName(unit).c_str(), static_cast<unsigned>(unit), pos[0], pos[1], pos[2],
                ReadOr<std::uint8_t>(unit + 6, 0), ReadOr<std::uint16_t>(unit + 0x20, 0), ReadOr<std::int32_t>(unit + 0x120, 0),
                ReadOr<std::int32_t>(unit + 0x124, 0), ReadOr<std::int32_t>(unit + 0x128, 0), ReadOr<std::int32_t>(unit + 0xD78, 0),
                ReadOr<std::uint8_t>(unit + 0xFAC, 0), ReadOr<std::int16_t>(unit + 0x1364, 0));
    } else {
        RM_LOGW("world: chest at %.0f %.0f %.0f not placed", pos[0], pos[1], pos[2]);
    }
    return unit;
}

namespace {

using ItemMakeAtFn = std::uintptr_t(__thiscall*)(std::uintptr_t self, const float* pos, const float* rot, int id, int flag, int count,
                                                int effect, float life, int a, int b);
constexpr int kHourglassItem = 0x0608;
constexpr float kHourglassScale = 2.0f;  // the Mercenaries maps' own records'

std::string Signed(float v) {
    char text[24];
    std::snprintf(text, sizeof(text), "%+.1f", v);
    return text;
}

std::uintptr_t MakeHourglass(const float* pos, const float* rot) {
    __try {
        const auto manager = *reinterpret_cast<std::uintptr_t*>(re5::addr::kItemManager);
        if (!manager) return 0;
        // As the game's one caller passes them (re5_layout.h kFnItemMakeAt): no flag, the record's amount, no end.
        const std::uintptr_t unit =
            reinterpret_cast<ItemMakeAtFn>(re5::addr::kFnItemMakeAt)(manager, pos, rot, kHourglassItem, -1, -1, 1, -1.0f, 0, 0xFF);
        if (!unit) return 0;
        for (int k = 0; k < 3; ++k) *reinterpret_cast<float*>(unit + re5::off::kUnitScale + k * 4) = kHourglassScale;
        return unit;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// Out of sItem's network table (kFnItemNetFree); true when the item has no slot of it any more.
bool LeaveItemNetwork(std::uintptr_t unit) {
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kItemManager, 0);
    const auto table = manager ? ReadOr<std::uintptr_t>(manager + re5::off::kItemNetTable, 0) : 0;
    const auto id = ReadOr<std::uint32_t>(unit + re5::off::kItemNetId, 0);
    if (!id) return true;
    if (!table || !engine::Caps().itemNet || id >= ReadOr<std::uint32_t>(manager + re5::off::kItemNetCount, 0)) return false;
    const std::uintptr_t slot = table + id * re5::off::kItemNetSlot;
    if (ReadOr<std::uintptr_t>(slot + re5::off::kItemNetSlotUnit, 0) != unit) return false;
    __try {
        *reinterpret_cast<std::uint32_t*>(unit + re5::off::kItemNetId) = 0;
        reinterpret_cast<void(__thiscall*)(std::uintptr_t, std::uintptr_t)>(re5::addr::kFnItemNetFree)(manager, slot);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// All live hourglasses, including ones whose pickup is disabled. Online cleanup still needs to find a partner's copy.
template <class F>
void EachHourglass(F&& f) {
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kItemManager, 0);
    const auto units = manager ? ReadOr<std::uintptr_t>(manager + re5::off::kItemUnits, 0) : 0;
    if (!units) return;
    const std::uint32_t count = std::min<std::uint32_t>(ReadOr<std::uint32_t>(manager + re5::off::kItemUnitCount, 0), 512);
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto unit = ReadOr<std::uintptr_t>(units + i * 4, 0);
        if (!unit || ReadOr<std::uintptr_t>(unit, 0) != re5::addr::kVtIt0608) continue;
        const std::uint32_t state = ReadOr<std::uint32_t>(unit + re5::off::kUnitState, 0) & 7;
        if (state != 1 && state != 2) continue;
        if (const auto at = ground_item::PlaceOf(unit, ReadItem)) f(unit, *at);
    }
}

bool RetireItem(std::uintptr_t unit) {
    // A unit's own way out (slot 0x30, as RetireChest's): it marks a live one for the engine's ordinary cleanup.
    constexpr std::uintptr_t retire = 0x00433C00;
    if (ReadOr<std::uintptr_t>(re5::addr::kVtIt0608 + 0x30, 0) != retire) return false;
    __try {
        reinterpret_cast<void(__thiscall*)(std::uintptr_t)>(retire)(unit);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

}  // namespace

GlassStand HourglassStand(const float spot[3]) {
    bool asked = true;
    GlassStand stand = StandGlass(spot[1], [&](StandMesh mesh, float from, float to) -> std::optional<StandHit> {
        const float a[3] = {spot[0], from, spot[2]};
        const float b[3] = {spot[0], to, spot[2]};
        const auto hit = engine::CastSegment(a, b, mesh == StandMesh::Seen ? engine::StageMesh::Seen : engine::StageMesh::Walked);
        asked = asked && hit.has_value();
        if (!hit || hit->flags == 0) return std::nullopt;
        return StandHit{hit->hit[1], (hit->surface & re5::off::kSurfaceWater) != 0};
    });
    if (asked) return stand;
    stand = {};  // the game's ray is not to be had: the spot's own height is all there is
    stand.fits = true;
    stand.y = spot[1] + kGlassLift;
    return stand;
}

std::uintptr_t PlaceHourglass(const float spot[3], const GlassStand& stand, bool online) {
    if (!engine::Caps().itemMake) {
        RM_LOGW("world: the game's ground item maker is not the one known; no hourglass placed");
        return 0;
    }
    // An item whose model the stage did not load ends the game.
    if (!resources::Available() || !resources::ArchiveLoaded(kHourglassArchive)) {
        RM_LOGW("world: %s is not loaded on this stage; hourglass not placed (%s)", kHourglassArchive,
                resources::RequestText(kHourglassArchive).c_str());
        return 0;
    }
    alignas(16) const float at[4] = {spot[0], stand.y, spot[2], 0.0f};
    alignas(16) const float rot[4] = {};
    const std::uintptr_t unit = MakeHourglass(at, rot);
    if (unit) {
        const auto floor = [&](const std::optional<float>& y) { return y ? Signed(*y - spot[1]) : std::string("none"); };
        RM_LOGI("world: hourglass %s %08X (vtable %08X) at %.0f %.0f %.0f, over the spot's height %s (the floor walked on %s, the one seen %s)",
                engine::ClassName(unit).c_str(), static_cast<unsigned>(unit), static_cast<unsigned>(ReadOr<std::uintptr_t>(unit, 0)), spot[0],
                stand.y, spot[2], Signed(stand.y - spot[1]).c_str(), floor(stand.walked).c_str(), floor(stand.seen).c_str());
        if (online && !LeaveItemNetwork(unit)) {
            // Its id could be another item's on the other PC: better none than one that takes that away.
            RM_LOGW("world: hourglass %08X keeps its place in the game's network table; taken away again", static_cast<unsigned>(unit));
            (void)RetireItem(unit);
            return 0;
        }
    } else {
        RM_LOGW("world: hourglass at %.0f %.0f %.0f not made", spot[0], stand.y, spot[2]);
    }
    return unit;
}

std::vector<std::array<float, 3>> Hourglasses(int matchGeneration) {
    std::vector<std::array<float, 3>> out;
    int inactive = 0;
    EachHourglass([&](std::uintptr_t unit, const std::array<float, 3>& at) {
        if (ground_item::PickupEnabled(unit, ReadItem)) out.push_back(at);
        else ++inactive;
    });
    static int loggedGeneration = -1;
    if (inactive && loggedGeneration != matchGeneration) {
        loggedGeneration = matchGeneration;
        RM_LOGI("hourglass signs: skipped %d inactive pickups, %zu active", inactive, out.size());
    }
    return out;
}

int RetireHourglasses(const std::array<float, 3>& at) {
    std::vector<std::uintptr_t> units;
    EachHourglass([&](std::uintptr_t unit, const std::array<float, 3>& p) {
        if (std::hypot(p[0] - at[0], p[2] - at[2]) <= 100.0f && std::fabs(p[1] - at[1]) <= 150.0f) units.push_back(unit);
    });
    int gone = 0;
    for (const std::uintptr_t unit : units) gone += RetireItem(unit) ? 1 : 0;
    return gone;
}

bool RetireChest(std::uintptr_t unit, const float pos[3]) {
    // uOm0100::getDTI is AD9430. Its own opened animation at AD918B ends by
    // calling slot 0x30, which marks a live unit for ordinary engine cleanup.
    constexpr std::uintptr_t statueTable = 0x00FF0158;
    constexpr std::uintptr_t retire = 0x00433C00;
    if (!unit || ReadOr<std::uintptr_t>(unit, 0) != statueTable ||
        ReadOr<std::uintptr_t>(statueTable + 0x30, 0) != retire) return false;
    for (int i = 0; i < 3; ++i) {
        float coordinate = 0.0f;
        if (!SafeRead(unit + re5::off::kUnitPosition + i * 4, coordinate) ||
            !std::isfinite(coordinate) || std::abs(coordinate - pos[i]) > 4.0f) return false;
    }
    __try {
        reinterpret_cast<void(__thiscall*)(std::uintptr_t)>(retire)(unit);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

}  // namespace rmre5::world
