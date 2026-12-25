#include "overlay.h"

#include <windows.h>

#include <d3d9.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <initializer_list>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "imgui.h"
#include "imgui_impl_dx9.h"
#include "imgui_impl_win32.h"
#include "dev_audio.h"
#include "music_player.h"
#include "mod.h"
#include "dev_capture.h"
#include "map_capture.h"
#include "log.h"
#include "naira_glyph.h"
#include "screen_coordinates.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace rmre5::overlay {
namespace {

std::mutex g_mutex;  // ImGui state is shared by the render, input and window threads
std::atomic<DrawCallback> g_draw{nullptr};
std::atomic<int> g_toggleKey{VK_F7};
std::atomic<ToggleHandler> g_toggleHandler{nullptr};
std::atomic<int> g_editorKey{0};
std::atomic<unsigned> g_editorPresses{0};
std::atomic<DWORD> g_lastEditorPress{0};
std::atomic<bool> g_focused{false};
std::atomic<DWORD> g_lastToggle{0};
std::atomic<DWORD> g_lastDirectInputKeys{0};
std::atomic<bool> g_initialized{false};  // read by game/UI and input threads, set by Present
ImFont* g_menuFont = nullptr;
ImFont* g_largeMenuFont = nullptr;
ImFont* g_glyphFont = nullptr;  // the Xbox buttons' letters (ui_glyphs)
ImFont* g_displayFont = nullptr;       // titles and big numbers (Anton)
ImFont* g_largeDisplayFont = nullptr;
ImFont* g_countFont = nullptr;         // the lobby's countdown number (Anton's digits, G and O, very large)
std::filesystem::path g_fontDir;       // configs\fonts: the mod's own faces
bool g_resetting = false;
std::atomic<bool> g_surfaceReady{false};
IDirect3DDevice9* g_frameDevice = nullptr;  // during the draw callback
HWND g_window = nullptr;
WNDPROC g_originalWndProc = nullptr;
unsigned char g_prevKeys[256]{};
float g_cursorX = -1.0f;
float g_cursorY = -1.0f;
std::atomic<bool> g_directInputMouseSeen{false};
// The leaderboards' name keyboard (board_menus.h): while on, the characters typed (WM_CHAR) wait here for the menu.
std::atomic<bool> g_textCapture{false};
std::mutex g_typedMutex;
std::string g_typed;
std::atomic<DWORD> g_lastTyped{0};

// Without DirectInput mouse data (e.g. the game reads the mouse another way)
// the overlay follows the Windows cursor inside the game window.
void FeedOsMousePosition() {
    POINT point;
    if (!g_window || !GetCursorPos(&point) || !ScreenToClient(g_window, &point)) return;
    ImGuiIO& io = ImGui::GetIO();
    RECT client{};
    if (GetClientRect(g_window, &client) && client.right > client.left && client.bottom > client.top) {
        const auto mapped = screencoordinates::Map(
            {static_cast<float>(point.x), static_cast<float>(point.y)},
            {static_cast<float>(client.right - client.left), static_cast<float>(client.bottom - client.top)},
            {io.DisplaySize.x, io.DisplaySize.y});
        io.AddMousePosEvent(mapped.x, mapped.y);
    }
}

void FeedOsCursor() {
    FeedOsMousePosition();
    ImGuiIO& io = ImGui::GetIO();
    io.AddMouseButtonEvent(0, (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0);
    io.AddMouseButtonEvent(1, (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0);
}

void Toggle() {
    // Both the WndProc and DirectInput paths can see the same key press.
    const DWORD now = GetTickCount();
    if (now - g_lastToggle.load() < 250) {
        return;
    }
    g_lastToggle = now;
    // The mod takes F7 first (the Rogue menu or the RUN card); the old window only when it lets it through or is open.
    if (!g_focused.load()) {
        if (const ToggleHandler handler = g_toggleHandler.load(); handler && handler()) return;
    }
    SetFocused(!g_focused.load());
}

// Both the WndProc and DirectInput paths can see the same press.
void EditorPress() {
    const DWORD now = GetTickCount();
    if (now - g_lastEditorPress.load() < 250) return;
    g_lastEditorPress = now;
    g_editorPresses.fetch_add(1);
}

bool DirectInputDrivesKeys() { return GetTickCount() - g_lastDirectInputKeys.load() < 500; }

bool IsInputMessage(UINT msg) {
    return (msg >= WM_KEYFIRST && msg <= WM_KEYLAST) || (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) ||
           msg == WM_INPUT;
}

LRESULT CALLBACK WndProc(HWND window, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_CLOSE) {
        RestoreDevAudioOnExit();
        musicplayer::Shutdown();  // the game's volume back if a Rogue soundtrack played in the menus
        ModFlush();  // the profile's background save before the game goes
    }
    if (msg == WM_KEYDOWN && g_textCapture.load() && !g_focused.load()) {
        // The key as the keyboard's layout types it (WM_KEYDOWN, whether or not the game translates its messages into
        // WM_CHAR): printable ASCII, Backspace as 8 and Enter as 13. The game reads its keys through DirectInput.
        char typed = 0;
        if (wParam == VK_BACK) {
            typed = 8;
        } else if (wParam == VK_RETURN) {
            typed = 13;
        } else {
            BYTE keys[256] = {};
            WCHAR text[4] = {};
            if (GetKeyboardState(keys) &&
                ToUnicode(static_cast<UINT>(wParam), static_cast<UINT>((lParam >> 16) & 0xFF), keys, text, 4, 0x4) == 1 &&
                text[0] >= 32 && text[0] < 127) {
                typed = static_cast<char>(text[0]);
            }
        }
        if (typed != 0) {
            std::lock_guard lock(g_typedMutex);
            if (g_typed.size() < 64) g_typed += typed;
            g_lastTyped = GetTickCount();
        }
    }
    if (msg == WM_KEYDOWN && static_cast<int>(wParam) == g_toggleKey.load() && !(lParam & (1 << 30))) {
        Toggle();
        return 0;
    }
    if (msg == WM_KEYDOWN && g_editorKey.load() != 0 && static_cast<int>(wParam) == g_editorKey.load() && !(lParam & (1 << 30))) {
        EditorPress();
        return 0;
    }
    if (g_initialized && g_focused.load() && !DirectInputDrivesKeys()) {
        std::lock_guard lock(g_mutex);
        // Do not queue unscaled Win32 positions: ImGui may process a click
        // before a corrected position queued at the next render frame.
        if (msg == WM_MOUSEMOVE || msg == WM_NCMOUSEMOVE) {
            if (!g_directInputMouseSeen.load()) FeedOsMousePosition();
        } else {
            if (msg >= WM_LBUTTONDOWN && msg <= WM_MBUTTONDBLCLK && !g_directInputMouseSeen.load())
                FeedOsMousePosition();
            ImGui_ImplWin32_WndProcHandler(window, msg, wParam, lParam);
        }
    }
    if (g_focused.load() && IsInputMessage(msg)) {
        return 0;
    }
    return CallWindowProcW(g_originalWndProc, window, msg, wParam, lParam);
}

int ToggleScancode() {
    // An extended key (the arrows, Right Ctrl: E0 xx) as DirectInput numbers it (0x80 | xx); a mouse button none (0).
    const UINT scan = MapVirtualKeyW(static_cast<UINT>(g_toggleKey.load()), MAPVK_VK_TO_VSC_EX);
    if ((scan & 0xFF00u) == 0xE000u) return static_cast<int>((scan & 0x7Fu) | 0x80u);
    return static_cast<int>(scan & 0xFFu);
}

// DirectInput scancodes (DIK_*) to ImGui keys used for menu navigation.
struct KeyMap {
    int dik;
    ImGuiKey key;
};
// Digits and Enter are not forwarded to ImGui: they are menu hotkeys (see
// TakeHotkeys) and would otherwise also activate the focused widget.
constexpr KeyMap kKeys[] = {
    {0xC8, ImGuiKey_UpArrow}, {0xD0, ImGuiKey_DownArrow}, {0xCB, ImGuiKey_LeftArrow}, {0xCD, ImGuiKey_RightArrow},
    {0x39, ImGuiKey_Space},   {0x01, ImGuiKey_Escape},    {0x0F, ImGuiKey_Tab},       {0x0E, ImGuiKey_Backspace},
    {0x2A, ImGuiKey_LeftShift}, {0x1D, ImGuiKey_LeftCtrl},
};

// DIK_1..DIK_9 are 0x02..0x0A; DIK_RETURN 0x1C, DIK_NUMPADENTER 0x9C.
std::atomic<unsigned> g_hotkeys{0};

// The menu can open by itself (arena cleared) while the player is still
// firing; input that started before it opened must not click anything.
std::atomic<DWORD> g_focusSince{0};
bool g_buttonsArmed = false;  // all mouse buttons seen released since focus
constexpr DWORD kFocusGraceMs = 600;
bool InGrace() { return GetTickCount() - g_focusSince.load() < kFocusGraceMs; }

bool Initialize(IDirect3DDevice9* device) {
    D3DDEVICE_CREATION_PARAMETERS params{};
    if (FAILED(device->GetCreationParameters(&params))) {
        return false;
    }
    g_window = params.hFocusWindow;
    if (!g_window) {
        IDirect3DSwapChain9* chain = nullptr;
        D3DPRESENT_PARAMETERS present{};
        if (SUCCEEDED(device->GetSwapChain(0, &chain))) {
            chain->GetPresentParameters(&present);
            chain->Release();
            g_window = present.hDeviceWindow;
        }
    }
    if (!g_window) {
        RM_LOGE("overlay: no window handle from device");
        return false;
    }
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    // The overlay's own font first (the default), then the mod screens' serif (MenuFont), then the buttons' letters.
    // The Naira sign (U+20A6; the user, 2026-11-29: "Make naira the actual symbol instead of the name") is merged into
    // each from a face that has it: Georgia has none, so the serif takes Times New Roman's and the others Arial's (Proton's
    // Windows folder on the Deck has those too).
    char windows[MAX_PATH] = {};
    const UINT length = GetWindowsDirectoryA(windows, MAX_PATH);
    const auto fontFile = [&](const char* face) {
        const std::string path = length > 0 && length < MAX_PATH ? std::string(windows) + "\\Fonts\\" + face : std::string();
        return !path.empty() && GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES ? path : std::string();
    };
    static const ImWchar kNairaRange[] = {0x20A6, 0x20A6, 0};
    const auto mergeNaira = [&](float size, std::initializer_list<const char*> faces) -> const char* {
        for (const char* face : faces) {
            const std::string path = fontFile(face);
            if (path.empty()) continue;
            ImFontConfig merge;
            merge.MergeMode = true;
            if (io.Fonts->AddFontFromFileTTF(path.c_str(), size, &merge, kNairaRange)) return face;
        }
        return nullptr;
    };
    io.Fonts->AddFontDefault();
    const char* nairaDefault = mergeNaira(13.0f, {"arial.ttf", "segoeui.ttf", "tahoma.ttf"});
    const char* menuTypeface = "ImGui default";
    const char* nairaMenu = nullptr;
    // Kijuju Heat (the user's pick on the Menu Style Board, 2026-11-29): the mod's own faces from configs\fonts (Barlow
    // Condensed for text, Anton for titles and big numbers; SIL Open Font License), the same on the PC and the Deck. The
    // system's stand in when one is missing.
    const auto ownFont = [&](const char* face) {
        if (g_fontDir.empty()) return std::string();
        std::error_code ec;
        const auto path = g_fontDir / face;
        return std::filesystem::exists(path, ec) ? path.string() : std::string();
    };
    for (const char* face : {"BarlowCondensed-SemiBold.ttf", "georgia.ttf", "times.ttf", "tahoma.ttf"}) {
        std::string path = ownFont(face);
        if (path.empty()) path = fontFile(face);
        if (path.empty()) continue;
        g_menuFont = io.Fonts->AddFontFromFileTTF(path.c_str(), 32.0f);
        if (g_menuFont) {
            nairaMenu = mergeNaira(32.0f, {"arial.ttf", "segoeui.ttf", "times.ttf"});
            // Large backbuffers can draw the same text at 60-100 physical pixels.
            g_largeMenuFont = io.Fonts->AddFontFromFileTTF(path.c_str(), 80.0f);
            if (g_largeMenuFont) mergeNaira(80.0f, {"arial.ttf", "segoeui.ttf", "times.ttf"});
            menuTypeface = face;
            break;
        }
    }
    const char* displayTypeface = "the menu font";
    for (const char* face : {"Anton-Regular.ttf", "impact.ttf"}) {
        std::string path = ownFont(face);
        if (path.empty()) path = fontFile(face);
        if (path.empty()) continue;
        if ((g_displayFont = io.Fonts->AddFontFromFileTTF(path.c_str(), 48.0f)) != nullptr) {
            mergeNaira(48.0f, {"arial.ttf", "segoeui.ttf", "times.ttf"});
            g_largeDisplayFont = io.Fonts->AddFontFromFileTTF(path.c_str(), 112.0f);
            if (g_largeDisplayFont) mergeNaira(112.0f, {"arial.ttf", "segoeui.ttf", "times.ttf"});
            // The Countdown workshop (2026-12-25, "C · The whole screen"): the lobby's number fills the middle of the screen, too
            // large for the 112 px face to stay sharp; its digits (and GO's letters) alone, baked once more at 256 px.
            static const ImWchar kCountRange[] = {'0', '9', 'G', 'G', 'O', 'O', 0};
            ImFontConfig count;
            count.OversampleH = count.OversampleV = 1;
            g_countFont = io.Fonts->AddFontFromFileTTF(path.c_str(), 256.0f, &count, kCountRange);
            displayTypeface = face;
            break;
        }
    }
    const char* glyphTypeface = "none";
    for (const char* face : {"BarlowCondensed-Bold.ttf", "segoeuib.ttf", "arialbd.ttf", "tahomabd.ttf"}) {
        std::string path = ownFont(face);
        if (path.empty()) path = fontFile(face);
        if (path.empty()) continue;
        if ((g_glyphFont = io.Fonts->AddFontFromFileTTF(path.c_str(), 40.0f)) != nullptr) {
            glyphTypeface = face;
            break;
        }
    }
    // A face can load and still lack the sign (Proton's stand-ins): build once and look; a font without it gets the mod's
    // own drawn into the atlas (naira_glyph.h). The backend uploads the atlas later from these 8-bit pixels.
    int nairaDrawn = 0;
    {
        ImFontAtlas* atlas = io.Fonts;
        atlas->Build();
        std::vector<std::pair<int, ImFont*>> drawn;
        for (ImFont* font : {atlas->Fonts.empty() ? nullptr : atlas->Fonts[0], g_menuFont, g_largeMenuFont, g_displayFont, g_largeDisplayFont}) {
            if (!font || font->FindGlyphNoFallback(0x20A6)) continue;
            const auto box = nairaglyph::Measure(font->FontSize, font->Ascent);
            drawn.push_back({atlas->AddCustomRectFontGlyph(font, 0x20A6, box.width, box.height, box.advance, ImVec2(box.left, box.top)), font});
        }
        if (!drawn.empty()) {
            atlas->Build();
            unsigned char* pixels = nullptr;
            int width = 0, height = 0;
            atlas->GetTexDataAsAlpha8(&pixels, &width, &height);
            for (const auto& [id, font] : drawn) {
                const ImFontAtlasCustomRect* r = atlas->GetCustomRectByIndex(id);
                if (!pixels || !r->IsPacked()) continue;
                nairaglyph::Paint(pixels + static_cast<std::size_t>(r->Y) * width + r->X, width, r->Width, r->Height);
                ++nairaDrawn;
            }
        }
    }
    RM_LOGI("overlay: menu font %s, titles %s, button letters %s, the Naira sign from %s (menus) and %s (the rest)%s", menuTypeface,
            displayTypeface, glyphTypeface,
            nairaMenu ? nairaMenu : "none", nairaDefault ? nairaDefault : "none",
            nairaDrawn ? (", drawn by the mod for " + std::to_string(nairaDrawn) + " font(s) without it").c_str() : "");
    RM_LOGI("overlay: the font atlas is %dx%d (the countdown's number %s)", io.Fonts->TexWidth, io.Fonts->TexHeight,
            g_countFont ? "baked at 256 px" : "drawn with the titles' face");
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 4.0f;
    style.Colors[ImGuiCol_WindowBg].w = 0.88f;
    if (!ImGui_ImplWin32_Init(g_window) || !ImGui_ImplDX9_Init(device)) {
        RM_LOGE("overlay: ImGui backend init failed");
        return false;
    }
    g_originalWndProc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(g_window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&WndProc)));
    RM_LOGI("overlay initialized on window %p", static_cast<void*>(g_window));
    return true;
}

}  // namespace

void SetDrawCallback(DrawCallback callback) { g_draw = callback; }
unsigned TakeHotkeys() { return g_hotkeys.exchange(0); }
void SetToggleKey(int virtualKey) { g_toggleKey = virtualKey; }
void PressToggle() { Toggle(); }
void SetToggleHandler(ToggleHandler handler) { g_toggleHandler = handler; }
void SetEditorKey(int virtualKey) { g_editorKey = virtualKey; }
unsigned TakeEditorPresses() { return g_editorPresses.exchange(0); }
void PressEditorKey() { EditorPress(); }
void SetTextCapture(bool on) {
    if (g_textCapture.exchange(on) == on) return;
    std::lock_guard lock(g_typedMutex);
    g_typed.clear();
}

std::string TakeTypedText() {
    std::lock_guard lock(g_typedMutex);
    std::string out;
    out.swap(g_typed);
    return out;
}

bool TypedRecently(unsigned ms) { return g_textCapture.load() && GetTickCount() - g_lastTyped.load() < ms; }

bool IsFocused() { return g_focused.load(); }
bool IsInitialized() { return g_initialized; }
bool MenuRendererReady() { return g_initialized.load() && g_draw.load() != nullptr; }
bool MenuSurfaceReady() { return g_surfaceReady.load(); }
ImFont* GlyphFont(float /*physicalSize*/) { return g_glyphFont; }
ImFont* DisplayFont(float physicalSize) {
    if (!g_displayFont) return MenuFont(physicalSize);
    return physicalSize >= 64.0f && g_largeDisplayFont ? g_largeDisplayFont : g_displayFont;
}
ImFont* CountFont() { return g_countFont; }
void SetFontDirectory(const std::filesystem::path& dir) { g_fontDir = dir; }
ImFont* MenuFont(float physicalSize) {
    return physicalSize >= 48.0f && g_largeMenuFont ? g_largeMenuFont : g_menuFont;
}
void* WindowHandle() { return g_window; }
IDirect3DDevice9* FrameDevice() { return g_frameDevice; }

void SetFocused(bool focused) {
    if (focused && !g_focused.load()) {
        g_focusSince = GetTickCount();
        g_buttonsArmed = false;
    }
    g_focused = focused;
    g_hotkeys = 0;
    RM_LOGD("overlay focus %s", focused ? "on" : "off");
}

void FeedKeyboard(const unsigned char* keys) {
    g_lastDirectInputKeys = GetTickCount();
    const int toggle = ToggleScancode();
    if (toggle > 0 && toggle < 256 && (keys[toggle] & 0x80) && !(g_prevKeys[toggle] & 0x80)) {
        Toggle();
    }
    if (const int editor = g_editorKey.load(); editor != 0) {
        const int scan = static_cast<int>(MapVirtualKeyW(static_cast<UINT>(editor), MAPVK_VK_TO_VSC));
        if (scan > 0 && scan < 256 && (keys[scan] & 0x80) && !(g_prevKeys[scan] & 0x80)) EditorPress();
    }
    if (g_focused.load()) {
        auto pressed = [&](int dik) { return (keys[dik] & 0x80) && !(g_prevKeys[dik] & 0x80); };
        unsigned bits = 0;
        for (int digit = 1; digit <= 9; ++digit) {
            if (pressed(0x01 + digit)) bits |= 1u << digit;
        }
        if (pressed(0x1C) || pressed(0x9C)) bits |= kHotkeyEnter;
        if (bits && !InGrace()) g_hotkeys.fetch_or(bits);
    }
    if (g_initialized && g_focused.load()) {
        std::lock_guard lock(g_mutex);
        ImGuiIO& io = ImGui::GetIO();
        for (const auto& entry : kKeys) {
            const bool down = (keys[entry.dik] & 0x80) != 0;
            if (down != ((g_prevKeys[entry.dik] & 0x80) != 0)) {
                io.AddKeyEvent(entry.key, down);
            }
        }
    }
    std::memcpy(g_prevKeys, keys, sizeof(g_prevKeys));
}

void FeedMouse(long dx, long dy, long wheel, const unsigned char* buttons) {
    g_directInputMouseSeen = true;
    if (!g_initialized || !g_focused.load()) {
        return;
    }
    std::lock_guard lock(g_mutex);
    ImGuiIO& io = ImGui::GetIO();
    if (g_cursorX < 0.0f) {
        g_cursorX = io.DisplaySize.x * 0.5f;
        g_cursorY = io.DisplaySize.y * 0.5f;
    }
    const float mouseSpeed = std::max(1.0f, io.DisplaySize.y / 1080.0f);
    g_cursorX = std::clamp(g_cursorX + static_cast<float>(dx) * mouseSpeed, 0.0f, std::max(0.0f, io.DisplaySize.x - 1.0f));
    g_cursorY = std::clamp(g_cursorY + static_cast<float>(dy) * mouseSpeed, 0.0f, std::max(0.0f, io.DisplaySize.y - 1.0f));
    static DWORD lastLog = 0;
    if ((dx || dy) && GetTickCount() - lastLog > 2000) {
        lastLog = GetTickCount();
        RM_LOGD("overlay mouse delta %ld,%ld -> %.0f,%.0f", dx, dy, g_cursorX, g_cursorY);
    }
    const bool anyDown = (buttons[0] | buttons[1] | buttons[2]) & 0x80;
    if (!g_buttonsArmed) {
        g_buttonsArmed = !anyDown && !InGrace();
    }
    for (int i = 0; i < 3; ++i) {
        io.AddMouseButtonEvent(i, g_buttonsArmed && (buttons[i] & 0x80) != 0);
    }
    if (wheel) {
        io.AddMouseWheelEvent(0.0f, static_cast<float>(wheel) / 120.0f);
    }
}

void OnPresent(IDirect3DDevice9* device) {
    std::lock_guard lock(g_mutex);
    if (!g_initialized) {
        static bool failed = false;
        if (failed) {
            return;
        }
        if (!Initialize(device)) {
            failed = true;
            return;
        }
        g_initialized = true;
    }
    if (g_resetting || device->TestCooperativeLevel() != D3D_OK) {
        g_surfaceReady = false;
        return;
    }
    if (!g_surfaceReady && !ImGui::GetIO().Fonts->TexID && !ImGui_ImplDX9_CreateDeviceObjects()) {
        ImGui_ImplDX9_InvalidateDeviceObjects();
        return;
    }
    g_surfaceReady = true;
    // A map picture the game thread asked for: the game's own frame, before the overlay draws on it.
    map_capture::TakeRequested(device);

    // Draw into the back buffer regardless of what the game left bound.
    IDirect3DSurface9* previousTarget = nullptr;
    IDirect3DSurface9* backBuffer = nullptr;
    device->GetRenderTarget(0, &previousTarget);
    if (SUCCEEDED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &backBuffer))) {
        device->SetRenderTarget(0, backBuffer);
    }

    ImGui_ImplDX9_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGuiIO& frameIo = ImGui::GetIO();
    // Win32 reports client coordinates, which can differ from the actual render
    // target under DPI virtualization or when the game uses a different render
    // resolution. The DX9 renderer uses DisplaySize for its physical viewport,
    // so lay out the overlay in back-buffer pixels and translate mouse input.
    D3DSURFACE_DESC backDesc{};
    if (backBuffer && SUCCEEDED(backBuffer->GetDesc(&backDesc)) && backDesc.Width && backDesc.Height) {
        const ImVec2 target(static_cast<float>(backDesc.Width), static_cast<float>(backDesc.Height));
        static ImVec2 lastTarget(0.0f, 0.0f);
        static ImVec2 lastClient(0.0f, 0.0f);
        if (target.x != lastTarget.x || target.y != lastTarget.y ||
            frameIo.DisplaySize.x != lastClient.x || frameIo.DisplaySize.y != lastClient.y) {
            RM_LOGI("overlay: client %.0fx%.0f, back buffer %.0fx%.0f", frameIo.DisplaySize.x, frameIo.DisplaySize.y, target.x, target.y);
            if (lastTarget.x > 0.0f && lastTarget.y > 0.0f && g_cursorX >= 0.0f) {
                const auto mapped = screencoordinates::ResizeCursor({g_cursorX, g_cursorY},
                                                                    {lastTarget.x, lastTarget.y}, {target.x, target.y});
                g_cursorX = mapped.x;
                g_cursorY = mapped.y;
            }
            lastTarget = target;
            lastClient = frameIo.DisplaySize;
        }
        frameIo.DisplaySize = target;
    }
    frameIo.MouseDrawCursor = g_focused.load();
    if (g_focused.load()) {
        if (g_directInputMouseSeen.load()) {
            // The Win32 backend queues the OS cursor position, which this game
            // hides and recentres; the DirectInput-driven cursor is queued last
            // so it wins.
            ImGuiIO& io = ImGui::GetIO();
            if (g_cursorX < 0.0f) {
                g_cursorX = io.DisplaySize.x * 0.5f;
                g_cursorY = io.DisplaySize.y * 0.5f;
            }
            io.AddMousePosEvent(g_cursorX, g_cursorY);
        } else {
            FeedOsCursor();
        }
    }
    ImGui::NewFrame();
    g_frameDevice = device;
    if (const auto draw = g_draw.load()) {
        draw();
    }
    g_frameDevice = nullptr;
    ImGui::EndFrame();
    if (SUCCEEDED(device->BeginScene())) {
        ImGui::Render();
        ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
        device->EndScene();
    }

    if (previousTarget) {
        device->SetRenderTarget(0, previousTarget);
        previousTarget->Release();
    }
    if (backBuffer) {
        backBuffer->Release();
    }
    MaybeCaptureBackBuffer(device);
}

void OnBeforeReset() {
    std::lock_guard lock(g_mutex);
    if (g_initialized) {
        g_surfaceReady = false;
        g_resetting = true;
        ImGui_ImplDX9_InvalidateDeviceObjects();
    }
}

void OnAfterReset() {
    std::lock_guard lock(g_mutex);
    if (g_initialized) {
        g_resetting = false;
    }
}

}  // namespace rmre5::overlay
