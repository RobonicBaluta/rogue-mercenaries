#include <windows.h>

#include <d3d9.h>
#include <MinHook.h>

#include "engine.h"
#include "hook_create.h"
#include "hooks.h"
#include "log.h"
#include "memory.h"
#include "overlay.h"

namespace rmre5 {

namespace detail {
extern HookStatus g_status;
}
using detail::g_status;

namespace {

using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
using ResetFn = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
using SwapPresentFn = HRESULT(STDMETHODCALLTYPE*)(IDirect3DSwapChain9*, const RECT*, const RECT*, HWND,
                                                  const RGNDATA*, DWORD);

PresentFn g_origPresent = nullptr;
ResetFn g_origReset = nullptr;
SwapPresentFn g_origSwapPresent = nullptr;
thread_local bool t_inPresent = false;

LONGLONG QpcNow() {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}

// Time the mod adds to each presented frame (core tick + overlay), logged as
// average and worst case every 600 frames.
void RecordModFrameCost(LONGLONG ticks) {
    static LONGLONG frequency = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return f.QuadPart;
    }();
    static double sumUs = 0.0;
    static double maxUs = 0.0;
    static int frames = 0;
    const double us = static_cast<double>(ticks) * 1e6 / static_cast<double>(frequency);
    sumUs += us;
    maxUs = us > maxUs ? us : maxUs;
    if (++frames == 600) {
        RM_LOGI("perf: mod cost per frame avg %.1f us, max %.1f us (600 frames)", sumUs / frames, maxUs);
        sumUs = maxUs = 0.0;
        frames = 0;
    }
}

HRESULT STDMETHODCALLTYPE PresentDetour(IDirect3DDevice9* device, const RECT* src, const RECT* dst, HWND window,
                                         const RGNDATA* dirty) {
    if (!t_inPresent) {
        t_inPresent = true;
        if (++g_status.presents % 600 == 1) {
            RM_LOGD("present heartbeat %llu ticks %llu (device Present)", g_status.presents, g_status.ticks);
        }
        const LONGLONG start = QpcNow();
        TickGame("present");
        overlay::OnPresent(device);
        RecordModFrameCost(QpcNow() - start);
        t_inPresent = false;
    }
    const HRESULT hr = g_origPresent(device, src, dst, window, dirty);
    return AnswerDevicePresent(device, hr);
}

HRESULT STDMETHODCALLTYPE SwapPresentDetour(IDirect3DSwapChain9* chain, const RECT* src, const RECT* dst, HWND window,
                                             const RGNDATA* dirty, DWORD flags) {
    if (!t_inPresent) {
        IDirect3DDevice9* device = nullptr;
        if (SUCCEEDED(chain->GetDevice(&device))) {
            t_inPresent = true;
            if (++g_status.presents % 600 == 1) {
                RM_LOGD("present heartbeat %llu ticks %llu (swap chain Present)", g_status.presents, g_status.ticks);
            }
            TickGame("present");
            overlay::OnPresent(device);
            t_inPresent = false;
            device->Release();
        }
    }
    return g_origSwapPresent(chain, src, dst, window, dirty, flags);
}

HRESULT STDMETHODCALLTYPE ResetDetour(IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* params) {
    overlay::OnBeforeReset();
    const HRESULT hr = ResetWhileLost(device, g_origReset(device, params), [&] { return g_origReset(device, params); });
    if (SUCCEEDED(hr)) {
        overlay::OnAfterReset();
    }
    RM_LOGI("IDirect3DDevice9::Reset -> 0x%08lX", static_cast<unsigned long>(hr));
    NoteDeviceReset(hr);
    return hr;
}

// `queue`: enabled with the mod's one batch (MH_ApplyQueued); else at once (the game's device found later, after it).
bool HookOne(void* target, void* detour, void** original, const char* name, bool queue = true) {
    MH_STATUS status = CreateHookWaiting(target, detour, original);
    if (status == MH_OK) {
        status = queue ? MH_QueueEnableHook(target) : MH_EnableHook(target);
    }
    if (status != MH_OK) {
        RM_LOGE("hook %s at %p failed: %s", name, target, MH_StatusToString(status));
        return false;
    }
    RM_LOGI("hook %s at %p %s", name, target, queue ? "queued" : "enabled");
    return true;
}

// Which d3d9.dll the game has (a wrapper's in the game folder: ReShade, DXVK, a SweetFX injector) and the graphics
// adapter: what a refused probe device needs to be told apart by.
void LogD3d9Setup(IDirect3D9* d3d) {
    wchar_t path[MAX_PATH] = L"(not loaded)";
    if (HMODULE m = GetModuleHandleW(L"d3d9.dll")) GetModuleFileNameW(m, path, MAX_PATH);
    D3DADAPTER_IDENTIFIER9 id{};
    const bool known = d3d && SUCCEEDED(d3d->GetAdapterIdentifier(D3DADAPTER_DEFAULT, 0, &id));
    char narrow[MAX_PATH] = {};
    WideCharToMultiByte(CP_UTF8, 0, path, -1, narrow, MAX_PATH, nullptr, nullptr);
    RM_LOGI("d3d9: %s; adapter %s (vendor %04lX device %04lX, driver %s)", narrow, known ? id.Description : "unknown",
            known ? id.VendorId : 0ul, known ? id.DeviceId : 0ul, known ? id.Driver : "unknown");
}

// The game's own device (its renderer's, engine::GameD3dDevice), when no probe device could be made (a tester's PC,
// 2026-12-03: "d3d9 probe device creation failed: 0x80070057", so no overlay: the Rogue menu was the game's plain one).
// Waits on a thread of its own for the game to make it, then hooks Present and Reset through its vtable: the functions
// the game itself calls, whoever's d3d9.dll they are.
DWORD WINAPI HookGameDeviceLater(LPVOID) {
    const DWORD start = GetTickCount();
    std::uintptr_t device = 0;
    while ((device = engine::GameD3dDevice()) == 0) {
        if (GetTickCount() - start > 180000) {
            RM_LOGE("d3d9: the game's own device never appeared (3 minutes): no overlay");
            return 0;
        }
        Sleep(100);
    }
    const auto vtable = ReadOr<std::uintptr_t>(device, 0);
    const auto present = vtable ? ReadOr<std::uintptr_t>(vtable + 17 * 4, 0) : 0;
    const auto reset = vtable ? ReadOr<std::uintptr_t>(vtable + 16 * 4, 0) : 0;
    if (!present || !reset) {
        RM_LOGE("d3d9: the game's device %08X has no readable vtable: no overlay", static_cast<unsigned>(device));
        return 0;
    }
    bool ok = HookOne(reinterpret_cast<void*>(present), reinterpret_cast<void*>(&PresentDetour), reinterpret_cast<void**>(&g_origPresent),
                      "IDirect3DDevice9::Present (the game's own device)", false);
    ok &= HookOne(reinterpret_cast<void*>(reset), reinterpret_cast<void*>(&ResetDetour), reinterpret_cast<void**>(&g_origReset),
                  "IDirect3DDevice9::Reset (the game's own device)", false);
    g_status.d3d9 = ok;
    RM_LOGI("d3d9: overlay through the game's own device %08X after %.1f s: %s", static_cast<unsigned>(device),
            (GetTickCount() - start) / 1000.0, ok ? "ok" : "FAILED");
    return 0;
}

}  // namespace

bool InstallD3d9Hooks(bool gameDeviceOnly) {
    if (gameDeviceOnly) {
        if (!engine::Caps().renderDevice) {
            RM_LOGE("d3d9: d3d9_game_device.flag, but the game's renderer does not match: no overlay");
            return false;
        }
        RM_LOGW("d3d9: d3d9_game_device.flag: no probe device, the game's own device");
        if (HANDLE thread = CreateThread(nullptr, 0, &HookGameDeviceLater, nullptr, 0, nullptr)) {
            CloseHandle(thread);
            return true;
        }
        return false;
    }
    // A throwaway device on a hidden window exposes the d3d9 implementation's
    // vtable; the game's device shares the same function bodies.
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"RogueMercenariesD3D9Probe";
    RegisterClassExW(&wc);
    HWND window = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr,
                                  wc.hInstance, nullptr);
    if (!window) {
        RM_LOGE("d3d9 probe window failed: %lu", GetLastError());
        return false;
    }

    bool ok = false;
    bool made = false;
    IDirect3D9* d3d = Direct3DCreate9(D3D_SDK_VERSION);
    if (d3d) {
        // The first as it always was; then plainer ones (a d3d9 that maps onto another API, or a wrapper, may refuse a
        // flag: E_INVALIDARG, 0x80070057, is no d3d9 error code of its own).
        struct Try {
            DWORD flags;
            D3DFORMAT format;
            UINT size;
            const char* what;
        };
        constexpr Try kTries[] = {
            {D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_DISABLE_DRIVER_MANAGEMENT, D3DFMT_UNKNOWN, 0, "software, no driver management"},
            {D3DCREATE_SOFTWARE_VERTEXPROCESSING, D3DFMT_UNKNOWN, 0, "software"},
            {D3DCREATE_HARDWARE_VERTEXPROCESSING, D3DFMT_X8R8G8B8, 64, "hardware, X8R8G8B8 64x64"},
            {D3DCREATE_MIXED_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE, D3DFMT_X8R8G8B8, 64, "mixed, X8R8G8B8 64x64"},
        };
        for (const Try& t : kTries) {
            D3DPRESENT_PARAMETERS pp{};
            pp.Windowed = TRUE;
            pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
            pp.BackBufferFormat = t.format;
            pp.BackBufferWidth = t.size;
            pp.BackBufferHeight = t.size;
            pp.hDeviceWindow = window;
            IDirect3DDevice9* device = nullptr;
            const HRESULT hr = d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window, t.flags, &pp, &device);
            if (FAILED(hr) || !device) {
                RM_LOGE("d3d9 probe device creation failed: 0x%08lX (%s)", static_cast<unsigned long>(hr), t.what);
                continue;
            }
            made = true;
            if (&t != &kTries[0]) RM_LOGI("d3d9 probe device made (%s)", t.what);
            void** deviceVtable = *reinterpret_cast<void***>(device);
            IDirect3DSwapChain9* chain = nullptr;
            void** chainVtable = nullptr;
            if (SUCCEEDED(device->GetSwapChain(0, &chain))) {
                chainVtable = *reinterpret_cast<void***>(chain);
            }
            ok = HookOne(deviceVtable[17], reinterpret_cast<void*>(&PresentDetour),
                         reinterpret_cast<void**>(&g_origPresent), "IDirect3DDevice9::Present");
            ok &= HookOne(deviceVtable[16], reinterpret_cast<void*>(&ResetDetour),
                          reinterpret_cast<void**>(&g_origReset), "IDirect3DDevice9::Reset");
            if (chainVtable) {
                ok &= HookOne(chainVtable[3], reinterpret_cast<void*>(&SwapPresentDetour),
                              reinterpret_cast<void**>(&g_origSwapPresent), "IDirect3DSwapChain9::Present");
                chain->Release();
            }
            device->Release();
            break;
        }
        if (!made) LogD3d9Setup(d3d);
        d3d->Release();
    } else {
        RM_LOGE("d3d9 probe: Direct3DCreate9 failed");
    }
    DestroyWindow(window);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    g_status.d3d9 = ok;
    if (!made && engine::Caps().renderDevice) {
        // No device of our own: the game's, once it makes it (the overlay comes up then).
        if (HANDLE thread = CreateThread(nullptr, 0, &HookGameDeviceLater, nullptr, 0, nullptr)) {
            CloseHandle(thread);
            RM_LOGW("d3d9: no probe device; waiting for the game's own device instead");
            return true;
        }
    }
    return ok;
}

}  // namespace rmre5
