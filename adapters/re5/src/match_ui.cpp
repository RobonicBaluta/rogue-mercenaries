// The pause screen's move() runs throughout a match. The hook handles menu input, publishes each
// seat's view to the shared renderer and freezes the world for local intermissions. Online
// intermissions keep the game ticking. Each couch player has an independent stack, cursor and
// controller. The game's text routine remains available as a fallback and for the fight HUD.

#include "hook_create.h"
#include "match_ui.h"

#include <windows.h>

#include <MinHook.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <vector>

#include "engine.h"
#include "hold_press.h"
#include "hooks.h"
#include "intermission_panel.h"
#include "intermission_view.h"
#include "menu_control_hints.h"
#include "log.h"
#include "memory.h"
#include "menu_mouse.h"
#include "overlay.h"
#include "pickup_hud.h"
#include "re5_layout.h"
#include "late_hooks.h"
#include "coop_pads.h"

namespace rmre5::matchui {
namespace {

using namespace nativemenu;
using MoveFn = void(__fastcall*)(std::uintptr_t self, void*);
using ActionPromptDrawFn = void(__thiscall*)(std::uintptr_t self);
using ActionPromptCheckFn = bool(__thiscall*)(std::uintptr_t self, std::uintptr_t controls, int seat);
using LockFn = void(__stdcall*)(void* cs);
using KeyboardBitsFn = std::uint32_t(__thiscall*)(std::uintptr_t pads, int mode);
using ListStepFn = int(__thiscall*)(std::uintptr_t self, std::uint32_t trigger, std::uint32_t repeat, int cursor, int count);
std::atomic<int> g_splitTextSize{1};
std::mutex g_hintsMutex;
std::array<menucontrols::Hints, 5> g_controlHints;

int PadIndex(int pad) {
    const int user = pad == -2 ? PrimaryPadUser() : pad;
    return user < 0 || user > 3 ? 4 : user;
}

// The confirm button still down (a row chosen by holding it, hold_press.h): the pad's A (B where the game swaps them) or
// the keyboard's Enter or Space, with the game's window in front.
bool ConfirmHeld(int pad, bool keyboard) {
    const int user = PadIndex(pad);
    if (user < 4) {
        bool swapped = false;
        {
            std::lock_guard lock(g_hintsMutex);
            swapped = g_controlHints[static_cast<std::size_t>(user)].padConfirm == "B";
        }
        if (RawXInputButtonsOf(user) & (swapped ? 0x2000u : 0x1000u)) return true;
    }
    return keyboard && GetForegroundWindow() == overlay::WindowHandle() &&
           ((GetAsyncKeyState(VK_RETURN) & 0x8000) != 0 || (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0);
}

constexpr int kMaxRows = 8;
constexpr int kRowChars = 34;
constexpr int kHelpChars = 56;
constexpr int kHeaderY = 150;
constexpr int kFirstRowY = 230;
constexpr int kRowPitch = 42;
constexpr int kHelpY = 600;
// HUD (1280x720 canvas, x = text centre): the Mercenaries HUD put the score at 100..347 and
// the combo at 923..1127 (y 117..160) and the clock's big digits at 613..667 (y 110..163).
constexpr int kNoticeY = 36;
constexpr int kSideY = 128;
constexpr int kLeftX = 224;
constexpr int kRightX = 1056;
constexpr int kCenterY = 176;
// M10: in a split screen the game draws its counter small at the top of each view (about 28..57 on
// the canvas, dist/media-0.2.1/24-two-players-split-screen.jpg), so the label goes just under it.
constexpr int kSplitCenterY = 70;
constexpr float kHeaderScale = 0.55f;
constexpr float kRowScale = 0.5f;
constexpr float kHelpScale = 0.42f;
constexpr float kNoticeScale = 0.38f;
constexpr float kSideScale = 0.46f;
constexpr float kCenterScale = 0.36f;
// Text-only fallback layouts for the game's native draw routine.
struct Layout {
    int headerY, firstRowY, rowPitch, helpY, maxRows;
    float headerScale, rowScale, helpScale;
};
constexpr Layout kFullLayouts[] = {
    {kHeaderY, kFirstRowY, kRowPitch, kHelpY, kMaxRows, kHeaderScale, kRowScale, kHelpScale},
    {118, 193, 49, 605, 8, 0.68f, 0.62f, 0.50f},
    {98, 180, 58, 613, 7, 0.80f, 0.75f, 0.59f},
};
constexpr Layout kSplitLayouts[] = {
    {22, 64, 32, 290, 7, 0.46f, 0.40f, 0.34f},
    {26, 70, 34, 308, 7, 0.58f, 0.52f, 0.42f},
    {22, 62, 35, 312, 7, 0.64f, 0.59f, 0.47f},
};
constexpr std::uint32_t kWhite = 0xFFFFFFFFu;
constexpr std::uint32_t kSelected = 0xFFFFD27Fu;
constexpr std::uint32_t kLocked = 0xFFFF5050u;
constexpr std::uint32_t kDim = 0xB0FFFFFFu;

MoveFn g_origMove = nullptr;
ActionPromptDrawFn g_origActionPromptDraw = nullptr;
ActionPromptCheckFn g_origActionPromptCheck = nullptr;
bool g_actionPromptHooksReady = false;  // set at installation, before queued hooks become active
std::array<std::atomic<DWORD>, 4> g_pickupDrawn{};
std::atomic<bool> g_enabled{false};
std::atomic<Model*> g_model{nullptr};
std::atomic<Model*> g_ownedModel{nullptr};
// Read by the online startup tick without taking the game menu lock.
std::atomic<int> g_ownedCursor{-1};
// MUSIC and an album's songs, whoever owns the other screens (the online screens' model too), and the View button's opener.
std::atomic<Model*> g_musicModel{nullptr};
// The screen on top of each player's stack (-1 none), for Showing without the lock.
std::atomic<int> g_showing[2] = {-1, -1};
Model* g_modelBeforeOwned = nullptr; // under g_mutex
std::atomic<bool> g_open{false};
std::atomic<bool> g_refreshRequested{false};
std::atomic<bool> g_pausedByUs{false};

struct Focus {
    int cursor = 0;
    int offset = 0;
    std::string selectedKey;
};

struct Level {
    ScreenId id = ScreenId::Main;
    // Online store and organizer share a native screen ID. Keep their cursors independently,
    // just as a local model pushed on the stack keeps the underlying shop selection.
    std::array<Focus, static_cast<std::size_t>(Panel::Count)> panels{};
};

// One player's screens: their stack, the top screen's content, and their one-action-per-press latch.
struct Host {
    std::vector<Level> stack;
    Screen screen;
    bool dirty = false;
    bool latch = false;
    bool focusReplaced = false;
    unsigned lastPad = 0;  // the pad's X, Y and bumpers last frame (the screen's shortcuts, 2026-11-29)
    unsigned lastKeys = 0; // the keyboard's R, F, Q and E last frame (the same shortcuts)
    holdpress::State hold; // a row chosen by holding A (SELL), while it is held
    std::string aimedKey;  // the row the pointer was moved onto (holdpress::Aim): a click sells at once only there
    runshoplayout::BackGuard shopBack;  // the run's shop's B waits a moment after the shop comes on screen

    Focus& CurrentFocus() { return stack.back().panels[static_cast<std::size_t>(screen.panel)]; }
};

double HoldClock() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

std::mutex g_mutex;  // the game thread (move) and the mod tick
Host g_hosts[2];      // solo or player 1, then the second couch player's stack
bool g_dual = false;  // M10: a host per player
// A screen of one player's own opened in the fight (the tester's special): only their half shows it and Back on its
// first screen closes it (the user, 2026-12-06: "when I use the change weapon power from tester char on splitscreen I
// can't close it again": both halves had it, Back kept a split screen's first screen up, player 2's was refused).
int g_soloSeat = -1;
int g_pads[2] = {-2, -2};
int g_keyboardSeat = -1;  // SetPlayerPads
Hud g_hud;
std::vector<LabText> g_lab;  // developer: the UI lab's texts

// M10: what the overlay draws (its own lock: the overlay draws under the mod's mutex, which the
// screens' builds take under g_mutex).
std::mutex g_viewMutex;
View g_views[2];
bool g_viewShown[2] = {false, false};

std::uintptr_t App() { return ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0); }

// The pause menu's own way of asking the application to pause: the request bit under the
// application's lock when the game runs threaded.
void WriteAppFlags(std::uint32_t set, std::uint32_t clear) {
    const auto app = App();
    if (!app) return;
    const bool threaded = ReadOr<std::uint8_t>(app + re5::off::kAppThreadedFlag, 0) != 0 ||
                          ReadOr<std::uint8_t>(re5::addr::kAppForceLock, 0) != 0;
    const auto enter = ReadOr<std::uintptr_t>(re5::addr::kImportEnterCriticalSection, 0);
    const auto leave = ReadOr<std::uintptr_t>(re5::addr::kImportLeaveCriticalSection, 0);
    void* cs = reinterpret_cast<void*>(app + re5::off::kAppLock);
    if (threaded && enter && leave) reinterpret_cast<LockFn>(enter)(cs);
    std::uint32_t flags = ReadOr<std::uint32_t>(app + re5::off::kAppFlags, 0);
    flags = (flags | set) & ~clear;
    SafeStore<std::uint32_t>(app + re5::off::kAppFlags, flags);
    if (threaded && enter && leave) reinterpret_cast<LockFn>(leave)(cs);
}

void HideView(int h) {
    std::lock_guard lock(g_viewMutex);
    g_viewShown[h] = false;
}

// The player host `h`'s screens are built and decided for: their own on a split screen, the opener of a screen of one
// player's own (also on one screen in turns), else -1 (the model's turn, UiSeat).
int HostSeat(int h) { return g_soloSeat >= 0 ? g_soloSeat : g_dual ? h : -1; }

// The model that builds and decides screen `id`: MUSIC's own for it and an album's songs, else the screens' own.
Model* ModelFor(ScreenId id) {
    if (id == ScreenId::Music || id == ScreenId::Jukebox) {
        if (Model* music = g_musicModel.load()) return music;
    }
    return g_model.load();
}

void Rebuild(int h) {
    Host& host = g_hosts[h];
    if (host.stack.empty()) return;
    const ScreenId id = host.stack.back().id;
    Model* model = ModelFor(id);
    g_showing[h] = static_cast<int>(id);
    const int seat = HostSeat(h);
    host.screen = !model ? Screen{} : seat >= 0 ? model->BuildFor(id, seat) : model->Build(id);
    host.shopBack.Built(host.screen.runShop != nullptr, host.screen.owner, HoldClock());
    Focus& level = host.CurrentFocus();
    level.cursor = intermissionnav::RestoreCursor(host.screen, level.cursor, level.selectedKey);
    if (g_ownedModel.load()) g_ownedCursor = level.cursor;
    host.focusReplaced |= intermissionnav::FocusReplaced(host.screen, level.cursor, level.selectedKey);
    if (!host.screen.items.empty() && !host.screen.items[level.cursor].key.empty())
        level.selectedKey = host.screen.items[level.cursor].key;
    host.dirty = true;
}

void CloseLocked() {
    for (Host& host : g_hosts) host = Host{};
    g_showing[0] = g_showing[1] = -1;
    g_dual = false;
    g_soloSeat = -1;
    HideView(0);
    HideView(1);
    g_open = false;
    if (g_ownedModel.exchange(nullptr)) {
        g_model = g_modelBeforeOwned;
        g_modelBeforeOwned = nullptr;
    }
    if (g_pausedByUs.exchange(false)) {
        WriteAppFlags(0, re5::off::kAppPauseRequest | re5::off::kAppPaused);
    }
    RM_LOGI("match ui: closed");
}

void Draw(std::uintptr_t self, int slot, int x, int y, float scale, std::uint32_t argb) {
    nativemenu::DrawSlot(self, slot, x, y, scale, argb);
}

// A row's hit box (canvas units): its label at the cursor row's scale with some room either side,
// at least kMinRowHalfWidth wide each way, and the row pitch high.
constexpr float kRowHitMargin = 24.0f;
constexpr float kMinRowHalfWidth = 120.0f;

// The visible row under the pointer (0..visible-1), or -1. The row slots hold last frame's labels,
// the ones on screen.
int RowUnderPointer(const menumouse::Input& mouse, const Layout& layout, int visible) {
    const float scale = layout.rowScale * 1.12f;
    for (int r = 0; r < visible; ++r) {
        const float half = std::max(nativemenu::SlotHalfWidth(r, scale) + kRowHitMargin, kMinRowHalfWidth);
        if (mouse.Over(640.0f, static_cast<float>(layout.firstRowY + r * layout.rowPitch), half,
                       static_cast<float>(layout.rowPitch) * 0.5f)) {
            return r;
        }
    }
    return -1;
}

// Split screen's vote on one map: both players on the vote (one may wait, having voted), one with the map.
bool RouteMapView(const View& v) { return v.panel == Panel::Route && !v.map.layers.empty(); }
bool SharedRouteLocked() {
    if (!g_viewShown[0] || !g_viewShown[1]) return false;
    const View& a = g_views[0];
    const View& b = g_views[1];
    return (RouteMapView(a) && (RouteMapView(b) || b.panel == Panel::Waiting)) ||
           (RouteMapView(b) && a.panel == Panel::Waiting);
}
int PanelItemUnderPointer(const menumouse::Input& mouse, int h, const Screen& screen, bool shared) {
    if (!mouse.valid) return -1;
    std::lock_guard lock(g_viewMutex);
    if (!g_viewShown[h]) return -1;
    // Split screen's vote on one map: the whole screen's map (DrawSplitRoute), not the player's half.
    if (shared) return SplitRouteHit(g_views[h], screen, mouse.x, mouse.y);
    if (g_views[h].compact != g_hud.split) return -1;
    return MenuHit(g_views[h], screen, mouse.x, mouse.y);
}

bool SharedRouteNow() {
    std::lock_guard lock(g_viewMutex);
    return g_dual && SharedRouteLocked();
}

void MoveCursorTo(std::uintptr_t self, Host& host, Focus& level, int index) {
    if (index == level.cursor) return;
    level.cursor = index;
    if (g_ownedModel.load()) g_ownedCursor = index;
    level.selectedKey = host.screen.items[index].key;
    host.dirty = true;
    nativemenu::Sound(nativemenu::SoundKind::Move, self);
}

// ---- M10: each player's own buttons ----------------------------------------------------------

struct Buttons {
    std::uint32_t trigger = 0;  // pressed this frame
    std::uint32_t repeat = 0;   // held long enough to repeat
};

std::uint32_t KeyboardBits(std::uintptr_t fn, std::uintptr_t pads) {
    __try {
        return reinterpret_cast<KeyboardBitsFn>(fn)(pads, 1);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// Player `seat`'s menu buttons: their pad's bits in the game's pad object (what its menu input
// query reads for the main pad), and the keyboard's for the player the game gives the keyboard to
// (player 1 always when they have no pad).
Buttons SeatButtons(int seat) {
    Buttons b;
    const auto app = App();
    if (app && ReadOr<std::uint8_t>(app + re5::off::kAppMenuInputOff, 0) != 0) return b;
    const auto pads = ReadOr<std::uintptr_t>(re5::addr::kPadInstance, 0);
    if (!pads || ReadOr<std::uint8_t>(pads + re5::off::kPadsInputOff, 1) != 0) return b;
    const int pad = g_pads[seat];
    if (pad >= 0 && pad < 4) {
        const auto at = pads + static_cast<std::uintptr_t>(pad) * re5::off::kPadStride;
        b.trigger = ReadOr<std::uint32_t>(at + re5::off::kPadTrigger, 0);
        b.repeat = ReadOr<std::uint32_t>(at + re5::off::kPadRepeat, 0);
    }
    // The keyboard's player as the lobby record has it (mod.cpp RecordCoopLobby), else the game's own switch.
    const int keyboard = ReadOr<std::int32_t>(pads + re5::off::kPadsKeyboardPlayer, 0);
    const bool keys = g_keyboardSeat >= 0 ? seat == g_keyboardSeat
                      : seat == 0         ? (g_pads[0] < 0 || keyboard == 0)
                                          : (keyboard == 1 && g_pads[0] >= 0);
    if (keys) {
        b.trigger |= KeyboardBits(re5::addr::kFnKeyboardTrigger, pads);
        b.repeat |= KeyboardBits(re5::addr::kFnKeyboardRepeat, pads);
    }
    return b;
}

int ListStep(std::uintptr_t self, const Buttons& b, int cursor, int count) {
    __try {
        return reinterpret_cast<ListStepFn>(re5::addr::kFnMenuListStep)(self, b.trigger, b.repeat, cursor, count);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return cursor;
    }
}

// A grid screen's cursor: the cells three to a row (left and right along a row, up and down a row),
// the listed rows under them one by one.
int GridStep(int cursor, int count, int grid, std::uint32_t bits, const intermissionlayout::Layout& panel,
             int offset) {
    const auto mask = [](std::uintptr_t at) { return ReadOr<std::uint32_t>(at, 0); };
    const bool up = (bits & mask(re5::addr::kMenuMaskUp)) != 0;
    const bool down = (bits & mask(re5::addr::kMenuMaskDown)) != 0;
    const bool left = (bits & mask(re5::addr::kMenuMaskLeft)) != 0;
    const bool right = (bits & mask(re5::addr::kMenuMaskRight)) != 0;
    using intermissionnav::Direction;
    if (!left && !right && !up && !down) return cursor;
    const auto direction = left ? Direction::Left : right ? Direction::Right : up ? Direction::Up : Direction::Down;
    return intermissionnav::Step(cursor, count, grid, offset, panel, direction);
}

// ---- texts -----------------------------------------------------------------------------------

std::string HelpOf(const Host& host, const Focus& level, bool more) {
    const int n = static_cast<int>(host.screen.items.size());
    std::string help = n > 0 ? host.screen.items[static_cast<std::size_t>(level.cursor)].help : host.screen.empty_help;
    if (n > 0) {
        if (const std::string health = healthbar::RowsText(host.screen.items[static_cast<std::size_t>(level.cursor)].healthRows); !health.empty())
            help += "\n" + health;
    }
    if (more) help += "\nMore below.";
    return help;
}

std::uint32_t RowColour(const Item& item, bool selected) {
    std::uint32_t colour = item.locked ? kLocked : (item.color != 0 ? item.color : (selected ? kSelected : kWhite));
    // The cursor row is full strength; the others are dimmed.
    return (colour & 0x00FFFFFFu) | (selected ? 0xFF000000u : 0x98000000u);
}

// Host 0's rows in the game's font.
void DrawGameTexts(std::uintptr_t self, Host& host, const Layout& layout) {
    Focus& level = host.CurrentFocus();
    const int n = static_cast<int>(host.screen.items.size());
    const int visible = std::min(n, layout.maxRows);
    if (level.cursor < level.offset) level.offset = level.cursor;
    if (level.cursor >= level.offset + visible) level.offset = level.cursor - visible + 1;
    level.offset = std::clamp(level.offset, 0, std::max(n - visible, 0));
    if (host.dirty) {
        host.dirty = false;
        for (int r = 0; r < kMaxRows; ++r) {
            const int index = level.offset + r;
            std::string label = index < n ? host.screen.items[static_cast<std::size_t>(index)].label : std::string();
            if (index < n && !host.screen.items[index].detail.empty()) {
                const auto suffix = "  " + host.screen.items[index].detail;
                label.resize(std::min(label.size(), kRowChars - std::min<std::size_t>(kRowChars, suffix.size())));
                label += suffix;
            }
            if (label.size() > kRowChars) label.resize(kRowChars);
            nativemenu::SetSlotText(r, label);
        }
        const bool more = n > visible && level.offset + visible < n;
        nativemenu::SetSlotText(nativemenu::kHelpSlot, nativemenu::WrapText(HelpOf(host, level, more), kHelpChars));
        nativemenu::SetSlotText(nativemenu::kHeaderSlot, host.screen.header);
    }
    Draw(self, nativemenu::kHeaderSlot, 640, layout.headerY, layout.headerScale, kWhite);
    for (int r = 0; r < visible; ++r) {
        const int index = level.offset + r;
        const bool selected = index == level.cursor;
        Draw(self, r, 640, layout.firstRowY + r * layout.rowPitch, selected ? layout.rowScale * 1.12f : layout.rowScale,
             RowColour(host.screen.items[static_cast<std::size_t>(index)], selected));
    }
    Draw(self, nativemenu::kHelpSlot, 640, layout.helpY, layout.helpScale, kWhite);
}

void PublishView(int h, Host& host, int keyboardSeat) {
    Focus& level = host.CurrentFocus();
    View view = MenuView(host.screen, level.cursor, level.offset, g_hud.split, MenuTextSize());
    if (g_dual) {
        view.pad = g_pads[h];
        view.keyboard = h == keyboardSeat;
    }
    // A row held for (SELL): its bar.
    if (host.hold.index >= 0) {
        const double now = HoldClock();
        for (ViewRow& row : view.rows) row.held = holdpress::Progress(host.hold, row.index, row.hold, now);
    }
    if (view.panel == Panel::Inventory) view.backAction = "Back";
    else if (view.runShop) view.backAction = "Leave shop";  // B leaves the run's shop (the Refine shop answers, 2026-12-25)
    else if (view.panel == Panel::Shop && !g_ownedModel.load()) view.backAction = "Leave shop";
    if (!host.screen.backWord.empty()) view.backAction = host.screen.backWord;  // the run map's "Shop" (2026-12-22)
    view.musicButton = g_musicModel.load() != nullptr && !host.stack.empty() && host.stack.back().id != ScreenId::Music &&
                       host.stack.back().id != ScreenId::Jukebox;
    ApplyControlHints(view);
    // SELL with the mouse: a click sells it (hold_press.h OnPress), and its help says so.
    if (view.input == prompts::Input::Mouse && view.cursor >= 0 && view.cursor < static_cast<int>(host.screen.items.size()) &&
        host.screen.items[static_cast<std::size_t>(view.cursor)].clickChooses)
        view.help = holdpress::ClickHelp(view.help);
    host.dirty = false;
    std::lock_guard lock(g_viewMutex);
    g_views[h] = std::move(view);
    g_viewShown[h] = true;
}

// ---- one frame -------------------------------------------------------------------------------

// M10: a host per player while the run splits the screen, each player's pad known.
void UpdateDual(bool overlayReady) {
    Model* model = g_model.load();
    const int seats = model ? model->SplitSeats() : 0;
    const bool dual = overlayReady && g_hud.split && g_pads[1] >= 0 && seats >= 2;
    // One screen in turns where there should be one each, said once until it changes (a tester, 2026-12-04: "when we play
    // splitscreen we have to take our turns to shop": no line said so, cooppads.h).
    {
        static std::string told;
        const std::string why = cooppads::WhyOneScreen(overlayReady, g_hud.split, g_pads[1], seats);
        if (why != told) {
            told = why;
            if (!why.empty()) RM_LOGW("match ui: one screen for both players, in turns: %s", why.c_str());
        }
    }
    if (dual == g_dual) return;
    g_dual = dual;
    if (dual) {
        g_hosts[1] = Host{};
        g_showing[1] = -1;
        if (g_soloSeat == 1) {
            // Player 2's own screen: theirs alone, player 1's half shows none.
            g_hosts[1].stack = std::move(g_hosts[0].stack);
            g_hosts[0] = Host{};
            g_showing[0] = -1;
            HideView(0);
        } else if (g_soloSeat < 0 && !g_hosts[0].stack.empty()) {
            g_hosts[1].stack.assign(1, Level{g_hosts[0].stack.front().id});
        }
        g_hosts[1].latch = true;  // the press that led here must be released first
        if (g_soloSeat >= 0) {
            RM_LOGI("match ui: player %d's screen alone (player 1 on %d, player 2 on pad %d)", g_soloSeat + 1, g_pads[0], g_pads[1]);
        } else {
            RM_LOGI("match ui: a screen for each player (player 1 on %d, player 2 on pad %d; the keyboard and mouse: %s)", g_pads[0], g_pads[1],
                    g_keyboardSeat == 1 ? "player 2's" : g_keyboardSeat == 0 ? "player 1's" : "the game's switch");
        }
    } else {
        if (g_soloSeat == 1 && g_hosts[0].stack.empty()) {
            g_hosts[0].stack = std::move(g_hosts[1].stack);  // one screen again: player 2's own is the one
            g_hosts[0].latch = true;
        }
        g_hosts[1] = Host{};
        g_showing[1] = -1;
        HideView(1);
        RM_LOGI("match ui: one screen for both players");
    }
    // Both follow the run from here (SeatScreen), host 0 built for its player.
    for (int h = 0; h < 2; ++h) {
        if (!g_hosts[h].stack.empty()) Rebuild(h);
    }
}

// A decision on host `h`'s screen `id` (A's, B's or a screen's own button's). False when the screens closed.
bool ApplyDecision(std::uintptr_t self, int h, const Decision& d, ScreenId id) {
    Host& host = g_hosts[h];
    switch (d.outcome) {
        case Outcome::Stay: break;
        case Outcome::Denied: nativemenu::Sound(nativemenu::SoundKind::Deny, self); break;
        case Outcome::Refresh:
            nativemenu::Sound(nativemenu::SoundKind::Decide, self);
            Rebuild(h);
            break;
        case Outcome::Push:
            nativemenu::Sound(nativemenu::SoundKind::Decide, self);
            host.stack.push_back(Level{d.next});
            Rebuild(h);
            break;
        case Outcome::Back:
            nativemenu::Sound(nativemenu::SoundKind::Cancel, self);
            if (host.stack.size() > 1) {
                host.stack.pop_back();
                Rebuild(h);
            } else if (g_dual && g_soloSeat < 0) {
                // M10: a player's first screen is where the run has them; it stays.
                Model* model = g_model.load();
                host.stack.assign(1, Level{model ? model->SeatScreen(h, id) : id});
                Rebuild(h);
            } else {
                CloseLocked();
                return false;
            }
            break;
        case Outcome::BackPast:
            nativemenu::Sound(nativemenu::SoundKind::Decide, self);
            if (host.stack.size() > 1) {
                host.stack.resize(std::max<std::size_t>(1, intermissionnav::KeepAfterBackPast(host.stack, d.next)));
                Rebuild(h);
            }
            break;
        case Outcome::BackTo:
            nativemenu::Sound(nativemenu::SoundKind::Cancel, self);
            if (intermissionnav::ApplyBackTo(host.stack, d.next)) Rebuild(h);
            break;
        case Outcome::Close:
        case Outcome::StartRun:
        case Outcome::StartNativeMercenaries:
            nativemenu::Sound(nativemenu::SoundKind::Decide, self);
            CloseLocked();
            return false;
    }
    // The other player's screen shows what this one changed (a vote, the storage).
    if (g_dual && d.outcome != Outcome::Stay && d.outcome != Outcome::Denied) Rebuild(1 - h);
    return true;
}

// One frame of host `h`: where it belongs, input, then its texts. False when the screens closed.
bool FrameHost(std::uintptr_t self, int h, int mouseSeat, bool overlayReady) {
    Host& host = g_hosts[h];
    if (host.stack.empty()) return true;
    Model* model = g_model.load();
    if (g_dual && model && g_soloSeat < 0) {
        // M10: a player's screens follow the run (a reward chosen, the shop left or a vote cast: a
        // wait for the other; everyone done: the next screen). A player's own screen in the fight is no part of that.
        const ScreenId want = model->SeatScreen(h, host.stack.front().id);
        if (want != host.stack.front().id) {
            host.stack.assign(1, Level{want});
            Rebuild(h);
        }
    }
    const ScreenId id = host.stack.back().id;
    Focus* level = &host.CurrentFocus();
    int n = static_cast<int>(host.screen.items.size());
    const Layout& layout = g_hud.split ? kSplitLayouts[MenuTextSize()] : kFullLayouts[MenuTextSize()];
    const bool grid = overlayReady && host.screen.grid > 0;
    // The mouse follows the keyboard seat: the row under a moving pointer takes the cursor, the wheel steps
    // through the list, a click on a row chooses it and the right button goes back.
    menumouse::Input mouse{};
    int over = -1;
    if (h == mouseSeat) {
        mouse = menumouse::Take(menumouse::Host::Match, true);
        const bool shared = SharedRouteNow();
        if (h == 1 && !shared) mouse.y -= 360.0f;
        if (overlayReady) {
            over = PanelItemUnderPointer(mouse, h, host.screen, shared);
        } else {
            const int row = RowUnderPointer(mouse, layout, std::min(n, layout.maxRows));
            over = row >= 0 ? level->offset + row : -1;
        }
        if (over >= n) over = -1;
        host.aimedKey = holdpress::Aim(host.aimedKey, over >= 0 ? host.screen.items[static_cast<std::size_t>(over)].key : std::string(),
                                       mouse.moved);
        if (mouse.moved && over >= 0) MoveCursorTo(self, host, *level, over);
        if (mouse.wheelSteps != 0 && n > 0) MoveCursorTo(self, host, *level, std::clamp(level->cursor - mouse.wheelSteps, 0, n - 1));
    }
    const bool click = mouse.leftPresses > 0 && over >= 0;
    if (click) {
        MoveCursorTo(self, host, *level, over);
        static int logs = 0;
        if (logs < 60) {
            ++logs;
            RM_LOGI("match ui: mouse click on row %d of screen %d", level->cursor, static_cast<int>(id));
        }
    }
    Buttons buttons;
    if (g_dual) {
        buttons = SeatButtons(h);
    } else {
        buttons.trigger = nativemenu::InputBits();
    }
    bool keyDecide = (buttons.trigger & nativemenu::PadBits(re5::off::kPadDecideMask)) != 0;
    const bool keyCancel = (buttons.trigger & nativemenu::PadBits(re5::off::kPadCancelMask)) != 0;
    // The screen's shortcuts (the UI rework, 2026-11-29): X and Y choose the item that carries that button from anywhere
    // on the screen; LB and RB jump to the first item of the previous or next shop category. This host's pad, pressed now.
    // The View button (the keyboard's M) opens MUSIC from any screen (the user's Music Menu answers, 2026-12-08); on MUSIC
    // and an album's songs X and Y are the screen's own (a taste, the songs).
    std::string press;
    {
        const int padUser = g_dual ? g_pads[h] : PrimaryPadUser();
        const unsigned raw = padUser >= 0 && padUser <= 3 ? (RawXInputButtonsOf(padUser) & 0xC320u) : 0u;
        unsigned pressed = raw & ~host.lastPad;
        host.lastPad = raw;
        // The keyboard's R, F, Q, E and M for the player at the keyboard (the mouse's seat).
        const unsigned keys = h == mouseSeat ? (KeyboardShortcutBits() & 0xC320u) : 0u;
        pressed |= keys & ~host.lastKeys;
        host.lastKeys = keys;
        if (pressed && !host.latch && (n > 0 || (pressed & 0x0020u))) {
            if (pressed & 0x0020u) {
                if (g_musicModel.load()) press = "VIEW";
            } else if (pressed & 0xC000u) {
                const std::string want = (pressed & 0x4000u) ? "X" : "Y";
                bool carried = false;
                for (int i = 0; i < n; ++i) {
                    if (host.screen.items[static_cast<std::size_t>(i)].button != want) continue;
                    MoveCursorTo(self, host, *level, i);
                    keyDecide = true;  // chosen as with A (a locked one is denied as with A)
                    carried = true;
                    break;
                }
                if (!carried && (host.screen.music || id == ScreenId::Jukebox)) press = want;
            } else if (pressed & 0x0300u) {
                // The run's shop: from shelf to shelf (run_shop_layout.h); the other screens: from tab to tab.
                const int to = host.screen.runShop
                                   ? runshoplayout::JumpShelf(runshoplayout::ShelvesOf(*host.screen.runShop), n, level->cursor, (pressed & 0x0200u) != 0)
                                   : intermissionnav::CategoryJump(host.screen, level->cursor, (pressed & 0x0200u) != 0);
                if (to >= 0 && to != level->cursor) {
                    MoveCursorTo(self, host, *level, to);
                    nativemenu::Sound(nativemenu::SoundKind::Move, self);
                }
            }
        }
    }
    if (!press.empty()) {
        Model* by = press == "VIEW" ? g_musicModel.load() : ModelFor(id);
        const Decision d = by ? by->Press(id, press, level->cursor) : Decision{};
        if (d.outcome == Outcome::Stay) {
            press.clear();
        } else {
            host.latch = true;
            if (!ApplyDecision(self, h, d, id)) return false;
            level = &host.CurrentFocus();
            n = static_cast<int>(host.screen.items.size());
        }
    }
    ObserveMenuInput(g_dual ? g_pads[h] : -2, h == mouseSeat, click || mouse.rightPresses || (mouse.moved && over >= 0),
                     keyDecide, keyCancel);
    ObserveDevice(g_dual ? g_pads[h] : -2, h == mouseSeat);
    const bool decide = keyDecide || click;
    const bool cancel = keyCancel || mouse.rightPresses > 0;
    // One action per press, whichever device: the latch opens once nothing is held.
    if (!decide && !cancel && !mouse.leftHeld && !mouse.rightHeld) host.latch = false;
    // The other player can take this storage entry in the same frame. Display the replacement
    // before accepting a new controller press. A click already matched its visible row identity.
    if (host.focusReplaced && keyDecide && !click) host.latch = true;
    // The stage's end, a box reel, a refine's card (A or B) or a stop's reveal still playing (2026-12-01): a press ends it; the
    // next one goes on. The one the panel draws now (a closed refine's card no longer stands for a stop's reveal under it).
    const std::uint32_t playing = intermissionnav::PressTarget(host.screen, PlayingNow(h));
    const bool cardBack = cancel && playing != 0 && playing == host.screen.refineReveal.id;
    // What this frame's press does on the cursor's row (hold_press.h OnPress): SELL clicked with the mouse, the pointer
    // moved onto it (holdpress::Aim), is chosen at once; a held row pressed otherwise starts its bar.
    const auto pressOnCursor = [&] {
        if (level->cursor < 0 || level->cursor >= n) return holdpress::Press::Ordinary;
        const Item& item = host.screen.items[static_cast<std::size_t>(level->cursor)];
        const bool aimedClick = click && !host.aimedKey.empty() && host.aimedKey == item.key;
        return holdpress::OnPress(item.hold, item.clickChooses, aimedClick);
    };
    // A row chosen by holding A (SELL, hold_press.h): while A stays down its bar fills; full, the row is chosen; let go
    // early (a tap) or moved off, nothing happens.
    bool holding = false;
    if (host.hold.index >= 0) {
        const Item* item = level->cursor >= 0 && level->cursor < n ? &host.screen.items[static_cast<std::size_t>(level->cursor)] : nullptr;
        const bool held = ConfirmHeld(g_dual ? g_pads[h] : -2, h == mouseSeat) || (h == mouseSeat && mouse.leftHeld);
        const holdpress::Step step = holdpress::Update(host.hold, level->cursor, item ? item->key : std::string(),
                                                       item ? item->hold : 0.0f, false, held, HoldClock());
        if (step == holdpress::Step::Done && item && ModelFor(id)) {
            RM_LOGI("match ui: A held on %s: chosen", item->key.c_str());
            host.latch = true;
            const int seat = HostSeat(h);
            Model* by = ModelFor(id);
            const Decision d = seat >= 0 ? by->DecideFor(id, level->cursor, seat) : by->Decide(id, level->cursor);
            if (!ApplyDecision(self, h, d, id)) return false;
            level = &host.CurrentFocus();
            n = static_cast<int>(host.screen.items.size());
            holding = true;  // this frame's input is spent
        } else if (step == holdpress::Step::Dropped) {
            RM_LOGI("match ui: A let go before the hold filled: nothing chosen");
        } else if (step == holdpress::Step::Holding) {
            holding = true;
        }
    }
    if (!press.empty() || holding) {
        // This frame's press went to the screen's own button, or A is held on a hold row (above).
    } else if ((decide || cardBack) && !host.latch && overlayReady && AnimationPlaying(h, playing)) {
        host.latch = true;
        EndAnimation(h, playing);
        nativemenu::Sound(nativemenu::SoundKind::Move, self);
        if (playing == host.screen.stopReveal.id) RM_LOGI("match ui: a press ended the stop's result on screen %d (nothing chosen)", static_cast<int>(id));
    } else if (decide && !host.latch && pressOnCursor() == holdpress::Press::StartHold) {
        // A hold row: the press starts its bar; it is chosen once full.
        host.latch = true;
        const Item& item = host.screen.items[static_cast<std::size_t>(level->cursor)];
        holdpress::Update(host.hold, level->cursor, item.key, item.hold, true, true, HoldClock());
    } else if (cancel && !decide && !host.latch && host.screen.runShop && host.shopBack.Holds(HoldClock())) {
        // The run's shop just came on screen: this B stays (runshoplayout::BackGuard; B leaves it otherwise).
        host.latch = true;
        RM_LOGI("match ui: B right after the shop came on screen: stays in the shop");
    } else if ((decide || cancel) && !host.latch && ModelFor(id)) {
        host.latch = true;
        const int index = decide ? level->cursor : -1;
        if (decide && pressOnCursor() == holdpress::Press::ChooseNow) {
            RM_LOGI("match ui: a click on %s: chosen without the hold (the mouse)", host.screen.items[static_cast<std::size_t>(index)].key.c_str());
            host.aimedKey.clear();  // the next sale's click needs the pointer moved again
        }
        const int seat = HostSeat(h);
        Model* by = ModelFor(id);
        const Decision d = seat >= 0 ? by->DecideFor(id, index, seat) : by->Decide(id, index);
        if (!ApplyDecision(self, h, d, id)) return false;
    } else if (const int side = id == ScreenId::SoundSettings && level->cursor >= 0 && level->cursor < n &&
                                        host.screen.items[static_cast<std::size_t>(level->cursor)].stepper && ModelFor(id)
                                    ? MenuLeftRight(g_dual ? MenuButtons{buttons.trigger, buttons.repeat} : PrimaryMenuButtons())
                                    : 0;
               side != 0) {
        // The RUN card's SOUND (the Sound and keys workshop): a value row's left and right change it, as on MOD SETTINGS.
        const Decision d = ModelFor(id)->Press(id, side < 0 ? "LEFT" : "RIGHT", level->cursor);
        if (d.outcome == Outcome::Refresh) {
            nativemenu::Sound(nativemenu::SoundKind::Move, self);
            Rebuild(h);
        } else if (d.outcome == Outcome::Denied) {
            nativemenu::Sound(nativemenu::SoundKind::Deny, self);
        }
    } else if (n > 1) {
        const int before = level->cursor;
        int after = before;
        if (overlayReady && host.screen.music) {
            // The MUSIC screen's covers: four ways.
            after = StepMusic(g_dual ? MenuButtons{buttons.trigger, buttons.repeat} : PrimaryMenuButtons(), before, n);
        } else if (overlayReady && host.screen.runShop) {
            // The run's shop: over its shelves and onto the bar of buttons under them.
            after = StepRunShop(g_dual ? MenuButtons{buttons.trigger, buttons.repeat} : PrimaryMenuButtons(), before, *host.screen.runShop, n);
        } else if (grid && engine::Caps().seatMenuInput) {
            const int cells = std::min(n, host.screen.grid);
            const bool tabs = std::any_of(host.screen.items.begin(), host.screen.items.end(), [](const auto& item) { return !item.category.empty(); });
            const auto geometry = intermissionlayout::Make(g_hud.split, g_splitTextSize.load(), true, host.screen.gridColumns, tabs);
            const int firstListed = intermissionnav::FirstListed(level->offset, before, cells, n, geometry.listRows);
            after = GridStep(before, n, cells, buttons.trigger | buttons.repeat, geometry, firstListed);
        } else if (g_dual) {
            after = ListStep(self, buttons, before, n);
        } else {
            after = nativemenu::Navigate(self, before, n);
        }
        if (after != before && after >= 0 && after < n) {
            MoveCursorTo(self, host, *level, after);
            if (h == mouseSeat) menumouse::KeyNavigated();
        }
    }
    // The game's menu text renderer clips to its top viewport and its inventory grid has no
    // matching row renderer. Draw both split-screen players through the overlay so each screen
    // stays visible in its own half, including player 1's ordinary lists.
    if (!overlayReady) {
        HideView(0);
        // A panel can return to a native-font screen on this press.
        nativemenu::HoldTexts(true);
        if (nativemenu::TextsReady()) {
            DrawGameTexts(self, host, layout);
            host.focusReplaced = false;
        }
    } else {
        PublishView(h, host, mouseSeat);
        host.focusReplaced = false;
    }
    return true;
}

// One frame of the open screens.
void Frame(std::uintptr_t self, bool overlayReady) {
    if (g_pausedByUs.load()) HoldWorldPause("the mod's screen");  // local screens keep the world still
    UpdateDual(overlayReady);
    if (g_refreshRequested.exchange(false)) {
        for (int h = 0; h < 2; ++h) if (!g_hosts[h].stack.empty()) Rebuild(h);
    }
    int mouseSeat = 0;
    if (g_dual && g_keyboardSeat >= 0) {
        mouseSeat = g_keyboardSeat;  // the mouse goes with the keyboard
    } else if (g_dual && g_pads[0] >= 0) {
        const auto pads = ReadOr<std::uintptr_t>(re5::addr::kPadInstance, 0);
        if (pads && ReadOr<std::int32_t>(pads + re5::off::kPadsKeyboardPlayer, 0) == 1) mouseSeat = 1;
    }
    if (!FrameHost(self, 0, mouseSeat, overlayReady)) return;
    if (g_dual) FrameHost(self, 1, mouseSeat, overlayReady);
}

std::atomic<bool> g_pauseMenuOpen{false};

bool SuppressContextualActions() {
    // The check's hook is made (it may wait for another mod's, late_hooks.h): else the prompts would hide while their
    // buttons still act.
    return g_actionPromptHooksReady && g_origActionPromptCheck != nullptr && g_open.load() && g_ownedModel.load() && !g_pausedByUs.load();
}

void __fastcall ActionPromptDrawDetour(std::uintptr_t self, void*) {
    // The native update just cleared the old prompt sprites. Leave them hidden while
    // a live intermission owns the menu. Combat resumes using the original draw.
    if (SuppressContextualActions()) return;
    g_origActionPromptDraw(self);

    // The game has cleared the previous sprites and lit this frame's. A nearby door, a melee prompt or
    // the item-get animation alone says nothing about whether the player can see an item's picture.
    namespace addr = re5::addr;
    const auto slot = ReadOr<unsigned>(self + addr::kPromptPlayerSlot, ~0u);
    if (slot >= g_pickupDrawn.size()) return;
    for (const auto offset : addr::kPromptActions) {
        const auto action = self + offset;
        if (!ReadOr<std::uint8_t>(action + addr::kPromptActive, 0) || !ReadOr<std::uint8_t>(action + addr::kPromptVisible, 0)) continue;
        const int layer = ReadOr<int>(action + addr::kPromptLayer, -1);
        const auto item = nativemenu::LayoutElementOnLayer(layer, "itemget");
        if (item && ReadOr<std::uint8_t>(item + addr::kSpriteDraw, 0)) {
            g_pickupDrawn[slot] = GetTickCount();
            break;
        }
    }
}

bool __fastcall ActionPromptCheckDetour(std::uintptr_t self, void*, std::uintptr_t controls, int seat) {
    // sActionButton dispatches the jump, give, etc. only when this check succeeds.
    // The menu can still read the same input via the ordinary menu query.
    if (SuppressContextualActions()) return false;
    return g_origActionPromptCheck(self, controls, seat);
}

// The RUN card's ROGUE: RUN row (research/pause-menu-row.md): page 4 appended to each list (END CO-OP PLAY's, in no
// Mercenaries list), its label and help lent while the pause is open; page 4 chosen, the move after the game's turns it into
// RESUME (page 4's own code would only run on the next move) and the card opens once the pause has closed.
using MouseMapFn = std::uintptr_t(__stdcall*)(int map, int pad);
MouseMapFn g_origMouseMap = nullptr;
std::atomic<bool> g_runRowWanted{false};
std::atomic<bool> g_runRowAdded{false};  // a list has the row now (the mouse map has five rows)
std::atomic<int> g_runRowChosen{-1};
int g_runRowPending = -1;  // chosen, the pause still closing (the pause's thread alone)
bool g_runRowLabels = false;
unsigned g_runRowPanels = 0;  // the panels the mod gave the row (an online campaign host's own END CO-OP PLAY stays the game's)
constexpr int kRunRowPage = 4;
constexpr std::uintptr_t kPausePanels = 0x48, kPausePanelStride = 0x68;

std::uintptr_t __stdcall PauseMouseMapDetour(int map, int pad) {
    // Five rows: the campaign host's map (rows 0..4, then Back); the guest's four: the offline map.
    if (g_runRowAdded.load()) map = map == 0x5A ? 0xE1 : map == 0xE6 ? 0x5A : map;
    return g_origMouseMap(map, pad);
}

void PauseRunRow(std::uintptr_t pause) {
    if (ReadOr<std::uint8_t>(pause + re5::off::kMenuState, 0) == 0) {
        // Closed: a chosen row's card opens now; the lent texts go back.
        if (g_runRowPending >= 0) {
            g_runRowChosen = g_runRowPending;
            g_runRowPending = -1;
        }
        if (g_runRowLabels) {
            nativemenu::RestorePauseRunLabels();
            g_runRowLabels = false;
        }
        g_runRowAdded = false;
        g_runRowPanels = 0;
        return;
    }
    bool added = false;
    for (int panel = 0; panel < 4; ++panel) {
        const std::uintptr_t p = pause + kPausePanels + static_cast<std::uintptr_t>(panel) * kPausePanelStride;
        const unsigned bit = 1u << panel;
        if (ReadOr<std::uint8_t>(p, 0) == 0) continue;
        const int page = ReadOr<std::int32_t>(p + 0x34, -1);
        const int count = ReadOr<std::int32_t>(p + 0x40, 0);
        bool has = false;
        for (int r = 0; r < count && r < 5; ++r) has |= ReadOr<std::int32_t>(p + 0x44 + static_cast<std::uintptr_t>(r) * 4, 0) == kRunRowPage;
        if (!has) g_runRowPanels &= ~bit;  // its list built again (a pause opened anew)
        if (page == kRunRowPage && has && (g_runRowPanels & bit) != 0) {
            // ROGUE: RUN chosen: RESUME instead (the game closes the screen on its next move).
            SafeStore<std::int32_t>(p + 0x34, 1);
            g_runRowPending = std::clamp(ReadOr<std::int32_t>(p + 0x08, panel), 0, 1);
            RM_LOGI("match ui: ROGUE: RUN chosen on the pause screen (player %d)", g_runRowPending + 1);
            continue;
        }
        if (!g_runRowWanted.load() || page != 0 || count < 1) continue;
        if (has) {
            added = added || (g_runRowPanels & bit) != 0;
            continue;
        }
        if (count > 4) continue;
        if (!g_runRowLabels) {
            g_runRowLabels = nativemenu::SetPauseRunLabels("ROGUE: RUN", "Move, end this arena, save and leave, or abandon the run.");
            if (!g_runRowLabels) {
                static bool told = false;
                if (!std::exchange(told, true)) RM_LOGW("match ui: the pause's ROGUE: RUN row has no text (messages not lent); no row");
                return;
            }
        }
        SafeStore<std::int32_t>(p + 0x44 + static_cast<std::uintptr_t>(count) * 4, kRunRowPage);
        SafeStore<std::int32_t>(p + 0x40, count + 1);
        g_runRowPanels |= bit;
        added = true;
    }
    g_runRowAdded = added;
}

void __fastcall PauseMoveDetour(std::uintptr_t self, void*) {
    g_pauseMenuOpen = ReadOr<std::uint8_t>(self + re5::off::kMenuState, 0) != 0;
    // While a mod screen is open the game's own pause menu stays shut (its closed state only
    // watches for the pause button); otherwise the screen runs as usual.
    const bool blockPause = g_open.load() && ReadOr<std::uint8_t>(self + re5::off::kMenuState, 1) == 0;
    if (!blockPause) g_origMove(self, nullptr);
    if (!blockPause && engine::Caps().pauseRunRow && g_origMouseMap != nullptr) PauseRunRow(self);
    if (!g_enabled.load()) return;
    std::lock_guard lock(g_mutex);
    const bool hud = !g_hud.notice.empty() || !g_hud.left.empty() || !g_hud.center.empty() || !g_hud.right.empty();
    const bool open = g_open.load() && (!g_hosts[0].stack.empty() || !g_hosts[1].stack.empty());
    const bool overlayReady = overlay::MenuRendererReady();
    const bool wantsTexts = open ? !overlayReady : hud || !g_lab.empty();
    nativemenu::HoldTexts(wantsTexts);
    if (open) {
        if (overlayReady && !overlay::MenuSurfaceReady()) {
            for (auto& host : g_hosts) host.latch = true;
            return;
        }
        if (wantsTexts && !nativemenu::TextsReady()) return;
        Frame(self, overlayReady);
    } else {
        if (!wantsTexts || !nativemenu::TextsReady()) return;
        // Row slots 0..2 and the help slot; an opening screen rewrites them all (Rebuild).
        const struct {
            const std::string& text;
            int slot, x, y;
            float scale;
            std::uint32_t argb;
        } texts[] = {
            {g_hud.notice, nativemenu::kHelpSlot, 640, kNoticeY, kNoticeScale, kWhite},
            {g_hud.left, 0, kLeftX, kSideY, kSideScale, kWhite},
            {g_hud.center, 1, 640, g_hud.split ? kSplitCenterY : kCenterY, kCenterScale, kDim},
            {g_hud.right, 2, kRightX, kSideY, kSideScale, kWhite},
        };
        for (const auto& t : texts) {
            if (t.text.empty()) continue;
            nativemenu::SetSlotText(t.slot, t.text);
            Draw(self, t.slot, t.x, t.y, t.scale, t.argb);
        }
        // The UI lab: a slot's text is written once a frame, then drawn as often as asked.
        std::string written[10];
        for (const LabText& t : g_lab) {
            if (t.slot < 0 || t.slot > 9 || t.text.empty()) continue;
            if (written[t.slot] != t.text) {
                nativemenu::SetSlotText(t.slot, t.text);
                written[t.slot] = t.text;
            }
            Draw(self, t.slot, t.x, t.y, t.scale, t.argb);
        }
    }
}

MH_STATUS QueueHook(std::uintptr_t address, void* detour, void** original) {
    auto* target = reinterpret_cast<void*>(address);
    const MH_STATUS status = CreateHookWaiting(target, detour, original);
    return status == MH_OK ? MH_QueueEnableHook(target) : status;
}

}  // namespace

bool PauseMenuOpen() { return g_pauseMenuOpen.load(); }
void SetPauseRunRow(bool on) { g_runRowWanted = on; }
int TakePauseRunRow() { return g_runRowChosen.exchange(-1); }
bool Available() { return g_enabled.load(); }

bool Install() {
    if (!engine::Caps().pauseScreen) {
        RM_LOGW("match ui: pause screen signature or menu helpers missing; in-match screens stay on the overlay");
        return false;
    }
    // RE5 Photo Mode checks this function's first bytes before it hooks: with it loaded, the hook comes after (late_hooks.h).
    MH_STATUS status = latehooks::Queue(re5::addr::kFnPauseMove, reinterpret_cast<void*>(&PauseMoveDetour),
                                        reinterpret_cast<void**>(&g_origMove), "pause screen move");
    if (status != MH_OK) {
        RM_LOGE("match ui: hook failed: %s", MH_StatusToString(status));
        return false;
    }
    g_enabled = true;
    RM_LOGI("match ui: hook on uIdPause00::move queued");
    if (engine::Caps().pauseRunRow) {
        // The ROGUE: RUN row's mouse map (five rows); not one of RE5 Photo Mode's checked functions.
        status = QueueHook(re5::addr::kFnPauseMouseMap, reinterpret_cast<void*>(&PauseMouseMapDetour),
                           reinterpret_cast<void**>(&g_origMouseMap));
        if (status != MH_OK) {
            g_origMouseMap = nullptr;
            RM_LOGW("match ui: the pause's mouse map hook failed (%s): no ROGUE: RUN row", MH_StatusToString(status));
        } else {
            RM_LOGI("match ui: the pause's ROGUE: RUN row ready (mouse map hook queued)");
        }
    } else {
        RM_LOGW("match ui: the pause screen's rows do not match: no ROGUE: RUN row (F7 opens the RUN card)");
    }
    if (engine::Caps().actionPrompts) {
        // RE3Controls checks this function's first bytes before it hooks it (its A in place of X on the prompts): with it
        // loaded, the hook comes after (late_hooks.h).
        status = latehooks::Queue(re5::addr::kFnActionPromptCheck, reinterpret_cast<void*>(&ActionPromptCheckDetour),
                                  reinterpret_cast<void**>(&g_origActionPromptCheck), "action prompts' check");
        if (status == MH_OK) {
            status = QueueHook(re5::addr::kFnActionPromptDraw, reinterpret_cast<void*>(&ActionPromptDrawDetour),
                               reinterpret_cast<void**>(&g_origActionPromptDraw));
        }
        g_actionPromptHooksReady = status == MH_OK;
        if (g_actionPromptHooksReady) RM_LOGI("match ui: contextual action checks and draw hooks queued");
        else RM_LOGW("match ui: contextual action hooks unavailable: %s", MH_StatusToString(status));
    }
    return true;
}

void SetModel(Model* model) {
    // A coordinator owning an in-match screen supplies its own model until it
    // closes; the ordinary per-tick model assignment must not replace it.
    if (Model* owner = g_ownedModel.load()) {
        if (model != owner) return;
    }
    g_model = model;
}

void Open(ScreenId first, Presentation presentation, int seat) {
    if (!g_enabled.load()) return;
    std::lock_guard lock(g_mutex);
    if (g_open.load()) return;
    for (Host& host : g_hosts) host = Host{};
    g_dual = false;
    g_soloSeat = seat == 0 || seat == 1 ? seat : -1;
    g_hosts[0].stack.assign(1, Level{first});
    g_hosts[0].latch = true;  // the press that led here must be released first
    Rebuild(0);
    g_open = true;
    const bool pauseWorld = presentation == Presentation::PauseWorld;
    if (pauseWorld) WriteAppFlags(re5::off::kAppPauseRequest, 0);
    g_pausedByUs = pauseWorld;
    RM_LOGI("match ui: opened screen %d, world %s%s", static_cast<int>(first), pauseWorld ? "paused" : "live",
            g_soloSeat == 1 ? ", player 2's own" : g_soloSeat == 0 ? ", player 1's own" : "");
}

void Close() {
    std::lock_guard lock(g_mutex);
    if (g_open.load()) CloseLocked();
}

bool IsOpen() { return g_open.load(); }

bool PickupPromptVisible(int slot) {
    if (slot < 0 || slot >= static_cast<int>(g_pickupDrawn.size())) return false;
    const DWORD drawn = g_pickupDrawn[static_cast<std::size_t>(slot)].load();
    return pickuphud::Recent(drawn, GetTickCount());
}

MenuButtons PrimaryMenuButtons() {
    MenuButtons out;
    out.trigger = nativemenu::InputBits();
    const auto pads = ReadOr<std::uintptr_t>(re5::addr::kPadInstance, 0);
    if (!pads || ReadOr<std::uint8_t>(pads + re5::off::kPadsInputOff, 1) != 0) return out;
    const int pad = PadIndex(-2);
    if (pad >= 0 && pad < 4) out.repeat = ReadOr<std::uint32_t>(pads + static_cast<std::uintptr_t>(pad) * re5::off::kPadStride + re5::off::kPadRepeat, 0);
    out.repeat |= KeyboardBits(re5::addr::kFnKeyboardRepeat, pads);
    return out;
}

int StepList(const MenuButtons& buttons, int cursor, int count) {
    __try {
        return reinterpret_cast<ListStepFn>(re5::addr::kFnMenuListStep)(0, buttons.trigger, buttons.repeat, cursor, count);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return cursor;
    }
}

int StepPortraits(const MenuButtons& buttons, int cursor, int count, int textSize) {
    const auto mask = [](std::uintptr_t a) { return ReadOr<std::uint32_t>(a, 0); };
    const std::uint32_t bits = buttons.trigger | buttons.repeat;
    const bool up = (bits & mask(re5::addr::kMenuMaskUp)) != 0;
    const bool down = (bits & mask(re5::addr::kMenuMaskDown)) != 0;
    const bool left = (bits & mask(re5::addr::kMenuMaskLeft)) != 0;
    const bool right = (bits & mask(re5::addr::kMenuMaskRight)) != 0;
    if (!up && !down && !left && !right) return cursor;
    using intermissionnav::Direction;
    const auto grid = intermissionlayout::MakePortraitGrid(intermissionlayout::Make(false, textSize, false), textSize, count, false);
    return intermissionnav::PortraitStep(cursor, count, grid.columns,
                                         left ? Direction::Left : right ? Direction::Right : up ? Direction::Up : Direction::Down);
}

int StepShop(const MenuButtons& buttons, int cursor, const nativemenu::ShopShelf& shelf, int textSize) {
    const auto mask = [](std::uintptr_t a) { return ReadOr<std::uint32_t>(a, 0); };
    const std::uint32_t bits = buttons.trigger | buttons.repeat;
    const bool up = (bits & mask(re5::addr::kMenuMaskUp)) != 0;
    const bool down = (bits & mask(re5::addr::kMenuMaskDown)) != 0;
    const bool left = (bits & mask(re5::addr::kMenuMaskLeft)) != 0;
    const bool right = (bits & mask(re5::addr::kMenuMaskRight)) != 0;
    if (!up && !down && !left && !right) return cursor;
    using intermissionnav::Direction;
    const auto s = shoplayout::Make(intermissionlayout::Make(false, textSize, false), textSize, false, shelf);
    return shoplayout::Step(s, cursor, left ? Direction::Left : right ? Direction::Right : up ? Direction::Up : Direction::Down);
}

int StepRunShop(const MenuButtons& buttons, int cursor, const nativemenu::RunShop& shop, int items) {
    const auto mask = [](std::uintptr_t a) { return ReadOr<std::uint32_t>(a, 0); };
    const std::uint32_t bits = buttons.trigger | buttons.repeat;
    const bool up = (bits & mask(re5::addr::kMenuMaskUp)) != 0;
    const bool down = (bits & mask(re5::addr::kMenuMaskDown)) != 0;
    const bool left = (bits & mask(re5::addr::kMenuMaskLeft)) != 0;
    const bool right = (bits & mask(re5::addr::kMenuMaskRight)) != 0;
    if (!up && !down && !left && !right) return cursor;
    using intermissionnav::Direction;
    return runshoplayout::Step(runshoplayout::ShelvesOf(shop), items, shop.leave, cursor,
                               left ? Direction::Left : right ? Direction::Right : up ? Direction::Up : Direction::Down);
}

int StepAchievements(const MenuButtons& buttons, int cursor, const nativemenu::Screen& screen, int textSize) {
    const auto mask = [](std::uintptr_t a) { return ReadOr<std::uint32_t>(a, 0); };
    const std::uint32_t bits = buttons.trigger | buttons.repeat;
    const bool up = (bits & mask(re5::addr::kMenuMaskUp)) != 0;
    const bool down = (bits & mask(re5::addr::kMenuMaskDown)) != 0;
    const bool left = (bits & mask(re5::addr::kMenuMaskLeft)) != 0;
    const bool right = (bits & mask(re5::addr::kMenuMaskRight)) != 0;
    if (!up && !down && !left && !right) return cursor;
    using intermissionnav::Direction;
    const auto s = achlayout::Make(intermissionlayout::Make(false, textSize, false, 3, true), false, achlayout::TabOf(screen.items, cursor));
    return achlayout::Step(s, cursor, left ? Direction::Left : right ? Direction::Right : up ? Direction::Up : Direction::Down);
}

int StepDoors(const MenuButtons& buttons, int cursor, const nativemenu::Screen& screen, int textSize) {
    const auto mask = [](std::uintptr_t a) { return ReadOr<std::uint32_t>(a, 0); };
    const std::uint32_t bits = buttons.trigger | buttons.repeat;
    const int dy = (bits & mask(re5::addr::kMenuMaskUp)) != 0 ? -1 : (bits & mask(re5::addr::kMenuMaskDown)) != 0 ? 1 : 0;
    const int dx = dy != 0 ? 0 : (bits & mask(re5::addr::kMenuMaskLeft)) != 0 ? -1 : (bits & mask(re5::addr::kMenuMaskRight)) != 0 ? 1 : 0;
    if (dx == 0 && dy == 0) return cursor;
    std::vector<std::string> keys;
    for (const auto& item : screen.items) keys.push_back(item.key);
    return doorslayout::Step(doorslayout::Make(intermissionlayout::Make(false, textSize, false), keys, false), cursor, dx, dy);
}

int StepMusic(const MenuButtons& buttons, int cursor, int count) {
    const auto mask = [](std::uintptr_t a) { return ReadOr<std::uint32_t>(a, 0); };
    const std::uint32_t bits = buttons.trigger | buttons.repeat;
    const bool up = (bits & mask(re5::addr::kMenuMaskUp)) != 0;
    const bool down = (bits & mask(re5::addr::kMenuMaskDown)) != 0;
    const bool left = (bits & mask(re5::addr::kMenuMaskLeft)) != 0;
    const bool right = (bits & mask(re5::addr::kMenuMaskRight)) != 0;
    if (!up && !down && !left && !right) return cursor;
    using intermissionnav::Direction;
    return musiclayout::Step(cursor, count, left ? Direction::Left : right ? Direction::Right : up ? Direction::Up : Direction::Down);
}

void SetMusicModel(Model* model) { g_musicModel = model; }

bool Showing(ScreenId id) {
    const int want = static_cast<int>(id);
    return g_open.load() && (g_showing[0].load() == want || g_showing[1].load() == want);
}

namespace {
std::atomic<MenuMessageSource> g_messageSource{nullptr};
}

void SetMenuMessageSource(MenuMessageSource source) { g_messageSource = source; }

MenuMessage CurrentMenuMessage() {
    const MenuMessageSource source = g_messageSource.load();
    return source ? source() : MenuMessage{};
}

int MenuLeftRight(const MenuButtons& buttons) {
    const auto mask = [](std::uintptr_t a) { return ReadOr<std::uint32_t>(a, 0); };
    const std::uint32_t bits = buttons.trigger | buttons.repeat;
    if ((bits & mask(re5::addr::kMenuMaskLeft)) != 0) return -1;
    if ((bits & mask(re5::addr::kMenuMaskRight)) != 0) return 1;
    return 0;
}

int StepNameKeys(const MenuButtons& buttons, int cursor, int keys, int count, int columns) {
    const auto mask = [](std::uintptr_t a) { return ReadOr<std::uint32_t>(a, 0); };
    const std::uint32_t bits = buttons.trigger | buttons.repeat;
    const int dy = (bits & mask(re5::addr::kMenuMaskUp)) != 0 ? -1 : (bits & mask(re5::addr::kMenuMaskDown)) != 0 ? 1 : 0;
    const int dx = dy != 0 ? 0 : (bits & mask(re5::addr::kMenuMaskLeft)) != 0 ? -1 : (bits & mask(re5::addr::kMenuMaskRight)) != 0 ? 1 : 0;
    if (dx == 0 && dy == 0) return cursor;
    return boardlayout::StepKeys(cursor, keys, count, columns, dx, dy);
}

bool OpenOwned(Model* owner, ScreenId first, Presentation presentation) {
    if (!owner || !g_enabled.load()) return false;
    std::lock_guard lock(g_mutex);
    if (g_open.load() || g_ownedModel.load()) return false;
    g_modelBeforeOwned = g_model.load();
    g_ownedCursor = -1;
    g_ownedModel = owner;
    g_model = owner;
    for (Host& host : g_hosts) host = Host{};
    g_dual = false;
    g_soloSeat = -1;
    g_hosts[0].stack.assign(1, Level{first});
    g_hosts[0].latch = true;
    Rebuild(0);
    const bool pauseWorld = presentation == Presentation::PauseWorld;
    if (pauseWorld) WriteAppFlags(re5::off::kAppPauseRequest, 0);
    g_pausedByUs = pauseWorld;
    g_open = true;
    RM_LOGI("match ui: opened owned screen %d, world %s", static_cast<int>(first), pauseWorld ? "paused" : "live");
    return true;
}
bool CloseOwned(Model* owner) {
    if (!owner) return false;
    std::lock_guard lock(g_mutex);
    if (g_ownedModel.load() != owner) return false;
    CloseLocked();
    return true;
}
bool IsOwnedBy(const Model* owner) { return owner && g_ownedModel.load() == owner; }
int OwnedCursor(const Model* owner) { return IsOwnedBy(owner) ? g_ownedCursor.load() : -1; }
void RequestRefresh() { g_refreshRequested = true; }

void SetHud(const Hud& hud) {
    std::lock_guard lock(g_mutex);
    g_hud = hud;
}

void SetPlayerPads(int one, int two, int keyboardSeat) {
    std::lock_guard lock(g_mutex);
    // Player 2's own screens need the game's seat-input helpers; without them, one screen in turns.
    g_pads[0] = one;
    g_pads[1] = engine::Caps().seatMenuInput ? two : -2;
    g_keyboardSeat = keyboardSeat == 0 || keyboardSeat == 1 ? keyboardSeat : -1;
}

void SetSplitTextSize(int size) { g_splitTextSize = std::clamp(size, 0, 2); }
int MenuTextSize() { return g_splitTextSize.load(); }

void ObserveMenuInput(int pad, bool keyboard, bool pointerUsed, bool confirm, bool back) {
    const int user = PadIndex(pad);
    std::lock_guard lock(g_hintsMutex);
    auto& state = g_controlHints[user];
    state.UpdateMasks(nativemenu::PadBits(re5::off::kPadDecideMask), nativemenu::PadBits(re5::off::kPadCancelMask));
    if (confirm == back) {
        if (pointerUsed) state.device = menucontrols::Device::Mouse;
        return;
    }
    const unsigned buttons = RawXInputButtonsOf(user) & 0xF3F0u;
    const char* padButton = nullptr;
    switch (buttons) {
        case 0x1000: padButton = "A"; break;
        case 0x2000: padButton = "B"; break;
        case 0x4000: padButton = "X"; break;
        case 0x8000: padButton = "Y"; break;
        case 0x0100: padButton = "LB"; break;
        case 0x0200: padButton = "RB"; break;
        case 0x0010: padButton = "Start"; break;
        case 0x0020: padButton = "View"; break;
        case 0x0040: padButton = "LS"; break;
        case 0x0080: padButton = "RS"; break;
    }
    const char* key = nullptr;
    if (keyboard && GetForegroundWindow() == overlay::WindowHandle()) {
        if (GetAsyncKeyState(VK_RETURN) & 0x8000) key = "Enter";
        else if (GetAsyncKeyState(VK_SPACE) & 0x8000) key = "Space";
        else if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) key = "Esc";
    }
    if (padButton && !key) state.Press(menucontrols::Device::Pad, confirm, padButton);
    else if (key && !buttons) state.Press(menucontrols::Device::Keyboard, confirm, key);
    else if (pointerUsed) state.device = menucontrols::Device::Mouse;
    else state.device = menucontrols::Device::Unknown;
}

void ApplyControlHints(View& view) {
    std::lock_guard lock(g_hintsMutex);
    const auto& hints = g_controlHints[PadIndex(view.pad)];
    view.confirmIsB = hints.padConfirm == "B";
    using menucontrols::Device;
    switch (hints.device) {
        case Device::Pad: view.input = prompts::Input::Pad; break;
        case Device::Keyboard: view.input = prompts::Input::Keyboard; break;
        case Device::Mouse: view.input = prompts::Input::Mouse; break;
        default: {
            // Nothing pressed yet: the pad when one is connected, else the keyboard.
            const int user = view.pad == -2 ? PrimaryPadUser() : view.pad;
            view.input = XInputConnected(user) ? prompts::Input::Pad : prompts::Input::Keyboard;
        }
    }
    if (!hints.keyConfirm.empty()) view.confirmKey = hints.keyConfirm;
    if (!hints.keyBack.empty()) view.backKey = hints.keyBack;
}

void ObserveDevice(int pad, bool keyboard) {
    const int user = PadIndex(pad);
    const unsigned buttons = user < 4 ? RawXInputButtonsOf(user) : 0u;
    bool key = false;
    if (keyboard && GetForegroundWindow() == overlay::WindowHandle()) {
        for (const int vk : {VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_RETURN, VK_SPACE, VK_ESCAPE, VK_BACK, VK_TAB, VK_PRIOR, VK_NEXT,
                             static_cast<int>('Q'), static_cast<int>('E'), static_cast<int>('R'), static_cast<int>('F'),
                             static_cast<int>('W'), static_cast<int>('A'), static_cast<int>('S'), static_cast<int>('D')}) {
            if (GetAsyncKeyState(vk) & 0x8000) {
                key = true;
                break;
            }
        }
    }
    if (!buttons && !key) return;
    std::lock_guard lock(g_hintsMutex);
    auto& state = g_controlHints[user];
    const auto before = state.device;
    if (buttons && !key) state.device = menucontrols::Device::Pad;
    else if (key && !buttons) state.device = menucontrols::Device::Keyboard;
    if (state.device != before) {
        static int logs = 0;
        if (logs++ < 20) RM_LOGI("match ui: the prompts follow the %s now (pad %d)", state.device == menucontrols::Device::Pad ? "pad" : "keyboard", pad);
    }
}

unsigned KeyboardShortcutBits() {
    if (GetForegroundWindow() != overlay::WindowHandle()) return 0;
    unsigned bits = 0;
    if (GetAsyncKeyState('R') & 0x8000) bits |= 0x4000u;
    if (GetAsyncKeyState('F') & 0x8000) bits |= 0x8000u;
    if (GetAsyncKeyState('Q') & 0x8000) bits |= 0x0100u;
    if (GetAsyncKeyState('E') & 0x8000) bits |= 0x0200u;
    if (GetAsyncKeyState('M') & 0x8000) bits |= 0x0020u;  // the View button's key: MUSIC (2026-12-08)
    if (GetAsyncKeyState('Z') & 0x8000) bits |= 0x10000u;  // LT's and RT's: the SHOP's filters (2026-12-12; the title host reads them
    if (GetAsyncKeyState('C') & 0x8000) bits |= 0x20000u;  // there alone)
    return bits;
}

int StepBar(const MenuButtons& buttons, int at, int count) {
    const auto mask = [](std::uintptr_t a) { return ReadOr<std::uint32_t>(a, 0); };
    const std::uint32_t bits = buttons.trigger | buttons.repeat;
    const bool back = (bits & mask(re5::addr::kMenuMaskLeft)) != 0 || (bits & mask(re5::addr::kMenuMaskUp)) != 0;
    const bool forward = (bits & mask(re5::addr::kMenuMaskRight)) != 0 || (bits & mask(re5::addr::kMenuMaskDown)) != 0;
    return lobbylayout::BarStep(at, count, back, forward);
}

std::string MenuControlHint(int pad, bool select, const std::string& backAction) {
    std::lock_guard lock(g_hintsMutex);
    return g_controlHints[PadIndex(pad)].Legend(select, backAction);
}

unsigned DetailButtons(int pad, bool keyboard, bool triggers) {
    if (GetForegroundWindow() != overlay::WindowHandle()) return 0;
    const int user = pad == -2 ? PrimaryPadUser() : pad;
    const unsigned buttons = RawXInputButtonsOf(user);
    const bool padPrev = triggers ? user >= 0 && user <= 3 && RawXInputLeftTriggerOf(user) > 128 : (buttons & 0x0100) != 0;
    const bool padNext = triggers ? user >= 0 && user <= 3 && RawXInputRightTriggerOf(user) > 128 : (buttons & 0x0200) != 0;
    const bool prev = padPrev || (keyboard && (GetAsyncKeyState(VK_PRIOR) & 0x8000));
    const bool next = padNext || (keyboard && (GetAsyncKeyState(VK_NEXT) & 0x8000));
    return (prev ? 1u : 0u) | (next ? 2u : 0u);
}

void SetLabTexts(std::vector<LabText> texts) {
    std::lock_guard lock(g_mutex);
    g_lab = std::move(texts);
}

bool SplitView(int seat, View& out) {
    if (seat < 0 || seat > 1 || !g_open.load()) return false;
    std::lock_guard lock(g_viewMutex);
    if (!g_viewShown[seat]) return false;
    out = g_views[seat];
    return true;
}

bool SharedRouteViews(View& first, View& second, bool& haveFirst, bool& haveSecond) {
    if (!g_open.load()) return false;
    std::lock_guard lock(g_viewMutex);
    if (!SharedRouteLocked()) return false;
    haveFirst = RouteMapView(g_views[0]);
    haveSecond = RouteMapView(g_views[1]);
    first = g_views[0];
    second = g_views[1];
    return true;
}

bool HoldWorldPause(const char* why) {
    const auto app = App();
    if (!app) return false;
    if ((ReadOr<std::uint32_t>(app + re5::off::kAppFlags, 0) & (re5::off::kAppPauseRequest | re5::off::kAppPaused)) != 0) return false;
    WriteAppFlags(re5::off::kAppPauseRequest, 0);
    static int logs = 0;
    if (logs++ < 20) RM_LOGW("match ui: the world's pause was cleared under %s (the game window came back?); paused again", why);
    return true;
}

void SetWorldPause(bool paused) {
    if (paused) WriteAppFlags(re5::off::kAppPauseRequest, 0);
    else WriteAppFlags(0, re5::off::kAppPauseRequest | re5::off::kAppPaused);
    RM_LOGW("match ui: world pause %s", paused ? "requested" : "cleared");
}

}  // namespace rmre5::matchui
