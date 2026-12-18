// Campaign stage setup fixes. See stage_fixes.h.

#include "hook_create.h"
#include "stage_fixes.h"

#include <windows.h>

#include <intrin.h>

#include <MinHook.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <string>

#include "engine.h"
#include "log.h"
#include "memory.h"
#include "re5_layout.h"
#include "sewers_scene.h"
#include "stage_guests.h"

namespace rmre5::stagefix {
namespace {

using SetupFn = void(__fastcall*)(std::uintptr_t scene, void* edx);
using FindModelFn = std::uintptr_t(__thiscall*)(std::uintptr_t list, int kind, int id);

SetupFn g_origS308Setup = nullptr;
SetupFn g_origS705Update = nullptr;
SetupFn g_origS207Setup = nullptr;
using PlayerAddFn = std::uintptr_t(__fastcall*)(std::uintptr_t players, void* edx, int slot, int character, int costume, int arg);
PlayerAddFn g_origPlayerAdd = nullptr;
std::atomic<bool> g_inRun{false};
std::atomic<bool> g_matchEnded{false};  // since the Sewers' last update: its next match sets its cells again (SewersPressStep)

bool Mercenaries() {
    const auto app = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
    const auto work = app ? ReadOr<std::uintptr_t>(app + re5::off::kGameWork, 0) : 0;
    return work && ReadOr<std::int32_t>(work + re5::off::kGameMode, -1) == 2;
}

// The player's flamethrower as the stage looks it up: the model list's uBioModel of kind 0, id 1
// that is a uWp21 (0: none, or the lookup faulted).
std::uintptr_t CallFindModel(std::uintptr_t list, int kind, int id) {
    __try {
        return reinterpret_cast<FindModelFn>(re5::addr::kFnFindModel)(list, kind, id);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

std::uintptr_t FindFlamethrower() {
    const auto list = ReadOr<std::uintptr_t>(re5::addr::kModelList, 0);
    const std::uintptr_t model = list ? CallFindModel(list, 0, 1) : 0;
    return model && engine::ClassName(model) == "uWp21" ? model : 0;
}

bool BaseSetup(std::uintptr_t scene) {
    __try {
        reinterpret_cast<SetupFn>(re5::addr::kFnSceneBaseSetup)(scene, nullptr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void __fastcall S308SetupDetour(std::uintptr_t scene, void* edx) {
    const bool inRun = g_inRun.load();
    const std::uintptr_t flamethrower = FindFlamethrower();
    if (!inRun && flamethrower) {
        g_origS308Setup(scene, edx);
        return;
    }
    const bool ok = BaseSetup(scene);
    RM_LOGI("stage fix: s308's own setup skipped (%s); its base setup %s", inRun ? "a run's arena" : "no flamethrower",
            ok ? "ran" : "faulted");
}

using CollisionPartFn = void(__stdcall*)(int mesh, int part, int on);

bool SwitchCollisionPart(const StagePart& part, bool on) {
    __try {
        reinterpret_cast<CollisionPartFn>(re5::addr::kFnStageCollisionPart)(part.mesh, part.part, on ? 1 : 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

using PathFinderFn = std::uintptr_t(__thiscall*)(std::uintptr_t owner, int which);
using WalkMeshBoxFn = void(__thiscall*)(std::uintptr_t finder, const float* box, int open, const float* frame);

// The stage's path finder once its walk mesh is loaded (0: not yet, or the lookup faulted).
std::uintptr_t PathFinder() {
    const auto owner = ReadOr<std::uintptr_t>(re5::addr::kPathFinderOwner, 0);
    if (!owner) return 0;
    std::uintptr_t finder = 0;
    __try {
        finder = reinterpret_cast<PathFinderFn>(re5::addr::kFnPathFinder)(owner, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
    return finder && ReadOr<std::uintptr_t>(finder + re5::off::kPathFinderMesh, 0) ? finder : 0;
}

bool CallWalkMeshBox(std::uintptr_t finder, const float* box, bool open) {
    __try {
        reinterpret_cast<WalkMeshBoxFn>(re5::addr::kFnWalkMeshBox)(finder, box, open ? 1 : 0,
                                                                  reinterpret_cast<const float*>(re5::addr::kIdentity));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// One box switched as the press would (0x00B32100): its matrix unturned with the centre as translation, then the half extents.
bool SwitchWalkMeshBox(std::uintptr_t finder, const WalkMeshBox& b) {
    alignas(16) float box[20] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, b.x, b.y, b.z, 1, b.halfX, b.halfY, b.halfZ, 0};
    return CallWalkMeshBox(finder, box, b.open);
}

// After the scene's update: the collision of each press it did not find goes off, and once a match that cell's walk mesh is
// set as an empty cell's (sewers_scene.h SewersPressStep). Only in the mod's matches (a campaign stage builds all four), only
// when the update looked for its presses (it returns first while the game holds the screens: a press there would seem gone),
// and only on the scene the game switches parts on, with both its meshes there.
void PressPartsOff(std::uintptr_t scene, const SewersScene& now, bool newMatch) {
    static SewersPressFix fix;
    if (!engine::Caps().stage705PressParts || (!g_inRun.load() && !Mercenaries())) return;
    const auto app = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
    if (!app || (ReadOr<std::uint32_t>(app + re5::off::kAppScreenFlags, re5::off::kAppScreensPaused) & re5::off::kAppScreensPaused) != 0) return;
    const auto root = ReadOr<std::uintptr_t>(re5::addr::kLinkUnitRoot, 0);
    if (!root || ReadOr<std::uintptr_t>(root + re5::off::kLinkUnitManager, 0) != scene || !ReadOr<std::uintptr_t>(re5::addr::kCollision, 0)) return;
    for (int mesh = 0; mesh < 2; ++mesh) {
        if (ReadOr<std::int32_t>(scene + re5::off::kSceneCollisionMeshes + mesh * 4, -1) == -1) return;
    }
    const bool ended = g_matchEnded.exchange(false);  // read each time: on the match's first update too
    std::uintptr_t finder = 0;
    const SewersPressPlan plan = SewersPressStep(fix, scene, now, newMatch || ended, [&finder] {
        finder = engine::Caps().stage705PressWalkMesh ? PathFinder() : 0;
        return finder != 0;
    });
    int told = 0, faulted = 0, cells = 0, boxesFaulted = 0;
    std::string which, walkWhich;
    for (std::size_t i = 0; i < plan.partsOff.size(); ++i) {
        if (!plan.partsOff[i]) continue;
        int bad = 0;
        for (const StagePart& part : kSewersPressParts[i]) bad += SwitchCollisionPart(part, false) ? 0 : 1;
        if (plan.tell[i]) {
            ++told;
            faulted += bad;
            which += (which.empty() ? "" : ", ") + std::to_string(11 + i);
        }
        if (plan.walk[i]) {
            for (const WalkMeshBox& b : SewersEmptyCell(i)) boxesFaulted += SwitchWalkMeshBox(finder, b) ? 0 : 1;
            ++cells;
            walkWhich += (walkWhich.empty() ? "" : ", ") + std::to_string(11 + i);
        }
    }
    if (told != 0) {
        RM_LOGI("stage fix: the Sewers' hidden presses' collision off (%d of 4 hidden; set ids %s; %d of %d parts faulted): their cells are open floor",
                plan.hidden, which.c_str(), faulted, told * 5);
    }
    if (cells != 0) {
        RM_LOGI("stage fix: the Sewers' hidden presses' walk mesh as empty cells' (set ids %s: the top 1.2 m up shut, the floor open; %d of %d boxes faulted)",
                walkWhich.c_str(), boxesFaulted, cells * 2);
    }
}

// The Sewers' update, each frame: the steps that need what the map hides, or that are the story's, put back first
// (sewers_scene.h has why); after it, what stays of the presses the map hides switched off.
void __fastcall S705UpdateDetour(std::uintptr_t scene, void* edx) {
    static bool told = false;  // this arena's line is in the log
    SewersScene now;
    bool read = SafeRead(scene + re5::off::kS705PressStep, now.pressStep) && SafeRead(scene + re5::off::kS705IntroStep, now.introStep);
    for (std::size_t i = 0; i < now.presses.size(); ++i) read = read && SafeRead(scene + re5::off::kS705Presses + i * 4, now.presses[i]);
    bool newMatch = false;
    if (read) {
        const SewersSteps steps = SewersStepsFor(now, Mercenaries());
        if (steps.introSkipped) {  // the match's first update
            told = false;
            newMatch = true;
            SafeStore<std::uint8_t>(scene + re5::off::kS705IntroStep, steps.intro);
            RM_LOGI("stage fix: the Sewers' way in (two players getting up) left out of the match");
        }
        if (steps.pressHeld) {
            SafeStore<std::uint8_t>(scene + re5::off::kS705PressStep, steps.press);
            if (!told) {
                told = true;
                int there = 0;
                for (const std::uintptr_t press : now.presses) there += press != 0 ? 1 : 0;
                RM_LOGI("stage fix: the Sewers' presses are hidden (%d of 4 there): the count of what they crush stays off", there);
            }
        }
    }
    g_origS705Update(scene, edx);
    if (!read) return;
    SewersScene after;
    for (std::size_t i = 0; i < after.presses.size(); ++i) {
        if (!SafeRead(scene + re5::off::kS705Presses + i * 4, after.presses[i])) return;
    }
    PressPartsOff(scene, after, newMatch);
}

// The Refinery: its pipes stay cold in a match (the user's pick, 2026-12-17), and the walk mesh open where they would burn.
void __fastcall S207SetupDetour(std::uintptr_t scene, void* edx) {
    if (!g_inRun.load() && !Mercenaries()) {
        g_origS207Setup(scene, edx);
        return;
    }
    const bool ok = BaseSetup(scene);
    RM_LOGI("stage fix: the Refinery's own setup (the fires on its pipes) left out of the match; its base setup %s", ok ? "ran" : "faulted");
}

// The game's add-player: a stage's own call for its story ally is refused in a match (stage_guests.h); the mod's own partners
// and everything else go on as they are.
std::uintptr_t __fastcall PlayerAddDetour(std::uintptr_t players, void* edx, int slot, int character, int costume, int arg) {
    const auto from = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    if (StoryGuestCall(re5::addr::kStoryGuestCalls, from) && Mercenaries()) {
        static std::uintptr_t told = 0;  // the Dock asks again each frame
        if (told != from) {
            told = from;
            RM_LOGI("stage fix: the stage's own story ally (character %X, asked for at 0x%08X) left out of the match", static_cast<unsigned>(character),
                    static_cast<unsigned>(from));
        }
        return 0;
    }
    return g_origPlayerAdd(players, edx, slot, character, costume, arg);
}

template <typename Fn>
bool QueueHook(std::uintptr_t address, void* detour, Fn* original, const char* what) {
    auto* target = reinterpret_cast<void*>(address);
    MH_STATUS status = CreateHookWaiting(target, detour, reinterpret_cast<void**>(original));
    if (status == MH_OK) status = MH_QueueEnableHook(target);
    if (status != MH_OK) {
        RM_LOGE("stage fix: hook %s at 0x%08X failed: %s", what, static_cast<unsigned>(address), MH_StatusToString(status));
        return false;
    }
    RM_LOGI("stage fix: %s hook queued", what);
    return true;
}

// Stage 100's own checks (stage_fixes.h): the bytes the game has, and the ones a run's match gets.
struct CodePatch {
    std::uintptr_t address;
    const char* original;
    const char* patched;
    const char* what;
};
constexpr CodePatch kStage100[] = {
    {0x008661BE, "75 09", "EB 09", "the walk without a weapon"},
    {0x00B70141, "74 25", "90 90", "the weapon model"},
    {0x00B65F82, "75 38", "EB 38", "the holster"},
    {0x00B668FB, "75 0A", "EB 0A", "the weapon's mode"},
    {0x00B8B480, "74 2B", "90 90", "the weapon's buttons"},
    {0x009F11B9, "74 5A", "90 90", "the cockpit's grid state"},
    {0x00A70C69, "74 91", "90 90", "the inventory grid on screen"},
    {0x00C6C440, "0F 84 18 0C 00 00", "66 0F 1F 44 00 00", "the inventory's opening"},
};
// Stage 109's (the Savanna, the story's jeep battle "S109 3-4 [jeep sen]"; stage_fixes.h): the inventory opens and the weapon
// rings show as on every stage.
constexpr CodePatch kStage109[] = {
    {0x009F1040, "0F 84 CF 01 00 00", "66 0F 1F 44 00 00", "the cockpit's weapon rings"},
    {0x00C6C449, "0F 84 0F 0C 00 00", "66 0F 1F 44 00 00", "the inventory's opening"},
};
bool g_stage100Off = false;  // the patched bytes are in (stage 100's and stage 109's)

std::size_t HexBytes(const char* hex, unsigned char* out, std::size_t room) {
    std::size_t n = 0;
    for (const char* p = hex; *p && n < room;) {
        if (*p == ' ') {
            ++p;
            continue;
        }
        out[n++] = static_cast<unsigned char>(std::strtoul(std::string(p, 2).c_str(), nullptr, 16));
        p += 2;
    }
    return n;
}

// Every site of one stage to `off` (the run's bytes) or back; true when each one is as asked.
template <std::size_t N>
bool SwitchStageChecks(const CodePatch (&patches)[N], const char* stage, const char* offText, bool off) {
    int done = 0;
    for (const auto& patch : patches) {
        unsigned char bytes[8];
        const std::size_t size = HexBytes(off ? patch.patched : patch.original, bytes, sizeof(bytes));
        if (BytesMatch(patch.address, off ? patch.patched : patch.original) ||
            engine::WriteCode(patch.address, off ? patch.original : patch.patched, bytes, size)) {
            ++done;
        } else {
            RM_LOGW("stage fix: %s's check of %s at 0x%08X is not as expected; left as it is", stage, patch.what,
                    static_cast<unsigned>(patch.address));
        }
    }
    RM_LOGI("stage fix: %s's story checks %s (%d of %d)", stage, off ? offText : "back", done, static_cast<int>(N));
    return done == static_cast<int>(N);
}

bool SwitchStage100(bool off) {
    const bool s100 = SwitchStageChecks(kStage100, "s100", "off for the run (weapon and inventory as on every stage)", off);
    const bool s109 = SwitchStageChecks(kStage109, "s109", "off for the run (inventory and weapon rings as on every stage)", off);
    return s100 && s109;
}

}  // namespace

bool Install() {
    bool ok = true;
    if (engine::Caps().stage308Setup) {
        ok = QueueHook(re5::addr::kFnS308Setup, reinterpret_cast<void*>(&S308SetupDetour), &g_origS308Setup, "s308 setup");
    } else {
        RM_LOGW("stage fix: s308's setup signatures missing; s308 is left as it is");
        ok = false;
    }
    if (engine::Caps().stage705Update) {
        ok = QueueHook(re5::addr::kFnS705Update, reinterpret_cast<void*>(&S705UpdateDetour), &g_origS705Update, "s705 update") && ok;
    } else {
        RM_LOGW("stage fix: s705's update signatures missing; s705 is left as it is");
        ok = false;
    }
    if (engine::Caps().stage207Setup) {
        ok = QueueHook(re5::addr::kFnS207Setup, reinterpret_cast<void*>(&S207SetupDetour), &g_origS207Setup, "s207 setup") && ok;
    } else {
        RM_LOGW("stage fix: s207's setup signatures missing; the Refinery's pipes burn");
        ok = false;
    }
    if (engine::Caps().storyGuests) {
        ok = QueueHook(re5::addr::kFnPlayerAdd, reinterpret_cast<void*>(&PlayerAddDetour), &g_origPlayerAdd, "story allies") && ok;
    } else {
        RM_LOGW("stage fix: the add-player's signatures missing; a stage's story ally may stand in a match");
        ok = false;
    }
    return ok;
}

void SetInRun(bool inRun, bool runWanted, bool inMatch) {
    g_inRun = inRun;
    static bool wasInMatch = false;
    if (wasInMatch && !inMatch) g_matchEnded = true;
    wasInMatch = inMatch;
    if (inMatch || runWanted == g_stage100Off) return;
    SwitchStage100(runWanted);
    g_stage100Off = runWanted;  // once per change, even when a site was not as expected
}

}  // namespace rmre5::stagefix
