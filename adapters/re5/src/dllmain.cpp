#include <windows.h>

#include <MinHook.h>

#include <cstdio>
#include <fstream>
#include <string>

#include "cockpit_hud.h"
#include "crash.h"
#include "dev_audio.h"
#include "dev_capture.h"
#include "map_capture.h"
#include "engine.h"
#include "bingo_plugin.h"
#include "em_bingo_chain.h"
#include "file_redirect.h"
#include "gpu_memory.h"
#include "area_cameras.h"
#include "gameplay.h"
#include "scene_look.h"
#include "stage_fixes.h"
#include "hook_create.h"
#include "hooks.h"
#include "hud_names.h"
#include "late_hooks.h"
#include "log.h"
#include "menu_mouse.h"
#include "menu_probe.h"
#include "net_probe.h"
#include "steam_word.h"
#include "online_sessions.h"
#include "autopilot.h"
#include "native_menu.h"
#include "match_ui.h"
#include "itembox_guard.h"
#include "director.h"
#include "resources.h"
#include "resource_heap.h"
#include "resource_heap_plan.h"
#include "world.h"
#include "host.h"
#include "mod.h"
#include "overlay.h"
#include "plugin_host.h"
#include "probe.h"
#include "proxy.h"
#include "settings.h"
#include "version.h"
#include "rm/common.h"

namespace {

HMODULE g_module = nullptr;

rmre5::LogLevel ParseLevel(const std::string& name) {
    if (name == "error") return rmre5::LogLevel::Error;
    if (name == "warn") return rmre5::LogLevel::Warn;
    if (name == "debug") return rmre5::LogLevel::Debug;
    return rmre5::LogLevel::Info;
}

DWORD StartMod() {
    using namespace rmre5;
    const Paths paths = ResolvePaths(g_module);
    std::string settingsError;
    const Settings settings = LoadSettings(paths, &settingsError);
    LogOpen(paths.logDir / L"adapter.log", ParseLevel(settings.logLevel));
    RM_LOGI("Rogue Mercenaries %s (adapter re5 %s) starting", kModVersion, kAdapterVersion);
    {
        // How it was loaded: as the game's dinput8.dll, or as another loader's plugin (its
        // plugins folder, an .asi), which keeps that loader's dinput8.dll and its fixes.
        wchar_t self[MAX_PATH] = {};
        GetModuleFileNameW(g_module, self, MAX_PATH);
        const std::filesystem::path me(self);
        const bool proxy = me.parent_path() == paths.gameDir && _wcsicmp(me.filename().c_str(), L"dinput8.dll") == 0;
        RM_LOGI("loaded from %s (%s)", rm::PathText(me).c_str(), proxy ? "the game's dinput8.dll" : "a plugin of another loader");
        // The other mods it loaded as the game's dinput8.dll (plugin_host, from DllMain); as another loader's plugin,
        // Enhanced Movement when it was put in the mods folder.
        if (proxy || !plugins::Entries().empty()) {
            const auto& entries = plugins::Entries();
            if (entries.empty()) RM_LOGI("plugins: none (other RE5 mods' .dll and .asi files go in plugins\\)");
            int loaded = 0;
            for (const plugins::Entry& e : entries) {
                if (e.loaded) ++loaded;
                char error[48] = "";
                if (!e.loaded && !e.skipped) std::snprintf(error, sizeof(error), " (error %lu / 0x%08lX)", e.error, e.error);
                RM_LOGI("plugin %s: %s%s%s%s", rm::PathText(std::filesystem::path(e.path)).c_str(),
                        e.loaded ? "loaded" : e.skipped ? "left out" : "NOT loaded", error, *e.why ? ", " : "", e.why);
            }
            if (!entries.empty()) RM_LOGI("plugins: %d of %zu loaded", loaded, entries.size());
        }
    }
    RM_LOGI("game dir: %s", rm::PathText(paths.gameDir).c_str());
    RM_LOGI("data dir: %s", rm::PathText(paths.dataDir).c_str());
    // Enhanced Movement beside Project Bingo: the game calls both change, kept for Enhanced Movement's check, then chained
    // (em_bingo_chain.h). Its own thread, from now: Bingo patches about 3 s after the start.
    embingo::StartWatch();
    if (!settingsError.empty()) {
        RM_LOGW("%s", settingsError.c_str());
    }

    InstallCrashDiagnostics(paths.logDir);
    StartHangWatchdog(settings.developerMode);
    if (settings.muteAudio || std::filesystem::exists(paths.dataDir / L"dev_muted.flag")) {
        // Own thread so the mute lands before the intro starts playing.
        static Paths audioPaths = paths;
        static bool audioMute = settings.muteAudio;
        if (HANDLE t = CreateThread(nullptr, 0, [](LPVOID) -> DWORD {
                ManageDevAudio(audioPaths.dataDir, audioMute);
                return 0;
            }, nullptr, 0, nullptr)) {
            CloseHandle(t);
        }
    }
    if (!LoadRealDinput8()) {
        RM_LOGE("system dinput8.dll could not be loaded; input will fail");
    }
    if (!engine::VerifySignatures(120000)) {
        RM_LOGE("engine verification failed; gameplay hooks disabled (overlay still attempted)");
    }
    // Already initialized when DllMain hooked the game's start-up calls (resource_heap.h).
    if (const MH_STATUS init = MH_Initialize(); init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) {
        RM_LOGE("MinHook initialization failed");
        return 0;
    }
    // The game's resource heap: what was done at start-up (resource_heap.h).
    if (engine::Caps().buildIdentity) resourceheap::ReportStart();

    probe::Configure(settings);
    if (settings.developerMode) nativemenu::SetDevSimulation(settings.devNoExtraContent, settings.devMercenariesLocked);
    if (settings.developerMode) {
        ConfigureDevCapture(paths.dataDir);
    }
    map_capture::Configure(paths.dataDir);
    ConfigureTransitionMute(paths.dataDir);  // a co-op stage change's game over is silent (dev_audio.h)  // the maps the game has no picture for (map_picture.h)
    ModInit(paths, settings);
    SetHookSink(ModSink());
    overlay::SetToggleKey(settings.overlayKey);
    overlay::SetDrawCallback(settings.disableOverlayDraw ? nullptr : &ModDraw);

    if (settings.disableInputHooks) {
        RM_LOGW("dev: input hooks disabled");
    } else if (!InstallInputHooks(RealDirectInput8Create())) {
        RM_LOGE("input hooks failed: no game tick and no input blocking");
    }
    if (settings.disableD3d9Hooks) {
        RM_LOGW("dev: d3d9 hooks disabled");
    } else if (!InstallD3d9Hooks(std::filesystem::exists(paths.dataDir / L"d3d9_game_device.flag"))) {
        RM_LOGE("d3d9 hooks failed: no overlay");
    }
    gpumem::Init();  // the card and its memory, for the logs (gpu_memory.h)
    if (engine::Caps().buildIdentity) {
        InstallFatalErrorHook();
        // A full resource heap gets a region more ("inflate: ??? : -2", resource_heap.h); test_heap_ballast.txt fills it on purpose.
        std::string ballast;
        if (std::ifstream in(paths.dataDir / L"test_heap_ballast.txt", std::ios::binary); in) std::getline(in, ballast);
        resourceheap::InstallGrowth(resourceheap::TestBallastMb(ballast));
        InstallBufferLockHooks();
        InstallCardWaitHook();   // a card that never answers the device reset's wait (device_lost.h)
        InstallModelGuard();     // a model whose parts point past its vertices (model_guard.h)
        InstallShotPassGuard();  // a shot whose gun is gone (shot_guard.h)
        engine::ApplyCodeFixes();
        hudnames::InstallTabHook();  // each inventory tab its own player's name (hud_names.h)
    }
    if (settings.disableCombatHooks) {
        RM_LOGW("dev: combat hooks disabled");
    } else if (engine::Caps().buildIdentity) {
        TestOtherProgramsPatch(paths.dataDir);  // test_hook_pages.txt only (hook_create.h)
        InstallCombatHooks();
        InstallMercHooks();
        cockpithud::Install();
        if (settings.developerMode) InstallAttachProbe();
    }
    // The identity exchange is opt-in from Rogue's online flow, but both players need
    // the passive receiver, including a Deck using the player configuration.
    if (engine::Caps().buildIdentity && (settings.nativeMenu || settings.developerMode) && netprobe::Install())
        steamword::Install();  // Steam's word that the partner is gone, against its game still talking (steam_word.h)
    if (settings.nativeMenu && engine::Caps().buildIdentity) {
        nativemenu::Install();
        menumouse::Install();
        online_sessions::Install();
        if (settings.developerMode) nativemenu::EnableDrawProbe();
        matchui::Install();
        itemboxguard::Install();
        director::Install();
        resources::Install();
        world::Install();
        host::Install();
        areacams::Install();
        areacams::InstallSceneCamera();
        scenelook::Install();
        gameplay::Install();
        stagefix::Install();
        if (settings.directStart || engine::Caps().onlineSessionActions) autopilot::Install();
    }
    if (settings.developerMode && settings.devMenuProbe && engine::Caps().buildIdentity) {
        menuprobe::Install();
    }
    // Supported third-party mods: their files read from their own folder (empty until a mod skin is chosen).
    fileredirect::Install();
    // Enable everything in one batch: MinHook suspends every thread per apply,
    // and repeated suspensions coincided with silent clean exits of the game.
    const DWORD applyStart = GetTickCount();
    const MH_STATUS applied = MH_ApplyQueued();
    if (applied != MH_OK) {
        RM_LOGE("MH_ApplyQueued failed: %s; no hooks active", MH_StatusToString(applied));
        MarkHooksInactive();
    } else {
        RM_LOGI("all queued hooks enabled in one batch (%lu ms)", GetTickCount() - applyStart);
    }
    ModCapabilitiesReady();
    RM_LOGI("initialization complete");
    // The hooks a checking mod (RE5 Photo Mode) reads before it hooks: now that it has (late_hooks.h).
    latehooks::ApplyLate();
    gameplay::PublishReady(applied == MH_OK);
    // A hook whose code page another program held without execute (code_pages.h): each one's own line above says which.
    if (const int waited = HooksThatWaited(); waited > 0) {
        RM_LOGW("hooks: %d waited for a code page another program held without execute; %d of them made", waited,
                HooksMadeAfterWaiting());
    }
    return 0;
}

// No exception may leave this thread: it would end the game, not only the mod.
DWORD WINAPI Worker(LPVOID) {
    try {
        return StartMod();
    } catch (const std::exception& e) {
        RM_LOGE("the mod could not start: %s", e.what());
    } catch (...) {
        RM_LOGE("the mod could not start: unknown exception");
    }
    return 0;
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        DisableThreadLibraryCalls(module);
        // One copy runs the mod: with this DLL both as the game's dinput8.dll and in another
        // loader's plugins folder, the second one only forwards DirectInput (its exports).
        wchar_t name[64];
        swprintf_s(name, L"Local\\RogueMercenaries.%lu", GetCurrentProcessId());
        HANDLE once = CreateMutexW(nullptr, FALSE, name);
        if (once != nullptr && GetLastError() == ERROR_ALREADY_EXISTS) {
            CloseHandle(once);
            g_module = nullptr;  // not the running copy: no shutdown on detach either
            return TRUE;
        }
        // First: the game's resource heap is made bigger at its first start-up calls, before WinMain makes the heaps
        // (resource_heap.h; the "inflate: ??? : -2" of a full heap, Discord 1581054650415710390).
        rmre5::resourceheap::PrepareEarly();
        // As the game's dinput8.dll it is the plugin loader too: the other RE5 mods (plugins\*.dll,
        // *.asi) load now, at the time their own dinput8.dll loader would have loaded them.
        {
            wchar_t exe[MAX_PATH] = {};
            wchar_t self[MAX_PATH] = {};
            GetModuleFileNameW(nullptr, exe, MAX_PATH);
            GetModuleFileNameW(module, self, MAX_PATH);
            std::wstring gameDir(exe);
            gameDir.resize(gameDir.find_last_of(L"\\/") + 1);
            if (_wcsicmp(self, (gameDir + L"dinput8.dll").c_str()) == 0) rmre5::plugins::LoadAll(module, gameDir);
            // Enhanced Movement put in the mods folder (or its folder in plugins\, under another loader): started now, as
            // its own loader would (plugin_mods.h).
            rmre5::plugins::LoadEnhancedMovement(gameDir);
            // Project Bingo (RE4 Enemies) put in mods\Enemies\Project Bingo: the same (bingo_plugin.h).
            rmre5::bingoplugin::Load(gameDir);
        }
        if (HANDLE thread = CreateThread(nullptr, 0, &Worker, nullptr, 0, nullptr)) {
            CloseHandle(thread);
        }
    } else if (reason == DLL_PROCESS_DETACH) {
        if (g_module == nullptr) return TRUE;  // the idle copy (DLL_PROCESS_ATTACH)
        // reserved != nullptr: the process is exiting (ExitProcess), not FreeLibrary.
        RM_LOGI("process detach (%s)", reserved ? "process exit" : "FreeLibrary");
        if (reserved == nullptr) {
            rmre5::ModShutdown();
            rmre5::LogClose();
        }
    }
    return TRUE;
}
