// Native "ROGUE MERCENARIES" entry and mod menu inside RE5's Play menu
// (uIdStartUp01).
//
// Vanilla Play menu: the item count is raised by one (8 to 9; 7 to 8 for a player without the
// Extra Content DLC, whose menu has no eighth row), so the game draws, highlights and navigates one
// more row itself. Choosing it opens the Rogue menu inside the same screen object. This module
// reads the game's input, plays its menu sounds and publishes the focused screen to the same
// renderer used during a run. START RUN hands the frame back to the game's Mercenaries row.
// Back on the Rogue main screen returns to the vanilla list.
//
// Text: every row, the help line and the header are borrowed mes_system
// messages (PS3/Xbox-only texts a PC build never shows). Their pointers are
// redirected to fixed buffers encoded in the game's glyph format while the
// Play menu is open and restored as soon as it closes.

#include "hook_create.h"
#include "native_menu.h"

#include <windows.h>

#include <MinHook.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <tuple>
#include <string>
#include <vector>

#include "autopilot.h"
#include "engine.h"
#include "hooks.h"
#include "intermission_panel.h"
#include "intermission_view.h"
#include "log.h"
#include "memory.h"
#include "menu_mouse.h"
#include "overlay.h"
#include "re5_layout.h"

namespace rmre5::nativemenu {
namespace {

using MoveFn = void(__thiscall*)(std::uintptr_t self);
using MenuInputFn = std::uint32_t(__stdcall*)(int pad, int mode);
using NavigateFn = int(__thiscall*)(std::uintptr_t self, int cursor, int count);
using SoundFn = void(__thiscall*)(std::uintptr_t self);
using BallIndexFn = void(__thiscall*)(std::uintptr_t topMenu, int item);
using RowColorFn = void(__thiscall*)(std::uintptr_t self, std::uint32_t* argb, bool selected, std::uint8_t alpha,
                                     int fade);
using DrawHelpFn = void(__thiscall*)(std::uintptr_t self, int message, int y);
using DrawLabelFn = void(__thiscall*)(void* ecx, int message, int x, int y, const std::uint32_t* argb, float scale);

constexpr int kMercenariesItem = 6;
constexpr std::uint8_t kStateInput = 2;
constexpr std::uint32_t kRMessageCrc = 0x10C460E6;
constexpr std::uint32_t kMsg2Magic = 0x3247534D;  // "MSG2"
constexpr int kMaxRows = 8;                       // the highlight bar exists for rows 0..7
constexpr int kRowChars = 34;
constexpr int kHelpChars = 54;
constexpr int kHeaderY = 100;
constexpr float kHeaderScale = 0.55f;
constexpr char kLabel[] = "ROGUE MERCENARIES";
constexpr char kHelp[] = "Chain Mercenaries stages into one run\nwith perks and rewards in between.";

// The rows the game itself gives the menu: its init (0x00A39560) makes 8 when Extra Content is owned,
// and says so in kMenuExtraContentRow, and 7 otherwise (a friend's PC, 2026-11-08: no row, "the mod
// doesn't load"). Ours is the row after them.
int GameRows(std::uintptr_t menu) { return ReadOr<std::uint8_t>(menu + re5::off::kMenuExtraContentRow, 0) != 0 ? 8 : 7; }
int RogueItem(std::uintptr_t menu) { return GameRows(menu); }
int RogueRowY(std::uintptr_t menu) { return re5::addr::kPlayMenuFirstRowY + RogueItem(menu) * re5::addr::kPlayMenuRowPitch; }
// A ninth row takes the help line's place, which moves down; eight rows leave it where it is.
int HelpLineY(std::uintptr_t menu) {
    return re5::addr::kPlayMenuHelpY + (GameRows(menu) == 8 ? re5::addr::kPlayMenuRowPitch : 0);
}

// Borrowed message ids (mes_system): PS3 / Xbox LIVE texts. Slots 0..7 are
// the rows, 8 the help line, 9 the header.
constexpr int kPool[] = {626, 631, 632, 643, 653, 656, 956, 964, 1005, 1007};
constexpr int kSlotHelp = 8;
constexpr int kSlotHeader = 9;
constexpr int kSlots = static_cast<int>(sizeof(kPool) / sizeof(kPool[0]));
constexpr std::size_t kSlotWords = 2 * 128;  // (glyph, width) pairs per slot

MoveFn g_origMove = nullptr;
MoveFn g_origDraw = nullptr;
DrawHelpFn g_origDrawHelp = nullptr;
DrawLabelFn g_origDrawLabel = nullptr;
std::atomic<bool> g_enabled{false};
std::atomic<bool> g_chosen{false};
std::atomic<DWORD> g_lastMenuFrame{0};  // when the Play menu's last move() began, and again when it ended
// Inside the Play menu's move(): one that builds a screen can take long (the SKINS screen's look at the mods folder), and the
// menu is not gone meanwhile (OnGameTick).
std::atomic<bool> g_inMenuMove{false};
std::atomic<int> g_ticksWithoutMenu{0};  // the game's ticks since the last move() ended
std::atomic<bool> g_atInput{false};  // menu state was "input" after the last move()
std::atomic<Model*> g_model{nullptr};
std::atomic<bool> g_modMenu{false};      // the mod's screens are showing
std::atomic<int> g_visibleScreen{static_cast<int>(ScreenId::Main)};
std::atomic<bool> g_resetRequested{false};
std::atomic<int> g_openOnMenu{-1};       // screen to open by itself at the next Play menu (-1 = none)
std::atomic<int> g_openAbove{-1};        // a card to open above Main or ONLINE CO-OP by itself (OpenAbove; -1 = none)
std::uint64_t g_openedAloneAt = 0;       // GetTickCount64 as one opened (0: none lately); g_menuMutex's
std::atomic<bool> g_devDecideMercenaries{false};  // DecideMercenariesOnPlayMenu
// Play menu inside its draw on this thread. The engine runs menu move() on
// job threads, and the label/help helpers are shared by every menu.
thread_local std::uintptr_t t_drawingMenu = 0;
thread_local std::uint32_t t_lockedRows = 0;  // bit per visible row drawn red
thread_local std::uint32_t t_rowColors[8] = {};  // rarity colour per visible row (0 = default)

// Where each visible row's label was drawn, for the icons the overlay puts next to it.
struct RowDraw {
    std::string icon;
    int stage = -1;
    int x = 0, y = 0;
    int textWidth = 0;  // the label's glyph widths, unscaled
    int glyphs = 0;
    std::uint32_t argb = 0;
    DWORD drawnAt = 0;
};
std::mutex g_rowMutex;
std::array<RowDraw, 8> g_rowDraws{};
std::atomic<int> g_cursorPortrait{-1};
std::atomic<int> g_cursorStage{-1};

// ---- borrowed messages -------------------------------------------------------

// Texts are lent from menu job threads and returned from the game tick.
std::mutex g_textMutex;
std::array<std::array<std::uint16_t, kSlotWords>, kSlots> g_buffers{};
std::array<std::uintptr_t, kSlots> g_slotAddress{};   // message pointer cells
std::array<std::uintptr_t, kSlots> g_slotOriginal{};  // their original values
std::array<std::uint16_t, 0x200> g_width{};           // glyph widths from the loaded messages
bool g_widthsReady = false;
std::atomic<bool> g_textFailed{false};  // the game's font is not Latin (Japanese, Chinese, Russian): no Rogue row
std::atomic<bool> g_applied{false};

struct Messages {
    std::uintptr_t table = 0;
    int count = 0;
    std::string path;
};

// The loaded mes_system of the game's language, or any loaded one. This used to be the Spanish
// table's fixed address: in every other language that slot is empty, and the row silently never
// appeared (2026-11-08, the game in English).
std::uintptr_t SystemMessages(std::uintptr_t sMessage) {
    const auto table = [sMessage](int language) {
        return ReadOr<std::uintptr_t>(sMessage + re5::off::kMessageFirstTable + language * re5::off::kMessageLanguageStride, 0);
    };
    const auto save = ReadOr<std::uintptr_t>(re5::addr::kSaveData, 0);
    const int language =
        save ? ReadOr<std::int32_t>(save + ReadOr<std::int32_t>(save + re5::off::kSaveSlotIndex, 0) * re5::off::kSaveLanguageStride + re5::off::kSaveLanguage, -1)
             : -1;
    if (language >= 0 && language < re5::off::kMessageLanguages && table(language)) return table(language);
    for (int other = 0; other < re5::off::kMessageLanguages; ++other) {
        if (table(other)) return table(other);
    }
    return 0;
}

Messages FindMessages() {
    const auto sMessage = ReadOr<std::uintptr_t>(re5::addr::kSMessageInstance, 0);
    const auto rMessage = sMessage ? SystemMessages(sMessage) : 0;
    if (!rMessage || ReadOr<std::uint32_t>(rMessage + re5::off::kRMessageTypeCrc, 0) != kRMessageCrc) return {};
    const std::string path = ReadCString(rMessage + re5::off::kRMessagePath, 64);
    if (path.rfind("etc\\message\\mes_system", 0) != 0) return {};
    const auto data = ReadOr<std::uintptr_t>(rMessage + re5::off::kRMessageData, 0);
    if (!data || ReadOr<std::uint32_t>(data, 0) != kMsg2Magic) return {};
    return {ReadOr<std::uintptr_t>(rMessage + re5::off::kRMessageTable, 0),
            ReadOr<std::uint16_t>(data + re5::off::kMsg2Count, 0), path};
}

// Glyph code for a character in the game's message encoding (Latin fonts:
// A=0x38, a=0x6C, two codes apart; digits 1-9 at 2, 4, ... 18 and 0 at 0).
bool GlyphFor(char c, std::uint16_t& code) {
    if (c >= 'A' && c <= 'Z') code = static_cast<std::uint16_t>(0x38 + 2 * (c - 'A'));
    else if (c >= 'a' && c <= 'z') code = static_cast<std::uint16_t>(0x6C + 2 * (c - 'a'));
    else if (c >= '0' && c <= '9') code = static_cast<std::uint16_t>(2 * (c - '0'));
    else if (c == ' ') code = 0x1C;
    else if (c == ',') code = 0x24;
    else if (c == '.') code = 0x26;
    else if (c == '-') code = 0x2E;
    else if (c == '(') code = 0x18;
    else if (c == ')') code = 0x1A;
    else if (c == '?') code = 0x16;
    else if (c == ':') code = 0x20;  // research/pause-menu-row.md: "BSAA Coins:", width 35
    else return false;
    return code < g_width.size() && g_width[code] != 0;
}

// Writes `text` into a message buffer: (code, width) pairs, (0, 0x0403) line breaks,
// (0, 0x0401) terminators filling the rest. Unknown characters become spaces.
template <std::size_t Words>
void EncodeInto(std::array<std::uint16_t, Words>& buf, const std::string& text) {
    std::size_t n = 0;
    for (char c : text) {
        if (n + 4 > buf.size()) break;
        if (c == '\n') {
            buf[n++] = 0;
            buf[n++] = 0x0403;
            continue;
        }
        std::uint16_t code = 0x1C;
        if (!GlyphFor(c, code)) code = 0x1C;
        buf[n++] = code;
        buf[n++] = g_width[code];
    }
    for (; n + 1 < buf.size(); n += 2) {
        buf[n] = 0;
        buf[n + 1] = 0x0401;
    }
}

// The game's font has no Naira sign (UTF-8 E2 82 A6, rm::kNairaSign): its texts write N.
std::string NativeText(std::string text) {
    for (std::size_t at = text.find("\xE2\x82\xA6"); at != std::string::npos; at = text.find("\xE2\x82\xA6", at)) text.replace(at, 3, "N");
    return text;
}

void Encode(int slot, const std::string& text) { EncodeInto(g_buffers[static_cast<std::size_t>(slot)], NativeText(text)); }

// Breaks text into at most two lines of about `width` characters.
std::string Wrap(const std::string& text, std::size_t width) {
    std::string out;
    std::string line;
    int lines = 0;
    auto flush = [&] {
        if (lines > 0) out += '\n';
        out += line;
        line.clear();
        ++lines;
    };
    std::size_t i = 0;
    while (i < text.size() && lines < 2) {
        std::size_t end = text.find_first_of(" \n", i);
        if (end == std::string::npos) end = text.size();
        const std::string word = text.substr(i, end - i);
        if (!line.empty() && line.size() + 1 + word.size() > width) flush();
        if (lines >= 2) break;
        if (!line.empty()) line += ' ';
        line += word;
        if (end < text.size() && text[end] == '\n') flush();
        i = end + 1;
    }
    if (!line.empty() && lines < 2) flush();
    return out;
}

bool BuildWidths(const Messages& m) {
    // The game's own Mercenaries label must be Latin capitals in this encoding,
    // otherwise (Japanese, Chinese, Russian fonts) nothing can be encoded.
    const auto mercs = ReadOr<std::uintptr_t>(m.table + 943 * 4, 0);
    std::uint16_t first = 0;
    if (!mercs || !SafeRead(mercs, first) || first < 0x38 || first > 0x6A) {
        RM_LOGW("native menu: message font is not Latin; Rogue Mercenaries entry disabled");
        return false;
    }
    g_width.fill(0);
    for (int id = 0; id < m.count; ++id) {
        const auto text = ReadOr<std::uintptr_t>(m.table + id * 4, 0);
        if (!text) continue;
        for (int i = 0; i < 512; ++i) {
            std::uint16_t glyph[2] = {};
            if (!SafeCopy(glyph, text + i * 4, sizeof(glyph))) break;
            if (glyph[0] == 0 && glyph[1] == 0x0401) break;  // end of message
            // Control codes carry parameters >= 0x100 in the second field.
            if (glyph[0] < g_width.size() && glyph[1] > 0 && glyph[1] < 0x100) g_width[glyph[0]] = glyph[1];
        }
    }
    std::uint16_t code = 0;
    for (const char* p = kLabel; *p; ++p) {
        if (!GlyphFor(*p, code)) {
            RM_LOGW("native menu: no glyph for '%c'; entry disabled", *p);
            return false;
        }
    }
    return true;
}

void EncodeVanillaTexts() {
    Encode(0, kLabel);
    Encode(kSlotHelp, kHelp);
}

bool ApplyTexts() {
    if (g_applied.load()) return true;
    std::lock_guard lock(g_textMutex);
    if (g_applied.load()) return true;
    if (g_textFailed) return false;
    const Messages m = FindMessages();
    if (!m.table || m.count <= kPool[kSlots - 1]) {  // messages not loaded yet; retry next frame
        static int waits = 0;
        if (++waits == 300) RM_LOGW("native menu: the game's text table was not found (%d messages); no Rogue Mercenaries row yet", m.count);
        return false;
    }
    if (!g_widthsReady) {
        if (!BuildWidths(m)) {
            g_textFailed = true;
            return false;
        }
        g_widthsReady = true;
    }
    EncodeVanillaTexts();
    for (int i = 0; i < kSlots; ++i) {
        g_slotAddress[i] = m.table + kPool[i] * 4;
        g_slotOriginal[i] = ReadOr<std::uintptr_t>(g_slotAddress[i], 0);
        SafeStore(g_slotAddress[i], reinterpret_cast<std::uintptr_t>(g_buffers[i].data()));
    }
    g_applied = true;
    RM_LOGI("native menu: texts set (%d messages borrowed of %d, %s)", kSlots, m.count, m.path.c_str());
    return true;
}

void RestoreTexts() {
    std::lock_guard lock(g_textMutex);
    if (!g_applied.load()) return;
    g_applied = false;
    for (int i = 0; i < kSlots; ++i) {
        // Only put the original back if the cell still holds our pointer (the
        // message file may have been reloaded meanwhile).
        if (ReadOr<std::uintptr_t>(g_slotAddress[i], 0) == reinterpret_cast<std::uintptr_t>(g_buffers[i].data())) {
            SafeStore(g_slotAddress[i], g_slotOriginal[i]);
        }
        g_slotAddress[i] = 0;
    }
    RM_LOGI("native menu: texts restored");
}

// ---- the Organize/Buy screen's grid labels ---------------------------------------------

// mes_system 2366 + the panel's character (0 Chris, 1 Sheva; 2368 Jill, 2369 Wesker follow): the
// labels over the screen's two grids (drawn at 0x00A06041).
constexpr int kItemBoxLabels[] = {2366, 2367};
constexpr const char* kItemBoxLabelTexts[] = {"Chris", "Sheva"};
std::array<std::array<std::uint16_t, 64>, 2> g_labelBuffers{};
std::array<std::uintptr_t, 2> g_labelAddress{};
std::array<std::uintptr_t, 2> g_labelOriginal{};

// The message's text in the Latin encoding (letters only), to check what a cell holds.
std::string Letters(std::uintptr_t text) {
    std::string out;
    for (int i = 0; text && i < 32; ++i) {
        std::uint16_t glyph[2] = {};
        if (!SafeCopy(glyph, text + i * 4, sizeof(glyph)) || (glyph[0] == 0 && glyph[1] == 0x0401)) break;
        if (glyph[0] >= 0x38 && glyph[0] <= 0x6A && glyph[0] % 2 == 0) out += static_cast<char>('A' + (glyph[0] - 0x38) / 2);
        else if (glyph[0] >= 0x6C && glyph[0] <= 0x9E && glyph[0] % 2 == 0) out += static_cast<char>('a' + (glyph[0] - 0x6C) / 2);
        else out += '?';
    }
    return out;
}

// ---- game helpers ----------------------------------------------------------------

std::uint32_t MenuInputBits() {
    __try {
        return reinterpret_cast<MenuInputFn>(re5::addr::kFnMenuInput)(-1, -1);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

std::uint32_t PadMask(std::size_t offset) {
    const auto pad = ReadOr<std::uintptr_t>(re5::addr::kPadInstance, 0);
    return pad ? ReadOr<std::uint32_t>(pad + offset, 0) : 0;
}

void PlaySound(std::uintptr_t fn, std::uintptr_t self) { reinterpret_cast<SoundFn>(fn)(self); }

// The tick the game's own lists make when their cursor moves.
void PlayMoveSound(std::uintptr_t self) {
    if (engine::Caps().menuMoveSound) PlaySound(re5::addr::kFnMenuSoundMove, self);
}

void SetBallIndex(std::uintptr_t self, int item) {
    const auto topMenu = ReadOr<std::uintptr_t>(self + re5::off::kMenuTopMenu, 0);
    if (topMenu) reinterpret_cast<BallIndexFn>(re5::addr::kFnMenuSetBallIndex)(topMenu, item);
}

bool Extended(std::uintptr_t menu) {
    return g_applied.load() && ReadOr<std::int32_t>(menu + re5::off::kMenuItemCount, 0) == GameRows(menu) + 1;
}

std::atomic<bool> g_devMercenariesLocked{false};

// START RUN is the game's own decide on its Mercenaries row, which the game refuses on a save that has
// not opened that mode yet (the row reads "???"). The run does not need it: the mod sets up the match
// itself. The row counts as open for that one call; the save is not touched.
void MoveWithMercenariesOpen(std::uintptr_t self) {
    const auto work = ReadOr<std::uintptr_t>(ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0) + re5::off::kGameWork, 0);
    const auto address = work + re5::off::kGameWorkPlayMenuMask;
    const auto mask = work ? ReadOr<std::uint32_t>(address, 0) : 0;
    const std::uint32_t row = 1u << kMercenariesItem;
    const bool closed = work != 0 && (mask & row) == 0;
    if (closed) {
        SafeStore<std::uint32_t>(address, mask | row);
        RM_LOGI("native menu: this save has not opened The Mercenaries; a run does not need it");
    }
    // A click or an asynchronous Rogue selection reaches this call after the stock
    // mouse input has been consumed. Give RE5 one native decide on the selected row.
    const unsigned previousBits = autopilot::InjectMenuBits(autopilot::DecideBits());
    __try {
        g_origMove(self);
    } __finally {
        autopilot::InjectMenuBits(previousBits);
        if (closed) SafeStore<std::uint32_t>(address, mask);
    }
}

// ---- mod menu ------------------------------------------------------------------------

struct Level {
    ScreenId id = ScreenId::Main;
    int cursor = 0;
    int offset = 0;  // first visible item
    std::string selectedKey;
};

// Touched only from the Play menu's move() (one call per frame).
std::mutex g_menuMutex;
std::vector<Level> g_stack;
Screen g_screen;
bool g_dirty = false;
std::mutex g_titleViewMutex;
matchui::View g_titleView;
std::atomic<bool> g_titleViewReady{false};
std::atomic<bool> g_refreshRequested{false};
std::atomic<bool> g_startNativeRequested{false};
bool g_buttonLatch = false;  // decide/cancel acted on; wait for a release
std::uint64_t g_autoGoneAt = 0;  // the Screen::goAt last pressed by itself (each once)
// The mod menu was just left by a press (back, a BACK or CLOSE row): the Play menu is drawn but
// not moved until that press is over, so the game does not take it as its own (a second back,
// out of the Play menu, or a decide that reopened the mod menu).
bool g_holdVanilla = false;
unsigned g_lastTabButtons = 0;  // LB and RB held last frame (the tabs' jump on a press)
// Screen::restPress: the item the cursor is on, since when, and whether the model heard it rest there.
std::string g_restKey;
std::uint64_t g_restSince = 0;
bool g_restTold = false;

void Rebuild() {
    Model* model = g_model.load();
    g_screen = model ? model->Build(g_stack.back().id) : Screen{};
    g_visibleScreen.store(static_cast<int>(g_stack.back().id));
    Level& level = g_stack.back();
    level.cursor = intermissionnav::RestoreCursor(g_screen, level.cursor, level.selectedKey);
    g_dirty = true;
}

void EnterModMenu(std::uintptr_t self, bool sound = true) {
    g_startNativeRequested = false;
    g_stack.assign(1, Level{});
    Rebuild();
    // The menu's own starting row (the leaderboards' notice, 2026-12-02), else the first.
    if (const int at = intermissionnav::FocusIndex(g_screen); at > 0) {
        g_stack.back().cursor = at;
        g_stack.back().selectedKey = g_screen.focus;
    }
    // A screen the menu opens above itself (the leaderboards' first time, 2026-12-03).
    if (g_screen.openAbove >= 0) {
        g_stack.push_back(Level{static_cast<ScreenId>(g_screen.openAbove)});
        Rebuild();
        RM_LOGI("native menu: opened with screen %d above it", static_cast<int>(g_stack.back().id));
    }
    g_modMenu = true;
    SafeStore<std::uint8_t>(self + re5::off::kMenuBlink, 0);
    SetBallIndex(self, std::min(g_stack.back().cursor, kMaxRows - 1));
    if (sound) PlaySound(re5::addr::kFnMenuSoundDecide, self);
    RM_LOGI("native menu: mod menu opened");
}

void EndSplitPick(bool menuClosed);

void LeaveModMenu(std::uintptr_t self, int cursor) {
    overlay::SetTextCapture(false);
    EndSplitPick(true);
    g_stack.clear();
    g_titleViewReady = false;
    g_modMenu = false;
    g_refreshRequested = false;
    g_startNativeRequested = false;
    SafeStore<std::int32_t>(self + re5::off::kMenuItemCount, GameRows(self) + 1);
    SafeStore<std::int32_t>(self + re5::off::kMenuCursor, cursor);
    SafeStore<std::uint8_t>(self + re5::off::kMenuBlink, 0);
    SetBallIndex(self, cursor);
    EncodeVanillaTexts();
    RM_LOGI("native menu: mod menu closed (row %d)", cursor);
}

// Writes the visible window into the screen object and the texts into the
// borrowed messages.
void SyncRows(std::uintptr_t self) {
    Level& level = g_stack.back();
    const int n = static_cast<int>(g_screen.items.size());
    const int visible = std::min(n, kMaxRows);
    if (level.cursor < level.offset) level.offset = level.cursor;
    if (level.cursor >= level.offset + visible) level.offset = level.cursor - visible + 1;
    level.offset = std::clamp(level.offset, 0, std::max(n - visible, 0));
    SafeStore<std::int32_t>(self + re5::off::kMenuItemCount, visible);
    SafeStore<std::int32_t>(self + re5::off::kMenuCursor, level.cursor - level.offset);
    SafeStore<std::uint32_t>(self + re5::off::kMenuEnabledMask, 0xFFFF);
    SafeStore<std::uint8_t>(self + re5::off::kMenuBlink, 0);
    t_lockedRows = 0;
    for (int r = 0; r < kMaxRows; ++r) t_rowColors[r] = 0;
    for (int r = 0; r < visible; ++r) {
        const Item& item = g_screen.items[static_cast<std::size_t>(level.offset + r)];
        if (item.locked) t_lockedRows |= 1u << r;
        t_rowColors[r] = item.color;
    }
    const int portrait = n > 0 ? g_screen.items[static_cast<std::size_t>(level.cursor)].portrait : -1;
    g_cursorPortrait = portrait >= 0 ? portrait : g_screen.portrait;
    const int stage = n > 0 ? g_screen.items[static_cast<std::size_t>(level.cursor)].stage : -1;
    g_cursorStage = stage >= 0 ? stage : g_screen.stage;
    {
        std::lock_guard lock(g_rowMutex);
        for (int r = 0; r < kMaxRows; ++r) {
            const Item* item = r < visible ? &g_screen.items[static_cast<std::size_t>(level.offset + r)] : nullptr;
            g_rowDraws[r].icon = item ? item->icon : std::string();
            g_rowDraws[r].stage = item ? item->stage : -1;
        }
    }
    if (!g_dirty) return;
    g_dirty = false;
    for (int r = 0; r < kMaxRows; ++r) {
        const int index = level.offset + r;
        std::string label = index < n ? g_screen.items[static_cast<std::size_t>(index)].label : std::string();
        if (label.size() > kRowChars) label.resize(kRowChars);
        Encode(r, label);
    }
    std::string help = n > 0 ? g_screen.items[static_cast<std::size_t>(level.cursor)].help : g_screen.empty_help;
    if (n > 0) {
        if (const std::string health = healthbar::RowsText(g_screen.items[static_cast<std::size_t>(level.cursor)].healthRows); !health.empty())
            help += "\n" + health;
    }
    if (n > visible) {
        help += level.offset + visible < n ? "\nMore below." : "";
    }
    Encode(kSlotHelp, Wrap(help, kHelpChars));
    Encode(kSlotHeader, g_screen.header);
}

// ---- the mouse (menu_mouse) ------------------------------------------------------------

// The first line of a slot's text: the sum of its glyph widths and its glyph count.
void SlotMetrics(int slot, int& width, int& glyphs) {
    width = 0;
    glyphs = 0;
    const auto& buf = g_buffers[static_cast<std::size_t>(slot)];
    for (std::size_t i = 0; i + 1 < buf.size() && !(buf[i] == 0 && (buf[i + 1] == 0x0401 || buf[i + 1] == 0x0403)); i += 2) {
        width += buf[i + 1];
        ++glyphs;
    }
}

float HalfWidth(int slot, float scale) {
    int width = 0;
    int glyphs = 0;
    SlotMetrics(slot, width, glyphs);
    return (static_cast<float>(width) * kGlyphUnit + static_cast<float>(glyphs) * kGlyphSpacing) * scale * 0.5f;
}

// A row's hit box (canvas units): its label at the cursor row's scale with some room either side,
// at least kMinRowHalfWidth wide each way, and the row pitch high.
constexpr float kRowHitMargin = 24.0f;
constexpr float kMinRowHalfWidth = 120.0f;
bool PointerOnRow(const menumouse::Input& mouse, int slot, int y) {
    const float half = std::max(HalfWidth(slot, 1.0f) + kRowHitMargin, kMinRowHalfWidth);
    return mouse.Over(640.0f, static_cast<float>(y), half, static_cast<float>(re5::addr::kPlayMenuRowPitch) * 0.5f);
}

// The visible mod-menu row under the pointer (0..visible-1), or -1.
int ModRowUnderPointer(const menumouse::Input& mouse, int visible) {
    for (int r = 0; r < visible; ++r) {
        if (PointerOnRow(mouse, r, re5::addr::kPlayMenuFirstRowY + r * re5::addr::kPlayMenuRowPitch)) return r;
    }
    return -1;
}

// The cursor to `index`, as Navigate's moves are shown: the planet node and the tick.
void MoveCursor(std::uintptr_t self, Level& level, int index) {
    if (index == level.cursor) return;
    level.cursor = index;
    level.selectedKey = g_screen.items[index].key;
    g_dirty = true;
    SetBallIndex(self, std::min(index, kMaxRows - 1));
    PlayMoveSound(self);
}

void LogClick(const char* what, int row) {
    static int logs = 0;
    if (logs < 60) {
        ++logs;
        RM_LOGI("native menu: mouse %s on row %d", what, row);
    }
}

void __fastcall PlayMenuDrawDetour(std::uintptr_t self, void*);

// Leaves the mod menu on a press and draws the Play menu for this frame without its move (the
// press is still visible to it); PlayMenuMoveDetour keeps it so while the press lasts.
bool LeaveByPress(std::uintptr_t self) {
    LeaveModMenu(self, RogueItem(self));
    g_holdVanilla = true;
    PlayMenuDrawDetour(self, nullptr);
    return true;
}

// After a rebuild: the cursor to the item with `key` (empty: it stays).
void FocusKey(std::uintptr_t self, const std::string& key) {
    if (key.empty() || g_stack.empty()) return;
    for (std::size_t i = 0; i < g_screen.items.size(); ++i) {
        if (g_screen.items[i].key == key) {
            MoveCursor(self, g_stack.back(), static_cast<int>(i));
            return;
        }
    }
}

// A screen's own button's decision (Model::Press): as A's would go, the cursor staying where it is. True when the menu
// closed (the frame is drawn).
bool ApplyPress(std::uintptr_t self, const Decision& d) {
    switch (d.outcome) {
        case Outcome::Stay: return false;
        case Outcome::Refresh:
            PlaySound(re5::addr::kFnMenuSoundDecide, self);
            Rebuild();
            FocusKey(self, d.focus);
            return false;
        case Outcome::Push:
            PlaySound(re5::addr::kFnMenuSoundDecide, self);
            g_stack.push_back(Level{d.next});
            Rebuild();
            // Its key kept even when it is the first item: a later rebuild follows it (PERKS' CHOOSE A CHARACTER, gone once one
            // is chosen, gives way to the first empty slot: intermissionnav::RestoreCursor).
            if (const int at = intermissionnav::FocusIndex(g_screen); at >= 0) {
                g_stack.back().cursor = at;
                g_stack.back().selectedKey = g_screen.focus;
            }
            SetBallIndex(self, std::min(g_stack.back().cursor, kMaxRows - 1));
            return false;
        case Outcome::Back:
            PlaySound(re5::addr::kFnMenuSoundCancel, self);
            if (g_stack.size() > 1) {
                g_stack.pop_back();
                Rebuild();
                SetBallIndex(self, std::min(g_stack.back().cursor, kMaxRows - 1));
                return false;
            }
            return LeaveByPress(self);
        case Outcome::BackPast: {
            PlaySound(re5::addr::kFnMenuSoundDecide, self);
            const std::size_t keep = intermissionnav::KeepAfterBackPast(g_stack, d.next);
            if (keep == 0 || keep >= g_stack.size()) return LeaveByPress(self);
            g_stack.resize(keep);
            Rebuild();
            SetBallIndex(self, std::min(g_stack.back().cursor, kMaxRows - 1));
            return false;
        }
        case Outcome::BackTo:
            PlaySound(re5::addr::kFnMenuSoundCancel, self);
            if (intermissionnav::ApplyBackTo(g_stack, d.next)) {
                Rebuild();
                SetBallIndex(self, std::min(g_stack.back().cursor, kMaxRows - 1));
            }
            return false;
        case Outcome::Denied: PlaySound(re5::addr::kFnMenuSoundDeny, self); return false;
        case Outcome::Close:
            PlaySound(re5::addr::kFnMenuSoundCancel, self);
            return LeaveByPress(self);
        default: return false;  // StartRun and the native flow are A's alone
    }
}

// ---- both players' CHARACTERS (split_pick.h) ---------------------------------------------------
// U7, the user's pick in the Smaller Improvements workshop (2026-12-09): "Both players pick at once on the character
// select. Player 1's cursor is orange and player 2's is blue, and each pad moves its own. Skins open on each player's
// half." Player 1 has the menu's own input (their pad, the keyboard and the mouse); player 2 their own XInput pad (with two
// pads, or one beside the keyboard that opened the screen: splitpick::PadTwo), which the game's menu then reads as idle
// (SetMenuMutedPad) so it moves only their cursor. One pad alone, or none: the menu's input moves one player at a time, X
// (R) switches, and a skin worn passes it to the other player. Either player's B on the tiles leaves (the user,
// 2026-12-13: their one pad was taken as player 2's and could not).
splitpick::State g_split;
bool g_splitOn = false;                 // the screen is up: its cursors set, player 2's pad kept from the game's menu
int g_splitPadTwo = -2;                 // player 2's XInput user while the mod menu is open (-1 none, -2 not looked for)
splitpick::PadRepeat g_splitPadRepeat;  // player 2's pad, read as a menu reads it
unsigned g_splitButtons = 0;            // the menu input's X and View held last frame (one act a press)
splitpick::State g_splitShown;          // the cursors as drawn (TitleView); under g_titleViewMutex
int g_splitPadHeld = -1;                // player 2's pad after the screen, kept from the game's menu until it is let go

// A pad with a button or its left stick still down: A, B, X, Y, START, BACK, the D-pad, the stick past half its throw.
bool SplitPadBusy(int user) {
    if (user < 0 || user > 3 || !XInputConnected(user)) return false;
    short x = 0, y = 0;
    const bool stick = RawXInputLeftStickOf(user, &x, &y) && splitpick::StickBits(x, y) != 0;
    return stick || (RawXInputButtonsOf(user) & 0xF03Fu) != 0;
}

void EndSplitPick(bool menuClosed) {
    if (menuClosed) {
        g_splitPadTwo = -2;
        if (g_splitPadHeld >= 0) {
            g_splitPadHeld = -1;
            SetMenuMutedPad(-1);
        }
    }
    if (!g_splitOn) return;
    g_splitOn = false;
    // Player 2's pad still pressed (the B that left, the A that opened another screen, the stick): back in the game's menu
    // it would read as a new press and act again on the screen under this one, so it stays kept until let go
    // (KeepSplitPadHeld), as does a pad still held from the visit before.
    const int pad = g_split.padTwo ? g_splitPadTwo : -1;
    if (!menuClosed && SplitPadBusy(pad)) g_splitPadHeld = pad;
    SetMenuMutedPad(menuClosed ? -1 : g_splitPadHeld);
}

// Every mod menu frame: a pad held past the screen goes back to the game's menu once it is let go.
void KeepSplitPadHeld() {
    if (g_splitPadHeld < 0) return;
    if (g_splitOn && g_split.padTwo) {
        g_splitPadHeld = -1;  // the screen is up again with player 2's own pad: it keeps that one from the game's menu
        return;
    }
    if (SplitPadBusy(g_splitPadHeld)) {
        SetMenuMutedPad(g_splitPadHeld);
        return;
    }
    g_splitPadHeld = -1;
    SetMenuMutedPad(-1);
}

// The keyboard's Enter held now: the press that opened a screen was the keyboard's, as START RUN reads it
// (mod.cpp CaptureStartRunInput: Enter and the keypad's Enter only; a click or a tap is not the keyboard).
bool EnterHeld() { return RawKeyDown(0x1C) || RawKeyDown(0x9C); }

// Player 2's pad: its D-pad, A and B, and its left stick as the D-pad.
unsigned SplitPadBits(int user) {
    short x = 0, y = 0;
    const unsigned stick = RawXInputLeftStickOf(user, &x, &y) ? splitpick::StickBits(x, y) : 0u;
    constexpr unsigned kRead = splitpick::kUp | splitpick::kDown | splitpick::kLeft | splitpick::kRight | splitpick::kA | splitpick::kB;
    return (RawXInputButtonsOf(user) & kRead) | stick;
}

// The menu's own directions this frame (pressed or repeating), as the portrait tiles read them (matchui::StepPortraits).
splitpick::Input MenuDirection() {
    const matchui::MenuButtons b = matchui::PrimaryMenuButtons();
    const std::uint32_t bits = b.trigger | b.repeat;
    const auto has = [&](std::uintptr_t mask) { return (bits & ReadOr<std::uint32_t>(mask, 0)) != 0; };
    if (has(re5::addr::kMenuMaskLeft)) return splitpick::Input::Left;
    if (has(re5::addr::kMenuMaskRight)) return splitpick::Input::Right;
    if (has(re5::addr::kMenuMaskUp)) return splitpick::Input::Up;
    if (has(re5::addr::kMenuMaskDown)) return splitpick::Input::Down;
    return splitpick::Input::None;
}

// A player's PICK or WEAR as the model decided it: their skins open on their card, or close with the skin worn; anything
// else as A's own would go (a character bought, a mod's set-up screen). True when the menu closed.
bool SettleSplit(std::uintptr_t self, int player, const Decision& d) {
    if (d.outcome == Outcome::Refresh && (d.focus == "split:skins" || d.focus == "split:worn")) {
        PlaySound(re5::addr::kFnMenuSoundDecide, self);
        Rebuild();
        if (!g_screen.splitPick) return false;
        const SplitPick::Player& me = g_screen.splitPick->players[static_cast<std::size_t>(player)];
        if (d.focus == "split:skins") {
            splitpick::OpenSkins(g_split, player, me.wearing, static_cast<int>(me.skins.size()));
        } else {
            splitpick::CloseSkins(g_split, player);
            if (!g_split.padTwo) g_split.main = 1 - player;  // one controller: the other player's turn
        }
        return false;
    }
    // Another screen (a mod's set-up): the press that opened it acts there only once released, player 2's too.
    if (d.outcome != Outcome::Stay && d.outcome != Outcome::Refresh && d.outcome != Outcome::Denied) g_buttonLatch = true;
    return ApplyPress(self, d);
}

// The frame's input on both players' CHARACTERS. True when the menu closed (the frame is drawn).
bool SplitPickFrame(std::uintptr_t self) {
    Model* model = g_model.load();
    if (!model || !g_screen.splitPick) return false;
    const auto items = [] { return static_cast<int>(g_screen.items.size()); };
    const int textSize = matchui::MenuTextSize();
    bool connected[4];
    for (int u = 0; u < 4; ++u) connected[u] = XInputConnected(u);
    // X (R) and View (M) from the menu's own input: every pad but player 2's, and the keyboard.
    unsigned raw = matchui::KeyboardShortcutBits() & 0x4020u;
    for (int u = 0; u < 4; ++u) {
        if (!g_splitOn || !g_split.padTwo || u != g_splitPadTwo) raw |= RawXInputButtonsOf(u) & 0x4020u;
    }
    if (!g_splitOn) {
        const SplitPick& pick = *g_screen.splitPick;
        g_split = splitpick::Start(pick.players[0].character, pick.players[1].character, items());
        // Whose pad is whose: the one whose A (B, START) opened the screen, as its PLAYER row says (splitpick::PadTwo).
        // A pad still held from leaving the screen a moment ago is not what opened it again.
        int opener = -1;
        for (int u = 0; u < 4 && opener < 0; ++u) {
            if (connected[u] && u != g_splitPadHeld && (RawXInputButtonsOf(u) & 0x3010u) != 0) opener = u;
        }
        const bool keysOpened = opener < 0 && EnterHeld();
        // One pad: who opened the screen decides it each time (the keyboard beside it, or the pad alone).
        if (g_splitPadTwo < 0 || g_splitPadTwo > 3 || !connected[g_splitPadTwo] || splitpick::ConnectedPads(connected) < 2)
            g_splitPadTwo = splitpick::PadTwo(opener, keysOpened, pick.firstPlayer, PrimaryPadUser(), connected);
        g_split.padTwo = g_splitPadTwo >= 0;
        g_split.main = g_split.padTwo ? 0 : std::clamp(pick.firstPlayer, 0, 1);
        g_split.lead = g_split.main;
        g_splitPadRepeat = {};
        if (g_split.padTwo) g_splitPadRepeat.held = SplitPadBits(g_splitPadTwo);  // a press from the screen before acts not here
        g_splitButtons = raw;
        SetMenuMutedPad(g_split.padTwo ? g_splitPadTwo : g_splitPadHeld);  // a pad held from before stays kept until let go
        g_splitOn = true;
        RM_LOGI("native menu: both players' CHARACTERS: %s (pads %d; opened by %s from PLAYER %d's row)",
                g_split.padTwo ? ("player 2 on XInput user " + std::to_string(g_splitPadTwo)).c_str()
                               : ("one controller, X (R) switches player, on player " + std::to_string(g_split.main + 1)).c_str(),
                splitpick::ConnectedPads(connected),
                opener >= 0 ? ("XInput user " + std::to_string(opener)).c_str() : keysOpened ? "the keyboard's Enter" : "nothing seen",
                pick.firstPlayer + 1);
    } else if (g_split.padTwo && !connected[g_splitPadTwo]) {
        g_split.padTwo = false;  // player 2's pad gone: the menu's input moves one player at a time
        g_split.main = 0;
        SetMenuMutedPad(-1);
        RM_LOGI("native menu: both players' CHARACTERS: player 2's pad is gone; X (R) switches player");
    }
    if (g_split.padTwo) SetMenuMutedPad(g_splitPadTwo);  // kept from the game's menu while the screen is up (every frame)
    const unsigned pressed = raw & ~g_splitButtons;
    g_splitButtons = raw;
    if ((pressed & 0x0020u) && !g_buttonLatch) {
        // The View button (M): MUSIC, as from every Rogue screen.
        const Decision d = model->Press(g_stack.back().id, "VIEW", g_stack.back().cursor);
        if (d.outcome != Outcome::Stay) {
            g_buttonLatch = true;
            if (ApplyPress(self, d)) return true;
            if (!g_screen.splitPick) {
                EndSplitPick(false);
                return false;
            }
        }
    }
    if ((pressed & 0x4000u) && !g_split.padTwo) {
        g_split.main = 1 - g_split.main;
        g_split.lead = g_split.main;
        PlayMoveSound(self);
    }
    // The menu's own input moves player 1 (with one controller, the player it is on): the mouse, then A, B and the D-pad.
    const int me = g_split.padTwo ? 0 : std::clamp(g_split.main, 0, 1);
    const auto mi = static_cast<std::size_t>(me);
    const auto layout = splitpick::Make(intermissionlayout::Make(false, textSize, false), textSize, items());
    const menumouse::Input mouse = menumouse::Take(menumouse::Host::PlayMenu, true);
    const int mySkins = static_cast<int>(g_screen.splitPick->players[mi].skins.size());
    int overTile = -1, overSkin = -1;
    if (mouse.valid) {
        if (g_split.stage[mi] == splitpick::Stage::Skins) overSkin = splitpick::SkinAt(layout, me, mySkins, mouse.x, mouse.y);
        else overTile = splitpick::TileAt(layout, g_stack.back().offset, mouse.x, mouse.y);
    }
    if (mouse.moved && overTile >= 0 && overTile != g_split.tile[mi]) {
        g_split.tile[mi] = overTile;
        g_split.lead = me;
        PlayMoveSound(self);
    }
    if (mouse.moved && overSkin >= 0 && overSkin != g_split.skin[mi]) {
        g_split.skin[mi] = overSkin;
        PlayMoveSound(self);
    }
    const bool click = mouse.leftPresses > 0 && (overTile >= 0 || overSkin >= 0);
    if (click && overTile >= 0) {
        g_split.tile[mi] = overTile;
        g_split.lead = me;
    } else if (click) {
        g_split.skin[mi] = overSkin;
    }
    const std::uint32_t input = MenuInputBits();
    const bool keyDecide = (input & PadMask(re5::off::kPadDecideMask)) != 0;
    const bool keyCancel = (input & PadMask(re5::off::kPadCancelMask)) != 0;
    matchui::ObserveMenuInput(-2, true, click || mouse.rightPresses > 0 || (mouse.moved && (overTile >= 0 || overSkin >= 0)), keyDecide, keyCancel);
    const bool decide = keyDecide || click;
    const bool cancel = keyCancel || mouse.rightPresses > 0;
    if (!decide && !cancel && !mouse.leftHeld && !mouse.rightHeld) g_buttonLatch = false;
    std::array<splitpick::Input, 2> in{};
    if (decide && !g_buttonLatch) {
        g_buttonLatch = true;
        in[mi] = splitpick::Input::Confirm;
    } else if (cancel && !g_buttonLatch) {
        g_buttonLatch = true;
        in[mi] = splitpick::Input::Back;
    } else if ((in[mi] = MenuDirection()) != splitpick::Input::None) {
        menumouse::KeyNavigated();
    }
    // Player 2's own pad (the game's confirm on B swaps A and B for them too).
    if (g_split.padTwo) {
        bool swapped = false;
        {
            std::lock_guard lock(g_titleViewMutex);
            swapped = g_titleView.confirmIsB;
        }
        const double now = static_cast<double>(GetTickCount64()) / 1000.0;
        in[1] = splitpick::FromPad(splitpick::Fire(g_splitPadRepeat, SplitPadBits(g_splitPadTwo), now), swapped);
    }
    for (int p = 0; p < 2; ++p) {
        if (in[static_cast<std::size_t>(p)] == splitpick::Input::None || !g_screen.splitPick) continue;
        const int skins = static_cast<int>(g_screen.splitPick->players[static_cast<std::size_t>(p)].skins.size());
        const splitpick::Step step = splitpick::Apply(g_split, p, in[static_cast<std::size_t>(p)], items(), layout.grid.columns, skins);
        bool closed = false;
        switch (step.act) {
            case splitpick::Act::None: break;
            case splitpick::Act::Moved: PlayMoveSound(self); break;
            case splitpick::Act::CloseSkins: PlaySound(re5::addr::kFnMenuSoundCancel, self); break;
            case splitpick::Act::Leave: {
                // Either player's B: one act (player 2's pad stays kept from the game's menu until that B is up,
                // EndSplitPick).
                g_buttonLatch = true;
                RM_LOGI("native menu: both players' CHARACTERS: player %d's B leaves", p + 1);
                Decision back;
                back.outcome = Outcome::Back;
                closed = ApplyPress(self, back);
                break;
            }
            case splitpick::Act::Pick:
                closed = SettleSplit(self, p, model->Press(ScreenId::Characters, p == 0 ? "P1:PICK" : "P2:PICK", step.index));
                break;
            case splitpick::Act::Wear:
                closed = SettleSplit(self, p, model->Press(ScreenId::Characters, p == 0 ? "P1:WEAR" : "P2:WEAR", step.index));
                break;
        }
        if (closed) return true;
    }
    if (!g_screen.splitPick) {
        EndSplitPick(false);  // another screen now (back to the menu, a mod's set-up, MUSIC)
        return false;
    }
    // The rows of tiles shown follow the player who moved last (MenuView's offset from the level's cursor).
    const int n = items();
    for (std::size_t p = 0; p < 2; ++p) {
        g_split.tile[p] = std::clamp(g_split.tile[p], 0, std::max(0, n - 1));
        const int skins = static_cast<int>(g_screen.splitPick->players[p].skins.size());
        g_split.skin[p] = std::clamp(g_split.skin[p], 0, std::max(0, skins - 1));
    }
    Level& level = g_stack.back();
    const int lead = g_split.tile[static_cast<std::size_t>(std::clamp(g_split.lead, 0, 1))];
    if (n > 0 && lead != level.cursor) {
        level.cursor = lead;
        level.selectedKey = g_screen.items[static_cast<std::size_t>(lead)].key;
    }
    std::lock_guard lock(g_titleViewMutex);
    g_splitShown = g_split;
    return false;
}

// Returns true when the frame was fully handled (including the draw).
bool ModMenuFrame(std::uintptr_t self, bool readInput) {
    if (ReadOr<std::uint8_t>(self + re5::off::kMenuState, 0) != kStateInput) {
        // Something else moved the screen on; fall back to the vanilla list.
        LeaveModMenu(self, RogueItem(self));
        return false;
    }
    if (g_startNativeRequested.exchange(false)) {
        LeaveModMenu(self, kMercenariesItem);
        RM_LOGI("native menu: asynchronous online flow handoff requested");
        MoveWithMercenariesOpen(self);
        return true;
    }
    if (g_refreshRequested.exchange(false) && !g_stack.empty()) Rebuild();
    // A card asked for by itself (OpenAbove): over Main or ONLINE CO-OP only, never over a screen in the middle of something.
    if (int card = g_openAbove.load(); card >= 0 && !g_stack.empty() &&
                                       (g_stack.back().id == ScreenId::Main || g_stack.back().id == ScreenId::OnlineCoop) &&
                                       g_openAbove.compare_exchange_strong(card, -1)) {
        const ScreenId below = g_stack.back().id;
        g_stack.push_back(Level{static_cast<ScreenId>(card)});
        Rebuild();
        if (const int at = intermissionnav::FocusIndex(g_screen); at >= 0) {  // the card's own starting row (HELP: NOT NOW)
            g_stack.back().cursor = at;
            g_stack.back().selectedKey = g_screen.focus;
        }
        SetBallIndex(self, std::min(g_stack.back().cursor, kMaxRows - 1));
        g_buttonLatch = true;  // a button still held acts only once released
        g_openedAloneAt = GetTickCount64();
        RM_LOGI("native menu: screen %d opened above screen %d by itself", card, static_cast<int>(below));
    }
    Level* level = &g_stack.back();
    const int n = static_cast<int>(g_screen.items.size());
    const bool showPanel = g_model.load() && overlay::MenuRendererReady();
    overlay::SetTextCapture(showPanel && g_screen.nameKeys != nullptr);  // the name's keyboard takes the keys typed
    if (showPanel && !overlay::MenuSurfaceReady()) {
        readInput = false;
        g_buttonLatch = true;
    }
    // A card that opened by itself takes no button for its first second (kOpenedAloneMs), then only new presses.
    if (g_openedAloneAt != 0) {
        if (GetTickCount64() - g_openedAloneAt < kOpenedAloneMs) {
            readInput = false;
            g_buttonLatch = true;
        } else {
            g_openedAloneAt = 0;
        }
    }
    KeepSplitPadHeld();  // player 2's pad back to the game's menu once the press that left their screen is over
    // Both players' CHARACTERS (split_pick.h): its own input, both cursors at once.
    if (readInput && showPanel && g_screen.splitPick) {
        if (SplitPickFrame(self)) return true;  // the menu closed
        level = &g_stack.back();
        readInput = false;
    } else if (!g_screen.splitPick) {
        EndSplitPick(false);
    }
    if (readInput) {
        // The mouse: the row under a moving pointer takes the cursor, the wheel steps through the
        // list, a click on a row chooses it and the right button goes back.
        menumouse::Input mouse = menumouse::Take(menumouse::Host::PlayMenu, true);
        int over = -1;
        if (showPanel) {
            std::lock_guard lock(g_titleViewMutex);
            if (g_titleViewReady && mouse.valid) over = matchui::MenuHit(g_titleView, g_screen, mouse.x, mouse.y);
        } else {
            const int row = ModRowUnderPointer(mouse, std::min(n, kMaxRows));
            if (row >= 0) over = level->offset + row;
        }
        // A KEYS row waiting for its key (Screen::keyCapture): the pointer, the wheel, the left button and the tabs' names leave
        // the cursor be (the right button still asks to keep the old key).
        const bool capturing = showPanel && g_screen.keyCapture;
        if (capturing) {
            over = -1;
            mouse.wheelSteps = 0;
            mouse.leftPresses = 0;
        }
        // The SHOP's shelf: a click on a tab or a filter opens it (Model::Press "TAB:<n>", "FILTER:<n>"); the wheel goes a line
        // of squares at a time.
        std::string chipClick;
        if (showPanel && g_screen.shop && mouse.leftPresses > 0) {
            std::lock_guard lock(g_titleViewMutex);
            if (g_titleViewReady && mouse.valid) chipClick = matchui::ShopChipAt(g_titleView, mouse.x, mouse.y);
        }
        // One tab at a time (MOD SETTINGS): a click on a tab's name opens it, on its first row.
        if (showPanel && g_screen.oneTab && mouse.leftPresses > 0) {
            int to = -1;
            {
                std::lock_guard lock(g_titleViewMutex);
                if (g_titleViewReady && mouse.valid) to = intermissionnav::CategoryFirst(g_screen, matchui::TabChipAt(g_titleView, mouse.x, mouse.y));
            }
            if (to >= 0 && g_screen.items[static_cast<std::size_t>(to)].category != g_screen.items[static_cast<std::size_t>(level->cursor)].category)
                MoveCursor(self, *level, to);
        }
        // What up, down and the wheel go through: the cursor's tab alone on such a screen.
        const auto span = intermissionnav::ListSpan(g_screen, level->cursor);
        if (mouse.moved && over >= 0) MoveCursor(self, *level, over);
        if (mouse.wheelSteps != 0 && n > 0) {
            if (showPanel && g_screen.shop) {
                int at = level->cursor;
                const auto s = shoplayout::Make(intermissionlayout::Make(false, matchui::MenuTextSize(), false), matchui::MenuTextSize(), false, *g_screen.shop);
                for (int i = 0; i < std::abs(mouse.wheelSteps); ++i)
                    at = shoplayout::Step(s, at, mouse.wheelSteps > 0 ? intermissionnav::Direction::Up : intermissionnav::Direction::Down);
                if (at != level->cursor) MoveCursor(self, *level, at);
            } else if (showPanel && g_screen.achievements) {
                // ACHIEVEMENTS' tiles: a row of the cursor's tab at a time.
                const auto s = achlayout::Make(intermissionlayout::Make(false, matchui::MenuTextSize(), false, 3, true), false,
                                               achlayout::TabOf(g_screen.items, level->cursor));
                int at = level->cursor;
                for (int i = 0; i < std::abs(mouse.wheelSteps); ++i)
                    at = achlayout::Step(s, at, mouse.wheelSteps > 0 ? intermissionnav::Direction::Up : intermissionnav::Direction::Down);
                if (at != level->cursor) MoveCursor(self, *level, at);
            } else if (!(showPanel && g_screen.doors)) {  // the doors: the D-pad and the pointer alone (BACK and Y have no door)
                MoveCursor(self, *level, std::clamp(level->cursor - mouse.wheelSteps, showPanel ? span.from : 0, (showPanel ? span.to : n) - 1));
            }
        }
        const bool click = mouse.leftPresses > 0 && over >= 0;
        // A click on a value row's arrow steps its value (value_rows.h); anywhere else on the row is its A.
        int clickStep = 0;
        if (click && showPanel) {
            std::lock_guard lock(g_titleViewMutex);
            if (g_titleViewReady) clickStep = matchui::ValueStepAt(g_titleView, mouse.x, mouse.y);
        }
        if (click) {
            MoveCursor(self, *level, over);
            LogClick(clickStep < 0 ? "click left arrow" : clickStep > 0 ? "click right arrow" : "click", level->cursor);
        }
        // LB and RB (Q and E on the keyboard) jump between a screen's tabs (the SHOP's kinds, LEADERBOARDS' boards), as in
        // the screens between arenas (match_ui); nothing on a screen without tabs. X and Y (R and F) choose the item that
        // carries that button (the run's end's EVERY ARENA and LEADERBOARDS, 2026-12-02), as A would.
        bool shortcut = false;
        // The refined LEADERBOARDS' own buttons (Model::Press, 2026-12-03): X or Y when no item carries it, R3, START and
        // LT; on the name's keyboard the keyboard's keys type (Q E R F are not shortcuts there).
        std::string press;
        const bool typing = showPanel && g_screen.nameKeys != nullptr;
        {
            const int padUser = PrimaryPadUser();
            unsigned raw = padUser >= 0 && padUser <= 3 ? (RawXInputButtonsOf(padUser) & 0xC3B0u) : 0u;
            if (padUser >= 0 && padUser <= 3 && RawXInputLeftTriggerOf(padUser) > 128) raw |= 0x10000u;
            // RT, and the keyboard's Z and C for LT and RT: the SHOP shelf's filters (the Shop Rework, 2026-12-12).
            const bool shelf = showPanel && g_screen.shop != nullptr;
            // The shelf's from any pad: split screen's player 2 opens their own SHOP (WHICH PLAYER) with theirs.
            for (int user = 0; shelf && user < 4; ++user) {
                raw |= RawXInputButtonsOf(user) & 0xC300u;
                if (RawXInputLeftTriggerOf(user) > 128) raw |= 0x10000u;
                if (RawXInputRightTriggerOf(user) > 128) raw |= 0x20000u;
            }
            // The boards' Z too: LT, Enhanced Movement's side (2026-12-24); and C, RT, the two-player boards' length (2026-12-24).
            const bool board = showPanel && g_screen.board != nullptr;
            if (board && padUser >= 0 && padUser <= 3 && RawXInputRightTriggerOf(padUser) > 128) raw |= 0x20000u;  // the pad's RT
            if (!typing) raw |= matchui::KeyboardShortcutBits() & (shelf || board ? 0x3C320u : 0xC320u);
            // Capturing: Q, E, R, F and M are keys to pick there, the pad's LB, RB, X and Y wait; what is held then stays held after
            // (no press as the capture ends: M picked would open MUSIC over the card that asks about it).
            const unsigned pressed = capturing ? 0u : raw & ~g_lastTabButtons;
            g_lastTabButtons = raw;
            if (shelf) {
                // The shelf's LB and RB change its tab, LT and RT its filter (the model's: its tabs are not the items').
                if (!g_buttonLatch) {
                    if (pressed & 0x0100u) press = "LB";
                    else if (pressed & 0x0200u) press = "RB";
                    else if (pressed & 0x20000u) press = "RT";
                }
                if (!chipClick.empty() && !g_buttonLatch) press = chipClick;
            } else if ((pressed & 0x0300u) && n > 0) {
                // An item that carries LB or RB (the run's end's WEAR IT, the Wardrobe out of the shop workshop) is chosen by it, as
                // X and Y choose theirs; else the tabs' jump.
                const std::string want = (pressed & 0x0200u) ? "RB" : "LB";
                for (int i = 0; i < n && !g_buttonLatch; ++i) {
                    if (g_screen.items[static_cast<std::size_t>(i)].button != want) continue;
                    MoveCursor(self, *level, i);
                    shortcut = true;
                    break;
                }
                const int to = shortcut ? -1 : intermissionnav::CategoryJump(g_screen, level->cursor, (pressed & 0x0200u) != 0);
                if (to >= 0 && to != level->cursor) MoveCursor(self, *level, to);
            }
            if ((pressed & 0xC000u) && n > 0 && !g_buttonLatch && !shortcut) {
                const std::string want = (pressed & 0x4000u) ? "X" : "Y";
                for (int i = 0; i < n; ++i) {
                    if (g_screen.items[static_cast<std::size_t>(i)].button != want) continue;
                    MoveCursor(self, *level, i);
                    shortcut = true;
                    break;
                }
                if (!shortcut) press = want;
            }
            // The View button (the keyboard's M): MUSIC, from any Rogue screen (the user's Music Menu answers, 2026-12-08).
            if ((pressed & 0x0020u) && !g_buttonLatch && !shortcut) press = "VIEW";
            if (press.empty() && !g_buttonLatch) {
                if (pressed & 0x0080u) press = "R3";
                else if (pressed & 0x0010u) press = "START";
                else if (pressed & 0x10000u) press = "LT";
                else if (board && (pressed & 0x20000u)) press = "RT";
            }
        }
        // A press that rebuilt or left the screen ends this frame's input: what follows (the cursor's moves, A and B) read the
        // screen as it was (its item count, the name's keys) and would act on the new one with them.
        bool screenChanged = false;
        if (Model* model = g_model.load(); model && showPanel) {
            bool changed = false;
            Decision pressedDecision;
            if (typing) {
                // The keys typed on a real keyboard, one Press each ("char:a", "BACKSPACE", "ENTER").
                for (const char c : overlay::TakeTypedText()) {
                    const std::string what = c == 8 ? std::string("BACKSPACE") : c == 13 ? std::string("ENTER") : std::string("char:") + c;
                    const Decision d = model->Press(level->id, what, level->cursor);
                    if (d.outcome == Outcome::Refresh) changed = true;
                    else if (d.outcome != Outcome::Stay) pressedDecision = d;
                }
            }
            if (!press.empty() && (n > 0 || press == "VIEW" || g_screen.shop) && !g_buttonLatch) {
                // A screen that uses the button takes the press (START may also be the game's decide); others keep it.
                const Decision d = model->Press(level->id, press, level->cursor);
                if (d.outcome != Outcome::Stay) {
                    g_buttonLatch = true;
                    pressedDecision = d;
                }
            }
            if (changed && pressedDecision.outcome == Outcome::Stay) {
                Rebuild();
                level = &g_stack.back();
                screenChanged = true;
            }
            if (pressedDecision.outcome != Outcome::Stay) {
                if (ApplyPress(self, pressedDecision)) return true;  // the menu closed
                level = &g_stack.back();
                screenChanged = true;
            }
        }
        const std::uint32_t input = MenuInputBits();
        // Typing on the keyboard: its keys are letters there, not the game's decide or cancel.
        const bool typedNow = typing && overlay::TypedRecently(250);
        const bool keyDecide = !typedNow && (input & PadMask(re5::off::kPadDecideMask)) != 0;
        const bool keyCancel = !typedNow && (input & PadMask(re5::off::kPadCancelMask)) != 0;
        matchui::ObserveMenuInput(-2, true, click || mouse.rightPresses || (mouse.moved && over >= 0), keyDecide, keyCancel);
        bool decide = keyDecide || (click && clickStep == 0) || shortcut;
        const bool cancel = keyCancel || mouse.rightPresses > 0;
        // One action per press, whichever device: the latch opens once nothing is held.
        if (!decide && !cancel && !mouse.leftHeld && !mouse.rightHeld) g_buttonLatch = false;
        if (capturing && !screenChanged) {
            // The key the player presses is the model's: each frame it looks (Model::Press "CAPTURE": the new key taken, or
            // RE5's own asked about first). A chooses nothing; B, Esc or the right button ask to keep the old key.
            Decision d;
            if (Model* model = g_model.load()) {
                const bool fresh = (decide || cancel) && !g_buttonLatch;
                if (fresh) g_buttonLatch = true;
                d = model->Press(level->id, fresh && cancel ? "CANCEL-CAPTURE" : "CAPTURE", level->cursor);
            }
            if (d.outcome != Outcome::Stay) {
                if (ApplyPress(self, d)) return true;  // the menu closed
                level = &g_stack.back();
            }
            screenChanged = true;  // the cursor's moves, steps and choices wait for the key
        }
        // The run's end still playing (2026-12-02): A or a click ends it; the next press goes on (X and Y go on at once).
        // The one the panel draws now: the run's end, the stage's end, a refine's card (A or B) or a stop's reveal.
        const std::uint32_t playing = intermissionnav::PressTarget(g_screen, matchui::PlayingNow(0));
        // RANDOM's reveal goes on by itself once its reel has rested (Screen::goAt): A, once, with nothing held.
        if (!decide && !cancel && !screenChanged && !g_buttonLatch && showPanel && g_screen.goAt != 0 && g_autoGoneAt != g_screen.goAt &&
            GetTickCount64() >= g_screen.goAt && !matchui::AnimationPlaying(0, playing)) {
            g_autoGoneAt = g_screen.goAt;
            decide = true;
            RM_LOGI("native menu: RANDOM's reveal went on by itself");
        }
        const bool cardBack = cancel && playing != 0 && playing == g_screen.refineReveal.id;
        if (screenChanged) {
            // This frame's press went to the screen's own button (above).
        } else if ((decide || cardBack) && !shortcut && !g_buttonLatch && showPanel && matchui::AnimationPlaying(0, playing)) {
            g_buttonLatch = true;
            matchui::EndAnimation(0, playing);
            PlaySound(re5::addr::kFnMenuSoundMove, self);
        } else if (decide && !g_buttonLatch) {
            g_buttonLatch = true;
            // A shortcut on the run's end leaves its cursor on CONTINUE for when the player comes back (A goes on).
            if (shortcut && g_screen.runEnd.id != 0) {
                Level& from = g_stack.back();
                const int chosen = from.cursor;
                from.cursor = 0;
                from.selectedKey = n > 0 ? g_screen.items[0].key : std::string();
                Model* model = g_model.load();
                Decision d = model ? model->Decide(from.id, chosen) : Decision{};
                if (d.outcome == Outcome::Push) {
                    PlaySound(re5::addr::kFnMenuSoundDecide, self);
                    g_stack.push_back(Level{d.next});
                    Rebuild();
                    SetBallIndex(self, 0);
                } else if (d.outcome == Outcome::Refresh) {
                    // RB's "Wear its looks" (the WARDROBE workshop's quick pick): done, the screen again without it.
                    PlaySound(re5::addr::kFnMenuSoundDecide, self);
                    Rebuild();
                    SetBallIndex(self, 0);
                } else if (d.outcome == Outcome::Denied) {
                    PlaySound(re5::addr::kFnMenuSoundDeny, self);
                }
                level = &g_stack.back();
            } else {
                Model* model = g_model.load();
                Decision d;
                d.outcome = model ? Outcome::Stay : Outcome::StartRun;  // no model: behave like the plain row
                if (model && n > 0) d = model->Decide(level->id, level->cursor);
                switch (d.outcome) {
                    case Outcome::Stay: break;
                    case Outcome::Refresh:
                        PlaySound(re5::addr::kFnMenuSoundDecide, self);
                        Rebuild();
                        FocusKey(self, d.focus);
                        break;
                    case Outcome::Push:
                        PlaySound(re5::addr::kFnMenuSoundDecide, self);
                        g_stack.push_back(Level{d.next});
                        Rebuild();
                        // Its own starting item (the character or skin worn now), else the first.
                        // Its key kept even on the first item (as above).
                        if (const int at = intermissionnav::FocusIndex(g_screen); at >= 0) {
                            g_stack.back().cursor = at;
                            g_stack.back().selectedKey = g_screen.focus;
                        }
                        SetBallIndex(self, std::min(g_stack.back().cursor, kMaxRows - 1));
                        break;
                    case Outcome::Back:
                        PlaySound(re5::addr::kFnMenuSoundCancel, self);
                        if (g_stack.size() > 1) {
                            g_stack.pop_back();
                            Rebuild();
                        } else {
                            return LeaveByPress(self);
                        }
                        break;
                    case Outcome::StartRun:
                        // Drive the same Mercenaries decide for pad, keyboard and mouse.
                        LeaveModMenu(self, kMercenariesItem);
                        g_chosen = true;
                        RM_LOGI("native menu: START RUN chosen");
                        MoveWithMercenariesOpen(self);
                        return true;
                    case Outcome::StartNativeMercenaries:
                        // Enter the game's flow without telling the adapter that a Rogue run started.
                        LeaveModMenu(self, kMercenariesItem);
                        RM_LOGI("native menu: native Mercenaries flow chosen");
                        MoveWithMercenariesOpen(self);
                        return true;
                    case Outcome::Denied: PlaySound(re5::addr::kFnMenuSoundDeny, self); break;
                    case Outcome::BackTo:
                        PlaySound(re5::addr::kFnMenuSoundCancel, self);
                        if (intermissionnav::ApplyBackTo(g_stack, d.next)) {
                            Rebuild();
                            SetBallIndex(self, std::min(g_stack.back().cursor, kMaxRows - 1));
                        }
                        break;
                    case Outcome::BackPast: {
                        // A skin picked: back past CHARACTERS to the screen that opened it (the user, 2026-11-30).
                        PlaySound(re5::addr::kFnMenuSoundDecide, self);
                        const std::size_t keep = intermissionnav::KeepAfterBackPast(g_stack, d.next);
                        if (keep == 0 || keep >= g_stack.size()) return LeaveByPress(self);
                        g_stack.resize(keep);
                        Rebuild();
                        SetBallIndex(self, std::min(g_stack.back().cursor, kMaxRows - 1));
                        break;
                    }
                    case Outcome::Close:
                        PlaySound(re5::addr::kFnMenuSoundCancel, self);
                        return LeaveByPress(self);
                }
                level = &g_stack.back();
            }
        } else if (cancel && !g_buttonLatch) {
            g_buttonLatch = true;
            // A screen whose B is its own first (Screen::backPress: the WARDROBE's, from a look back to its slot); Stay: the usual.
            Decision own;
            if (showPanel && g_screen.backPress) {
                if (Model* model = g_model.load()) own = model->Press(level->id, "BACK", level->cursor);
            }
            if (own.outcome == Outcome::Refresh) {
                PlaySound(re5::addr::kFnMenuSoundCancel, self);
                Rebuild();
                FocusKey(self, own.focus);
                level = &g_stack.back();
            } else if (own.outcome != Outcome::Stay) {
                if (ApplyPress(self, own)) return true;  // the menu closed
                level = &g_stack.back();
            } else {
                PlaySound(re5::addr::kFnMenuSoundCancel, self);
                if (g_stack.size() > 1) {
                    g_stack.pop_back();
                    Rebuild();
                    level = &g_stack.back();
                    SetBallIndex(self, std::min(level->cursor, kMaxRows - 1));
                } else {
                    return LeaveByPress(self);
                }
            }
        } else if (const int side = n == 2 && showPanel && g_screen.confirm ? matchui::MenuLeftRight(matchui::PrimaryMenuButtons()) : 0;
                   side != 0) {
            // A confirm card's buttons sit side by side: left and right move between them too.
            if ((side < 0 ? 0 : 1) != level->cursor) MoveCursor(self, *level, side < 0 ? 0 : 1);
        } else if (const int step = n > 0 && showPanel && !g_screen.portraits && level->cursor >= 0 && level->cursor < n &&
                                            g_screen.items[static_cast<std::size_t>(level->cursor)].stepper
                                        ? (clickStep != 0 ? clickStep : matchui::MenuLeftRight(matchui::PrimaryMenuButtons()))
                                        : 0;
                   step != 0) {
            // A row with left and right of its own (RUN LENGTH's ASCENSION): the model changes its value.
            Model* model = g_model.load();
            const Decision d = model ? model->Press(level->id, step < 0 ? "LEFT" : "RIGHT", level->cursor) : Decision{};
            if (d.outcome == Outcome::Refresh) {
                PlaySound(re5::addr::kFnMenuSoundMove, self);
                Rebuild();
                level = &g_stack.back();
            } else if (d.outcome == Outcome::Denied) {
                PlaySound(re5::addr::kFnMenuSoundDeny, self);
            }
        } else if (n > 0 && !(showPanel && g_screen.runEnd.id != 0)) {  // the run's end: no cursor to move (A, Y, X)
            const int before = level->cursor;
            // The portrait tiles go four ways (the user's design, 2026-11-30); the lists the game's way, round the cursor's tab
            // alone on a screen that shows one at a time (MOD SETTINGS).
            const auto tab = showPanel ? intermissionnav::ListSpan(g_screen, before) : intermissionnav::Span{0, n};
            const int after = showPanel && g_screen.shop  ? matchui::StepShop(matchui::PrimaryMenuButtons(), before, *g_screen.shop, matchui::MenuTextSize())
                              : showPanel && g_screen.music ? matchui::StepMusic(matchui::PrimaryMenuButtons(), before, n)
                              : showPanel && g_screen.achievements
                                  ? matchui::StepAchievements(matchui::PrimaryMenuButtons(), before, g_screen, matchui::MenuTextSize())
                              : showPanel && g_screen.portraits
                                  ? matchui::StepPortraits(matchui::PrimaryMenuButtons(), before, n, matchui::MenuTextSize())
                              : showPanel && g_screen.doors ? matchui::StepDoors(matchui::PrimaryMenuButtons(), before, g_screen, matchui::MenuTextSize())
                              : showPanel && g_screen.nameKeys ? (typedNow ? before
                                                   : matchui::StepNameKeys(matchui::PrimaryMenuButtons(), before, g_screen.nameKeys->keys, n,
                                                                           g_screen.nameKeys->columns))
                                       : tab.from + reinterpret_cast<NavigateFn>(re5::addr::kFnMenuNavigate)(self, before - tab.from, tab.to - tab.from);
            if (after != before && after >= 0 && after < n) {
                MoveCursor(self, *level, after);
                menumouse::KeyNavigated();
            }
        }
    }
    // The cursor resting on one item (Screen::restPress, 0.4 s): the model hears it once a visit; its Refresh rebuilds the
    // screen without a sound (the WARDROBE's NEW gone, its open slot following the cursor).
    if (showPanel && g_screen.restPress && !g_stack.empty()) {
        const Level& at = g_stack.back();
        const std::string key = at.cursor >= 0 && at.cursor < static_cast<int>(g_screen.items.size()) ? g_screen.items[static_cast<std::size_t>(at.cursor)].key
                                                                                                         : std::string();
        const std::uint64_t now = GetTickCount64();
        if (key != g_restKey) {
            g_restKey = key;
            g_restSince = now;
            g_restTold = false;
        } else if (!g_restTold && !key.empty() && now - g_restSince >= 400) {
            g_restTold = true;
            if (Model* model = g_model.load(); model && model->Press(at.id, "REST", at.cursor).outcome == Outcome::Refresh) {
                Rebuild();
                level = &g_stack.back();
            }
        }
    } else if (!g_restKey.empty()) {
        g_restKey.clear();  // another screen: the next visit rests anew
        g_restTold = false;
    }
    if (showPanel) {
        auto view = matchui::MenuView(g_screen, level->cursor, level->offset, false, matchui::MenuTextSize());
        view.backAction = g_screen.backWord.empty() ? "Back" : g_screen.backWord;
        view.musicButton = level->id != ScreenId::Music && level->id != ScreenId::Jukebox && level->id != ScreenId::LeaderboardName;
        matchui::ObserveDevice(-2, true);
        matchui::ApplyControlHints(view);  // the prompts as the device in use shows them (2026-11-29)
        std::lock_guard lock(g_titleViewMutex);
        g_titleView = std::move(view);
        g_titleViewReady = true;
    } else {
        g_titleViewReady = false;
        SyncRows(self);
    }
    PlayMenuDrawDetour(self, nullptr);
    return true;
}

// ---- hooks ---------------------------------------------------------------------------

void __fastcall PlayMenuMoveDetour(std::uintptr_t self, void*) {
    if (!g_enabled.load()) {
        g_origMove(self);
        return;
    }
    // This frame's move() is under way, then over: a long one is not the menu gone (OnGameTick).
    struct MoveUnderWay {
        MoveUnderWay() {
            g_inMenuMove = true;
            g_lastMenuFrame = GetTickCount();
        }
        ~MoveUnderWay() {
            g_lastMenuFrame = GetTickCount();
            g_ticksWithoutMenu = 0;
            g_inMenuMove = false;
        }
    } underWay;
    std::lock_guard lock(g_menuMutex);
    if (g_resetRequested.exchange(false) && g_modMenu.load()) LeaveModMenu(self, RogueItem(self));
    if (g_modMenu.load()) {
        if (ModMenuFrame(self, true)) {
            g_atInput = ReadOr<std::uint8_t>(self + re5::off::kMenuState, 0) == kStateInput;
            return;
        }
    }
    if (g_holdVanilla) {
        // The press that left the mod menu, until it is over (keys, pad or mouse buttons).
        const menumouse::Input mouse = menumouse::Take(menumouse::Host::PlayMenu, false);
        const std::uint32_t bits = MenuInputBits() & (PadMask(re5::off::kPadDecideMask) | PadMask(re5::off::kPadCancelMask));
        if (bits != 0 || mouse.leftHeld || mouse.rightHeld) {
            PlayMenuDrawDetour(self, nullptr);
            g_atInput = true;
            return;
        }
        g_holdVanilla = false;
        g_buttonLatch = false;
    }
    if (g_devMercenariesLocked.load()) {
        const auto work = ReadOr<std::uintptr_t>(ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0) + re5::off::kGameWork, 0);
        if (work) {
            SafeStore<std::uint32_t>(work + re5::off::kGameWorkPlayMenuMask,
                                     ReadOr<std::uint32_t>(work + re5::off::kGameWorkPlayMenuMask, 0) & ~(1u << kMercenariesItem));
        }
    }
    std::int32_t count = 0;
    // Add our row to the game's 7 or 8 (one more once extended).
    // Trial/benchmark variants use other counts and keep the vanilla menu.
    const int gameRows = GameRows(self);
    if (SafeRead(self + re5::off::kMenuItemCount, count) && (count == gameRows || count == gameRows + 1)) {
        SafeStore<std::int32_t>(self + re5::off::kMenuItemCount, ApplyTexts() ? gameRows + 1 : gameRows);
    }
    static std::uintptr_t loggedMenu = 0;
    if (loggedMenu != self) {
        loggedMenu = self;
        RM_LOGI("native menu: the Play menu has %d rows of its own (item count %d); ROGUE MERCENARIES is row %d", gameRows, count, RogueItem(self));
    }
    const auto cursor = ReadOr<std::int32_t>(self + re5::off::kMenuCursor, -1);
    static int lastCursor = -2;
    static int cursorLines = 0;
    if (cursor != lastCursor && cursorLines < 64) {
        lastCursor = cursor;
        ++cursorLines;
        RM_LOGI("native menu: cursor on row %d of %d", cursor, ReadOr<std::int32_t>(self + re5::off::kMenuItemCount, 0));
    }
    const auto state = ReadOr<std::uint8_t>(self + re5::off::kMenuState, 0);
    // Back from a finished run: the mod menu opens by itself on the run's results.
    if (state == kStateInput && Extended(self) && g_openOnMenu.load() >= 0) {
        const auto screen = static_cast<ScreenId>(g_openOnMenu.exchange(-1));
        EnterModMenu(self, false);
        if (screen != ScreenId::Main) {
            g_stack.push_back(Level{screen});
            Rebuild();
        }
        g_buttonLatch = true;  // a button still held from the match acts only once released
        ModMenuFrame(self, false);
        g_atInput = true;
        RM_LOGI("native menu: opened on screen %d by itself", static_cast<int>(screen));
        return;
    }
    if (state == kStateInput && g_devDecideMercenaries.exchange(false)) {
        SafeStore<std::int32_t>(self + re5::off::kMenuCursor, kMercenariesItem);
        SetBallIndex(self, kMercenariesItem);
        RM_LOGW("native menu: dev: the game's decide on The Mercenaries (no run)");
        MoveWithMercenariesOpen(self);
        return;
    }
    // The game's own menu mouse has areas for its rows only. The Windows cursor (the one the game's
    // menu mouse follows) over ours moves the cursor there, and a click on it opens the mod menu.
    if (state == kStateInput && Extended(self)) {
        const menumouse::Input mouse = menumouse::Take(menumouse::Host::PlayMenu, false);
        const bool over = mouse.windowsCursor && PointerOnRow(mouse, 0, RogueRowY(self));
        if (over && (mouse.moved || mouse.leftPresses > 0) && cursor != RogueItem(self)) {
            SafeStore<std::int32_t>(self + re5::off::kMenuCursor, RogueItem(self));
            SetBallIndex(self, RogueItem(self));
            PlayMoveSound(self);
        }
        if (over && mouse.leftPresses > 0) {
            matchui::ObserveMenuInput(-2, true, true, false, false);
            LogClick("click", RogueItem(self));
            EnterModMenu(self);
            g_buttonLatch = true;  // this click opened the menu
            ModMenuFrame(self, false);
            g_atInput = true;
            return;
        }
    }
    // move() handles decide before navigation, so the cursor here is the
    // row drawn highlighted last frame.
    if (state == kStateInput && (MenuInputBits() & PadMask(re5::off::kPadDecideMask)) != 0) {
        RM_LOGI("native menu: decide on row %d of %d", cursor, ReadOr<std::int32_t>(self + re5::off::kMenuItemCount, 0));
        if (cursor == RogueItem(self) && Extended(self)) {
            matchui::ObserveMenuInput(-2, true, false, true, false);
            EnterModMenu(self);
            g_buttonLatch = true;  // this press opened the menu
            ModMenuFrame(self, false);
            g_atInput = true;
            return;
        }
    }
    g_origMove(self);
    // A decide moves the state off "input" within this same call.
    g_atInput = ReadOr<std::uint8_t>(self + re5::off::kMenuState, 0) == kStateInput;
}

// A named element of a menu's layout (the selection glow "sel_01".."sel_08"), with the game's own
// lookup (re5::addr::kFnLayoutElement). 0 when there is none or the call faulted.
std::uintptr_t LayoutElement(std::uintptr_t menu, const char* name) {
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kLayoutManager, 0);
    const int layer = ReadOr<std::int32_t>(menu + 0x18, -1);
    if (!engine::Caps().menuRowGlow || !manager || layer < 0 || layer >= 0x5C) return 0;
    __try {
        std::uintptr_t text = 0;
        reinterpret_cast<void(__thiscall*)(std::uintptr_t*, const char*)>(re5::addr::kFnLayoutName)(&text, name);
        return reinterpret_cast<std::uintptr_t(__thiscall*)(std::uintptr_t, std::uintptr_t, int)>(re5::addr::kFnLayoutElement)(manager, text, layer);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// Our row's selection glow. The game's layout has one per row of its own (sel_01..sel_08); with
// Extra Content ours is the ninth and had none (the user, 2026-11-21: "rogue mercenaries doesn't
// have the red underglow in the menu, which is weird because the other menu point do"). While
// it is selected, sel_08 is drawn on it through the game's own row glow with our row's y; once
// it is not (or the mod menu is up, which uses sel_08 for its own eighth row) sel_08 goes back.
std::uintptr_t g_movedGlow = 0;  // sel_08, while it stands on our row
float g_glowHomeY = 0.0f;        // its own row's y

void PutGlowBack() {
    if (!g_movedGlow) return;
    SafeStore<float>(g_movedGlow + re5::addr::kLayoutElementY, g_glowHomeY);
    g_movedGlow = 0;
}

void OurRowGlow(std::uintptr_t menu, bool selected) {
    if (!selected || GameRows(menu) != 8) {  // seven rows: sel_08 is our row's own
        PutGlowBack();
        return;
    }
    const std::uintptr_t glow = LayoutElement(menu, "sel_08");
    if (!glow) return;
    if (g_movedGlow != glow) {
        g_movedGlow = glow;
        g_glowHomeY = ReadOr<float>(glow + re5::addr::kLayoutElementY, 0.0f);
    }
    const int message = ReadOr<std::uint16_t>(re5::addr::kPlayMenuLabelTable + static_cast<std::uintptr_t>(RogueItem(menu)) * 2, 0);
    // Every frame, as the game does for its own rows (its move takes the glow down each frame).
    __try {
        reinterpret_cast<void(__thiscall*)(std::uintptr_t, int, int, bool, int)>(re5::addr::kFnMenuRowGlow)(menu, 8, message, true,
                                                                                                         RogueRowY(menu));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}


void __fastcall PlayMenuDrawDetour(std::uintptr_t self, void*) {
    const bool mod = g_enabled.load() && g_modMenu.load();
    if (mod && g_titleViewReady.load()) return;
    const bool extended = !mod && g_enabled.load() && Extended(self);
    if (extended) {
        // move() refreshes the enabled mask from game work every frame and
        // then calls this draw.
        const auto mask = ReadOr<std::uint32_t>(self + re5::off::kMenuEnabledMask, 0);
        SafeStore<std::uint32_t>(self + re5::off::kMenuEnabledMask, mask | (1u << RogueItem(self)));
    }
    if (mod || extended) t_drawingMenu = self;
    g_origDraw(self);
    if (g_applied.load() && engine::Caps().menuRowGlow) {
        OurRowGlow(self, extended && ReadOr<std::int32_t>(self + re5::off::kMenuCursor, -1) == RogueItem(self));
    }
    t_drawingMenu = 0;
    if (!g_applied.load()) return;
    if (mod) {
        // The game's help was suppressed in DrawHelpDetour; draw the mod's.
        g_origDrawHelp(self, kPool[kSlotHelp], re5::addr::kPlayMenuHelpY);
        std::uint32_t argb = 0;
        reinterpret_cast<RowColorFn>(re5::addr::kFnMenuRowColor)(self, &argb, false, 0xFF, 0);
        g_origDrawLabel(reinterpret_cast<void*>(self), kPool[kSlotHeader], 640, kHeaderY, &argb, kHeaderScale);
    } else if (extended && ReadOr<std::int32_t>(self + re5::off::kMenuCursor, -1) == RogueItem(self)) {
        // Ours: the game draws none for row 8, and for row 7 its Extra Content text (kept out below).
        g_origDrawHelp(self, kPool[kSlotHelp], HelpLineY(self));
    }
}

std::atomic<bool> g_drawProbe{false};

void ProbeDraw(const char* kind, std::uintptr_t self, int message, int x, int y, float scale) {
    static std::mutex mutex;
    static std::set<std::tuple<int, int, int, int>> seen;
    std::lock_guard lock(mutex);
    if (seen.size() >= 160 || !seen.insert({message, x, y, static_cast<int>(scale * 100)}).second) return;
    RM_LOGI("draw probe: %s self=%08X message %d at (%d, %d) scale %.2f", kind, static_cast<unsigned>(self), message, x,
            y, scale);
}

void RecordRowDraw(int row, int x, int y, float scale, std::uint32_t argb) {
    int width = 0;
    int glyphs = 0;
    SlotMetrics(row, width, glyphs);
    std::lock_guard lock(g_rowMutex);
    RowDraw& d = g_rowDraws[static_cast<std::size_t>(row)];
    static std::set<std::tuple<int, int, int>> logged;
    if (!d.icon.empty() && logged.size() < 64 && logged.insert({row, width, static_cast<int>(scale * 1000)}).second) {
        RM_LOGI("native menu: row %d label at (%d, %d) scale %.3f, glyph widths %d", row, x, y, scale, width);
    }
    d.x = x;
    d.y = y;
    d.textWidth = width;
    d.glyphs = glyphs;
    d.argb = argb;
    d.drawnAt = GetTickCount();
}

void __fastcall DrawLabelDetour(void* ecx, void*, int message, int x, int y, const std::uint32_t* argb,
                                float scale) {
    if (g_drawProbe.load() && !t_drawingMenu) ProbeDraw("label", reinterpret_cast<std::uintptr_t>(ecx), message, x, y, scale);
    if (t_drawingMenu) {
        if (g_modMenu.load()) {
            const int row = (y - re5::addr::kPlayMenuFirstRowY) / re5::addr::kPlayMenuRowPitch;
            if (row >= 0 && row < kMaxRows && y == re5::addr::kPlayMenuFirstRowY + row * re5::addr::kPlayMenuRowPitch) {
                message = kPool[row];
                if (t_lockedRows & (1u << row)) {
                    // The game's own "disabled" tint: keep alpha and red.
                    thread_local std::uint32_t red = 0;
                    red = (argb ? *argb : 0xFFFFFFFFu) & 0xFFFF0000u;
                    argb = &red;
                } else if (t_rowColors[row] != 0) {
                    // Rarity colour, with the game's alpha (its highlight fades the others).
                    thread_local std::uint32_t tint = 0;
                    tint = ((argb ? *argb : 0xFFFFFFFFu) & 0xFF000000u) | (t_rowColors[row] & 0x00FFFFFFu);
                    argb = &tint;
                }
                RecordRowDraw(row, x, y, scale, argb ? *argb : 0xFFFFFFFFu);
            }
        } else if (y == RogueRowY(t_drawingMenu)) {
            message = kPool[0];
        }
    }
    g_origDrawLabel(ecx, message, x, y, argb, scale);
}

void __fastcall DrawHelpDetour(std::uintptr_t self, void*, int message, int y) {
    if (g_drawProbe.load() && self != t_drawingMenu) ProbeDraw("help", self, message, 0, y, 1.0f);
    if (self && self == t_drawingMenu) {
        if (g_modMenu.load()) return;  // replaced after the draw
        if (ReadOr<std::int32_t>(self + re5::off::kMenuCursor, -1) == RogueItem(self)) return;  // ours, after the draw
        if (y == re5::addr::kPlayMenuHelpY) y = HelpLineY(self);
    }
    g_origDrawHelp(self, message, y);
}

bool QueueHook(std::uintptr_t address, void* detour, void** original) {
    auto* target = reinterpret_cast<void*>(address);
    MH_STATUS status = CreateHookWaiting(target, detour, original);
    if (status == MH_OK) status = MH_QueueEnableHook(target);
    if (status != MH_OK) {
        RM_LOGE("native menu: hook at 0x%08X failed: %s", static_cast<unsigned>(address), MH_StatusToString(status));
        return false;
    }
    return true;
}

}  // namespace

void SetModel(Model* model) { g_model = model; }

void EnableDrawProbe() { g_drawProbe = true; }


void SetDevSimulation(bool noExtraContent, bool mercenariesLocked) {
    g_devMercenariesLocked = mercenariesLocked;
    if (!noExtraContent) return;
    RM_LOGW("dev: the game is told it owns no Extra Content");
    // What the game sets from Steam at start-up; kept clear so its menus take the path a player
    // without the DLC gets. A test aid: the thread lives as long as the process.
    if (HANDLE t = CreateThread(nullptr, 0, [](LPVOID) -> DWORD {
            for (;;) {
                if (const auto app = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0)) {
                    SafeStore<std::uint8_t>(app + re5::off::kAppOwnsExtraContent, 0);
                    SafeStore<std::uint8_t>(app + re5::off::kAppOwnsExtraContent2, 0);
                }
                if (const auto message = ReadOr<std::uintptr_t>(re5::addr::kSMessageInstance, 0)) {
                    SafeStore<std::int32_t>(message + re5::off::kMessageExtraContent, 0);
                }
                Sleep(20);
            }
        }, nullptr, 0, nullptr)) {
        CloseHandle(t);
    }
}

std::atomic<bool> g_holdTexts{false};
bool TextsReady() { return ApplyTexts(); }
bool TextsFailed() { return g_textFailed.load(); }
void HoldTexts(bool hold) { g_holdTexts = hold; }
void SetSlotText(int slot, const std::string& text) {
    if (slot >= 0 && slot < kSlots) Encode(slot, text);
}
void DrawSlot(std::uintptr_t self, int slot, int x, int y, float scale, std::uint32_t argb) {
    if (slot < 0 || slot >= kSlots || !g_origDrawLabel || !self) return;
    g_origDrawLabel(reinterpret_cast<void*>(self), kPool[slot], x, y, &argb, scale);
}
std::uint32_t InputBits() { return MenuInputBits(); }
std::uint32_t PadBits(std::size_t offset) { return PadMask(offset); }
int Navigate(std::uintptr_t self, int cursor, int count) {
    return reinterpret_cast<NavigateFn>(re5::addr::kFnMenuNavigate)(self, cursor, count);
}
void Sound(SoundKind kind, std::uintptr_t self) {
    if (kind == SoundKind::Move) {
        PlayMoveSound(self);
        return;
    }
    PlaySound(kind == SoundKind::Decide ? re5::addr::kFnMenuSoundDecide
              : kind == SoundKind::Cancel ? re5::addr::kFnMenuSoundCancel : re5::addr::kFnMenuSoundDeny, self);
}
std::string WrapText(const std::string& text, std::size_t width) { return Wrap(text, width); }
float SlotHalfWidth(int slot, float scale) { return slot >= 0 && slot < kSlots ? HalfWidth(slot, scale) : 0.0f; }

std::vector<RowIcon> VisibleRowIcons() {
    std::vector<RowIcon> out;
    if (!g_modMenu.load() || g_titleViewReady.load() || !MenuAtInput()) return out;
    const DWORD now = GetTickCount();
    std::lock_guard lock(g_rowMutex);
    for (const RowDraw& d : g_rowDraws) {
        if ((d.icon.empty() && d.stage < 0) || now - d.drawnAt > 150) continue;
        out.push_back({d.icon, d.stage, d.x, d.y, d.textWidth, d.glyphs, d.argb});
    }
    return out;
}

int CursorPortrait() { return g_modMenu.load() && !g_titleViewReady.load() && MenuAtInput() ? g_cursorPortrait.load() : -1; }
int CursorStage() { return g_modMenu.load() && !g_titleViewReady.load() && MenuAtInput() ? g_cursorStage.load() : -1; }

bool TitleView(matchui::View& view) {
    if (!g_titleViewReady.load() || !g_modMenu.load() || !MenuAtInput()) return false;
    std::lock_guard lock(g_titleViewMutex);
    view = g_titleView;
    if (view.splitPick) view.splitState = g_splitShown;  // both players' CHARACTERS: their cursors
    return true;
}

bool SetItemBoxLabels(const std::string& first, const std::string& second) {
    std::lock_guard lock(g_textMutex);
    const Messages m = FindMessages();
    if (!g_widthsReady || !m.table || m.count <= kItemBoxLabels[1]) return false;
    for (std::size_t i = 0; i < 2; ++i) {
        const auto cell = m.table + static_cast<std::uintptr_t>(kItemBoxLabels[i]) * 4;
        const auto text = ReadOr<std::uintptr_t>(cell, 0);
        if (text == reinterpret_cast<std::uintptr_t>(g_labelBuffers[i].data())) continue;  // already ours
        // Only over the game's own names: another language's table may number them differently.
        if (Letters(text) != kItemBoxLabelTexts[i]) {
            RM_LOGW("native menu: message %d is not \"%s\"; the item box keeps its labels", kItemBoxLabels[i], kItemBoxLabelTexts[i]);
            return false;
        }
        g_labelAddress[i] = cell;
        g_labelOriginal[i] = text;
    }
    EncodeInto(g_labelBuffers[0], first);
    EncodeInto(g_labelBuffers[1], second);
    for (std::size_t i = 0; i < 2; ++i) SafeStore(g_labelAddress[i], reinterpret_cast<std::uintptr_t>(g_labelBuffers[i].data()));
    return true;
}

// Developer: mes_system message `id` shows `text` (empty: the game's again).
std::map<int, std::pair<std::uintptr_t, std::unique_ptr<std::array<std::uint16_t, 64>>>> g_devMessages;
void SetMessageText(int id, const std::string& text) {
    std::lock_guard lock(g_textMutex);
    const Messages m = FindMessages();
    if (!g_widthsReady || !m.table || id < 0 || id >= m.count) {
        RM_LOGW("dev msgset: no message %d", id);
        return;
    }
    const auto cell = m.table + static_cast<std::uintptr_t>(id) * 4;
    auto it = g_devMessages.find(id);
    if (text.empty()) {
        if (it != g_devMessages.end()) {
            SafeStore(cell, it->second.first);
            g_devMessages.erase(it);
        }
        RM_LOGW("dev msgset: message %d is the game's again", id);
        return;
    }
    if (it == g_devMessages.end()) {
        it = g_devMessages.emplace(id, std::make_pair(ReadOr<std::uintptr_t>(cell, 0), std::make_unique<std::array<std::uint16_t, 64>>())).first;
    }
    EncodeInto(*it->second.second, text);
    SafeStore(cell, reinterpret_cast<std::uintptr_t>(it->second.second->data()));
    RM_LOGW("dev msgset: message %d now \"%s\" (was \"%s\")", id, text.c_str(), Letters(it->second.first).c_str());
}

// A game item's name in the item messages (every loaded mes_item; the item record's dword 16, +0x40, names its
// message; dev itemnames): `text` while set, the game's own again with an empty text or RestoreItemNames.
std::map<std::pair<std::uintptr_t, int>, std::pair<std::uintptr_t, std::unique_ptr<std::array<std::uint16_t, 64>>>> g_itemNames;
bool SetItemName(std::uint32_t item, const std::string& text) {
    std::lock_guard lock(g_textMutex);
    const auto records = ReadOr<std::uintptr_t>(re5::addr::kItemTableRoot + ((item >> 8) & 0xFF) * 4, 0);
    const int message = records ? ReadOr<std::int32_t>(records + (item & 0xFF) * 0x48 + 0x40, -1) : -1;
    if (message < 0 || message > 0xFFFF || (!text.empty() && !g_widthsReady)) return false;
    const auto sMessage = ReadOr<std::uintptr_t>(re5::addr::kSMessageInstance, 0);
    int changed = 0;
    for (int language = 0; sMessage && language < re5::off::kMessageLanguages; ++language) {
        for (int file = 0; file < 19; ++file) {
            const auto rMessage = ReadOr<std::uintptr_t>(
                sMessage + re5::off::kMessageFirstTable + (static_cast<std::uintptr_t>(language) * 19 + file) * 0x3A0, 0);
            if (!rMessage || ReadOr<std::uint32_t>(rMessage + re5::off::kRMessageTypeCrc, 0) != kRMessageCrc) continue;
            if (ReadCString(rMessage + re5::off::kRMessagePath, 64).find("mes_item") == std::string::npos) continue;
            const auto data = ReadOr<std::uintptr_t>(rMessage + re5::off::kRMessageData, 0);
            if (!data || ReadOr<std::uint32_t>(data, 0) != kMsg2Magic) continue;
            const auto table = ReadOr<std::uintptr_t>(rMessage + re5::off::kRMessageTable, 0);
            if (!table || message >= ReadOr<std::uint16_t>(data + re5::off::kMsg2Count, 0)) continue;
            const auto cell = table + static_cast<std::uintptr_t>(message) * 4;
            const auto key = std::make_pair(table, message);
            auto it = g_itemNames.find(key);
            if (text.empty()) {
                if (it != g_itemNames.end()) {
                    SafeStore(cell, it->second.first);
                    g_itemNames.erase(it);
                    ++changed;
                }
                continue;
            }
            if (it == g_itemNames.end()) {
                it = g_itemNames.emplace(key, std::make_pair(ReadOr<std::uintptr_t>(cell, 0), std::make_unique<std::array<std::uint16_t, 64>>())).first;
            }
            EncodeInto(*it->second.second, text);
            SafeStore(cell, reinterpret_cast<std::uintptr_t>(it->second.second->data()));
            ++changed;
        }
    }
    return changed > 0;
}

std::string GameItemName(std::uint32_t item) {
    const auto records = ReadOr<std::uintptr_t>(re5::addr::kItemTableRoot + ((item >> 8) & 0xFF) * 4, 0);
    const int message = records && (item & 0xFF) < 0x80 ? ReadOr<std::int32_t>(records + (item & 0xFF) * 0x48 + 0x40, -1) : -1;
    const auto sMessage = ReadOr<std::uintptr_t>(re5::addr::kSMessageInstance, 0);
    if (message < 0 || message > 0xFFFF || !sMessage) return {};
    const auto save = ReadOr<std::uintptr_t>(re5::addr::kSaveData, 0);
    const int own =
        save ? ReadOr<std::int32_t>(save + ReadOr<std::int32_t>(save + re5::off::kSaveSlotIndex, 0) * re5::off::kSaveLanguageStride + re5::off::kSaveLanguage, -1)
             : -1;
    for (int pass = 0; pass <= re5::off::kMessageLanguages; ++pass) {
        const int language = pass == 0 ? own : pass - 1;
        if (language < 0 || language >= re5::off::kMessageLanguages || (pass > 0 && language == own)) continue;
        for (int file = 0; file < 19; ++file) {
            const auto rMessage = ReadOr<std::uintptr_t>(
                sMessage + re5::off::kMessageFirstTable + (static_cast<std::uintptr_t>(language) * 19 + file) * 0x3A0, 0);
            if (!rMessage || ReadOr<std::uint32_t>(rMessage + re5::off::kRMessageTypeCrc, 0) != kRMessageCrc) continue;
            if (ReadCString(rMessage + re5::off::kRMessagePath, 64).find("mes_item") == std::string::npos) continue;
            const auto data = ReadOr<std::uintptr_t>(rMessage + re5::off::kRMessageData, 0);
            if (!data || ReadOr<std::uint32_t>(data, 0) != kMsg2Magic || message >= ReadOr<std::uint16_t>(data + re5::off::kMsg2Count, 0)) continue;
            const auto table = ReadOr<std::uintptr_t>(rMessage + re5::off::kRMessageTable, 0);
            const auto text = table ? ReadOr<std::uintptr_t>(table + static_cast<std::uintptr_t>(message) * 4, 0) : 0;
            if (!text) continue;
            std::string out;
            for (int i = 0; i < 40; ++i) {
                std::uint16_t glyph[2] = {};
                if (!SafeCopy(glyph, text + i * 4, sizeof(glyph)) || (glyph[0] == 0 && glyph[1] == 0x0401)) break;
                const std::uint16_t c = glyph[0];
                // A control code carries its parameter (>= 0x100) in the second field: a line break is a space, the
                // rest are not letters (one after the items' names read as the digit 0: "Egg (Rotten)0", 2026-12-04).
                if (glyph[1] >= 0x100) {
                    if (c == 0 && glyph[1] == 0x0403) out += ' ';
                    continue;
                }
                if (c >= 0x38 && c <= 0x6A && c % 2 == 0) out += static_cast<char>('A' + (c - 0x38) / 2);
                else if (c >= 0x6C && c <= 0x9E && c % 2 == 0) out += static_cast<char>('a' + (c - 0x6C) / 2);
                else if (c <= 18 && c % 2 == 0) out += static_cast<char>('0' + c / 2);
                else if (c == 0x1C) out += ' ';
                else if (c == 0x24) out += ',';
                else if (c == 0x26) out += '.';
                else if (c == 0x2E) out += '-';
                else if (c == 0x18) out += '(';
                else if (c == 0x1A) out += ')';
                else if (c == 0x16) out += '?';
                else out += '\x01';
            }
            // A glyph the mod does not know between two letters (the mixed herbs' "G+R") is a plus; elsewhere left out.
            std::string clean;
            for (std::size_t i = 0; i < out.size(); ++i) {
                if (out[i] != '\x01') {
                    clean += out[i];
                    continue;
                }
                const bool letters = i > 0 && i + 1 < out.size() && std::isalpha(static_cast<unsigned char>(out[i - 1])) &&
                                     std::isalpha(static_cast<unsigned char>(out[i + 1]));
                if (letters) clean += '+';
            }
            while (!clean.empty() && clean.back() == ' ') clean.pop_back();
            if (!clean.empty()) return clean;
        }
    }
    return {};
}

void RestoreItemNames() {
    std::lock_guard lock(g_textMutex);
    for (const auto& [key, entry] : g_itemNames) SafeStore(key.first + static_cast<std::uintptr_t>(key.second) * 4, entry.first);
    g_itemNames.clear();
}

std::uintptr_t LayoutElementOf(std::uintptr_t screen, const char* name) { return LayoutElement(screen, name); }

std::uintptr_t LayoutElementOnLayer(int layer, const char* name) {
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kLayoutManager, 0);
    if (!engine::Caps().menuRowGlow || !manager || layer < 0 || layer >= 0x5C) return 0;
    __try {
        std::uintptr_t text = 0;
        reinterpret_cast<void(__thiscall*)(std::uintptr_t*, const char*)>(re5::addr::kFnLayoutName)(&text, name);
        return reinterpret_cast<std::uintptr_t(__thiscall*)(std::uintptr_t, std::uintptr_t, int)>(re5::addr::kFnLayoutElement)(manager, text, layer);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

void LogMessagesWith(const std::string& text) {
    std::lock_guard lock(g_textMutex);
    const auto sMessage = ReadOr<std::uintptr_t>(re5::addr::kSMessageInstance, 0);
    int hits = 0, files = 0;
    for (int language = 0; sMessage && language < re5::off::kMessageLanguages; ++language) {
        for (int file = 0; file < 19; ++file) {
            const auto rMessage = ReadOr<std::uintptr_t>(
                sMessage + re5::off::kMessageFirstTable + (static_cast<std::uintptr_t>(language) * 19 + file) * 0x3A0, 0);
            if (!rMessage || ReadOr<std::uint32_t>(rMessage + re5::off::kRMessageTypeCrc, 0) != kRMessageCrc) continue;
            const auto data = ReadOr<std::uintptr_t>(rMessage + re5::off::kRMessageData, 0);
            if (!data || ReadOr<std::uint32_t>(data, 0) != kMsg2Magic) continue;
            const auto table = ReadOr<std::uintptr_t>(rMessage + re5::off::kRMessageTable, 0);
            const int count = ReadOr<std::uint16_t>(data + re5::off::kMsg2Count, 0);
            const std::string path = ReadCString(rMessage + re5::off::kRMessagePath, 64);
            ++files;
            for (int id = 0; table && id < count; ++id) {
                const std::string letters = Letters(ReadOr<std::uintptr_t>(table + static_cast<std::uintptr_t>(id) * 4, 0));
                if (letters.find(text) != std::string::npos) {
                    RM_LOGW("dev msgfind: \"%s\" is in message %d of %s (language %d, file %d): %s", text.c_str(), id, path.c_str(), language, file,
                            letters.c_str());
                    ++hits;
                }
            }
        }
    }
    RM_LOGW("dev msgfind: \"%s\": %d messages in %d loaded files", text.c_str(), hits, files);
}

void RestoreItemBoxLabels() {
    std::lock_guard lock(g_textMutex);
    for (std::size_t i = 0; i < 2; ++i) {
        if (g_labelAddress[i] && ReadOr<std::uintptr_t>(g_labelAddress[i], 0) == reinterpret_cast<std::uintptr_t>(g_labelBuffers[i].data())) {
            SafeStore(g_labelAddress[i], g_labelOriginal[i]);
        }
        g_labelAddress[i] = 0;
    }
}

// The pause's page-4 label and help (SetPauseRunLabels).
constexpr int kPauseRunMessages[] = {1842, 1843};
std::array<std::array<std::uint16_t, 96>, 2> g_pauseRunBuffers{};
std::array<std::uintptr_t, 2> g_pauseRunAddress{};
std::array<std::uintptr_t, 2> g_pauseRunOriginal{};

bool SetPauseRunLabels(const std::string& label, const std::string& help) {
    std::lock_guard lock(g_textMutex);
    const Messages m = FindMessages();
    if (!g_widthsReady || !m.table || m.count <= kPauseRunMessages[1]) return false;
    // The pause draws page 4's label from its table's fifth u16 (the help is the next message).
    if (ReadOr<std::uint16_t>(re5::addr::kPauseLabelTable + 4 * 2, 0) != kPauseRunMessages[0]) return false;
    for (std::size_t i = 0; i < 2; ++i) {
        const auto cell = m.table + static_cast<std::uintptr_t>(kPauseRunMessages[i]) * 4;
        const auto text = ReadOr<std::uintptr_t>(cell, 0);
        if (!text) return false;
        if (text == reinterpret_cast<std::uintptr_t>(g_pauseRunBuffers[i].data())) continue;  // already ours
        g_pauseRunAddress[i] = cell;
        g_pauseRunOriginal[i] = text;
    }
    EncodeInto(g_pauseRunBuffers[0], label);
    EncodeInto(g_pauseRunBuffers[1], help);
    for (std::size_t i = 0; i < 2; ++i) SafeStore(g_pauseRunAddress[i], reinterpret_cast<std::uintptr_t>(g_pauseRunBuffers[i].data()));
    return true;
}

void RestorePauseRunLabels() {
    std::lock_guard lock(g_textMutex);
    for (std::size_t i = 0; i < 2; ++i) {
        if (g_pauseRunAddress[i] &&
            ReadOr<std::uintptr_t>(g_pauseRunAddress[i], 0) == reinterpret_cast<std::uintptr_t>(g_pauseRunBuffers[i].data())) {
            SafeStore(g_pauseRunAddress[i], g_pauseRunOriginal[i]);
        }
        g_pauseRunAddress[i] = 0;
    }
}

bool Install() {
    if (!engine::Caps().playMenu) {
        RM_LOGW("native menu: signatures missing; Play menu entry disabled");
        return false;
    }
    // The move hook goes last: without it the other detours never activate.
    if (!QueueHook(re5::addr::kFnMenuDrawHelp, reinterpret_cast<void*>(&DrawHelpDetour),
                   reinterpret_cast<void**>(&g_origDrawHelp)) ||
        !QueueHook(re5::addr::kFnMenuDrawLabel, reinterpret_cast<void*>(&DrawLabelDetour),
                   reinterpret_cast<void**>(&g_origDrawLabel)) ||
        !QueueHook(re5::addr::kFnPlayMenuDraw, reinterpret_cast<void*>(&PlayMenuDrawDetour),
                   reinterpret_cast<void**>(&g_origDraw)) ||
        !QueueHook(re5::addr::kFnPlayMenuMove, reinterpret_cast<void*>(&PlayMenuMoveDetour),
                   reinterpret_cast<void**>(&g_origMove))) {
        return false;
    }
    g_enabled = true;
    RM_LOGI("native menu: hook uIdStartUp01::move at 0x%08X queued", static_cast<unsigned>(re5::addr::kFnPlayMenuMove));
    return true;
}

void OnGameTick() {
    // The menu object stops calling move() when it closes; restore the texts. Gone means the game went on for a while without
    // it: half a second and some of its own ticks since the last move() ended, none under way. A slow move() or a stall of
    // the whole game is not (the user, 2026-12-07: "When I select a character the manu crashes and sends me to the main
    // menu": the SKINS screen's build took over half a second, read as the menu closed, and the mod menu was left).
    constexpr int kTicksMenuGone = 10;
    if (g_inMenuMove.load()) return;
    int ticks = g_ticksWithoutMenu.load();
    if (ticks < kTicksMenuGone && g_ticksWithoutMenu.compare_exchange_strong(ticks, ticks + 1)) ++ticks;  // else a move() just ended
    if (g_applied.load() && !g_holdTexts.load() && ticks >= kTicksMenuGone && GetTickCount() - g_lastMenuFrame.load() > 500) {
        RestoreTexts();
        if (g_modMenu.load()) g_resetRequested = true;
    }
}

bool MenuAtInput() { return g_atInput.load() && GetTickCount() - g_lastMenuFrame.load() < 500; }

bool IsShowing(ScreenId id) {
    return g_modMenu.load() && g_visibleScreen.load() == static_cast<int>(id);
}

void RequestRefresh() { g_refreshRequested.store(true); }
void RequestStartNativeMercenaries() { g_startNativeRequested.store(true); }
void OpenOnPlayMenu(ScreenId screen) { g_openOnMenu = static_cast<int>(screen); }
void CancelOpenOnPlayMenu() { g_openOnMenu = -1; }
bool OpenOnPlayMenuIfFree(ScreenId screen) {
    int none = -1;
    return g_openOnMenu.compare_exchange_strong(none, static_cast<int>(screen));
}
void CancelOpenOnPlayMenuOf(ScreenId screen) {
    int want = static_cast<int>(screen);
    g_openOnMenu.compare_exchange_strong(want, -1);
}
void OpenAbove(ScreenId card) { g_openAbove = static_cast<int>(card); }
void CancelOpenAbove(ScreenId card) {
    int was = static_cast<int>(card);
    g_openAbove.compare_exchange_strong(was, -1);
}
void DecideMercenariesOnPlayMenu() { g_devDecideMercenaries = true; }
bool TakeChosen() { return g_chosen.exchange(false); }
bool Chosen() { return g_chosen.load(); }

}  // namespace rmre5::nativemenu
