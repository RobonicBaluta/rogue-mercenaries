// Per-PC preferences for regular RE5 (desk some-qol). Hooks stay inert until the player opts in.
#include "gameplay.h"

#include <windows.h>
#include <MinHook.h>

#include <atomic>
#include <mutex>

#include "area_cameras.h"
#include "aim_draw.h"
#include "rm/screen_fx.h"
#include "engine.h"
#include "late_hooks.h"
#include "log.h"
#include "memory.h"
#include "plugin_mods.h"
#include "re5_layout.h"
#include "scene_look.h"

namespace rmre5::gameplay {
namespace {
namespace off = re5::off;
namespace addr = re5::addr;
using Ptr = std::uintptr_t;
using Projection = void*(__fastcall*)(Ptr, void*, void*);
using Update = void(__fastcall*)(Ptr);
using Leg = void(__fastcall*)(unsigned, void*, Ptr, Ptr, unsigned);
using InputUpdate = void(__fastcall*)(Ptr, void*, Ptr);
using DeadZone = void(__stdcall*)(Ptr);
InputUpdate g_inputUpdate = nullptr;
DeadZone g_deadZone = nullptr;
thread_local unsigned g_samples = 0;
std::array<std::atomic<Ptr>, 4> g_fresh{};
using Point = std::array<float, 3>;
Projection g_projection = nullptr;
Leg g_leg = nullptr;
std::array<Update, 4> g_action{};
bool g_viewFailed = true, g_walkFailed = true;  // startup thread until both hook batches have completed
std::atomic<bool> g_viewReady{false}, g_walkReady{false};
std::atomic<int> g_field{0}, g_aim{0};
std::atomic<Tint> g_tint{Tint::Original};
std::atomic<bool> g_walk{false};
std::atomic<bool> g_emOff{false};
std::atomic<unsigned> g_logged{0};

Ptr Work() {
    const auto root = ReadOr<Ptr>(addr::kGameRoot, 0);
    return root ? ReadOr<Ptr>(root + off::kGameWork, 0) : 0;
}

int Mode() {
    const auto work = Work();
    return work ? ReadOr<int>(work + off::kGameMode, -1) : -1;
}

bool Local(Ptr player) {
    if (!player || !LocalControl(ReadOr<int>(player + off::kPlayerControl, -1))) return false;
    const auto players = ReadOr<Ptr>(addr::kSPlayerInstance, 0);
    const unsigned slot = ReadOr<std::uint8_t>(player + off::kPlayerNumber, 0xff);
    return players && slot < 4 && ReadOr<Ptr>(players + off::kSPlayerList + slot * 4, 0) == player;
}

bool Normal(Ptr camera, Ptr player) {
    if (!camera || !player || ReadOr<Ptr>(player + off::kPlayerCamera, 0) != camera ||
        ReadOr<Ptr>(camera + off::kCamCtrlOwner, 0) != player) return false;
    const auto current = ReadOr<Ptr>(camera + off::kCamCtrlCurrent, 0);
    return current && current == ReadOr<Ptr>(camera + off::kCamCtrlNormal, 0) && !areacams::Overrides(camera);
}

// DriveScope edits the equipped gun's actual scope type in a run. Look at that value, including on the guest.
Ptr ShoulderGun(Ptr player) {
    const auto first = player + off::kPlayerInventory + off::kInventoryFirstSlot;
    for (int i = 0; i < off::kInventorySlots; ++i) {
        const auto slot = first + i * off::kInventorySlotSize;
        if (ReadOr<std::uint8_t>(slot + off::kSlotValid, 0) != 1 || ReadOr<int>(slot + off::kSlotEquipped, 0) != 1) continue;
        const auto item = ReadOr<unsigned>(slot + off::kSlotItemId, 0);
        const auto id = item & 0xff;
        if ((item & 0xff00) != 0x100 || id >= addr::kWeaponRecordCount) return 0;
        const auto record = addr::kWeaponRecords + id * addr::kWeaponRecordSize;
        return ReadOr<int>(record + off::kWeaponScopeType, -1) == 0 ? record : 0;
    }
    return 0;
}
bool Shoulder(Ptr player) { return ShoulderGun(player) != 0; }

float EffectiveView(Ptr camera, float base, Action& action) {
    const int field = g_field.load(), aim = g_aim.load();
    if ((!field && !aim) || !camera || !Playing(Mode())) return base;
    const auto player = ReadOr<Ptr>(camera + off::kCamCtrlOwner, 0);
    if (!Local(player) || !Normal(camera, player) || ReadOr<int>(camera + off::kCamCtrlZoneCamera, -1) != -1) return base;
    if (!FreeStance(ReadOr<unsigned>(player + off::kPlayerStateFlags, ~0u))) return base;
    action = Classify(ReadOr<int>(player + off::kCharActionRequest, -1));
    const bool scope = action == Action::Aim && !Shoulder(player);
    return View(base, field, aim, action, scope);
}

// Scale the two projection terms only. The controller reads the unmodified lens next frame, even if it did not
// refresh its state. Rogue's own world markers use the same effective angle through engine::ReadCameraViews.
void* __fastcall Project(Ptr camera, void* edx, void* out) {
    void* result = g_projection(camera, edx, out);
    if (!out || (!g_field.load() && !g_aim.load())) return result;
    const float base = ReadOr<float>(camera + off::kCameraFov, 0);
    Action action = Action::Other;
    const float angle = EffectiveView(camera, base, action);
    if (angle == base || !std::isfinite(base)) return result;
    const float scale = ProjectionScale(base, angle);
    std::array<float, 16> projection;
    if (SafeRead(reinterpret_cast<Ptr>(out), projection)) {
        projection[0] *= scale;
        projection[5] *= scale;
        const unsigned bit = action == Action::Pickup ? 128u : action == Action::Aim ? 256u : 1u;
        if (SafeStore(reinterpret_cast<Ptr>(out), projection) && !(g_logged.fetch_or(bit) & bit))
            RM_LOGI("gameplay: %s view %.1f vertical degrees (RE5 %.1f)",
                    action == Action::Pickup ? "pickup" : action == Action::Aim ? "shoulder" : "player", angle, base);
    }
    return result;
}

// A slot belongs to a single local player. The pose pass may run on another thread. Never hold the
// lock across an engine call. Discard old strides on player changes and after leaving a weapon action.
struct Motion {
    Ptr player = 0;
    DWORD at = 0;
    Step previous;
    bool moved = false;
    Gait gait;
    PositionClock clock;
};
std::mutex g_motionLock;
std::array<Motion, 4> g_motion{};

Ptr FootTarget(unsigned bone, Ptr unit, Ptr matrix, Point& original) {
    Motion motion;
    {
        std::lock_guard lock(g_motionLock);
        for (const auto& m : g_motion) if (m.player == unit) motion = m;
    }
    if (motion.player != unit || !motion.gait.weight || GetTickCount() - motion.at > 100) return 0;
    const auto action = Classify(ReadOr<int>(unit + off::kCharActionRequest, -1));
    if ((action != Action::Aim && action != Action::Reload) || !Local(unit) ||
        !FreeStance(ReadOr<unsigned>(unit + off::kPlayerStateFlags, ~0u))) return 0;
    std::array<float, 16> root;
    const Ptr target = engine::JointTarget(unit, bone + 3);
    if (!target || !SafeRead(matrix, root) || !SafeRead(target, original)) return 0;
    const auto d = motion.gait.direction;
    const Step local{d.x * root[0] + d.z * root[2], d.x * root[8] + d.z * root[10]};
    if (!(std::hypot(local.x, local.z) < 1.5f)) return 0;
    const Foot foot = FootOffset(motion.gait.phase, local, bone == 20);
    const float weight = motion.gait.weight;
    const Point goal{original[0] + weight * foot.x, original[1] + weight * foot.up, original[2] + weight * foot.z};
    if (!std::isfinite(goal[0] + goal[1] + goal[2])) return 0;
    return SafeStore(target, goal) ? target : 0;
}

void __fastcall Solve(unsigned bone, void* edx, Ptr unit, Ptr matrix, unsigned type) {
    // Let RE5 bend the knees and ankles from the weapon pose. Keep its original target for the next blend.
    Point original{};
    const auto first = bone & 0xff;
    const bool leg = (first == 16 || first == 20) && type >= 0x2a && type <= 0x2f;
    const Ptr target = leg && g_walk.load() && unit && matrix ? FootTarget(first, unit, matrix, original) : 0;
    g_leg(bone, edx, unit, matrix, type);
    if (target) SafeStore(target, original);
}

// 00B8A3E0 calls 00B82CB0 for each stick only when the game accepts a fresh sample. Its early
// exits leave +410/+420 unchanged. Observe this without writing to the game's input or aim controls.
void __stdcall SampleStick(Ptr vector) {
    g_deadZone(vector);
    ++g_samples;
}

void __fastcall ReadControls(Ptr input, void* edx, Ptr player) {
    const unsigned slot = g_walk.load() && player ? ReadOr<std::uint8_t>(player + off::kPlayerNumber, 0xff) : 0xff;
    if (slot < g_fresh.size()) g_fresh[slot] = 0;
    g_samples = 0;
    g_inputUpdate(input, edx, player);
    if (slot < g_fresh.size() && g_samples == 2) g_fresh[slot] = input;
}

void Walk(Ptr action, unsigned index) {
    const auto player = ReadOr<Ptr>(action + off::kWeaponActionPlayer, 0);
    if (!Local(player) || !Playing(Mode())) return;
    const int id = ReadOr<int>(player + off::kCharActionRequest, -1);
    if (ReadOr<Ptr>(player + off::kPlayerAction, 0) != action || id != kWeaponActions[index] ||
        !FreeStance(ReadOr<unsigned>(player + off::kPlayerStateFlags, ~0u)) ||
        ReadOr<Ptr>(player + off::kUnitAttachParent, 1) ||
        ReadOr<std::int16_t>(player + off::kHp, 0) <= 1) return;
    const auto camera = ReadOr<Ptr>(player + off::kPlayerCamera, 0);
    if (!Normal(camera, player)) return;
    const auto pads = ReadOr<Ptr>(addr::kPadInstance, 0);
    const auto controller = ReadOr<Ptr>(player + off::kPlayerDodgeOwner, 0);
    if (!pads || !controller || ReadOr<std::uint8_t>(pads + off::kPadsInputOff, 1)) return;
    const Ptr app = ReadOr<Ptr>(addr::kGameRoot, 0);
    const Ptr input = controller + off::kLocalInput;
    const auto work = Work();
    const int slot = ReadOr<std::uint8_t>(player + off::kPlayerNumber, 0xff);
    if (!app || !work || slot >= 4) return;
    const bool fresh = g_fresh[slot].exchange(0) == input;
    const auto flags = ReadOr<unsigned>(app + off::kAppFlags, ~0u);
    const bool open = InputOpen(flags, ReadOr<unsigned>(app + off::kAppRequests, ~0u),
                                ReadOr<std::uint8_t>(input + off::kInputSuppressed, 1) != 0,
                                ReadOr<std::uint8_t>(input + off::kInputBlocked, 1) != 0,
                                ReadOr<std::uint8_t>(player + off::kPlayerFrozen, 1) != 0, fresh);
    const bool pad = ReadOr<int>(pads + off::kPadsKeyboardPlayer, -1) != slot || ReadOr<std::uint8_t>(pads + off::kPadsGamepad, 0);
    const int layout = pad ? ReadOr<int>(work + off::kControlType + slot * off::kControlStride, -1) : -1;
    Axes axes;
    if (open && pad) {
        const bool zoom = ReadOr<std::uint8_t>(player + off::kPlayerZoomInput, 1) != 0;
        axes = WalkStick(layout, zoom, ReadOr<Axes>(input + off::kMoveAxes, {}), ReadOr<Axes>(input + off::kRightAxes, {}));
    } else if (open && !engine::WalkKeys(slot, axes.right, axes.forward)) return;
    if (index == 1 && !(g_logged.fetch_or(512) & 512))
        RM_LOGI("gameplay: aim walk ready for player %d, layout %d, input %s, axes %.2f %.2f", slot, layout,
                open ? "open" : "idle or held", axes.right, axes.forward);
    const auto clock = ReadOr<Ptr>(addr::kStepClock, 0);
    if (!clock) return;
    const float seconds = ReadOr<float>(clock + off::kStepSeconds, 0) * ReadOr<float>(player + off::kUnitTimeRate, 0);
    if (!(seconds > 0 && seconds <= 0.25f)) return;
    Point eye, target, feet;
    if (!SafeRead(camera + off::kCameraEye, eye) || !SafeRead(camera + off::kCameraTarget, target) ||
        !SafeRead(player + off::kUnitPosition, feet)) return;
    const Step step = Stride(axes, target[0] - eye[0], target[2] - eye[2], seconds);
    if (!std::isfinite(feet[0] + feet[1] + feet[2])) return;
    const float distance = std::hypot(step.x, step.z);
    std::uint8_t online = 0;
    if (!SafeRead(work + off::kGameNetworked, online)) return;
    const DWORD now = GetTickCount();
    Motion next;
    {
        std::lock_guard lock(g_motionLock);
        const auto& last = g_motion[slot];
        if (last.player == player && now - last.at <= 250) next = last;
    }
    // Aim updates carry direction only. Ask RE5 to send its type 4 position as well, using a separate
    // cadence so an update here cannot consume the timer needed by the shot, aim or reload.
    if (online && !(flags & 0x10000600u)) {
        const bool send = next.clock.Due(distance > 0, seconds);
        if ((send || distance > 0) && !engine::WalkNetwork(player, send)) return;
        if (send && !(g_logged.fetch_or(64) & 64)) RM_LOGI("gameplay: native co-op walk position, player %d", slot);
    }
    const Step resolved = next.moved ? Step{feet[0] - next.previous.x, feet[2] - next.previous.z} : Step{};
    if (next.moved && std::hypot(resolved.x, resolved.z) > 0.01f && !(g_logged.fetch_or(1024) & 1024))
        RM_LOGI("gameplay: walk resolved for player %d, travelled %.2f %.2f cm", slot, resolved.x, resolved.z);
    next.gait.Advance(resolved, seconds);
    next.previous = {feet[0], feet[2]};
    next.moved = distance > 0;
    // The same position and phase as the extra step in RE5's walk action. Do not change facing, vertical motion,
    // fire/reload speed, the weapon's aim or the remote player's position.
    feet[0] += step.x;
    feet[2] += step.z;
    if (distance && !SafeStore(player + off::kUnitPosition, feet)) return;
    next.player = player;
    next.at = now;
    {
        std::lock_guard lock(g_motionLock);
        g_motion[slot] = next;
    }
    if (!distance) return;
    const unsigned bit = 4u << index;
    if (!(g_logged.fetch_or(bit) & bit)) {
        constexpr const char* names[] = {"raise", "aim", "fire", "reload"};
        RM_LOGI("gameplay: local walk %s, player %d, dt %.4f, step %.2f %.2f", names[index], slot, seconds, step.x, step.z);
    }
}

template <unsigned Index>
void __fastcall Weapon(Ptr action) {
    if (g_walk.load()) Walk(action, Index);
    g_action[Index](action);
}

bool WalkHook(Ptr address, void* to, void** original, const char* name) {
    const auto status = latehooks::Queue(address, to, original, name, &g_walkFailed);
    if (status != MH_OK) RM_LOGW("gameplay: %s unavailable (%s)", name, MH_StatusToString(status));
    return status == MH_OK;
}
#include "aim_runtime.inc"
}  // namespace

void Install() {
    const auto& caps = engine::Caps();
    InstallAim(caps);
    g_viewFailed = !caps.gameplayView ||
        latehooks::Queue(re5::addr::kFnCameraProjection, reinterpret_cast<void*>(&Project),
                         reinterpret_cast<void**>(&g_projection), "field of view", &g_viewFailed) != MH_OK;
    // All four or none. With an unavailable action, any already queued detours simply call through.
    g_walkFailed = !caps.gameplayWalk ||
        !WalkHook(addr::kFnLocalInput, reinterpret_cast<void*>(&ReadControls), reinterpret_cast<void**>(&g_inputUpdate), "walk input") ||
        !WalkHook(addr::kFnStickDeadZone, reinterpret_cast<void*>(&SampleStick), reinterpret_cast<void**>(&g_deadZone), "walk sticks") ||
        !WalkHook(addr::kFnReadyBegin, reinterpret_cast<void*>(&Weapon<0>), reinterpret_cast<void**>(&g_action[0]), "walk raising") ||
        !WalkHook(addr::kFnReadyLoop, reinterpret_cast<void*>(&Weapon<1>), reinterpret_cast<void**>(&g_action[1]), "walk aiming") ||
        !WalkHook(addr::kFnFireUpdate, reinterpret_cast<void*>(&Weapon<2>), reinterpret_cast<void**>(&g_action[2]), "walk firing") ||
        !WalkHook(addr::kFnReloadUpdate, reinterpret_cast<void*>(&Weapon<3>), reinterpret_cast<void**>(&g_action[3]), "walk reloading") ||
        !WalkHook(addr::kFnLegSolve, reinterpret_cast<void*>(&Solve), reinterpret_cast<void**>(&g_leg), "walk legs");
}

void PublishReady(bool applied) {
    if (GetModuleHandleW(pluginmods::kEmDll.data())) {
        const auto log = latehooks::ModuleLog(pluginmods::kEmDll.data(), pluginmods::kEmLog.data());
        SetEmHooksOff(pluginmods::EmHookState(log) == pluginmods::EmHooks::Off);
    }
    sightReady = applied && !sightFailed;
    aimReady = applied && !aimFailed && sightReady.load();
    RM_LOGI("aiming: available sight=%d free=%d", SightReady(), AimReady());
    g_viewReady = applied && !g_viewFailed;
    g_walkReady = applied && !g_walkFailed;
    RM_LOGI("gameplay: available view=%d tint=%d walk=%d", ViewReady(), TintReady(), WalkReady());
}

bool SightReady() { return sightReady.load(); }
bool AimReady() { return aimReady.load(); }

void SyncAim(const aim::Profiles& options) {
    auto next = options;
    for (auto& o : next) {
        if (!AimReady()) o.free = false;
        if (!SightReady()) o.sight = aim::Sight::Original;
    }
    {
        std::lock_guard lock(aimLock);
        if (profiles == next) return;
        tracking = {};
        for (auto& at : lastSight) at = 0;
        profiles = next;
    }
    freeControl = next[0].free || next[1].free;
    showSight = freeControl.load() || next[0].Custom() || next[1].Custom();
    for (int i = 0; i < 2; ++i)
        RM_LOGI("aiming: P%d free=%d pointer=%d sight=%d shape=%d", i + 1, next[i].free, next[i].pointer,
                static_cast<int>(next[i].sight), static_cast<int>(next[i].shape));
}

void DrawAim() {
    if (!showSight.load() || !Playing(Mode())) return;
    for (const auto& cam : engine::ReadCameraViews()) {
        if (cam.viewport < 0 || cam.viewport > 1) continue;
        const auto player = ReadOr<Ptr>(cam.camera + off::kCamCtrlOwner, 0);
        AimFrame f;
        if (!Aiming(player, f) || f.camera != cam.camera || f.view != cam.viewport) continue;
        auto& o = f.options;
        if (!o.Custom()) {
            if (!f.mouse || !o.free) continue;  // the pad already has RE5's moving laser
            o = {};
            o.sight = aim::Sight::Crosshair;
            o.colour.index = 0;
        }
        const auto laser = ReadOr<Ptr>(player + off::kAimLaser, 0);
        const bool active = laser && ReadOr<int>(laser + off::kLaserSeat, -1) == f.slot &&
                            ReadOr<std::uint8_t>(laser + off::kLaserActive, 0);
        // The longbow has no laser. RE5 still resolves its shot before testing mbLaserSight.
        if (!active && !f.mouse && ReadOr<std::uint8_t>(f.gun + addr::kWeaponRecordLaserSight, 1)) continue;
        Point from, to;
        if (!SafeRead(active ? laser + off::kLaserStart : player + off::kAimOrigin, from) ||
            !SafeRead(active && !f.mouse ? laser + off::kLaserEnd : player + off::kAimHit, to)) continue;
        const float left = static_cast<float>(f.box[0]), top = static_cast<float>(f.box[1]);
        const float width = f.box[2] - left, height = f.box[3] - top;
        const auto matrix = rm::screenfx::Multiply(rm::screenfx::LookAtRH(cam.eye, cam.target, cam.up),
            rm::screenfx::PerspectiveFovRH(cam.fov, cam.aspect, cam.nearPlane, cam.farPlane));
        const auto hit = rm::screenfx::Project(matrix, to.data(), width, height);
        if (!hit || !std::isfinite(hit->x) || !std::isfinite(hit->y)) continue;
        const ImVec2 spot{left + hit->x, top + hit->y};
        const float scale = std::max(.72f, height / 720.0f);
        auto* list = ImGui::GetBackgroundDrawList();
        list->PushClipRect({left, top}, {left + width, top + height}, true);
        if (o.Beam()) {
            const auto start = rm::screenfx::Project(matrix, from.data(), width, height);
            const auto origin = start && std::isfinite(start->x) && std::isfinite(start->y)
                              ? ImVec2{left + start->x, top + start->y} : spot;
            aim::Beam(list, origin, spot, scale, o);
        }
        if (o.Cross()) aim::Mark(list, spot, scale, o);
        lastSight[f.slot] = GetTickCount();
        list->PopClipRect();
    }
}

bool ViewReady() { return g_viewReady.load(); }
void SetEmHooksOff(bool disabled) { g_emOff = disabled; }
bool EmControlsMovement() { return !g_emOff.load() && GetModuleHandleW(pluginmods::kEmDll.data()) != nullptr; }
bool WalkReady() { return g_walkReady.load() && engine::Caps().gameplayWalk; }
bool TintReady() { return engine::Caps().gameplayTint && scenelook::Ready(); }

void Sync(const Options& o, Movement movement) {
    const bool walk = movement.walk;
    const int field = ViewReady() ? Degrees(o.field) : 0, aim = ViewReady() ? Degrees(o.aim) : 0;
    const auto tint = TintReady() ? o.tint : Tint::Original;
    if (g_field == field && g_aim == aim && g_tint == tint && g_walk == walk) return;
    if (g_walk != walk) for (auto& sample : g_fresh) sample = 0;
    g_walk = walk;
    g_field = field;
    g_aim = aim;
    g_tint = tint;
    g_logged = 0;
    RM_LOGI("gameplay: field %s aim %s tint %s walk %s (boards %s)", Label(field).c_str(), Label(aim).c_str(),
            Key(g_tint.load()), walk ? "on" : "off", movement.withEm ? "WITH EM" : "WITHOUT EM");
}

float ViewDegrees(Ptr camera, float base) {
    Action action = Action::Other;
    return EffectiveView(camera, base, action);
}

void ApplyTint(unsigned view, Ptr light) {
    const auto tint = g_tint.load();
    if (tint == Tint::Original || view >= 2 || !light || !Playing(Mode())) return;
    const auto system = ReadOr<Ptr>(addr::kSCameraInstance, 0);
    if (!system) return;
    const auto viewport = system + off::kSCameraViewports + view * off::kViewportSize;
    const auto camera = ReadOr<Ptr>(viewport + off::kViewportCamera, 0);
    if (!camera || !ReadOr<std::uint8_t>(viewport + off::kViewportActive, 0)) return;
    const auto player = ReadOr<Ptr>(camera + off::kCamCtrlOwner, 0);
    if (!Local(player) || ReadOr<Ptr>(player + off::kPlayerCamera, 0) != camera) return;
    const auto linker = ReadOr<Ptr>(addr::kLightLinker, 0);
    const auto filter = linker ? ReadOr<Ptr>(linker + off::kLinkerColourFilter + view * 4, 0) : 0;
    if (!filter || ReadOr<Ptr>(filter, 0) != addr::kVtableColourFilter) return;
    // The game's fresh input, never a previously softened output. The game replaces these four steps every mix.
    for (unsigned i = 0; i < 4; ++i) {
        const auto src = light + off::kStageColours + i * off::kCorrectorStride;
        const auto dst = filter + off::kCorrectorFirst + i * off::kCorrectorStride;
        const auto type = ReadOr<unsigned>(src + off::kCorrectorType, 0);
        if (!ColourStep(i, type) || !ReadOr<std::uint8_t>(dst + off::kCorrectorOn, 0) ||
            ReadOr<unsigned>(dst + off::kCorrectorType, 0) != type) continue;
        for (const auto offset : {off::kCorrectorFactor, off::kCorrectorSecond}) {
            if (offset == off::kCorrectorSecond && type != 10 && type != 12) continue;
            Colour original;
            if (!SafeRead(src + offset, original)) continue;
            const auto balanced = Balance(original, tint);
            if (balanced != original && SafeStore(dst + offset, balanced) && !(g_logged.fetch_or(2) & 2))
                RM_LOGI("gameplay: %s colour on view %u, stage step %u", Key(tint), view, i);
        }
    }
}

}  // namespace rmre5::gameplay
