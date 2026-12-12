// The renderer's dynamic buffer locks, done the game's way except when the device is lost (device_lost.h).
#include <windows.h>

#include <d3d9.h>
#include <MinHook.h>

#include <atomic>
#include <cstdint>
#include <mutex>

#include "address_space.h"
#include "device_lost.h"
#include "engine.h"
#include "hooks.h"
#include "log.h"
#include "re5_layout.h"

namespace rmre5 {

namespace {

using devicelost::Answer;

constexpr std::uintptr_t kBufferFlags = 0xC;
constexpr std::uintptr_t kBufferObject = 0x10;
constexpr std::uintptr_t kBufferData = 0x14;
constexpr std::uintptr_t kBufferBytes = 0x18;

using VertexLockFn = void*(__fastcall*)(void* ecx, void* buffer, char append);
using IndexLockFn = void*(__fastcall*)(void* ecx, void* buffer);
VertexLockFn g_origVertexLock = nullptr;
IndexLockFn g_origIndexLock = nullptr;

std::mutex g_spareMutex;
devicelost::SpareBlocks g_spare;
std::atomic<unsigned> g_spareLocks{0};   // locks that went to spare memory since the device was last reset
std::atomic<unsigned> g_losses{0};       // such losses this session
std::atomic<bool> g_presentSaidLost{false};

void* SpareFor(std::uintptr_t buffer, std::size_t bytes) {
    std::lock_guard<std::mutex> lock(g_spareMutex);
    return g_spare.For(buffer, bytes);
}

void NoteSpare(const char* kind, std::uintptr_t buffer, std::uint32_t bytes) {
    const unsigned n = g_spareLocks.fetch_add(1) + 1;
    if (n == 1) {
        const unsigned loss = g_losses.fetch_add(1) + 1;
        RM_LOGW("render: the device was lost as the game locked its %s buffer %08X (%u bytes, D3DERR_DEVICELOST): the frame "
                "writes into spare memory and goes on to its Present, where the game resets the device (loss %u this session)",
                kind, static_cast<unsigned>(buffer), bytes, loss);
    } else if (n == 1000 || n == 10000 || n == 100000) {
        RM_LOGW("render: %u buffer locks went to spare memory and the device has not been reset yet", n);
    }
}

// The game's lock (0x005ECE00 / 0x005ED080) step by step, with its Lock's result answered by devicelost::AnswerFor.
// `game` runs the game's own lock (for any error but a lost device: it reports it as it always did).
template <class Buffer9, class GameLock>
void* LockBuffer(void* buffer, std::uint32_t (*flagsFor)(std::uint32_t, bool), bool append, const char* kind, GameLock game) {
    const auto at = reinterpret_cast<std::uintptr_t>(buffer);
    auto* flags = reinterpret_cast<std::uint32_t*>(at + kBufferFlags);
    const std::uint32_t was = *flags;
    if (was & devicelost::kFlagLocked) return nullptr;
    auto* object = *reinterpret_cast<Buffer9**>(at + kBufferObject);
    *flags = was | devicelost::kFlagLocked;
    if (!object) return nullptr;  // the game's lock leaves it marked too
    void** data = reinterpret_cast<void**>(at + kBufferData);
    *data = nullptr;
    const HRESULT hr = object->Lock(0, 0, data, flagsFor(was, append));
    void* spare = nullptr;
    const std::uint32_t bytes = *reinterpret_cast<const std::uint32_t*>(at + kBufferBytes);
    if (hr == D3DERR_DEVICELOST) spare = SpareFor(at, bytes);
    switch (devicelost::AnswerFor(static_cast<std::int32_t>(hr), spare != nullptr)) {
        case Answer::Data:
            return *data;
        case Answer::Spare:
            *flags = was;  // not locked: the callers' unlock skips it
            *data = spare;
            NoteSpare(kind, at, bytes);
            return spare;
        case Answer::Game:
            break;
    }
    *flags = was;
    return game();
}

std::uint32_t VertexFlags(std::uint32_t bufferFlags, bool append) { return devicelost::VertexLockFlags(bufferFlags, append); }
std::uint32_t IndexFlags(std::uint32_t bufferFlags, bool) { return devicelost::IndexLockFlags(bufferFlags); }

void* __fastcall VertexLockDetour(void* ecx, void* buffer, char append) {
    return LockBuffer<IDirect3DVertexBuffer9>(buffer, &VertexFlags, append != 0, "vertex",
                                              [&] { return g_origVertexLock(ecx, buffer, append); });
}

void* __fastcall IndexLockDetour(void* ecx, void* buffer) {
    return LockBuffer<IDirect3DIndexBuffer9>(buffer, &IndexFlags, false, "index", [&] { return g_origIndexLock(ecx, buffer); });
}

bool QueueHook(std::uintptr_t target, void* detour, void** original, const char* name) {
    auto* fn = reinterpret_cast<void*>(target);
    MH_STATUS status = MH_CreateHook(fn, detour, original);
    if (status == MH_OK) status = MH_QueueEnableHook(fn);
    if (status != MH_OK) {
        RM_LOGE("hook %s at 0x%08X failed: %s", name, static_cast<unsigned>(target), MH_StatusToString(status));
        return false;
    }
    RM_LOGI("hook %s at 0x%08X queued", name, static_cast<unsigned>(target));
    return true;
}

}  // namespace

bool InstallBufferLockHooks() {
    if (!engine::Caps().bufferLocks) {
        RM_LOGW("render: the game's buffer locks are not the known code; a device lost there stays the game's fatal error");
        return false;
    }
    bool ok = QueueHook(re5::addr::kFnVertexBufferLock, reinterpret_cast<void*>(&VertexLockDetour),
                        reinterpret_cast<void**>(&g_origVertexLock), "renderer's vertex buffer lock (a lost device is survived)");
    ok &= QueueHook(re5::addr::kFnIndexBufferLock, reinterpret_cast<void*>(&IndexLockDetour), reinterpret_cast<void**>(&g_origIndexLock),
                    "renderer's index buffer lock (a lost device is survived)");
    return ok;
}

void NoteDevicePresent(void* device, long hr) {
    if (FAILED(hr) && hr != D3DERR_DEVICELOST) {
        // The game ends on this (0x00454F4D: its D3D result check, ERR08 for out of memory; Discord "RE6 chris causes memory
        // overrun crash", 2026-12-12): which error, and what was left of the 2 GB (address_space.h). Three times a game.
        static std::atomic<int> said{0};
        if (said.fetch_add(1) < 3) {
            const char* name = hr == E_OUTOFMEMORY ? "E_OUTOFMEMORY" : hr == D3DERR_OUTOFVIDEOMEMORY ? "D3DERR_OUTOFVIDEOMEMORY" : "another error";
            try {
                RM_LOGE("render: Present failed: %s (0x%08lX); memory: %s", name, static_cast<unsigned long>(hr), addrspace::Now().c_str());
            } catch (...) {  // no memory left even for the line: nothing may leave the game's Present
            }
        }
        return;
    }
    if (hr != D3DERR_DEVICELOST || g_presentSaidLost.exchange(true)) return;
    const char* front = "unknown";
    D3DDEVICE_CREATION_PARAMETERS params{};
    if (device && SUCCEEDED(static_cast<IDirect3DDevice9*>(device)->GetCreationParameters(&params)) && params.hFocusWindow) {
        front = GetForegroundWindow() == params.hFocusWindow ? "yes" : "no";
    }
    RM_LOGI("render: Present says the device is lost (game window in front: %s; %u buffer locks went to spare memory before it)",
            front, g_spareLocks.load());
}

void NoteDeviceReset(long hr) {
    if (FAILED(hr)) return;
    g_presentSaidLost = false;
    const unsigned spare = g_spareLocks.exchange(0);
    if (spare == 0) return;
    std::size_t held = 0;
    {
        std::lock_guard<std::mutex> lock(g_spareMutex);
        held = g_spare.Held();
    }
    RM_LOGI("render: the device is back (Reset ok) after %u buffer locks went to spare memory (%zu KB of it held)", spare,
            held / 1024);
}

}  // namespace rmre5
