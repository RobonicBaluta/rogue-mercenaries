// Night and fog. See scene_look.h.

#include "hook_create.h"
#include "scene_look.h"

#include <windows.h>

#include <MinHook.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <mutex>

#include "crash.h"
#include "engine.h"
#include "gameplay.h"
#include "log.h"
#include "memory.h"
#include "re5_layout.h"
#include "scene_look_math.h"

namespace rmre5::scenelook {
namespace {

// cdecl (view 0 or 1, the mixed light).
using ApplyFn = void(__cdecl*)(unsigned view, std::uintptr_t light);
ApplyFn g_orig = nullptr;
bool g_ready = false;

constexpr unsigned kViews = 2;  // split screen's two, as the game has them

struct View {
    std::uintptr_t light = 0;  // the game's block for this view's mix: the linker's own, there as long as the game
    Picture own, seen;         // the last mix before the look, and with it
    bool dressed = false;
    bool told = false;  // logged since the look came
    ULONGLONG at = 0;
};

std::mutex g_mutex;
std::optional<rm::EconomyConfig::MapLooks::Look> g_look;  // kept while it fades out
bool g_wanted = false;
float g_from = 0.0f;  // how far in it was when the fade began
ULONGLONG g_since = 0;
double g_fade = 0.0;
std::array<View, kViews> g_views;

float In(ULONGLONG now) {
    const float to = g_wanted ? 1.0f : 0.0f;
    if (!(g_fade > 0.0)) return to;
    const double k = std::clamp(static_cast<double>(now - g_since) / (g_fade * 1000.0), 0.0, 1.0);
    return g_from + (to - g_from) * static_cast<float>(k);
}

Picture Read(std::uintptr_t light) {
    Picture p;
    p.midGray = ReadOr<float>(light + re5::off::kViewMidGray, 0.0f);
    p.leastLight = ReadOr<float>(light + re5::off::kViewLeastLight, 0.0f);
    p.mostLight = ReadOr<float>(light + re5::off::kViewMostLight, 0.0f);
    p.fogStart = ReadOr<float>(light + re5::off::kViewFogStart, 0.0f);
    p.fogEnd = ReadOr<float>(light + re5::off::kViewFogEnd, 0.0f);
    p.fog = ReadOr<std::array<float, 4>>(light + re5::off::kViewFogColour, {});
    return p;
}

void Write(std::uintptr_t light, const Picture& p) {
    SafeStore(light + re5::off::kViewMidGray, p.midGray);
    SafeStore(light + re5::off::kViewLeastLight, p.leastLight);
    SafeStore(light + re5::off::kViewMostLight, p.mostLight);
    SafeStore(light + re5::off::kViewFogStart, p.fogStart);
    SafeStore(light + re5::off::kViewFogEnd, p.fogEnd);
    SafeStore(light + re5::off::kViewFogColour, p.fog);
}

// The view's colour filter: its last steps are the look's (all off without one).
bool WriteSteps(unsigned view, const Steps& steps) {
    const auto linker = ReadOr<std::uintptr_t>(re5::addr::kLightLinker, 0);
    const auto filter = linker ? ReadOr<std::uintptr_t>(linker + re5::off::kLinkerColourFilter + view * 4, 0) : 0;
    if (!filter || ReadOr<std::uintptr_t>(filter, 0) != re5::addr::kVtableColourFilter) return false;
    for (std::size_t i = 0; i < steps.size(); ++i) {
        const auto step = filter + re5::off::kCorrectorFirst + (kFirstStep + i) * re5::off::kCorrectorStride;
        SafeStore(step + re5::off::kCorrectorFactor, steps[i].factor);
        SafeStore(step + re5::off::kCorrectorType, steps[i].type);
    }
    return true;
}

bool CallCaught(unsigned view, std::uintptr_t light) {
    __try {
        g_orig(view, light);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool CallOriginal(unsigned view, std::uintptr_t light) {
    SetGuardedAccess(true);
    const bool ok = CallCaught(view, light);
    SetGuardedAccess(false);
    return ok;
}

void __cdecl ApplyDetour(unsigned view, std::uintptr_t light) {
    if (view < kViews && light) {
        std::lock_guard lock(g_mutex);
        View& v = g_views[view];
        const ULONGLONG now = GetTickCount64();
        const float t = g_look ? In(now) : 0.0f;
        if (t > 0.0f) {
            const Picture own = Read(light);
            const Picture seen = Apply(own, *g_look, t);
            Write(light, seen);
            v.light = light;
            v.own = own;
            v.seen = seen;
            const bool coloured = WriteSteps(view, StepsOf(*g_look, t));
            v.dressed = true;
            v.at = now;
            if (!v.told && t >= 1.0f) {
                v.told = true;
                RM_LOGI("scene look: %s on view %u%s: grey %.3f -> %.3f, light %.3f..%.3f -> %.3f..%.3f, fog %.0f..%.0f most %.2f "
                        "(%.3f %.3f %.3f) -> %.0f..%.0f most %.2f (%.3f %.3f %.3f), colour x%.2f %.2f %.2f",
                        g_look->id.c_str(), view, coloured ? "" : " (no colour filter)", own.midGray, seen.midGray, own.leastLight,
                        own.mostLight, seen.leastLight, seen.mostLight, own.fogStart, own.fogEnd, own.fog[3], own.fog[0], own.fog[1],
                        own.fog[2], seen.fogStart, seen.fogEnd, seen.fog[3], seen.fog[0], seen.fog[1], seen.fog[2], g_look->tint[0],
                        g_look->tint[1], g_look->tint[2]);
            }
        } else if (v.dressed) {
            WriteSteps(view, {});
            v.dressed = false;  // the rest is the game's own again with this very mix
        }
    }
    g_orig(view, light);
    gameplay::ApplyTint(view, light);
}

}  // namespace

bool Install() {
    if (!engine::Caps().sceneLook) {
        RM_LOGW("scene look: signatures missing; every map keeps its own light and fog");
        return false;
    }
    auto* target = reinterpret_cast<void*>(re5::addr::kFnLightApply);
    MH_STATUS status = CreateHookWaiting(target, reinterpret_cast<void*>(&ApplyDetour), reinterpret_cast<void**>(&g_orig));
    if (status == MH_OK) status = MH_QueueEnableHook(target);
    if (status != MH_OK) {
        RM_LOGE("scene look: hook at 0x%08X failed: %s", static_cast<unsigned>(re5::addr::kFnLightApply), MH_StatusToString(status));
        return false;
    }
    g_ready = true;
    RM_LOGI("scene look: the light's hook queued");
    return true;
}

bool Ready() { return g_ready; }

void Set(const rm::EconomyConfig::MapLooks::Look* look, double fade) {
    std::lock_guard lock(g_mutex);
    const ULONGLONG now = GetTickCount64();
    const float in = g_look ? In(now) : 0.0f;
    if (look == nullptr && !g_wanted) {
        if (!(fade > 0.0)) g_fade = 0.0;  // at once, also one still on its way out
        return;
    }
    g_from = in;
    g_since = now;
    g_fade = fade;
    g_wanted = look != nullptr;
    if (look == nullptr) return;
    g_look = *look;
    for (View& v : g_views) v.told = false;
}

void Settle() {
    std::array<std::uintptr_t, kViews> back{};
    {
        std::lock_guard lock(g_mutex);
        const ULONGLONG now = GetTickCount64();
        if (g_look && In(now) > 0.0f) return;
        for (unsigned i = 0; i < kViews; ++i) {
            View& v = g_views[i];
            if (!v.dressed || now - v.at < 500) continue;  // the game's next mix does it
            v.dressed = false;
            WriteSteps(i, {});
            // The game's block still as the look left it: its own numbers back in, and from there to the view (its textures in
            // it are counted, so the block itself is handed over, never a copy). The game was there since: it is right already.
            const auto linker = ReadOr<std::uintptr_t>(re5::addr::kLightLinker, 0);
            if (!linker || v.light != linker + re5::off::kLinkerViewLight + i * re5::off::kViewLightSize || !(Read(v.light) == v.seen)) continue;
            Write(v.light, v.own);
            back[i] = v.light;
        }
    }
    for (unsigned i = 0; i < kViews; ++i) {
        if (!back[i]) continue;
        const bool ok = CallOriginal(i, back[i]);
        RM_LOGI("scene look: view %u is the game's own again%s", i, ok ? "" : " (its light could not be given back)");
    }
}

}  // namespace rmre5::scenelook
