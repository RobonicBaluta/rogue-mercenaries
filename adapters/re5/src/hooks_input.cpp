#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>

#include <dinput.h>
#include <MinHook.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#include "combo_hold.h"
#include "engine.h"
#include "hook_create.h"
#include "hooks.h"
#include "log.h"
#include "memory.h"
#include "menu_mouse.h"
#include "overlay.h"
#include "re5_layout.h"
#include "steam_word.h"
#include "rm/common.h"
#include "xinput_route.h"

namespace rmre5 {

namespace detail {
extern HookSink* g_sink;
extern HookStatus g_status;
}  // namespace detail
using detail::g_sink;
using detail::g_status;

namespace {

using DirectInput8CreateFn = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
using GetDeviceStateFn = HRESULT(STDMETHODCALLTYPE*)(void* self, DWORD size, LPVOID data);
using GetDeviceDataFn = HRESULT(STDMETHODCALLTYPE*)(void* self, DWORD objectSize, LPDIDEVICEOBJECTDATA data,
                                                    LPDWORD inOut, DWORD flags);
using XInputGetStateFn = DWORD(WINAPI*)(DWORD user, void* state);
using XInputGetCapabilitiesFn = DWORD(WINAPI*)(DWORD user, DWORD flags, void* caps);

struct DeviceHook {
    void* target = nullptr;
    GetDeviceStateFn originalState = nullptr;
    GetDeviceDataFn originalData = nullptr;
};

// dinput8 may implement the A and W interfaces with distinct functions; each
// distinct target gets its own trampoline.
DeviceHook g_stateHooks[2];
DeviceHook g_dataHooks[2];
// The raw input of the last polls (RawKeyDown and friends); written on the game thread.
unsigned char g_rawKeys[256] = {};
unsigned char g_rawMouse[8] = {};  // the mouse's buttons as the game's last poll had them (the KEYS tab's mouse keys)
unsigned char g_rawJoy[32] = {};
bool g_rawJoySeen = false;
unsigned short g_rawXButtons = 0;
// M10: every XInput user's last buttons and answer; player 1's pad (the primary user); the combos
// owned on the other users' pads.
std::atomic<unsigned short> g_rawXButtonsUser[4];
std::atomic<unsigned char> g_rawXLeftTriggerUser[4];  // each user's left trigger (0..255) as its pad reports it
std::atomic<unsigned char> g_rawXRightTriggerUser[4];  // ...and right trigger (the SHOP's filters, 2026-12-12)
std::atomic<bool> g_xConnected[4];
std::atomic<int> g_primaryPadUser{0};
std::atomic<std::uint32_t> g_rawXLeftStickUser[4];  // each user's left stick: x in the low half, y in the high
std::atomic<std::uint32_t> g_rawXRightStickUser[4];  // ... and right stick (the drone view's turn)
std::atomic<long> g_mouseMotionX{0}, g_mouseMotionY{0};  // the mouse's counts since TakeMouseMotion last took them
std::atomic<int> g_mutedPad{-1};                    // SetMenuMutedPad: the user whose pad the game reads as idle ...
std::atomic<ULONGLONG> g_mutedPadAt{0};             // ... while it was set again in the last moments (every menu frame)
std::vector<unsigned short> g_ownedPads[4];
std::vector<combo::Hold> g_padHolds[4];  // per combo: how its buttons are being held (combo_hold.h)
XInputGetStateFn g_origXInputGetState = nullptr;
XInputGetCapabilitiesFn g_origXInputGetCapabilities = nullptr;
// Another mod's XInput in front of the hooked one (xinput_route.h, RE3Controls): the functions the game's import slot held
// as ours went in front, and how deep in them this thread's call is (the outermost of ours does the mod's part, once).
std::uintptr_t g_hookedXInputGetState = 0;  // the export the hook is on
xroute::Chain<XInputGetStateFn> g_padChain;
thread_local xroute::Depth t_padDepth;

// Virtual pads (SetVirtualPad, developer mode) and the polls per user.
std::mutex g_virtualMutex;
VirtualPad g_virtual[4];
DWORD g_virtualPacket[4] = {};
std::atomic<unsigned long> g_polls[4];
std::atomic<bool> g_pollLogged[4];

bool Blocking() { return g_sink && g_sink->BlockGameInput(); }
// Keys and buttons only (HookSink::HoldGameButtons); under a full block that one rules.
bool Holding() { return g_sink && !g_sink->BlockGameInput() && g_sink->HoldGameButtons(); }
// Holding, and the movement stick too (HookSink::HoldGameMoves).
bool HoldingMoves() { return Holding() && g_sink->HoldGameMoves(); }

// The mod's own bindings (SetOwnedInputs) and, per binding, how its buttons are being held (combo_hold.h).
std::mutex g_ownedMutex;
std::vector<OwnedInput> g_owned;
std::vector<combo::Hold> g_xHolds;
std::vector<combo::Hold> g_joyHolds;
// The game's taunt on a DirectInput pad: its two stick clicks' button numbers (SetGameTauntJoy; 0 until known).
std::atomic<unsigned> g_tauntJoy{0};

// A combo's wait given up for the game's taunt (combo_hold.h): the first few of a session in the log.
void LogTauntPassed(const char* device, unsigned combo) {
    static std::atomic<int> told{0};
    if (told.fetch_add(1) < 8) RM_LOGI("input: both stick clicks down on %s (the game's taunt): the mod's combo %04X stops holding them back", device, combo);
}

unsigned short HideXInput(unsigned short buttons) {
    std::lock_guard lock(g_ownedMutex);
    const ULONGLONG now = GetTickCount64();
    unsigned short hide = 0;
    for (std::size_t i = 0; i < g_owned.size() && i < g_xHolds.size(); ++i) {
        if (g_owned[i].xinput == 0) continue;
        bool forGame = false;
        hide |= static_cast<unsigned short>(
            combo::Hide(g_owned[i].xinput, buttons, combo::kXInputTaunt, g_xHolds[i], now, g_owned[i].windowMs, &forGame, g_owned[i].xinputLead));
        if (forGame) LogTauntPassed("player 1's XInput pad", g_owned[i].xinput);
    }
    return hide;
}

// The owned combos on another player's pad (SetOwnedPadInputs), with the same combo window as
// player 1's (combo::Hide).
unsigned short HidePad(int user, unsigned short buttons) {
    std::lock_guard lock(g_ownedMutex);
    const ULONGLONG now = GetTickCount64();
    unsigned short hide = 0;
    auto& combos = g_ownedPads[user];
    auto& holds = g_padHolds[user];
    for (std::size_t i = 0; i < combos.size() && i < holds.size(); ++i) {
        bool forGame = false;
        // Led by LB, as every combo of the mod's (OwnedFor): its other buttons without LB are the game's at once.
        const unsigned lead = (combos[i] & 0x0100) != 0 && combos[i] != 0x0100 ? 0x0100u : 0u;
        hide |= static_cast<unsigned short>(combo::Hide(combos[i], buttons, combo::kXInputTaunt, holds[i], now, combo::kWindowMs, &forGame, lead));
        if (forGame) LogTauntPassed("another player's XInput pad", combos[i]);
    }
    return hide;
}

unsigned HideJoy(const BYTE* rgb, int count) {
    std::lock_guard lock(g_ownedMutex);
    const ULONGLONG now = GetTickCount64();
    unsigned down = 0;
    for (int i = 0; i < count && i < 32; ++i) {
        if (rgb[i] & 0x80) down |= 1u << i;
    }
    const unsigned taunt = g_tauntJoy.load();
    unsigned hide = 0;
    for (std::size_t i = 0; i < g_owned.size() && i < g_joyHolds.size(); ++i) {
        if (g_owned[i].joy == 0) continue;
        bool forGame = false;
        hide |= combo::Hide(g_owned[i].joy, down, taunt, g_joyHolds[i], now, g_owned[i].windowMs, &forGame, g_owned[i].joyLead);
        if (forGame) LogTauntPassed("the DirectInput pad", g_owned[i].joy);
    }
    return hide;
}

bool KeyOwned(int scancode) {
    std::lock_guard lock(g_ownedMutex);
    for (const OwnedInput& o : g_owned) {
        if (o.key == scancode) return true;
    }
    return false;
}

void Tick() { TickGame("dinput"); }

// Device kind by object pointer, learned once through GetCapabilities.
enum class Kind { Unknown, Keyboard, Mouse, Other };
struct KnownDevice {
    void* device = nullptr;
    Kind kind = Kind::Unknown;
};
KnownDevice g_devices[16];

const char* KindName(Kind kind) {
    switch (kind) {
        case Kind::Keyboard: return "keyboard";
        case Kind::Mouse: return "mouse";
        case Kind::Other: return "other";
        default: return "unknown";
    }
}

Kind KindOf(void* device, const char* via, DWORD size) {
    for (const auto& known : g_devices) {
        if (known.device == device) return known.kind;
    }
    using GetCapabilitiesFn = HRESULT(STDMETHODCALLTYPE*)(void*, LPDIDEVCAPS);
    auto getCaps = reinterpret_cast<GetCapabilitiesFn>((*reinterpret_cast<void***>(device))[3]);
    DIDEVCAPS caps{};
    caps.dwSize = sizeof(caps);
    Kind kind = Kind::Other;
    if (SUCCEEDED(getCaps(device, &caps))) {
        const BYTE type = GET_DIDEVICE_TYPE(caps.dwDevType);
        kind = type == DI8DEVTYPE_KEYBOARD ? Kind::Keyboard : type == DI8DEVTYPE_MOUSE ? Kind::Mouse : Kind::Other;
    }
    for (auto& known : g_devices) {
        if (!known.device) {
            known.device = device;
            known.kind = kind;
            RM_LOGI("dinput device %p is %s (first seen via %s, size %lu)", device, KindName(kind), via, size);
            break;
        }
    }
    return kind;
}

// Keys and buttons pressed while the overlay owned input stay hidden from the
// game until released, so the key that closes the menu never leaks through.
bool g_heldKeys[256]{};
bool g_heldButtons[8]{};
bool g_bufferedButtons[8]{};

void FilterKeyboard(unsigned char* keys, bool blocking) {
    for (int i = 0; i < 256; ++i) {
        if (!blocking && (keys[i] & 0x80) && KeyOwned(i)) {
            keys[i] = 0;  // the mod's key
            continue;
        }
        const bool down = (keys[i] & 0x80) != 0;
        if (blocking) {
            g_heldKeys[i] = g_heldKeys[i] || down;
            keys[i] = 0;
        } else if (g_heldKeys[i]) {
            if (down) {
                keys[i] = 0;
            } else {
                g_heldKeys[i] = false;
            }
        }
    }
}

void FilterMouse(void* data, DWORD size, bool blocking) {
    auto* mouse = static_cast<DIMOUSESTATE*>(data);
    const int buttons = size == sizeof(DIMOUSESTATE2) ? 8 : 4;
    BYTE* rgb = mouse->rgbButtons;
    std::memcpy(g_rawMouse, rgb, static_cast<std::size_t>(buttons));
    if (!blocking) {
        // A mouse button the KEYS tab gave one of the mod's keys (0x100 + its button, rm/key_binds.h): the mod's.
        for (int i = 0; i < buttons; ++i) {
            if ((rgb[i] & 0x80) && KeyOwned(0x100 + i)) rgb[i] = 0;
        }
    }
    if (blocking) {
        for (int i = 0; i < buttons; ++i) g_heldButtons[i] = g_heldButtons[i] || (rgb[i] & 0x80);
        std::memset(data, 0, size);
        return;
    }
    for (int i = 0; i < buttons; ++i) {
        if (!g_heldButtons[i]) continue;
        if (rgb[i] & 0x80) {
            rgb[i] = 0;
        } else {
            g_heldButtons[i] = false;
        }
    }
}

template <int Index>
HRESULT STDMETHODCALLTYPE GetDeviceStateDetour(void* self, DWORD size, LPVOID data) {
    const HRESULT hr = g_stateHooks[Index].originalState(self, size, data);
    if (FAILED(hr) || !data) {
        if (size == 256) Tick();
        return hr;
    }
    const Kind kind = KindOf(self, "GetDeviceState", size);
    const bool blocking = Blocking();
    if (size == sizeof(DIJOYSTATE) || size == sizeof(DIJOYSTATE2)) {
        auto* joy = reinterpret_cast<DIJOYSTATE*>(data);
        std::memcpy(g_rawJoy, joy->rgbButtons, sizeof(g_rawJoy));
        g_rawJoySeen = true;
        if (!blocking) {
            const unsigned hide = HideJoy(joy->rgbButtons, 32);
            for (int i = 0; i < 32; ++i) {
                if (hide & (1u << i)) joy->rgbButtons[i] = 0;
            }
        }
        if (Holding()) {
            // Buttons and the d-pad (POV hats, centered 0xFFFFFFFF); the axes (sticks) stay.
            if (size == sizeof(DIJOYSTATE2)) {
                std::memset(reinterpret_cast<DIJOYSTATE2*>(data)->rgbButtons, 0, sizeof(DIJOYSTATE2::rgbButtons));
            } else {
                std::memset(joy->rgbButtons, 0, sizeof(joy->rgbButtons));
            }
            for (int i = 0; i < 4; ++i) joy->rgdwPOV[i] = 0xFFFFFFFF;
        }
    }
    if (size == 256) {  // keyboard state array: the once-per-frame poll
        std::memcpy(g_rawKeys, data, sizeof(g_rawKeys));
        overlay::FeedKeyboard(static_cast<const unsigned char*>(data));
        Tick();
        FilterKeyboard(static_cast<unsigned char*>(data), Blocking());
        if (Holding()) std::memset(data, 0, size);
    } else if (kind == Kind::Mouse && (size == sizeof(DIMOUSESTATE) || size == sizeof(DIMOUSESTATE2))) {
        const auto* mouse = static_cast<const DIMOUSESTATE*>(data);
        g_mouseMotionX.fetch_add(mouse->lX);
        g_mouseMotionY.fetch_add(mouse->lY);
        overlay::FeedMouse(mouse->lX, mouse->lY, mouse->lZ, mouse->rgbButtons);
        menumouse::Feed(mouse->lX, mouse->lY, mouse->lZ, mouse->rgbButtons);
        // An in-match mod screen has the mouse: like the overlay's block, buttons held then stay
        // hidden from the game until released.
        FilterMouse(data, size, blocking || menumouse::CaptureGameMouse());
        if (Holding()) {
            // Its buttons and wheel; the movement (the camera) stays.
            if (size == sizeof(DIMOUSESTATE2)) {
                auto* held = static_cast<DIMOUSESTATE2*>(data);
                held->lZ = 0;
                std::memset(held->rgbButtons, 0, sizeof(held->rgbButtons));
            } else {
                auto* held = static_cast<DIMOUSESTATE*>(data);
                held->lZ = 0;
                std::memset(held->rgbButtons, 0, sizeof(held->rgbButtons));
            }
        }
    } else if (blocking) {
        std::memset(data, 0, size);
        if (size == sizeof(DIJOYSTATE) || size == sizeof(DIJOYSTATE2)) {
            // Centered POV hats are 0xFFFFFFFF, not 0.
            auto* pov = reinterpret_cast<DIJOYSTATE*>(data)->rgdwPOV;
            for (int i = 0; i < 4; ++i) {
                pov[i] = 0xFFFFFFFF;
            }
        }
    }
    return hr;
}

// Buffered mouse records feed the overlay cursor; records for keys or buttons
// that must stay hidden are removed from the batch the game receives.
void FilterBuffered(Kind kind, DWORD objectSize, LPDIDEVICEOBJECTDATA data, LPDWORD inOut, bool blocking, bool holding) {
    auto* base = reinterpret_cast<unsigned char*>(data);
    long dx = 0, dy = 0, wheel = 0;
    bool mouseEvents = false;
    DWORD kept = 0;
    // An in-match mod screen has the mouse (menu_mouse): its records count as blocked.
    if (kind == Kind::Mouse && menumouse::CaptureGameMouse()) blocking = true;
    for (DWORD i = 0; i < *inOut; ++i) {
        auto* record = reinterpret_cast<DIDEVICEOBJECTDATA*>(base + i * objectSize);
        const DWORD ofs = record->dwOfs;
        const bool pressed = (record->dwData & 0x80) != 0;
        bool drop = blocking;
        if (kind == Kind::Mouse) {
            mouseEvents = true;
            if (ofs == DIMOFS_X) dx += static_cast<LONG>(record->dwData);
            else if (ofs == DIMOFS_Y) dy += static_cast<LONG>(record->dwData);
            else if (ofs == DIMOFS_Z) wheel += static_cast<LONG>(record->dwData);
            else if (ofs >= DIMOFS_BUTTON0 && ofs <= DIMOFS_BUTTON7) {
                const DWORD button = ofs - DIMOFS_BUTTON0;
                g_bufferedButtons[button] = pressed;
                if (KeyOwned(0x100 + static_cast<int>(button))) drop = true;  // the mod's key (FilterMouse)
                if (blocking && pressed) g_heldButtons[button] = true;
                if (!blocking && g_heldButtons[button]) {
                    drop = true;
                    if (!pressed) g_heldButtons[button] = false;
                }
                drop = drop || holding;
            }
            if (ofs == DIMOFS_Z) drop = drop || holding;  // the wheel
        } else if (kind == Kind::Keyboard && ofs < 256) {
            if (KeyOwned(static_cast<int>(ofs))) drop = true;
            if (blocking && pressed) g_heldKeys[ofs] = true;
            if (!blocking && g_heldKeys[ofs]) {
                drop = true;
                if (!pressed) g_heldKeys[ofs] = false;
            }
            drop = drop || holding;
        }
        if (!drop) {
            if (kept != i) std::memcpy(base + kept * objectSize, record, objectSize);
            ++kept;
        }
    }
    *inOut = kept;
    if (mouseEvents) {
        unsigned char buttons[4];
        for (int i = 0; i < 4; ++i) buttons[i] = g_bufferedButtons[i] ? 0x80 : 0;
        g_mouseMotionX.fetch_add(dx);
        g_mouseMotionY.fetch_add(dy);
        overlay::FeedMouse(dx, dy, wheel, buttons);
        menumouse::Feed(dx, dy, wheel, buttons);
    }
}

template <int Index>
HRESULT STDMETHODCALLTYPE GetDeviceDataDetour(void* self, DWORD objectSize, LPDIDEVICEOBJECTDATA data, LPDWORD inOut,
                                              DWORD flags) {
    const HRESULT hr = g_dataHooks[Index].originalData(self, objectSize, data, inOut, flags);
    if (SUCCEEDED(hr) && inOut && data && !(flags & DIGDD_PEEK) && objectSize >= sizeof(DIDEVICEOBJECTDATA)) {
        FilterBuffered(KindOf(self, "GetDeviceData", objectSize), objectSize, data, inOut, Blocking(), Holding());
    } else if (SUCCEEDED(hr) && inOut && !data && Blocking() && !(flags & DIGDD_PEEK)) {
        *inOut = 0;  // flush-only call
    }
    return hr;
}

// The mod's part of a pad's poll: what it reads of the pad, and what the game gets of it.
DWORD PadPolled(DWORD user, void* state, DWORD result) {
    if (user < 4) {
        g_polls[user].fetch_add(1);
        if (!g_pollLogged[user].exchange(true)) {
            RM_LOGI("xinput: the game polls user %lu (first answer %lu)", static_cast<unsigned long>(user), static_cast<unsigned long>(result));
        }
        VirtualPad v;
        DWORD packet = 0;
        {
            std::lock_guard lock(g_virtualMutex);
            v = g_virtual[user];
            packet = g_virtualPacket[user];
        }
        if (v.on && state) {
            // XINPUT_STATE: DWORD packet number, then XINPUT_GAMEPAD (WORD buttons, BYTE left and right
            // triggers, SHORT thumbs LX LY RX RY).
            auto* p = static_cast<unsigned char*>(state);
            std::memcpy(p, &packet, 4);
            std::memcpy(p + 4, &v.buttons, 2);
            p[6] = v.lt;
            p[7] = v.rt;
            const short thumbs[4] = {v.lx, v.ly, v.rx, v.ry};
            std::memcpy(p + 8, thumbs, sizeof(thumbs));
            result = ERROR_SUCCESS;
        }
        g_xConnected[user].store(result == ERROR_SUCCESS);  // as the game sees it (a developer's virtual pad too)
    }
    const int primary = g_primaryPadUser.load();
    if (result == ERROR_SUCCESS && state && user < 4) {
        // XINPUT_STATE: DWORD packet number, then XINPUT_GAMEPAD whose first WORD is the buttons.
        unsigned short raw = 0;
        std::memcpy(&raw, static_cast<const char*>(state) + sizeof(DWORD), sizeof(raw));
        g_rawXButtonsUser[user].store(raw);
        g_rawXLeftTriggerUser[user].store(static_cast<const unsigned char*>(state)[sizeof(DWORD) + 2]);
        g_rawXRightTriggerUser[user].store(static_cast<const unsigned char*>(state)[sizeof(DWORD) + 3]);
        std::uint16_t stick[2] = {};  // the gamepad block's LX and LY, after its buttons and triggers
        std::memcpy(stick, static_cast<const char*>(state) + sizeof(DWORD) + 4, sizeof(stick));
        g_rawXLeftStickUser[user].store(static_cast<std::uint32_t>(stick[0]) | (static_cast<std::uint32_t>(stick[1]) << 16));
        std::uint16_t right[2] = {};  // sThumbRX and sThumbRY, after the left stick
        std::memcpy(right, static_cast<const char*>(state) + sizeof(DWORD) + 8, sizeof(right));
        g_rawXRightStickUser[user].store(static_cast<std::uint32_t>(right[0]) | (static_cast<std::uint32_t>(right[1]) << 16));
        if (static_cast<int>(user) == primary) g_rawXButtons = raw;
    } else if (user < 4) {
        g_rawXButtonsUser[user].store(0);
        g_rawXLeftTriggerUser[user].store(0);
        g_rawXRightTriggerUser[user].store(0);
        g_rawXLeftStickUser[user].store(0);
        g_rawXRightStickUser[user].store(0);
        if (static_cast<int>(user) == primary) g_rawXButtons = 0;
    }
    if (result == ERROR_SUCCESS && state && user < 4 && static_cast<int>(user) == g_mutedPad.load() &&
        GetTickCount64() - g_mutedPadAt.load() < 300) {
        // Both players' CHARACTERS (SetMenuMutedPad): player 2's pad moves their own cursor, read above; the game's menu
        // sees it idle so it does not move player 1's too. Only while the screen keeps asking: a menu gone without its
        // goodbye frees the pad by itself.
        std::memset(static_cast<char*>(state) + sizeof(DWORD), 0, 12);
    }
    if (Blocking() && result == ERROR_SUCCESS && state) {
        // XINPUT_STATE: DWORD packet number followed by the gamepad block.
        std::memset(static_cast<char*>(state) + sizeof(DWORD), 0, 12);
    } else if (result == ERROR_SUCCESS && state && static_cast<int>(user) == primary) {
        auto* buttons = reinterpret_cast<unsigned short*>(static_cast<char*>(state) + sizeof(DWORD));
        const unsigned short hide = HideXInput(*buttons);
        if (hide) *buttons = static_cast<unsigned short>(*buttons & ~hide);
    } else if (result == ERROR_SUCCESS && state && user < 4) {
        auto* buttons = reinterpret_cast<unsigned short*>(static_cast<char*>(state) + sizeof(DWORD));
        const unsigned short hide = HidePad(static_cast<int>(user), *buttons);
        if (hide) *buttons = static_cast<unsigned short>(*buttons & ~hide);
    }
    if (result == ERROR_SUCCESS && state && Holding()) {
        // The gamepad block's buttons (a WORD) and its two triggers (a BYTE each); the sticks stay.
        std::memset(static_cast<char*>(state) + sizeof(DWORD), 0, 4);
        // The left stick (sThumbLX, sThumbLY) too while the moves are held; the right one (the camera) stays.
        if (HoldingMoves()) std::memset(static_cast<char*>(state) + sizeof(DWORD) + 4, 0, 4);
    }
    return result;
}

// The exported XInputGetState. Reached from inside the slot's function below (another mod's that asks this DLL), the mod's
// part is the outer call's: read here too, the buttons the mod holds back would come out of the outer one as let go.
DWORD WINAPI XInputGetStateDetour(DWORD user, void* state) {
    return xroute::ThroughExport(t_padDepth, g_origXInputGetState, [&](DWORD result) { return PadPolled(user, state, result); }, user, state);
}

// The game's import slot for XInputGetState, once another mod pointed it past that export (FollowPadCalls; only with the
// export hooked, so g_origXInputGetState is there).
DWORD WINAPI XInputGetStateFromSlot(DWORD user, void* state) {
    const auto inSlot = reinterpret_cast<XInputGetStateFn>(ReadOr<std::uintptr_t>(re5::addr::kImportXInputGetState, 0));
    return xroute::ThroughSlot(t_padDepth, g_padChain, inSlot, &XInputGetStateFromSlot, g_origXInputGetState,
                               [&](DWORD result) { return PadPolled(user, state, result); }, user, state);
}

// The file a function lies in, for the log.
std::string FileOf(std::uintptr_t address) {
    HMODULE module = nullptr;
    wchar_t path[MAX_PATH] = {};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(address), &module) ||
        GetModuleFileNameW(module, path, MAX_PATH) == 0)
        return "no file";
    return rm::PathText(std::filesystem::path(path));
}

// `ours` into the game's import slot while it still holds `theirs`. The slot is data; its page stays writable once made so:
// RE3Controls opens, writes and closes it from its own thread, and closing it here could fault a write of theirs.
bool PutInSlot(std::uintptr_t slot, std::uintptr_t theirs, std::uintptr_t ours) {
    MEMORY_BASIC_INFORMATION page{};
    if (VirtualQuery(reinterpret_cast<void*>(slot), &page, sizeof(page)) == 0 || page.State != MEM_COMMIT) return false;
    constexpr DWORD kWritable = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    DWORD old = 0;
    if ((page.Protect & kWritable) == 0 && !VirtualProtect(reinterpret_cast<void*>(slot), sizeof(void*), PAGE_READWRITE, &old)) return false;
    __try {
        return InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(slot), reinterpret_cast<void*>(ours),
                                                 reinterpret_cast<void*>(theirs)) == reinterpret_cast<void*>(theirs);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Game thread, four times a second: where the game's controller calls go. Past the hooked export (xinput_route.h), the mod
// goes in front of whatever is there, and calls it.
void FollowPadCalls(ULONGLONG now) {
    static ULONGLONG looked = 0;
    if (now - looked < 250) return;
    looked = now;
    if (!engine::Caps().padImport) return;
    static xroute::Watch watch;
    const auto ours = reinterpret_cast<std::uintptr_t>(&XInputGetStateFromSlot);
    const auto slot = ReadOr<std::uintptr_t>(re5::addr::kImportXInputGetState, 0);
    switch (watch.Look(slot, g_hookedXInputGetState, ours, now)) {
        case xroute::Act::None: break;
        case xroute::Act::Take:
        {
            const bool added = g_padChain.Add(reinterpret_cast<XInputGetStateFn>(slot));
            const bool put = added && PutInSlot(re5::addr::kImportXInputGetState, slot, ours);
            const DWORD error = GetLastError();
            watch.Taken();  // a failed try counts too: the watch gives up, and says so, after a few
            if (put) {
                RM_LOGI("xinput: the game's controller calls went to 0x%08X in %s, past the mod's hook: the mod now listens in front of it",
                        static_cast<unsigned>(slot), FileOf(slot).c_str());
            } else if (watch.Takes() == 1) {
                RM_LOGW("xinput: the game's controller calls go to 0x%08X in %s, past the mod's hook, and the mod could not go in front of "
                        "it (%s, error %lu); it tries again",
                        static_cast<unsigned>(slot), FileOf(slot).c_str(), added ? "the slot not written" : "too many in front", error);
            }
            break;
        }
        case xroute::Act::GiveUp:
            RM_LOGW("xinput: the game's controller calls still go to 0x%08X in %s after %d tries: the mod sees no controller",
                    static_cast<unsigned>(slot), FileOf(slot).c_str(), watch.Takes());
            break;
    }
}

DWORD WINAPI XInputGetCapabilitiesDetour(DWORD user, DWORD flags, void* caps) {
    bool virtualOn = false;
    if (user < 4) {
        std::lock_guard lock(g_virtualMutex);
        virtualOn = g_virtual[user].on;
    }
    if (virtualOn && caps) {
        // XINPUT_CAPABILITIES (20 bytes): Type, SubType, Flags, then a gamepad block of what it has.
        auto* p = static_cast<unsigned char*>(caps);
        std::memset(p, 0, 20);
        p[0] = 1;  // XINPUT_DEVTYPE_GAMEPAD
        p[1] = 1;  // XINPUT_DEVSUBTYPE_GAMEPAD
        const unsigned short all = 0xF3FF;
        std::memcpy(p + 4, &all, 2);
        p[6] = p[7] = 0xFF;
        const short full = 0x7FFF;
        for (int k = 0; k < 4; ++k) std::memcpy(p + 8 + k * 2, &full, 2);
        return ERROR_SUCCESS;
    }
    return g_origXInputGetCapabilities(user, flags, caps);
}

bool HookOne(void* target, void* detour, void** original, const char* name) {
    MH_STATUS status = CreateHookWaiting(target, detour, original);
    if (status == MH_OK) {
        status = MH_QueueEnableHook(target);
    }
    if (status != MH_OK) {
        RM_LOGE("hook %s at %p failed: %s", name, target, MH_StatusToString(status));
        return false;
    }
    RM_LOGI("hook %s at %p queued", name, target);
    return true;
}

template <class Device>
void CollectTargets(Device* device, std::vector<void*>& state, std::vector<void*>& data) {
    void** vtable = *reinterpret_cast<void***>(device);
    auto add = [](std::vector<void*>& list, void* fn) {
        for (void* existing : list) {
            if (existing == fn) {
                return;
            }
        }
        list.push_back(fn);
    };
    add(state, vtable[9]);   // GetDeviceState
    add(data, vtable[10]);   // GetDeviceData
}

}  // namespace

// The skills' bindings now come and go with the player's state (skill_keys.h: back to the game while dying, held or hit), so
// a change keeps the hold of every binding the old list had too, and a binding taken while its buttons are already down
// (LB held through a hit reaction, the knife out) leaves them to the game until they are let go (combo::Hold passed): a fresh
// hold would hold LB back for its window and the knife would drop.
void SetOwnedInputs(const std::vector<OwnedInput>& inputs) {
    std::lock_guard lock(g_ownedMutex);
    const auto sameBinding = [](const OwnedInput& a, const OwnedInput& b) {
        return a.key == b.key && a.xinput == b.xinput && a.joy == b.joy && a.windowMs == b.windowMs && a.xinputLead == b.xinputLead &&
               a.joyLead == b.joyLead;
    };
    const bool same = inputs.size() == g_owned.size() && std::equal(inputs.begin(), inputs.end(), g_owned.begin(), sameBinding);
    if (same) return;
    unsigned joyDown = 0;
    for (int i = 0; i < 32; ++i) {
        if (g_rawJoy[i] & 0x80) joyDown |= 1u << i;
    }
    const unsigned xDown = g_rawXButtons;
    std::vector<combo::Hold> xHolds, joyHolds;
    for (const OwnedInput& o : inputs) {
        const auto old = std::find_if(g_owned.begin(), g_owned.end(), [&](const OwnedInput& was) { return sameBinding(was, o); });
        const auto k = static_cast<std::size_t>(old - g_owned.begin());
        if (old != g_owned.end() && k < g_xHolds.size() && k < g_joyHolds.size()) {
            xHolds.push_back(g_xHolds[k]);
            joyHolds.push_back(g_joyHolds[k]);
            continue;
        }
        xHolds.push_back(combo::TakenHold(o.xinput, xDown));
        joyHolds.push_back(combo::TakenHold(o.joy, joyDown));
    }
    g_owned = inputs;
    g_xHolds = std::move(xHolds);
    g_joyHolds = std::move(joyHolds);
}

bool RawKeyDown(int scancode) {
    if (scancode >= 0x100 && scancode < 0x108) {
        const int button = scancode - 0x100;  // a mouse button (rm/key_binds.h kMouseMiddle ...): polled or buffered
        return (g_rawMouse[button] & 0x80) != 0 || g_bufferedButtons[button];
    }
    return scancode >= 0 && scancode < 256 && (g_rawKeys[scancode] & 0x80) != 0;
}
bool RawJoyButton(int index) { return index >= 0 && index < 32 && (g_rawJoy[index] & 0x80) != 0; }
bool RawJoySeen() { return g_rawJoySeen; }
unsigned short RawXInputButtons() { return g_rawXButtons; }

void SetPrimaryPadUser(int user) {
    const int clamped = user < 0 || user > 3 ? -1 : user;
    if (g_primaryPadUser.exchange(clamped) != clamped) {
        RM_LOGI("input: player 1's pad is %s", clamped < 0 ? "none (the keyboard)" : ("XInput user " + std::to_string(clamped)).c_str());
    }
}

int PrimaryPadUser() { return g_primaryPadUser.load(); }

unsigned short RawXInputButtonsOf(int user) { return user >= 0 && user < 4 ? g_rawXButtonsUser[user].load() : 0; }
unsigned char RawXInputLeftTriggerOf(int user) { return user >= 0 && user < 4 ? g_rawXLeftTriggerUser[user].load() : 0; }
unsigned char RawXInputRightTriggerOf(int user) { return user >= 0 && user < 4 ? g_rawXRightTriggerUser[user].load() : 0; }

bool XInputConnected(int user) { return user >= 0 && user < 4 && g_xConnected[user].load(); }

void SetMenuMutedPad(int user) {
    const int clamped = user < 0 || user > 3 ? -1 : user;
    g_mutedPadAt.store(GetTickCount64());
    if (g_mutedPad.exchange(clamped) != clamped) {
        RM_LOGI("input: %s", clamped < 0 ? "no pad kept from the game's menu" : ("XInput user " + std::to_string(clamped) + "'s pad kept from the game's menu (player 2's own cursor)").c_str());
    }
}

bool RawXInputLeftStickOf(int user, short* x, short* y) {
    if (user < 0 || user > 3 || !g_xConnected[user].load()) return false;
    const std::uint32_t packed = g_rawXLeftStickUser[user].load();
    if (x) *x = static_cast<short>(static_cast<std::uint16_t>(packed & 0xFFFFu));
    if (y) *y = static_cast<short>(static_cast<std::uint16_t>(packed >> 16));
    return true;
}

bool RawXInputRightStickOf(int user, short* x, short* y) {
    if (user < 0 || user > 3 || !g_xConnected[user].load()) return false;
    const std::uint32_t packed = g_rawXRightStickUser[user].load();
    if (x) *x = static_cast<short>(static_cast<std::uint16_t>(packed & 0xFFFFu));
    if (y) *y = static_cast<short>(static_cast<std::uint16_t>(packed >> 16));
    return true;
}

void TakeMouseMotion(long* dx, long* dy) {
    const long x = g_mouseMotionX.exchange(0), y = g_mouseMotionY.exchange(0);
    if (dx) *dx = x;
    if (dy) *dy = y;
}

void SetOwnedPadInputs(int user, const std::vector<unsigned short>& combos) {
    if (user < 0 || user > 3) return;
    std::lock_guard lock(g_ownedMutex);
    if (g_ownedPads[user] == combos) return;
    // As SetOwnedInputs: a combo the old list had keeps its hold, a new one with its buttons down leaves them to the game.
    const unsigned down = g_rawXButtonsUser[user].load();
    std::vector<combo::Hold> holds;
    for (const unsigned short binding : combos) {
        const auto old = std::find(g_ownedPads[user].begin(), g_ownedPads[user].end(), binding);
        const auto k = static_cast<std::size_t>(old - g_ownedPads[user].begin());
        if (old != g_ownedPads[user].end() && k < g_padHolds[user].size()) {
            holds.push_back(g_padHolds[user][k]);
            continue;
        }
        holds.push_back(combo::TakenHold(binding, down));
    }
    g_ownedPads[user] = combos;
    g_padHolds[user] = std::move(holds);
}

void SetGameTauntJoy(unsigned buttons) { g_tauntJoy.store(buttons); }

void SetVirtualPad(int user, const VirtualPad& pad) {
    if (user < 0 || user > 3) return;
    std::lock_guard lock(g_virtualMutex);
    const VirtualPad& old = g_virtual[user];
    if (old.on != pad.on || old.buttons != pad.buttons || old.lt != pad.lt || old.rt != pad.rt || old.lx != pad.lx ||
        old.ly != pad.ly || old.rx != pad.rx || old.ry != pad.ry) {
        ++g_virtualPacket[user];
    }
    g_virtual[user] = pad;
}

VirtualPad GetVirtualPad(int user) {
    if (user < 0 || user > 3) return {};
    std::lock_guard lock(g_virtualMutex);
    return g_virtual[user];
}

unsigned long XInputPolls(int user) { return user >= 0 && user < 4 ? g_polls[user].load() : 0; }

void TickGame(const char* source) {
    // The main thread both polls input and presents (observed on build
    // 11465250). DirectInput polling stops while the window is unfocused, so
    // either source may drive the tick; only the first thread seen counts.
    const DWORD thread = GetCurrentThreadId();
    if (g_status.gameThreadId == 0) {
        g_status.gameThreadId = thread;
        RM_LOGI("game thread is t%05lu (first tick from %s)", thread, source);
    } else if (g_status.gameThreadId != thread) {
        static bool warned = false;
        if (!warned) {
            warned = true;
            RM_LOGW("tick source %s runs on t%05lu, not the game thread; ignored", source, thread);
        }
        return;
    }
    static ULONGLONG last = 0;
    const ULONGLONG now = GetTickCount64();
    if (now - last < 8) {
        return;  // at most ~120 Hz
    }
    last = now;
    FollowPadCalls(now);
    ++g_status.ticks;
    // Steam's held words on the partner and this PC's own Steam (steam_word.h): before the mod's tick, which a fault can stop.
    steamword::Tick();
    if (g_sink) {
        g_sink->GameTick();
    }
}

void RecordDirectInputCreate(const void* riid) {
    const auto& iid = *static_cast<const IID*>(riid);
    const char* name = IsEqualIID(iid, IID_IDirectInput8A) ? "IDirectInput8A"
                       : IsEqualIID(iid, IID_IDirectInput8W) ? "IDirectInput8W"
                                                              : "other";
    RM_LOGI("game called DirectInput8Create for %s", name);
}

bool InstallInputHooks(void* realDirectInput8Create) {
    auto create = reinterpret_cast<DirectInput8CreateFn>(realDirectInput8Create);
    std::vector<void*> stateTargets;
    std::vector<void*> dataTargets;
    HINSTANCE instance = GetModuleHandleW(nullptr);

    IDirectInput8A* inputA = nullptr;
    if (SUCCEEDED(create(instance, DIRECTINPUT_VERSION, IID_IDirectInput8A, reinterpret_cast<void**>(&inputA), nullptr))) {
        IDirectInputDevice8A* keyboard = nullptr;
        if (SUCCEEDED(inputA->CreateDevice(GUID_SysKeyboard, &keyboard, nullptr))) {
            CollectTargets(keyboard, stateTargets, dataTargets);
            keyboard->Release();
        }
        inputA->Release();
    }
    IDirectInput8W* inputW = nullptr;
    if (SUCCEEDED(create(instance, DIRECTINPUT_VERSION, IID_IDirectInput8W, reinterpret_cast<void**>(&inputW), nullptr))) {
        IDirectInputDevice8W* keyboard = nullptr;
        if (SUCCEEDED(inputW->CreateDevice(GUID_SysKeyboard, &keyboard, nullptr))) {
            CollectTargets(keyboard, stateTargets, dataTargets);
            keyboard->Release();
        }
        inputW->Release();
    }
    if (stateTargets.empty() || stateTargets.size() > 2 || dataTargets.size() > 2) {
        RM_LOGE("unexpected DirectInput device vtables (state=%zu data=%zu)", stateTargets.size(), dataTargets.size());
        return false;
    }

    bool ok = true;
    void* stateDetours[2] = {reinterpret_cast<void*>(&GetDeviceStateDetour<0>),
                             reinterpret_cast<void*>(&GetDeviceStateDetour<1>)};
    void* dataDetours[2] = {reinterpret_cast<void*>(&GetDeviceDataDetour<0>),
                            reinterpret_cast<void*>(&GetDeviceDataDetour<1>)};
    for (std::size_t i = 0; i < stateTargets.size(); ++i) {
        g_stateHooks[i].target = stateTargets[i];
        ok &= HookOne(stateTargets[i], stateDetours[i], reinterpret_cast<void**>(&g_stateHooks[i].originalState),
                      "IDirectInputDevice8::GetDeviceState");
    }
    for (std::size_t i = 0; i < dataTargets.size(); ++i) {
        g_dataHooks[i].target = dataTargets[i];
        ok &= HookOne(dataTargets[i], dataDetours[i], reinterpret_cast<void**>(&g_dataHooks[i].originalData),
                      "IDirectInputDevice8::GetDeviceData");
    }
    g_status.input = ok;

    if (HMODULE xinput = GetModuleHandleW(L"xinput1_3.dll")) {
        if (void* target = reinterpret_cast<void*>(GetProcAddress(xinput, "XInputGetState"))) {
            g_status.xinput = HookOne(target, reinterpret_cast<void*>(&XInputGetStateDetour),
                                      reinterpret_cast<void**>(&g_origXInputGetState), "XInputGetState");
            if (g_status.xinput) g_hookedXInputGetState = reinterpret_cast<std::uintptr_t>(target);
        }
        if (void* target = reinterpret_cast<void*>(GetProcAddress(xinput, "XInputGetCapabilities"))) {
            HookOne(target, reinterpret_cast<void*>(&XInputGetCapabilitiesDetour),
                    reinterpret_cast<void**>(&g_origXInputGetCapabilities), "XInputGetCapabilities");
        }
    } else {
        RM_LOGW("xinput1_3.dll not loaded; controller input is not blocked while the overlay is focused");
    }
    return ok;
}

}  // namespace rmre5
