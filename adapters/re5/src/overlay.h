#pragma once

// Dear ImGui overlay drawn on the game's D3D9 device from the Present hook
// (render thread). Input arrives through a subclassed WndProc.

struct IDirect3DDevice9;
struct ImFont;

#include <filesystem>

namespace rmre5::overlay {

using DrawCallback = void (*)();

void SetDrawCallback(DrawCallback callback);
void SetToggleKey(int virtualKey);
/// The toggle key pressed another way (the mod's tick: a mouse button as the RUN card's key, which the window's key messages
/// don't carry). As the key: the handler first.
void PressToggle();
/// The toggle key's press goes here first (the user's pick in the Smaller Improvements workshop, 2026-12-09, U3: "F7 opens
/// the Rogue menu"); true takes it (no focus change), false lets it toggle the old window (developer mode). Called on the
/// window and input threads: it must only note the press.
using ToggleHandler = bool (*)();
void SetToggleHandler(ToggleHandler handler);
// A second key (the map editor's F8; 0: none): its presses are counted for the draw callback,
// which decides the focus itself. The game does not see the key.
void SetEditorKey(int virtualKey);
unsigned TakeEditorPresses();
// The editor's pad combo was pressed (counted like its key).
void PressEditorKey();

// While focused the overlay shows a cursor, takes keyboard/mouse and the game
// receives neutral input (see HookSink::BlockGameInput).
/// The leaderboards' name keyboard: while on, the characters typed on a real keyboard (printable ASCII, Backspace as 8,
/// Enter as 13) are kept for TakeTypedText; TypedRecently says one came in the last `ms`.
void SetTextCapture(bool on);
std::string TakeTypedText();
bool TypedRecently(unsigned ms);
bool IsFocused();
void SetFocused(bool focused);

bool IsInitialized();
bool MenuRendererReady();
bool MenuSurfaceReady();

// The game window (an HWND) the overlay draws over; null until the first frame.
void* WindowHandle();

// The device being drawn on, inside the draw callback only (else nullptr).
IDirect3DDevice9* FrameDevice();

// The installed menu typeface at a raster size suited to the physical text height.
// Null when no suitable system font is installed.
ImFont* MenuFont(float physicalSize = 32.0f);
/// The menus' display face (titles, big numbers: Anton, Kijuju Heat's, 2026-11-29); the menu font when it is missing.
ImFont* DisplayFont(float physicalSize = 48.0f);
/// The lobby countdown's number: Anton's digits, G and O baked at 256 px; null when Anton (or Impact) is missing.
ImFont* CountFont();
/// Before the overlay starts: the folder of the mod's own fonts (configs\fonts; the system's stand in when one is missing).
void SetFontDirectory(const std::filesystem::path& dir);
/// The Xbox buttons' letters (a bold sans: Segoe UI or Arial); null when none loaded.
ImFont* GlyphFont(float physicalSize = 32.0f);

// Menu hotkeys pressed while focused since the last call: bit n (1..9) for the
// digit keys, kHotkeyEnter for Enter. Read by the draw callback.
inline constexpr unsigned kHotkeyEnter = 1u << 10;
unsigned TakeHotkeys();

// Called by the input hooks with the game's own DirectInput state before it
// is blanked. Works even when the game holds the devices exclusively.
void FeedKeyboard(const unsigned char* keys256);
void FeedMouse(long dx, long dy, long wheel, const unsigned char* buttons4);

// Called by the D3D9 hooks.
void OnPresent(IDirect3DDevice9* device);
void OnBeforeReset();
void OnAfterReset();

}  // namespace rmre5::overlay
