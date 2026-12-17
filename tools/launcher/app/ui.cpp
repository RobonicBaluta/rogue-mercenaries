// Rogue Launcher's window (roadmap a-mod-launcher; the user's answers on the "A mod launcher" workshop, 2026-12-17: "A launcher
// with news", their note "wider window, maybe buttons instead of so many lines, make it looks slick"). One borderless window
// in the menus' Kijuju Heat look: the art and one big button on the left, the version's news and the Discord's on the right,
// four tabs (PLAY, VERSIONS, MODS, TOOLS), switches as tiles. Drawn with GDI+; every engine call runs on one worker thread.

#include <windows.h>
#include <windowsx.h>
#include <objidl.h>

#include <algorithm>
// GDI+'s headers use min and max, which NOMINMAX takes away.
namespace Gdiplus {
using std::max;
using std::min;
}  // namespace Gdiplus
#include <gdiplus.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>

#include <algorithm>
#include <cmath>
#include <atomic>
#include <condition_variable>
#include <ctime>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "engine.h"
#include "resource.h"
#include "version.h"

namespace rl {
int RunCli(const std::vector<std::wstring>& args);
}

namespace {

using namespace Gdiplus;
using rl::Engine;
namespace L = rm::launcher;

constexpr UINT WM_RUN = WM_APP + 1;
constexpr UINT_PTR kTimer = 1;
constexpr float kW = 1120, kH = 690, kTop = 54, kFoot = 30, kSide = 380;

// The palette (Kijuju Heat, as the workshop pages and the desk).
const Color kBg(255, 0x14, 0x0c, 0x07), kPanel(255, 0x1c, 0x12, 0x0b), kRow(255, 0x27, 0x19, 0x0f), kCell(255, 0x0f, 0x09, 0x05),
    kRule(230, 106, 68, 48), kPaper(255, 0xfb, 0xee, 0xdd), kDust(255, 0xe9, 0xc1, 0x70), kMuted(255, 0xc9, 0xa7, 0x8a),
    kFaint(255, 0xab, 0x90, 0x79), kGold(255, 0xf0, 0x8a, 0x24), kInk(255, 0x1d, 0x0f, 0x02), kOlive(255, 0xa6, 0xd4, 0x6f),
    kOliveDark(255, 0x3c, 0x4f, 0x25), kRust(255, 0xe2, 0x41, 0x2c), kBlurple(255, 0x58, 0x65, 0xf2);

enum class Tab { Play, Versions, Mods, Tools };

enum Id {
    kNone = -1, kClose = 1, kMin, kTabPlay, kTabVersions, kTabMods, kTabTools, kAccount, kMain, kCancel, kSwUnlocked, kSwPlugin, kSwFan,
    kChannelPublic, kChannelTester, kVersionTile, kNewsItem, kPackInstall, kPackRemove, kPackPage, kToolCheck, kToolBackups, kToolCopies,
    kToolLogs, kToolGame, kToolModsFolder, kBackupRow, kCopyRow, kDialogButton, kFootGame, kNexus, kSignInTester, kNoteItem, kRetry,
};

struct Hot {
    RectF r;
    int id;
    int arg;
};

struct PlanSummary {
    bool known = false, failed = false, nothing = false, fanMaps = false;
    std::uint64_t bytes = 0;
    std::size_t changes = 0;
    std::string error;
};

struct Dialog {
    std::string title, text;
    std::vector<std::pair<std::string, std::function<void()>>> buttons;
};

struct Fonts {
    std::unique_ptr<PrivateFontCollection> pfc;
    std::unique_ptr<FontFamily> display, semi, medium, bold;
    std::map<int, std::unique_ptr<Font>> cache;
};

// --data, --server and --game on the command line (a test's own folder and server; not for players).
std::wstring g_dataArg, g_serverArg, g_gameArg, g_tabArg;

struct App {
    HWND hwnd = nullptr;
    float s = 1.0f;  // DPI scale
    Engine engine{g_dataArg};
    Fonts fonts;
    std::unique_ptr<Bitmap> hero, icon, backdrop;
    std::vector<std::unique_ptr<Bitmap>> icons;  // res/icons.png cut up: each icon's badge, then its drawing
    DWORD lastReload = 0;
    std::atomic<bool> workerDone{false};
    // What the worker last told.
    rl::Catalogue cat;
    rl::Installed inst;
    bool started = false, connected = false;
    bool tried = false, fetching = true;  // the server asked once (connected or not); asked now
    std::string serverUrl, serverName;    // the address that answered last (the engine's Server())
    std::map<std::string, PlanSummary> plans;
    std::vector<int> packStates;
    std::vector<rl::Backup> backups;
    std::vector<rl::ProgressCopy> copies;
    std::wstring game;
    rl::Settings settings;  // the UI's copy; the worker's engine gets it with each job
    std::string accountName;
    // The screen.
    Tab tab = Tab::Play;
    std::string selVersion;
    std::string tool;  // "backups", "copies"
    bool busy = false;
    std::string step, detail;
    double frac = 0;
    std::atomic<bool> cancel{false};
    std::string message;
    bool messageBad = false;
    std::optional<Dialog> dialog;
    std::string nonce;
    int signInPolls = 0;
    std::int64_t playAt = 0;
    bool sawGame = false;
    std::vector<Hot> hots;
    int hover = -1, pressed = -1;
    float scroll = 0;
    int openNote = -1;  // the changelog line shown whole (the others fold at three lines)
    bool tracking = false;
    // The worker.
    std::thread worker;
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<std::function<void()>> jobs;
    bool quitting = false;
};

App* g = nullptr;

// ---- the worker ----------------------------------------------------------------------------------------------------------

void Ui(std::function<void(App&)> fn) {
    auto* p = new std::function<void(App&)>(std::move(fn));
    if (!PostMessageW(g->hwnd, WM_RUN, 0, reinterpret_cast<LPARAM>(p))) delete p;
}

void Post(std::function<void()> job) {
    {
        std::lock_guard<std::mutex> lock(g->mutex);
        g->jobs.push_back(std::move(job));
    }
    g->wake.notify_one();
}

void WorkerLoop() {
    for (;;) {
        std::function<void()> job;
        {
            std::unique_lock<std::mutex> lock(g->mutex);
            g->wake.wait(lock, [] { return g->quitting || !g->jobs.empty(); });
            if (g->quitting) {
                g->workerDone = true;
                return;
            }
            job = std::move(g->jobs.front());
            g->jobs.pop_front();
        }
        try {
            job();
        } catch (const std::exception& e) {
            const std::string why = e.what();
            Ui([why](App& a) {
                a.busy = false;
                a.message = "Something went wrong: " + why;
                a.messageBad = true;
            });
        }
    }
}

rl::Progress Reporter() {
    rl::Progress p;
    p.cancel = &g->cancel;
    auto last = std::make_shared<DWORD>(0);
    p.report = [last](const std::string& step, double f, const std::string& detail) {
        const DWORD now = GetTickCount();
        if (now - *last < 50 && f < 1.0) return;
        *last = now;
        Ui([step, f, detail](App& a) {
            a.step = step;
            a.frac = f;
            a.detail = detail;
        });
    };
    return p;
}

// ---- what the screen shows -----------------------------------------------------------------------------------------------

std::string WantChannel(const App& a) {
    if (a.settings.channel == "tester" && a.cat.isTester) return "tester";
    if (a.settings.channel == "public") return "public";
    return a.inst.channel == "tester" && a.cat.isTester ? "tester" : "public";
}

const std::vector<rl::VersionInfo>& WantList(const App& a) { return WantChannel(a) == "tester" ? a.cat.tester : a.cat.pub; }

L::Switches WantSwitches(const App& a) { return a.settings.swSet ? a.settings.sw : a.inst.sw; }

bool SameSw(const L::Switches& x, const L::Switches& y) { return x.unlocked == y.unlocked && x.plugin == y.plugin && x.fanMaps == y.fanMaps; }

std::string Target(const App& a) {
    if (!a.selVersion.empty() && a.cat.Find(a.selVersion)) return a.selVersion;
    const auto& l = WantList(a);
    return l.empty() ? std::string() : l.front().version;
}

std::string PlanKey(const std::string& v, const L::Switches& sw) {
    return v + "|" + std::to_string(L::KindOf(sw));
}

bool Offline(const App& a) { return a.tried && !a.connected && !a.fetching; }

struct Action {
    enum Kind { None, Play, Install, FindGame, Running, Retry } kind = None;
    std::string label, sub;
    bool calm = false;
};

Action MainAction(const App& a) {
    if (!a.started) return {Action::None, "STARTING", "Asking the server for its lists", true};
    if (!Engine::IsGameDir(a.game)) return {Action::FindGame, "FIND THE GAME", "Pick the Resident Evil 5 folder"};
    if (a.sawGame) return {Action::Running, "PLAYING", "Resident Evil 5 is running", true};
    const std::string target = Target(a);
    const L::Switches sw = WantSwitches(a);
    if (target.empty()) {
        if (a.inst.any) return {Action::Play, "PLAY", a.connected ? "Starts Resident Evil 5 through Steam" : "Offline: plays what is installed", true};
        if (!a.connected)
            return {Action::Retry, a.fetching ? "CONNECTING" : "TRY AGAIN", a.fetching ? "Asking the server for its lists" : "The server did not answer", false};
        return {Action::None, "NOTHING TO INSTALL", "The server lists no version yet", true};
    }
    const auto it = a.plans.find(PlanKey(target, sw));
    const PlanSummary* p = it == a.plans.end() ? nullptr : &it->second;
    if (a.inst.version == target && SameSw(a.inst.sw, sw) && !a.inst.byHand && (!p || !p->known || p->nothing))
        return {Action::Play, "PLAY", "Starts Resident Evil 5 through Steam", true};
    std::string sub = !p || (!p->known && !p->failed) ? "Checking what it needs" : p->failed ? p->error
                      : p->bytes ? "Downloads " + rl::Megabytes(p->bytes) : "Nothing to download";
    if (a.inst.version == target) {
        if (!a.inst.byHand && SameSw(a.inst.sw, sw)) return {Action::Install, "REPAIR", std::to_string(p ? p->changes : 0) + " file(s) differ. " + sub};
        return {Action::Install, a.inst.byHand ? "TAKE OVER " + target : "APPLY", sub};
    }
    if (!a.inst.any) return {Action::Install, "INSTALL " + target, sub};
    if (a.inst.version.empty() || L::IsNewer(target, a.inst.version)) return {Action::Install, "UPDATE TO " + target, sub};
    return {Action::Install, "GO BACK TO " + target, sub};
}

// ---- drawing helpers -----------------------------------------------------------------------------------------------------

std::wstring W(const std::string& s) { return rl::Wide(s); }

std::string Upper(std::string s) {
    for (char& c : s)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
    return s;
}

enum FontKind { kDisplay = 0, kSemi = 1, kMedium = 2, kBold = 3 };

Font* F(App& a, int kind, float px) {
    const int key = kind * 10000 + static_cast<int>(px * a.s * 10);
    auto& f = a.fonts.cache[key];
    if (!f) {
        FontFamily* fam = kind == kDisplay ? a.fonts.display.get() : kind == kSemi ? a.fonts.semi.get() : kind == kMedium ? a.fonts.medium.get() : a.fonts.bold.get();
        if (fam) f = std::make_unique<Font>(fam, px * a.s, fam->IsStyleAvailable(FontStyleRegular) ? FontStyleRegular : FontStyleBold, UnitPixel);
        if (!f || f->GetLastStatus() != Ok) f = std::make_unique<Font>(kind == kDisplay ? L"Impact" : L"Segoe UI", px * a.s * (kind == kDisplay ? 1.0f : 0.92f),
                                                                       kind == kMedium ? FontStyleRegular : FontStyleBold, UnitPixel);
    }
    return f.get();
}

RectF R(App& a, float x, float y, float w, float h) { return RectF(x * a.s, y * a.s, w * a.s, h * a.s); }

Color Alpha(const Color& c, int alpha) { return Color(static_cast<BYTE>(alpha), c.GetR(), c.GetG(), c.GetB()); }

Color Lift(const Color& c, int by) {
    auto f = [by](BYTE v) { return static_cast<BYTE>(std::min(255, v + by)); };
    return Color(c.GetA(), f(c.GetR()), f(c.GetG()), f(c.GetB()));
}

const Color kCard(228, 0x0f, 0x09, 0x05), kLight(255, 255, 245, 236);

void Fill(Graphics& gr, const RectF& r, const Color& c) {
    SolidBrush b(c);
    gr.FillRectangle(&b, r);
}

// The mod's frame, as its menus and its Nexus pages have it: a box with the top-right and bottom-left corners cut off.
void CutPath(GraphicsPath& p, const RectF& r, float c) {
    c = std::max(0.0f, std::min(c, std::min(r.Width, r.Height) / 2));
    const PointF pts[6] = {PointF(r.X, r.Y),
                           PointF(r.X + r.Width - c, r.Y),
                           PointF(r.X + r.Width, r.Y + c),
                           PointF(r.X + r.Width, r.Y + r.Height),
                           PointF(r.X + c, r.Y + r.Height),
                           PointF(r.X, r.Y + r.Height - c)};
    p.AddPolygon(pts, 6);
}

void FillCut(App& a, Graphics& gr, const RectF& r, const Color& c, float cut = 12) {
    GraphicsPath p;
    CutPath(p, r, cut * a.s);
    SolidBrush b(c);
    gr.FillPath(&b, &p);
}

void FrameCut(App& a, Graphics& gr, const RectF& r, const Color& c, float w = 1.5f, float cut = 12) {
    const float in = w * a.s / 2;  // the pen on the path's line: inset by half of it, so the frame stays inside r
    GraphicsPath p;
    CutPath(p, RectF(r.X + in, r.Y + in, r.Width - 2 * in, r.Height - 2 * in), cut * a.s - in * 0.6f);
    Pen pen(c, w * a.s);
    gr.DrawPath(&pen, &p);
}

void Panel(App& a, Graphics& gr, const RectF& r, const Color& fill, const Color& edge, float cut = 12, float w = 1.5f) {
    FillCut(a, gr, r, fill, cut);
    FrameCut(a, gr, r, edge, w, cut);
}

enum Align { kLeft, kCenter, kRight };

// `wrap`: over lines, ending in "…" at a word; `path`: one line, a path's middle left out ("D:\…\Resident Evil 5").
void Text(App& a, Graphics& gr, const std::string& s, Font* font, const Color& c, const RectF& r, Align h = kLeft, bool middle = false,
          bool wrap = false, bool path = false) {
    StringFormat fmt;
    fmt.SetAlignment(h == kLeft ? StringAlignmentNear : h == kCenter ? StringAlignmentCenter : StringAlignmentFar);
    fmt.SetLineAlignment(middle ? StringAlignmentCenter : StringAlignmentNear);
    fmt.SetTrimming(path ? StringTrimmingEllipsisPath : wrap ? StringTrimmingEllipsisWord : StringTrimmingEllipsisCharacter);
    fmt.SetFormatFlags(wrap ? StringFormatFlagsLineLimit : StringFormatFlagsNoWrap);
    SolidBrush b(c);
    const std::wstring w = W(s);
    gr.DrawString(w.c_str(), static_cast<INT>(w.size()), font, r, &fmt, &b);
    (void)a;
}

float TextHeight(Graphics& gr, const std::string& s, Font* font, float width) {
    StringFormat fmt;
    RectF out;
    const std::wstring w = W(s);
    gr.MeasureString(w.c_str(), static_cast<INT>(w.size()), font, RectF(0, 0, width, 100000), &fmt, &out);
    return out.Height;
}

float TextWidth(Graphics& gr, const std::string& s, Font* font) {
    StringFormat fmt(StringFormat::GenericTypographic());
    fmt.SetFormatFlags(StringFormatFlagsMeasureTrailingSpaces);
    RectF out;
    const std::wstring w = W(s);
    gr.MeasureString(w.c_str(), static_cast<INT>(w.size()), font, PointF(0, 0), &fmt, &out);
    return out.Width;
}

// Capitals spaced out, as the mod's kickers and labels ("THE ARSENAL"). GDI+ has no letter spacing: one character at a
// time. Returns the width in the window's units; `draw` false only measures. For the launcher's own words (a Discord name
// goes through Text: one character at a time would split an emoji).
float Spaced(App& a, Graphics& gr, const std::string& s, Font* f, const Color& c, float x, float y, float spacing, bool draw = true) {
    const std::wstring w = W(s);
    StringFormat fmt(StringFormat::GenericTypographic());
    fmt.SetFormatFlags(StringFormatFlagsMeasureTrailingSpaces | StringFormatFlagsNoWrap);
    SolidBrush b(c);
    float cx = x * a.s;
    for (std::size_t i = 0; i < w.size(); ++i) {
        RectF box;
        gr.MeasureString(&w[i], 1, f, PointF(0, 0), &fmt, &box);
        if (draw) gr.DrawString(&w[i], 1, f, PointF(cx, y * a.s), &fmt, &b);
        cx += box.Width + (i + 1 < w.size() ? spacing * a.s : 0);
    }
    return cx / a.s - x;
}

// Spaced capitals in a box: across as `h` says, down in the middle.
void SpacedIn(App& a, Graphics& gr, const std::string& s, Font* f, const Color& c, const RectF& box, Align h, float spacing) {
    const float w = Spaced(a, gr, s, f, c, 0, 0, spacing, false);
    const float bx = box.X / a.s, bw = box.Width / a.s;
    const float x = h == kLeft ? bx : h == kCenter ? bx + (bw - w) / 2 : bx + bw - w;
    const float lh = f->GetHeight(&gr) / a.s;
    Spaced(a, gr, s, f, c, x, box.Y / a.s + (box.Height / a.s - lh) / 2 + lh * 0.04f, spacing);
}

// The pages' kicker: a small line of spaced gold capitals above a headline.
float Kicker(App& a, Graphics& gr, const std::string& s, float x, float y, const Color& c = kGold, float px = 13) {
    return Spaced(a, gr, s, F(a, kBold, px), c, x, y, px * 0.24f);
}

// A two-tone headline, as on the mod's pages: the first words in paper, the last in gold. `h` > 0: down in the middle of it.
void TwoTone(App& a, Graphics& gr, const std::string& one, const std::string& two, float px, float x, float y, const Color& c1 = kPaper,
             const Color& c2 = kGold, float h = 0) {
    Font* f = F(a, kDisplay, px);
    const float w1 = TextWidth(gr, one, f) / a.s;
    const float bh = h > 0 ? h : px * 1.6f;
    Text(a, gr, one, f, c1, R(a, x, y, w1 + px, bh), kLeft, h > 0);
    Text(a, gr, two, f, c2, R(a, x + w1, y, kW, bh), kLeft, h > 0);
}

// The menus' icons (res/icons.png, from scripts/make_icons.py --launcher), in the same order as its LAUNCHER_ICONS.
enum IconId {
    kIHeal, kIClock, kITrophy, kIRadio, kICrosshair, kISupplies, kIKey, kIChain, kIFlag, kIShades, kISkull, kIHandgun, kIRifle, kIShotgun,
    kIMagnum, kISmg, kILauncher, kIBox, kIStar, kIPerson, kIBadge, kIBolt, kIShield, kIMedal,
};

// An icon tinted: `badge` the menus' hexagon with the drawing cut out, else the drawing alone.
void Icon(App& a, Graphics& gr, int id, const RectF& r, const Color& c, bool badge = false) {
    const std::size_t at = static_cast<std::size_t>(id) * 2 + (badge ? 0 : 1);
    if (id < 0 || at >= a.icons.size() || !a.icons[at]) return;
    ColorMatrix m = {{{c.GetR() / 255.0f, 0, 0, 0, 0},
                      {0, c.GetG() / 255.0f, 0, 0, 0},
                      {0, 0, c.GetB() / 255.0f, 0, 0},
                      {0, 0, 0, c.GetA() / 255.0f, 0},
                      {0, 0, 0, 0, 1}}};
    ImageAttributes attr;
    attr.SetColorMatrix(&m);
    attr.SetWrapMode(WrapModeTileFlipXY);
    Bitmap* b = a.icons[at].get();
    gr.DrawImage(b, r, 0, 0, static_cast<REAL>(b->GetWidth()), static_cast<REAL>(b->GetHeight()), UnitPixel, &attr);
}

int GunIcon(const std::string& kind) {
    if (kind == "magnum") return kIMagnum;
    if (kind == "shotgun") return kIShotgun;
    if (kind == "smg") return kISmg;
    if (kind == "rifle") return kIRifle;
    if (kind == "launcher") return kILauncher;
    return kIHandgun;
}

void AddHot(App& a, const RectF& r, int id, int arg = 0) { a.hots.push_back({r, id, arg}); }

bool Hovered(const App& a, int id, int arg = 0) {
    return a.hover >= 0 && a.hover < static_cast<int>(a.hots.size()) && a.hots[a.hover].id == id && a.hots[a.hover].arg == arg;
}

// A button in the mod's frame, its label in spaced capitals. `enabled` false: dim and not clickable.
void Button(App& a, Graphics& gr, const RectF& r, const std::string& label, int id, int arg, const Color& fill, const Color& ink, bool enabled = true,
            float px = 15) {
    const bool hov = enabled && Hovered(a, id, arg);
    FillCut(a, gr, r, enabled ? (hov ? Lift(fill, 22) : fill) : Alpha(fill, 80), 8);
    SpacedIn(a, gr, label, F(a, kBold, px), enabled ? ink : Alpha(ink, 140), r, kCenter, 1.3f);
    if (enabled) AddHot(a, r, id, arg);
}

void GhostButton(App& a, Graphics& gr, const RectF& r, const std::string& label, int id, int arg = 0, bool enabled = true, float px = 14) {
    const bool hov = enabled && Hovered(a, id, arg);
    Panel(a, gr, r, hov ? kRow : kCell, hov ? kGold : enabled ? kRule : Alpha(kRule, 110), 8);
    SpacedIn(a, gr, label, F(a, kBold, px), enabled ? (hov ? kGold : kPaper) : kFaint, r, kCenter, 1.3f);
    if (enabled) AddHot(a, r, id, arg);
}

// A link in spaced gold capitals, inside a line (CHANGE). Returns its width.
float Link(App& a, Graphics& gr, float x, float y, float h, const std::string& label, int id, int arg = 0, Align align = kLeft) {
    Font* f = F(a, kBold, 13);
    const float w = Spaced(a, gr, label, f, kGold, 0, 0, 1.5f, false) + 16;
    const RectF r = R(a, align == kRight ? x - w : x, y, w, h);
    const bool hov = Hovered(a, id, arg);
    Panel(a, gr, r, hov ? kGold : Alpha(kGold, 26), hov ? kGold : Alpha(kGold, 150), 6, 1.0f);
    SpacedIn(a, gr, label, f, hov ? kInk : kGold, r, kCenter, 1.5f);
    AddHot(a, r, id, arg);
    return w;
}

// A small label (NEWEST, INSTALLED, TESTER BUILD), an icon before it if `icon` >= 0. Returns its width.
float Chip(App& a, Graphics& gr, float x, float y, const std::string& text, const Color& fill, const Color& ink, int icon = -1) {
    Font* f = F(a, kBold, 11.5f);
    const float tw = Spaced(a, gr, text, f, ink, 0, 0, 1.3f, false);
    const float iw = icon >= 0 ? 16.0f : 0.0f;
    const float w = tw + 18 + iw;
    FillCut(a, gr, R(a, x, y, w, 21), fill, 6);
    if (icon >= 0) Icon(a, gr, icon, R(a, x + 8, y + 4, 13, 13), ink);
    SpacedIn(a, gr, text, f, ink, R(a, x + 9 + iw, y, tw, 21), kLeft, 1.3f);
    return w;
}

void Stripes(App& a, Graphics& gr, const RectF& r) {
    // The menus' hazard stripe, gold and ink.
    gr.SetClip(r);
    Fill(gr, r, kInk);
    SolidBrush gold(kGold);
    const float step = 20 * a.s;
    for (float x = r.X - r.Height; x < r.X + r.Width + r.Height; x += step) {
        PointF pts[4] = {PointF(x, r.Y + r.Height), PointF(x + 10 * a.s, r.Y + r.Height), PointF(x + 10 * a.s + r.Height, r.Y), PointF(x + r.Height, r.Y)};
        gr.FillPolygon(&gold, pts, 4);
    }
    gr.ResetClip();
}

// The art, dark and soft, behind the tabs that are not PLAY (as the mod's pages have their photo). Made once per size.
void Backdrop(App& a, Graphics& gr) {
    const RectF area = R(a, 0, kTop, kW - kSide, kH - kTop - kFoot);
    const INT bw = static_cast<INT>(std::ceil(area.Width)), bh = static_cast<INT>(std::ceil(area.Height));
    if (!a.backdrop || static_cast<INT>(a.backdrop->GetWidth()) != bw || static_cast<INT>(a.backdrop->GetHeight()) != bh) {
        a.backdrop = std::make_unique<Bitmap>(bw, bh, PixelFormat32bppPARGB);
        Graphics b(a.backdrop.get());
        SolidBrush ground(kBg);
        b.FillRectangle(&ground, 0, 0, bw, bh);
        if (a.hero) {
            // Drawn small, then large again: a blur for nothing.
            const INT sw = std::max<INT>(1, bw / 14), sh = std::max<INT>(1, bh / 14);
            Bitmap tiny(sw, sh, PixelFormat32bppPARGB);
            {
                Graphics s(&tiny);
                s.SetInterpolationMode(InterpolationModeHighQualityBicubic);
                const float iw = static_cast<float>(a.hero->GetWidth()), ih = static_cast<float>(a.hero->GetHeight());
                const float sc = std::max(sw / iw, sh / ih);
                s.DrawImage(a.hero.get(), RectF(sw - iw * sc, 0, iw * sc, ih * sc));
            }
            ColorMatrix m = {{{1, 0, 0, 0, 0}, {0, 1, 0, 0, 0}, {0, 0, 1, 0, 0}, {0, 0, 0, 0.30f, 0}, {0, 0, 0, 0, 1}}};
            ImageAttributes attr;
            attr.SetColorMatrix(&m);
            attr.SetWrapMode(WrapModeTileFlipXY);
            b.SetInterpolationMode(InterpolationModeHighQualityBilinear);
            b.DrawImage(&tiny, RectF(0, 0, static_cast<REAL>(bw), static_cast<REAL>(bh)), 0, 0, static_cast<REAL>(sw), static_cast<REAL>(sh), UnitPixel, &attr);
        }
        // Darker on the left, under the words.
        LinearGradientBrush shade(PointF(-1, 0), PointF(bw * 0.8f + 1, 0), Alpha(kBg, 215), Alpha(kBg, 60));
        b.FillRectangle(&shade, RectF(0, 0, bw * 0.8f, static_cast<REAL>(bh)));
        SolidBrush rest(Alpha(kBg, 60));
        b.FillRectangle(&rest, RectF(bw * 0.8f, 0, bw * 0.2f + 1, static_cast<REAL>(bh)));
    }
    gr.DrawImage(a.backdrop.get(), RectF(area.X, area.Y, static_cast<REAL>(bw), static_cast<REAL>(bh)));
}

std::string Capital(std::string s) {
    if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') s[0] = static_cast<char>(s[0] - 32);
    return s;
}

// ---- the parts of the window ---------------------------------------------------------------------------------------------

void DrawTopBar(App& a, Graphics& gr) {
    Fill(gr, R(a, 0, 0, kW, kTop), kCell);
    Fill(gr, R(a, 0, kTop - 1, kW, 1), kRule);
    if (a.icon) gr.DrawImage(a.icon.get(), R(a, 16, 13, 28, 28));
    TwoTone(a, gr, "ROGUE ", "LAUNCHER", 21, 52, 0, kGold, kPaper, kTop);
    const char* names[] = {"PLAY", "VERSIONS", "MODS", "TOOLS"};
    float x = 236;
    Font* tf = F(a, kBold, 15.5f);
    for (int i = 0; i < 4; ++i) {
        const float w = Spaced(a, gr, names[i], tf, kPaper, 0, 0, 2.2f, false) + 34;
        const RectF r = R(a, x, 0, w, kTop);
        const bool on = static_cast<int>(a.tab) == i, hov = Hovered(a, kTabPlay + i);
        SpacedIn(a, gr, names[i], tf, on ? kGold : hov ? kPaper : kMuted, r, kCenter, 2.2f);
        if (on) Fill(gr, R(a, x + 12, kTop - 4, w - 24, 3), kGold);
        AddHot(a, r, kTabPlay + i);
        x += w;
    }
    // The account (or the connection, while there is none), then the window's buttons.
    const float right = kW - 96;
    std::string who;
    bool connecting = false;
    Color fill = kPanel, edge = kRule, dot = kOlive, ink = kPaper;
    const bool blurple = !a.nonce.empty() || (a.accountName.empty() && a.connected);
    if (!a.nonce.empty()) who = "WAITING FOR DISCORD…";
    else if (!a.accountName.empty()) {
        who = Upper(a.accountName) + (a.cat.isTester ? "  ·  BETA TESTER" : "");
        edge = a.cat.isTester ? kGold : kRule;
        dot = !a.connected ? kRust : a.cat.isTester ? kGold : kOlive;
    } else if (a.connected) who = "SIGN IN WITH DISCORD";
    else if (Offline(a)) {
        who = "OFFLINE  ·  TRY AGAIN";
        edge = kRust;
        dot = kRust;
    } else {
        who = "CONNECTING…";
        dot = kGold;
        ink = kMuted;
        connecting = true;
    }
    if (blurple) {
        fill = kBlurple;
        edge = kBlurple;
        dot = kPaper;
        ink = Color(255, 255, 255, 255);
    }
    Font* f = F(a, kBold, 14.5f);
    const float w = TextWidth(gr, who, f) / a.s + 42;
    const RectF chip = R(a, right - w - 8, 12, w, 30);
    const bool hov = Hovered(a, kAccount) && !connecting;
    Panel(a, gr, chip, hov ? Lift(fill, 20) : fill, hov && !blurple ? kGold : edge, 8, 1.2f);
    SolidBrush dotb(dot);
    gr.FillEllipse(&dotb, R(a, right - w + 5, 23, 8, 8));
    Text(a, gr, who, f, ink, R(a, right - w + 18, 12, w - 22, 30), kLeft, true);
    if (!connecting) AddHot(a, chip, kAccount);
    const RectF mn = R(a, kW - 92, 0, 46, kTop), cl = R(a, kW - 46, 0, 46, kTop);
    if (Hovered(a, kMin)) Fill(gr, mn, kRow);
    if (Hovered(a, kClose)) Fill(gr, cl, kRust);
    Pen pen(kPaper, 1.4f * a.s);
    gr.DrawLine(&pen, (kW - 75) * a.s, 27 * a.s, (kW - 63) * a.s, 27 * a.s);
    gr.DrawLine(&pen, (kW - 29) * a.s, 21 * a.s, (kW - 17) * a.s, 33 * a.s);
    gr.DrawLine(&pen, (kW - 17) * a.s, 21 * a.s, (kW - 29) * a.s, 33 * a.s);
    AddHot(a, mn, kMin);
    AddHot(a, cl, kClose);
}

void DrawFooter(App& a, Graphics& gr) {
    const float y = kH - kFoot;
    Fill(gr, R(a, 0, y, kW, kFoot), kCell);
    Fill(gr, R(a, 0, y, kW, 1), kRule);
    // The game folder, and its CHANGE.
    const bool game = Engine::IsGameDir(a.game);
    Icon(a, gr, kICrosshair, R(a, 14, y + 8, 14, 14), game ? kFaint : kRust);
    const float kw = Spaced(a, gr, "GAME", F(a, kBold, 11.5f), kFaint, 0, 0, 1.8f, false);
    SpacedIn(a, gr, "GAME", F(a, kBold, 11.5f), kFaint, R(a, 34, y, kw, kFoot), kLeft, 1.8f);
    Font* pf = F(a, kMedium, 13.5f);
    const std::string path = game ? rl::Utf8(a.game) : "not found yet";
    const float gx = 34 + kw + 10, pw = std::min(TextWidth(gr, path, pf) / a.s + 8, 430.0f);
    Text(a, gr, path, pf, game ? kMuted : kRust, R(a, gx, y, pw, kFoot), kLeft, true, false, true);
    Link(a, gr, gx + pw + 6, y + 5, kFoot - 10, game ? "CHANGE" : "FIND IT", kFootGame);
    // The server, then the launcher.
    Font* rf = F(a, kMedium, 13.5f);
    std::string right = std::string("Launcher ") + RL_VERSION;
    if (rl::UnderWine()) right = "Steam Deck  ·  " + right;
    const float rw = TextWidth(gr, right, rf) / a.s;
    Text(a, gr, right, rf, kFaint, R(a, kW - 14 - rw - 8, y, rw + 8, kFoot), kRight, true);
    const std::string srv = a.connected ? a.serverName : a.fetching || !a.tried ? "connecting…" : "offline";
    const Color dc = a.connected ? kOlive : a.fetching || !a.tried ? kGold : kRust;
    const float sw = TextWidth(gr, srv, rf) / a.s;
    const float sx = kW - 14 - rw - 28 - sw;
    Text(a, gr, srv, rf, a.connected ? kFaint : dc, R(a, sx, y, sw + 8, kFoot), kLeft, true);
    SolidBrush dotb(dc);
    gr.FillEllipse(&dotb, R(a, sx - 13, y + 11, 8, 8));
}

// A tab with nothing to show: the reason, big, with its icon, and what to do (offline: TRY AGAIN). Returns its height.
float EmptyCard(App& a, Graphics& gr, float x, float y, float w, int icon, const std::string& title, const std::string& text, bool retry) {
    Font* f = F(a, kMedium, 15.5f);
    const float th = TextHeight(gr, text, f, (w - 112) * a.s) / a.s;
    const float h = std::max(124.0f, 62 + th + (retry ? 58 : 20));
    Panel(a, gr, R(a, x, y, w, h), kCard, retry ? Alpha(kRust, 210) : kRule, 14);
    Icon(a, gr, icon, R(a, x + 22, y + 22, 50, 50), retry ? kRust : kGold, true);
    Text(a, gr, title, F(a, kDisplay, 24), kPaper, R(a, x + 90, y + 16, w - 110, 36));
    Text(a, gr, text, f, kMuted, R(a, x + 90, y + 54, w - 110, th + 4), kLeft, false, true);
    if (retry) GhostButton(a, gr, R(a, x + 90, y + h - 50, 170, 34), a.fetching ? "TRYING…" : "TRY AGAIN", kRetry, 0, !a.fetching);
    return h;
}

std::string OfflineText(const App& a) {
    return (a.cat.error.empty() ? std::string("The server did not answer") : Capital(a.cat.error)) +
           ". What is installed still plays; the lists come back when the server answers.";
}

// The right column: the version's changelog, then the Discord's news.
void DrawSide(App& a, Graphics& gr, const rl::VersionInfo* v) {
    const float x = kW - kSide, y = kTop, h = kH - kTop - kFoot;
    Fill(gr, R(a, x, y, kSide, h), kPanel);
    Fill(gr, R(a, x, y, 1, h), kRule);
    gr.SetClip(R(a, x + 1, y, kSide - 1, h));
    float cy = y + 26 - a.scroll;
    const float tx = x + 26, tw = kSide - 52;
    if (v) {
        Kicker(a, gr, "WHAT'S NEW", tx, cy);
        cy += 20;
        TwoTone(a, gr, "NEW IN ", v->version, 30, tx - 2, cy);
        cy += 48;
        const bool tester = v->channel == "tester";
        const float cw = Chip(a, gr, tx, cy, tester ? "TESTER BUILD" : "PUBLIC", tester ? kRust : kOliveDark, tester ? kLight : kOlive);
        if (!v->date.empty()) Text(a, gr, v->date, F(a, kMedium, 14), kFaint, R(a, tx + cw + 10, cy, 200, 21), kLeft, true);
        cy += 36;
        Font* f = F(a, kMedium, 15.5f);
        if (v->notes.empty()) {
            Text(a, gr, "Fixes and changes: the README in the game folder has them.", f, kMuted, R(a, tx, cy, tw, 40), kLeft, false, true);
            cy += 44;
        }
        const float line = TextHeight(gr, "Ag", f, 1000 * a.s) / a.s;
        for (std::size_t i = 0; i < v->notes.size(); ++i) {
            // Each line folds at three lines of text; a click shows it whole.
            const auto& n = v->notes[i];
            const float full = TextHeight(gr, n, f, (tw - 16) * a.s) / a.s;
            const bool folds = full > line * 3.5f, open = a.openNote == static_cast<int>(i);
            const float hgt = folds && !open ? line * 3 : full;
            const RectF row = R(a, tx - 10, cy - 5, tw + 20, hgt + 10);
            const bool hov = folds && Hovered(a, kNoteItem, static_cast<int>(i));
            if (hov) FillCut(a, gr, row, kRow, 8);
            FillCut(a, gr, R(a, tx, cy + 7, 7, 7), open ? kRust : kGold, 2.5f);
            Text(a, gr, n, f, hov ? Color(255, 255, 250, 240) : kPaper, R(a, tx + 16, cy, tw - 16, hgt + 2), kLeft, false, true);
            if (folds) AddHot(a, row, kNoteItem, static_cast<int>(i));
            cy += hgt + 10;
        }
        cy += 12;
    } else {
        Kicker(a, gr, "WHAT'S NEW", tx, cy);
        cy += 26;
        if (Offline(a)) {
            Icon(a, gr, kIRadio, R(a, tx, cy, 40, 40), kRust, true);
            Text(a, gr, "THE SERVER IS QUIET", F(a, kDisplay, 21), kPaper, R(a, tx + 52, cy + 4, tw - 52, 32));
            cy += 50;
            const std::string t = "Each version's changes and the Discord's news show here when it answers.";
            const float th = TextHeight(gr, t, F(a, kMedium, 15), tw * a.s) / a.s;
            Text(a, gr, t, F(a, kMedium, 15), kMuted, R(a, tx, cy, tw, th + 4), kLeft, false, true);
            cy += th + 20;
        } else {
            Text(a, gr, a.connected ? "Pick a version for its changes." : "Asking the server…", F(a, kMedium, 15), kFaint, R(a, tx, cy, tw, 24));
            cy += 40;
        }
    }
    if (!a.cat.news.empty()) {
        Fill(gr, R(a, tx, cy, tw, 1), kRule);
        cy += 18;
        Kicker(a, gr, "FROM THE DISCORD", tx, cy, kDust);
        cy += 26;
        Font* f = F(a, kMedium, 15);
        for (std::size_t i = 0; i < a.cat.news.size(); ++i) {
            const auto& n = a.cat.news[i];
            const float hgt = std::min(TextHeight(gr, n.text, f, (tw - 28) * a.s) / a.s, 140.0f);
            const RectF card = R(a, tx, cy, tw, hgt + 46);
            const bool hov = Hovered(a, kNewsItem, static_cast<int>(i));
            Panel(a, gr, card, hov ? kRow : kCell, hov ? kGold : kRule, 10, 1.2f);
            FillCut(a, gr, R(a, tx + 14, cy + 14, 8, 8), kBlurple, 2.5f);
            Text(a, gr, n.at + "  ·  #announcements", F(a, kBold, 13), kDust, R(a, tx + 28, cy + 9, tw - 42, 18));
            Text(a, gr, n.text, f, kMuted, R(a, tx + 14, cy + 32, tw - 28, hgt + 4), kLeft, false, true);
            AddHot(a, card, kNewsItem, static_cast<int>(i));
            cy += hgt + 56;
        }
    }
    const float total = cy + a.scroll - y + 20;
    if (total > h) {
        // More below (or above): the column fades out and a thin bar shows where the wheel has it.
        const float under = total - h - a.scroll;
        if (under > 1) {
            LinearGradientBrush fade(PointF(0, (y + h - 40) * a.s - 1), PointF(0, (y + h) * a.s + 1), Alpha(kPanel, 0), kPanel);
            gr.FillRectangle(&fade, R(a, x + 1, y + h - 40, kSide - 1, 40));
        }
        const float bar = std::max(40.0f, h * h / total), at = y + (h - bar) * std::clamp(a.scroll / (total - h), 0.0f, 1.0f);
        Fill(gr, R(a, kW - 5, at + 4, 3, bar - 8), kRule);
    }
    gr.ResetClip();
    a.scroll = std::max(0.0f, std::min(a.scroll, total - h));
}

// A switch as a tile: its icon and name, its state, a light that says on or off.
void SwitchTile(App& a, Graphics& gr, float x, float y, float w, int icon, const std::string& name, bool on, const std::string& onText,
                const std::string& offText, int id, bool enabled, const std::string& why = {}) {
    const RectF r = R(a, x, y, w, 64);
    const bool hov = enabled && Hovered(a, id);
    const Color ink = on ? kLight : enabled ? kPaper : kFaint, label = on ? Color(230, 255, 236, 220) : kFaint;
    Panel(a, gr, r, on ? (hov ? Lift(kRust, 16) : kRust) : hov ? kRow : kCard, on ? Lift(kRust, 40) : hov ? kGold : kRule, 10);
    Icon(a, gr, icon, R(a, x + 12, y + 11, 14, 14), label);
    Spaced(a, gr, name, F(a, kBold, 11.5f), label, x + 31, y + 11, 1.6f);
    Text(a, gr, enabled ? (on ? onText : offText) : why, F(a, enabled ? kDisplay : kMedium, enabled ? 20.0f : 14.0f), ink, R(a, x + 10, y + 28, w - 20, 32));
    if (enabled) {
        // The light: lit when on.
        const RectF led = R(a, x + w - 22, y + 12, 10, 10);
        if (on) FillCut(a, gr, led, kLight, 3);
        else FrameCut(a, gr, led, hov ? kGold : kFaint, 1.2f, 3);
        AddHot(a, r, id);
    }
}

// What is going on, in one place under the buttons: the work's bar (the big button says the step), or the last message.
void DrawStatus(App& a, Graphics& gr, float x, float y, float w) {
    if (a.busy) {
        FillCut(a, gr, R(a, x, y, w, 10), Color(255, 0x2c, 0x1a, 0x10), 3);
        if (a.frac > 0) FillCut(a, gr, R(a, x, y, std::max(10.0f, static_cast<float>(w * std::clamp(a.frac, 0.0, 1.0))), 10), kGold, 3);
        const bool stop = a.step == "Downloading";
        Text(a, gr, a.detail.empty() ? a.step : a.detail, F(a, kMedium, 14.5f), kMuted, R(a, x, y + 18, w - (stop ? 100 : 0), 22));
        if (stop) GhostButton(a, gr, R(a, x + w - 88, y + 18, 88, 28), "STOP", kCancel, 0, true, 13);
    } else if (!a.message.empty()) {
        Font* f = F(a, kSemi, 15.5f);
        const float th = std::min(TextHeight(gr, a.message, f, (w - 54) * a.s) / a.s, 64.0f);
        const Color edge = a.messageBad ? kRust : kOliveDark;
        Panel(a, gr, R(a, x, y, w, th + 22), kCard, edge, 8, 1.2f);
        Icon(a, gr, a.messageBad ? kIBolt : kIShield, R(a, x + 13, y + (th + 22) / 2 - 9, 18, 18), a.messageBad ? kRust : kOlive);
        Text(a, gr, a.message, f, a.messageBad ? Color(255, 0xff, 0xc4, 0xb0) : kPaper, R(a, x + 42, y + 11, w - 54, th + 2), kLeft, false, true);
    }
}

void MainButton(App& a, Graphics& gr, float x, float y, float w) {
    const Action act = MainAction(a);
    const RectF r = R(a, x, y, w, 76);
    const bool waiting = act.kind == Action::Retry && a.fetching;
    const bool enabled = !a.busy && !waiting && act.kind != Action::None && act.kind != Action::Running;
    const bool hov = enabled && Hovered(a, kMain);
    const bool ghost = a.busy || act.kind == Action::None || act.kind == Action::Running || act.kind == Action::Retry;
    if (ghost) {
        Panel(a, gr, r, hov ? kRow : kCard, hov ? kGold : act.kind == Action::Retry ? kRust : kRule, 16, 1.5f);
    } else {
        FillCut(a, gr, r, hov ? Lift(kGold, 24) : kGold, 16);
        Stripes(a, gr, R(a, x + w - 70, y + 76 - 6, 54, 6));
    }
    const Color ink = ghost ? kPaper : kInk, sub = ghost ? kMuted : Color(215, 0x1d, 0x0f, 0x02);
    Text(a, gr, a.busy ? Upper(a.step) : act.label, F(a, kDisplay, 30), ink, R(a, x + 16, y + 7, w - 32, 42), kCenter);
    Text(a, gr, a.busy ? std::to_string(static_cast<int>(a.frac * 100)) + "%" : act.sub, F(a, kSemi, 15), sub, R(a, x + 16, y + 48, w - 32, 21), kCenter);
    if (enabled) AddHot(a, r, kMain);
}

// What is installed, and where: the version, how it stands against the newest, and the game folder with its CHANGE.
void InstalledCard(App& a, Graphics& gr, float x, float y, float w) {
    const float h = 108;
    Panel(a, gr, R(a, x, y, w, h), kCard, kRule, 12);
    const bool game = Engine::IsGameDir(a.game);
    Icon(a, gr, game ? kIBox : kICrosshair, R(a, x + 14, y + 13, 44, 44), game && a.inst.any ? kGold : game ? kFaint : kRust, true);
    Kicker(a, gr, "INSTALLED", x + 70, y + 13, kFaint, 12);
    const std::string installed = !game ? "No game folder yet" : !a.inst.any ? "Not installed yet" : a.inst.version.empty() ? "Unknown version"
                                                                                                  : a.inst.version;
    const bool big = game && a.inst.any && !a.inst.version.empty();
    Font* f = big ? F(a, kDisplay, 25) : F(a, kSemi, 19);
    const float tw = std::min(TextWidth(gr, installed, f) / a.s, w - 200);
    Text(a, gr, installed, f, kPaper, R(a, x + 68, y + (big ? 26 : 31), tw + 12, 34));
    float cx = x + 68 + tw + 14;
    const float cy = y + 35;
    if (big && a.inst.channel == "tester") cx += Chip(a, gr, cx, cy, "TESTER", kRust, kLight) + 6;
    const auto& list = WantList(a);
    if (a.inst.any && a.inst.byHand) Chip(a, gr, cx, cy, "COPIED BY HAND", kRow, kDust);
    else if (big && !list.empty() && a.inst.version == list.front().version) Chip(a, gr, cx, cy, "NEWEST", kOliveDark, kOlive, kIStar);
    else if (big && !list.empty() && L::IsNewer(list.front().version, a.inst.version)) Chip(a, gr, cx, cy, list.front().version + " IS OUT", kGold, kInk, kIBolt);
    Fill(gr, R(a, x + 14, y + 68, w - 28, 1), kRule);
    // The game folder.
    Font* pf = F(a, kMedium, 14);
    Icon(a, gr, kICrosshair, R(a, x + 15, y + 81, 14, 14), game ? kFaint : kRust);
    const std::string path = game ? rl::Utf8(a.game) : "Pick the folder Steam installed Resident Evil 5 in";
    const float lw = game ? 96.0f : 92.0f;
    Text(a, gr, path, pf, game ? kMuted : kDust, R(a, x + 36, y + 70, w - 36 - lw - 14, 36), kLeft, true, false, game);
    Link(a, gr, x + w - 14, y + 76, 24, game ? "CHANGE" : "FIND IT", kFootGame, 0, kRight);
}

void DrawPlay(App& a, Graphics& gr) {
    const float w = kW - kSide, top = kTop, h = kH - kTop - kFoot;
    const RectF area = R(a, 0, top, w, h);
    if (a.hero) {
        // Cover the area, the faces kept.
        const float iw = static_cast<float>(a.hero->GetWidth()), ih = static_cast<float>(a.hero->GetHeight());
        const float sc = std::max(area.Width / iw, area.Height / ih);
        const float dw = iw * sc, dh = ih * sc;
        gr.SetClip(area);
        gr.DrawImage(a.hero.get(), RectF(area.X + area.Width - dw, area.Y, dw, dh));
        gr.ResetClip();
    }
    LinearGradientBrush shade(PointF(-1, 0), PointF(area.Width * 0.8f + 1, 0), Alpha(kBg, 250), Alpha(kBg, 30));
    gr.FillRectangle(&shade, RectF(area.X, area.Y, area.Width * 0.8f, area.Height));
    Fill(gr, RectF(area.X + area.Width * 0.8f, area.Y, area.Width * 0.2f + 1, area.Height), Alpha(kBg, 30));
    LinearGradientBrush low(PointF(0, area.Y + area.Height * 0.55f), PointF(0, area.Y + area.Height + 1), Alpha(kBg, 0), kBg);
    gr.FillRectangle(&low, RectF(area.X, area.Y + area.Height * 0.55f, area.Width, area.Height * 0.45f + 1));

    const float x = 44, cw = 404;
    float y = top + 26;
    Kicker(a, gr, "RESIDENT EVIL 5  ·  THE MERCENARIES", x, y, kGold, 12.5f);
    y += 16;
    Text(a, gr, "ROGUE", F(a, kDisplay, 64), kGold, R(a, x - 3, y, 420, 84));
    y += 66;
    Text(a, gr, "MERCENARIES", F(a, kDisplay, 42), kPaper, R(a, x - 2, y, 440, 58));
    y += 58;
    Stripes(a, gr, R(a, x, y, 150, 6));
    y += 20;
    InstalledCard(a, gr, x, y, cw);
    y += 108 + 14;
    MainButton(a, gr, x, y, cw);
    y += 76 + 12;

    // The switches, as tiles (the user's note: "buttons instead of so many lines").
    const L::Switches sw = WantSwitches(a);
    const auto pit = a.plans.find(PlanKey(Target(a), sw));
    const bool fanKnown = pit != a.plans.end() && pit->second.known;
    const bool fanThere = !fanKnown || pit->second.fanMaps;
    const float tw = (cw - 16) / 3;
    const bool can = !a.busy && Engine::IsGameDir(a.game);
    SwitchTile(a, gr, x, y, tw, kIKey, "PROGRESS", sw.unlocked, "UNLOCKED", "MY OWN", kSwUnlocked, can);
    SwitchTile(a, gr, x + tw + 8, y, tw, kIChain, "LOADS AS", sw.plugin, "PLUGIN", "DINPUT8.DLL", kSwPlugin, can);
    SwitchTile(a, gr, x + 2 * (tw + 8), y, tw, kIFlag, "FAN MAPS", sw.fanMaps && fanThere, "ON", "OFF", kSwFan, can && fanThere, "not in this one");
    y += 64 + 14;
    DrawStatus(a, gr, x, y, cw);
    DrawSide(a, gr, a.cat.Find(Target(a)) ? a.cat.Find(Target(a)) : (a.inst.version.empty() ? nullptr : a.cat.Find(a.inst.version)));
}

void PageHeading(App& a, Graphics& gr, const std::string& kicker, const std::string& one, const std::string& two, const std::string& sub, float& y) {
    Kicker(a, gr, kicker, 42, y);
    y += 14;
    TwoTone(a, gr, one, two, 44, 40, y);
    y += 64;
    if (!sub.empty()) {
        Font* f = F(a, kMedium, 16);
        const float h = TextHeight(gr, sub, f, 640 * a.s) / a.s;
        Text(a, gr, sub, f, kMuted, R(a, 42, y, 650, h + 4), kLeft, false, true);
        y += h + 18;
    }
}

void DrawVersions(App& a, Graphics& gr) {
    Backdrop(a, gr);
    float y = kTop + 26;
    PageHeading(a, gr, "VERSIONS", "PICK A ", "VERSION", "The newest five of each list. Going back is as quick as going forward: only the files that differ come down.", y);
    const std::string ch = WantChannel(a);
    if (a.cat.isTester) {
        // Two halves of one switch: the list shown is filled in its own colour.
        const RectF whole = R(a, 42, y, 340, 38);
        GraphicsPath p;
        CutPath(p, whole, 10 * a.s);
        gr.SetClip(&p);
        auto half = [&](float hx, const char* label, int id, bool on, const Color& fill) {
            const RectF r = R(a, hx, y, 170, 38);
            const bool hov = !on && Hovered(a, id);
            Fill(gr, r, on ? fill : hov ? kRow : kCell);
            SpacedIn(a, gr, label, F(a, kBold, 14), on ? kLight : hov ? kGold : kMuted, r, kCenter, 1.6f);
            if (!on) AddHot(a, r, id);
        };
        half(42, "PUBLIC", kChannelPublic, ch == "public", kOliveDark);
        half(212, "TESTER BUILDS", kChannelTester, ch == "tester", kRust);
        gr.ResetClip();
        FrameCut(a, gr, whole, kRule, 1.2f, 10);
        y += 54;
    } else if (a.cat.testerCount > 0 && a.connected) {
        const RectF r = R(a, 42, y, 640, 40);
        const bool can = a.accountName.empty() && a.nonce.empty();
        const bool hov = can && Hovered(a, kSignInTester);
        Panel(a, gr, r, hov ? kRow : kCard, hov ? kGold : kRule, 10, 1.2f);
        Icon(a, gr, kIBadge, R(a, 56, y + 11, 18, 18), kDust);
        Text(a, gr, can ? "Beta Tester? Sign in with Discord for the tester builds." : "The tester builds are for the Discord's Beta Testers.", F(a, kSemi, 15.5f), kDust,
             R(a, 84, y, 470, 40), kLeft, true);
        if (can) {
            SpacedIn(a, gr, "SIGN IN", F(a, kBold, 13), hov ? kGold : kPaper, R(a, 560, y, 108, 40), kRight, 1.5f);
            AddHot(a, r, kSignInTester);
        }
        y += 56;
    }
    const auto& list = WantList(a);
    const std::string target = Target(a);
    const float tw = 208, th = 102, gap = 12;
    for (std::size_t i = 0; i < list.size(); ++i) {
        const auto& v = list[i];
        const float tx = 42 + (i % 3) * (tw + gap), ty = y + (i / 3) * (th + gap);
        const RectF r = R(a, tx, ty, tw, th);
        const bool sel = v.version == target, hov = Hovered(a, kVersionTile, static_cast<int>(i));
        Panel(a, gr, r, sel ? kRow : hov ? kPanel : kCard, sel ? kGold : hov ? kMuted : kRule, 14, sel ? 2.0f : 1.4f);
        Text(a, gr, v.version, F(a, kDisplay, 32), sel ? kGold : kPaper, R(a, tx + 16, ty + 8, tw - 32, 46));
        Text(a, gr, v.date, F(a, kMedium, 14), kFaint, R(a, tx + 17, ty + 50, tw - 32, 20));
        const float cy = ty + th - 31;
        if (v.version == a.inst.version) Chip(a, gr, tx + 16, cy, "INSTALLED", kOliveDark, kOlive, kIShield);
        else {
            const auto p = a.plans.find(PlanKey(v.version, WantSwitches(a)));
            if (i == 0) Chip(a, gr, tx + 16, cy, "NEWEST", kRow, kGold, kIStar);
            if (p != a.plans.end() && p->second.known)
                Text(a, gr, p->second.bytes ? Upper(rl::Megabytes(p->second.bytes)) : "NOTHING TO GET", F(a, kBold, 13), kMuted,
                     R(a, tx + 16, cy, tw - 32, 21), kRight, true);
        }
        AddHot(a, r, kVersionTile, static_cast<int>(i));
    }
    if (list.empty()) {
        if (Offline(a) || a.fetching) EmptyCard(a, gr, 42, y, 640, kIRadio, a.fetching ? "ASKING THE SERVER" : "THE SERVER IS QUIET", a.fetching ? "One moment." : OfflineText(a), !a.fetching || a.tried);
        else EmptyCard(a, gr, 42, y, 640, kIBox, "NOTHING HERE YET", "This list has no version yet.", false);
    } else {
        y += ((list.size() + 2) / 3) * (th + gap) + 6;
        MainButton(a, gr, 42, y, 416);
        DrawStatus(a, gr, 42, y + 90, 640);
    }
    DrawSide(a, gr, a.cat.Find(target));
}

void DrawMods(App& a, Graphics& gr) {
    Backdrop(a, gr);
    float y = kTop + 26;
    PageHeading(a, gr, "MODS", "WEAPON ", "PACKS", "Their makers said yes to these coming with Rogue Mercenaries: each gives its guns a new look in your runs.", y);
    if (a.cat.packs.empty()) {
        if (Offline(a) || a.fetching) EmptyCard(a, gr, 42, y, 660, kIRadio, a.fetching ? "ASKING THE SERVER" : "THE SERVER IS QUIET", a.fetching ? "One moment." : OfflineText(a), !a.fetching || a.tried);
        else EmptyCard(a, gr, 42, y, 660, kISupplies, "NO PACKS YET", "The server has no weapon packs yet.", false);
    }
    const float tw = 324, th = 124, gap = 10;
    for (std::size_t i = 0; i < a.cat.packs.size(); ++i) {
        const auto& p = a.cat.packs[i];
        const float tx = 42 + (i % 2) * (tw + gap), ty = y + (i / 2) * (th + gap);
        const int state = i < a.packStates.size() ? a.packStates[i] : 0;
        Panel(a, gr, R(a, tx, ty, tw, th), kCard, state ? Alpha(kOlive, 140) : kRule, 14, 1.4f);
        Icon(a, gr, GunIcon(p.kinds.empty() ? std::string() : p.kinds.front()), R(a, tx + 14, ty + 14, 38, 38), state ? kOlive : kGold, true);
        const bool hovName = Hovered(a, kPackPage, static_cast<int>(i));
        // The name in one line: a long one in a smaller size (down to 14 px) before it is cut.
        float npx = 19;
        Font* nf = F(a, kDisplay, npx);
        while (npx > 14 && TextWidth(gr, Upper(p.name), nf) / a.s > tw - 86) nf = F(a, kDisplay, --npx);
        const RectF title = R(a, tx + 62, ty + 10 + (19 - npx) * 0.6f, std::min(TextWidth(gr, Upper(p.name), nf) / a.s + 24, tw - 72), 28);
        Text(a, gr, Upper(p.name), nf, hovName ? kGold : kPaper, title);
        AddHot(a, title, kPackPage, static_cast<int>(i));
        Text(a, gr, "by " + p.author + "  ·  Nexus Mods", F(a, kMedium, 13.5f), hovName ? kGold : kDust, R(a, tx + 63, ty + 36, tw - 76, 18));
        // Its guns, as chips with their kind's drawing.
        float gx = tx + 14;
        Font* gf = F(a, kBold, 11.5f);
        for (std::size_t k = 0; k < p.guns.size(); ++k) {
            const std::string gname = Upper(p.guns[k]);
            const float cw = Spaced(a, gr, gname, gf, kPaper, 0, 0, 1.2f, false) + 34;
            if (gx + cw > tx + tw - 14) {
                Text(a, gr, "+" + std::to_string(p.guns.size() - k), F(a, kBold, 13), kMuted, R(a, gx, ty + 58, 40, 22), kLeft, true);
                break;
            }
            Panel(a, gr, R(a, gx, ty + 58, cw, 22), kCell, kRule, 6, 1.0f);
            Icon(a, gr, GunIcon(k < p.kinds.size() ? p.kinds[k] : std::string()), R(a, gx + 7, ty + 62, 14, 14), kMuted);
            SpacedIn(a, gr, gname, gf, kPaper, R(a, gx + 25, ty + 58, cw - 30, 22), kLeft, 1.2f);
            gx += cw + 6;
        }
        const RectF b = R(a, tx + 14, ty + th - 38, 168, 26);
        if (state == 2) {
            Chip(a, gr, tx + 192, ty + th - 35, "INSTALLED", kOliveDark, kOlive, kIShield);
            GhostButton(a, gr, b, "REMOVE", kPackRemove, static_cast<int>(i), !a.busy, 13);
        } else if (state == 1) {
            Chip(a, gr, tx + 14, ty + th - 35, "FOUND IN YOUR MODS FOLDER", kOliveDark, kOlive, kIShield);
        } else {
            Button(a, gr, b, "INSTALL  ·  " + Upper(rl::Megabytes(p.Bytes())), kPackInstall, static_cast<int>(i), kGold, kInk, !a.busy && Engine::IsGameDir(a.game), 13);
        }
    }
    if (!a.cat.packs.empty()) {
        y += ((a.cat.packs.size() + 1) / 2) * (th + gap);
        DrawStatus(a, gr, 42, y + 2, 660);
    }
    // The side: the other kinds of mods.
    const float x = kW - kSide, h = kH - kTop - kFoot;
    Fill(gr, R(a, x, kTop, kSide, h), kPanel);
    Fill(gr, R(a, x, kTop, 1, h), kRule);
    float cy = kTop + 26;
    const float tx = x + 26, tw2 = kSide - 52;
    Kicker(a, gr, "MORE MODS", tx, cy);
    cy += 20;
    TwoTone(a, gr, "BRING YOUR ", "OWN", 30, tx - 2, cy);
    cy += 54;
    auto card = [&](int icon, const std::string& title, const std::string& text) {
        Font* f = F(a, kMedium, 14.5f);
        const float th2 = TextHeight(gr, text, f, (tw2 - 70) * a.s) / a.s;
        const float hh = std::max(84.0f, th2 + 46);
        Panel(a, gr, R(a, tx, cy, tw2, hh), kCard, kRule, 12, 1.2f);
        Icon(a, gr, icon, R(a, tx + 14, cy + 14, 38, 38), kGold, true);
        Text(a, gr, title, F(a, kDisplay, 18), kPaper, R(a, tx + 62, cy + 10, tw2 - 74, 28));
        Text(a, gr, text, f, kMuted, R(a, tx + 62, cy + 36, tw2 - 74, th2 + 4), kLeft, false, true);
        cy += hh + 10;
    };
    card(kIShades, "COSTUMES", "From their makers' pages on Nexus Mods, into the mods folder's Skins folder. MOD SETTINGS in the game lists every one it knows.");
    card(kISkull, "ENEMIES", "Enemy mods go in the Enemies folder: a download dropped there is unpacked for you.");
    card(kIFlag, "FAN-MADE MAPS", "Come with the versions that have them: the FAN MAPS switch on PLAY.");
    cy += 4;
    GhostButton(a, gr, R(a, tx, cy, tw2, 38), "OPEN THE MODS FOLDER", kToolModsFolder, 0, Engine::IsGameDir(a.game));
}

void ToolCard(App& a, Graphics& gr, float x, float y, float w, float h, int icon, const std::string& title, const std::string& text, const std::string& button,
              int id, bool enabled, bool picked = false, bool pathText = false) {
    Panel(a, gr, R(a, x, y, w, h), picked ? kRow : kCard, picked ? kGold : kRule, 14, picked ? 2.0f : 1.4f);
    Icon(a, gr, icon, R(a, x + 14, y + 14, 36, 36), enabled || picked ? kGold : kFaint, true);
    Text(a, gr, title, F(a, kDisplay, 19), kPaper, R(a, x + 58, y + 16, w - 70, 30));
    if (pathText) {
        // A folder: its own name, then where it is (the middle left out when long).
        const std::string full = text;
        const auto cut = full.find_last_of("\\/");
        const std::string leaf = cut == std::string::npos ? full : full.substr(cut + 1);
        Text(a, gr, leaf, F(a, kSemi, 16), kPaper, R(a, x + 14, y + 60, w - 28, 22));
        Text(a, gr, full, F(a, kMedium, 13.5f), kMuted, R(a, x + 14, y + 82, w - 28, 20), kLeft, false, false, true);
    } else {
        Text(a, gr, text, F(a, kMedium, 14), kMuted, R(a, x + 14, y + 58, w - 28, h - 58 - 48), kLeft, false, true);
    }
    GhostButton(a, gr, R(a, x + 14, y + h - 44, w - 28, 32), button, id, 0, enabled, 13);
}

void DrawTools(App& a, Graphics& gr) {
    Backdrop(a, gr);
    float y = kTop + 26;
    PageHeading(a, gr, "TOOLS", "REPAIR AND ", "RESTORE", "", y);
    const bool game = Engine::IsGameDir(a.game), free = !a.busy;
    const float tw = 214, th = 178, gap = 12;
    ToolCard(a, gr, 42, y, tw, th, kIHeal, "CHECK FILES", "Every file of the installed version, checked. A changed or missing one is put right.", "CHECK", kToolCheck,
             free && game && a.inst.any && !a.inst.version.empty());
    ToolCard(a, gr, 42 + tw + gap, y, tw, th, kIClock, "PUT BACK", "Each install keeps the files it replaced: the folder back as it was before one.",
             "SHOW THE LAST THREE", kToolBackups, free && game, a.tool == "backups");
    ToolCard(a, gr, 42 + 2 * (tw + gap), y, tw, th, kITrophy, "PROGRESS COPIES",
             "Your progress, copied before every install: the last ten. Put one back if a version spoiled it.", "SHOW THE COPIES", kToolCopies, free, a.tool == "copies");
    y += th + gap;
    ToolCard(a, gr, 42, y, tw, th, kIRadio, "SEND LOGS", "Something went wrong? Your logs go to the mod's makers; say the code you get on Discord.", "SEND LOGS",
             kToolLogs, free);
    ToolCard(a, gr, 42 + tw + gap, y, tw, th, kICrosshair, "GAME FOLDER", game ? rl::Utf8(a.game) : "Not found yet: pick the folder Steam installed Resident Evil 5 in.",
             game ? "CHANGE" : "FIND IT", kToolGame, free, false, game);
    ToolCard(a, gr, 42 + 2 * (tw + gap), y, tw, th, kISupplies, "MODS FOLDER", "Where skins, guns, enemies and the fans' maps go: one folder each.", "OPEN",
             kToolModsFolder, game);
    y += th + gap + 4;
    DrawStatus(a, gr, 42, y, 666);

    // The side: the list a card opened.
    const float x = kW - kSide, h = kH - kTop - kFoot;
    Fill(gr, R(a, x, kTop, kSide, h), kPanel);
    Fill(gr, R(a, x, kTop, 1, h), kRule);
    float cy = kTop + 26;
    const float tx = x + 26, tw2 = kSide - 52;
    auto row = [&](int icon, const std::string& top, const std::string& sub, int id, int arg) {
        const RectF r = R(a, tx, cy, tw2, 60);
        const bool hov = Hovered(a, id, arg);
        Panel(a, gr, r, hov ? kRow : kCell, hov ? kGold : kRule, 10, 1.2f);
        Icon(a, gr, icon, R(a, tx + 14, cy + 21, 18, 18), hov ? kGold : kFaint);
        Text(a, gr, top, F(a, kBold, 15), kPaper, R(a, tx + 44, cy + 9, tw2 - 56, 20));
        Text(a, gr, sub, F(a, kMedium, 13.5f), kMuted, R(a, tx + 44, cy + 31, tw2 - 56, 20));
        AddHot(a, r, id, arg);
        cy += 68;
    };
    auto heading = [&](const std::string& kicker, const std::string& one, const std::string& two) {
        Kicker(a, gr, kicker, tx, cy);
        cy += 20;
        TwoTone(a, gr, one, two, 28, tx - 2, cy);
        cy += 52;
    };
    if (a.tool == "backups") {
        heading("PUT BACK", "BEFORE AN ", "INSTALL");
        if (a.backups.empty()) Text(a, gr, "No installs yet.", F(a, kMedium, 15), kFaint, R(a, tx, cy, tw2, 24));
        for (std::size_t i = 0; i < a.backups.size(); ++i)
            row(kIClock, "Before " + a.backups[i].to + "  ·  " + a.backups[i].at, "Back to " + a.backups[i].from + " (" + std::to_string(a.backups[i].files) + " files)",
                kBackupRow, static_cast<int>(i));
    } else if (a.tool == "copies") {
        heading("PROGRESS COPIES", "YOUR ", "PROGRESS");
        if (a.copies.empty()) Text(a, gr, "No copies yet: the first comes with the first install.", F(a, kMedium, 15), kFaint, R(a, tx, cy, tw2, 44), kLeft, false, true);
        for (std::size_t i = 0; i < a.copies.size(); ++i)
            row(kITrophy, a.copies[i].at, a.copies[i].why.empty() ? std::to_string(a.copies[i].files) + " files" : a.copies[i].why, kCopyRow, static_cast<int>(i));
    } else {
        heading("ON THIS PC", "WHERE THINGS ", "ARE");
        const std::string t = "Backups and progress copies stay on this PC, in your AppData\\Local\\RogueLauncher folder. The mod's own progress is "
                              "in AppData\\Local\\RogueMercenaries. Nothing here touches the game's own files.";
        const float th2 = TextHeight(gr, t, F(a, kMedium, 15), tw2 * a.s) / a.s;
        Text(a, gr, t, F(a, kMedium, 15), kMuted, R(a, tx, cy, tw2, th2 + 4), kLeft, false, true);
    }
}

void DrawDialog(App& a, Graphics& gr) {
    if (!a.dialog) return;
    a.hots.clear();  // only the dialog's buttons answer
    SolidBrush dim(Color(175, 0, 0, 0));
    gr.FillRectangle(&dim, R(a, 0, 0, kW, kH));
    const float w = 540;
    Font* f = F(a, kMedium, 16);
    const float th = TextHeight(gr, a.dialog->text, f, (w - 60) * a.s) / a.s;
    const float h = 150 + th;
    const float x = (kW - w) / 2, y = (kH - h) / 2;
    Panel(a, gr, R(a, x, y, w, h), kPanel, kGold, 20, 2.0f);
    Stripes(a, gr, R(a, x + 30, y + 22, 120, 6));
    Text(a, gr, a.dialog->title, F(a, kDisplay, 26), kGold, R(a, x + 28, y + 36, w - 56, 38));
    Text(a, gr, a.dialog->text, f, kPaper, R(a, x + 30, y + 78, w - 60, th + 6), kLeft, false, true);
    float bx = x + w - 30;
    for (int i = static_cast<int>(a.dialog->buttons.size()) - 1; i >= 0; --i) {
        const std::string& label = a.dialog->buttons[static_cast<std::size_t>(i)].first;
        const float bw = Spaced(a, gr, label, F(a, kBold, 14), kPaper, 0, 0, 1.3f, false) + 40;
        bx -= bw;
        if (i == 0) Button(a, gr, R(a, bx, y + h - 56, bw, 36), label, kDialogButton, i, kGold, kInk, true, 14);
        else GhostButton(a, gr, R(a, bx, y + h - 56, bw, 36), label, kDialogButton, i);
        bx -= 10;
    }
}

void Paint(App& a, HDC hdc) {
    RECT rc;
    GetClientRect(a.hwnd, &rc);
    const int w = rc.right, h = rc.bottom;
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
    HGDIOBJ old = SelectObject(mem, bmp);
    {
        Graphics gr(mem);
        gr.SetSmoothingMode(SmoothingModeAntiAlias);
        gr.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        gr.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        gr.SetPixelOffsetMode(PixelOffsetModeHalf);
        Fill(gr, RectF(0, 0, static_cast<REAL>(w), static_cast<REAL>(h)), kBg);
        a.hots.clear();
        switch (a.tab) {
            case Tab::Play: DrawPlay(a, gr); break;
            case Tab::Versions: DrawVersions(a, gr); break;
            case Tab::Mods: DrawMods(a, gr); break;
            case Tab::Tools: DrawTools(a, gr); break;
        }
        DrawTopBar(a, gr);
        DrawFooter(a, gr);
        {
            Pen edge(Color(255, 0x5a, 0x3a, 0x26), 1.0f * a.s);
            edge.SetAlignment(PenAlignmentInset);
            gr.DrawRectangle(&edge, RectF(0, 0, static_cast<REAL>(w), static_cast<REAL>(h)));
        }
        DrawDialog(a, gr);
    }
    BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
}

void Redraw() { InvalidateRect(g->hwnd, nullptr, FALSE); }

// ---- the work, from the window -------------------------------------------------------------------------------------------

void Say(App& a, const std::string& text, bool bad = false) {
    a.message = text;
    a.messageBad = bad;
}

void Ask(App& a, std::string title, std::string text, std::vector<std::pair<std::string, std::function<void()>>> buttons) {
    a.dialog = Dialog{std::move(title), std::move(text), std::move(buttons)};
}

// Runs on the worker: the engine's copy of the settings is the window's.
void WithEngine(std::function<void(Engine&)> fn) {
    const rl::Settings s = g->settings;
    Post([s, fn]() {
        g->engine.settings = s;
        fn(g->engine);
    });
}

void PlanFor(const std::string& version, const L::Switches& sw) {
    if (version.empty()) return;
    const std::string key = PlanKey(version, sw);
    if (g->plans.count(key)) return;
    g->plans[key] = PlanSummary{};
    WithEngine([version, sw, key](Engine& e) {
        PlanSummary out;
        std::string error;
        // The manifests are kept here, on the worker: a version's never changes.
        static std::map<std::string, L::Manifest> cache;
        std::optional<L::Manifest> m;
        if (const auto c = cache.find(version); c != cache.end()) m = c->second;
        else if ((m = e.FetchManifest(version, error))) cache[version] = *m;
        if (!m) {
            out.failed = true;
            out.error = error;
        } else {
            const rl::Installed inst = e.ReadInstalled(nullptr);
            const auto pi = e.MakePlan(*m, sw, inst);
            out.known = pi.ok;
            out.failed = !pi.ok;
            out.error = pi.error;
            out.fanMaps = m->fanMaps;
            out.bytes = pi.plan.fetchBytes;
            out.changes = pi.plan.fetch.size() + pi.plan.copy.size() + pi.plan.remove.size();
            out.nothing = pi.plan.Nothing();
        }
        Ui([key, out](App& a) { a.plans[key] = out; });
    });
}

void WantPlans(App& a) {
    PlanFor(Target(a), WantSwitches(a));
    if (a.tab == Tab::Versions)
        for (const auto& v : WantList(a)) PlanFor(v.version, WantSwitches(a));
}

void ReloadNow(App& a, bool catalogueToo) {
    a.lastReload = GetTickCount();
    if (catalogueToo) a.fetching = true;
    const rl::Catalogue snapshot = a.cat;
    WithEngine([catalogueToo, snapshot](Engine& e) {
        rl::Catalogue cat = snapshot;
        if (catalogueToo) cat = e.FetchCatalogue();
        const std::string account = e.name, url = e.Server(), host = e.ServerName();
        Ui([cat, account, catalogueToo, url, host](App& a) {
            if (catalogueToo) {
                a.cat = cat;
                a.connected = cat.loaded;
                a.tried = true;
                a.fetching = false;
                a.serverUrl = url;
                a.serverName = host;
            }
            a.accountName = account;
        });
        const rl::Installed inst = e.ReadInstalled(&cat);
        const auto states = e.PackStates(cat.packs, inst);
        const auto backups = e.Backups();
        const auto copies = e.ProgressCopies();
        Ui([inst, states, backups, copies](App& a) {
            a.inst = inst;
            a.packStates = states;
            a.backups = backups;
            a.copies = copies;
            a.plans.clear();
            a.started = true;
            WantPlans(a);
        });
        if (catalogueToo && cat.loaded && !e.token.empty()) e.CheckIn(inst);
    });
}

// From any thread: the reload starts on the window's thread, with its lists.
void Reload(bool catalogueToo) {
    Ui([catalogueToo](App& a) { ReloadNow(a, catalogueToo); });
}

void Startup(bool updated) {
    Post([updated]() {
        Engine& e = g->engine;
        e.LoadSettings();
        e.LoadAccount();
        if (!g_serverArg.empty()) e.settings.server = rl::Utf8(g_serverArg);
        if (!g_gameArg.empty()) e.settings.game = g_gameArg;
        if (!Engine::IsGameDir(e.settings.game)) {
            const auto games = e.FindGames();
            if (!games.empty()) {
                e.settings.game = games.front();
                e.SaveSettings();
            }
        }
        const rl::Settings s = e.settings;
        const std::string account = e.name, url = e.Server(), host = e.ServerName();
        Ui([s, account, updated, url, host](App& a) {
            a.settings = s;
            a.game = s.game;
            a.accountName = account;
            a.serverUrl = url;
            a.serverName = host;
            if (updated) Say(a, std::string("Rogue Launcher is updated to ") + RL_VERSION + ".");
        });
        const rl::Catalogue cat = e.FetchCatalogue();
        // A newer launcher first: it swaps itself in and starts again. Not right after an update: a server whose exe is
        // not the version it names would start it over and over.
        if (cat.loaded && updated && L::IsNewer(cat.launcherVersion, RL_VERSION)) {
            Ui([v = cat.launcherVersion](App& a) { Say(a, "The server names launcher " + v + " but sent " + RL_VERSION + ": this one stays.", true); });
        } else if (cat.loaded && L::IsNewer(cat.launcherVersion, RL_VERSION)) {
            Ui([](App& a) { a.busy = true; a.step = "Updating the launcher"; });
            std::string error;
            if (e.SelfUpdate(cat, Reporter(), error)) {
                Ui([](App& a) {
                    wchar_t self[MAX_PATH * 2] = {};
                    GetModuleFileNameW(nullptr, self, MAX_PATH * 2);
                    ShellExecuteW(nullptr, L"open", self, L"--updated", nullptr, SW_SHOWNORMAL);
                    DestroyWindow(a.hwnd);
                });
                return;
            }
            Ui([error](App& a) {
                a.busy = false;
                Say(a, "The launcher could not update itself: " + error, true);
            });
        }
        // Offline is shown where it matters (the big button, the lists, the top bar's chip), not as a message as well.
        Ui([cat, url = e.Server(), host = e.ServerName()](App& a) {
            a.cat = cat;
            a.connected = cat.loaded;
            a.tried = true;
            a.fetching = false;
            a.serverUrl = url;
            a.serverName = host;
        });
        Reload(false);
        if (cat.loaded && !e.token.empty()) e.CheckIn(e.ReadInstalled(&cat));
    });
}

// The folder picked, or the game inside it: a Steam library, its steamapps or its common folder picked instead of the
// game's own (the picker shows folders only, and "Resident Evil 5" is one more click down).
std::wstring GameIn(std::wstring dir) {
    while (dir.size() > 3 && (dir.back() == L'\\' || dir.back() == L'/')) dir.pop_back();
    if (Engine::IsGameDir(dir)) return dir;
    for (const wchar_t* sub : {L"Resident Evil 5", L"common\\Resident Evil 5", L"steamapps\\common\\Resident Evil 5",
                               L"SteamLibrary\\steamapps\\common\\Resident Evil 5", L"Steam\\steamapps\\common\\Resident Evil 5"}) {
        const std::wstring d = dir + (dir.back() == L'\\' ? L"" : L"\\") + sub;
        if (Engine::IsGameDir(d)) return d;
    }
    return {};
}

void PickGameFolder(App& a) {
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return;
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dlg->SetTitle(L"Resident Evil 5's folder (the one with re5dx9.exe), or the Steam library it is in");
    dlg->SetOkButtonLabel(L"Use this folder");
    // Opens where the game is now (or was last), else where the picker was last.
    if (!a.game.empty()) {
        IShellItem* at = nullptr;
        const std::wstring start = Engine::IsGameDir(a.game) ? a.game.substr(0, a.game.find_last_of(L'\\')) : a.game;
        if (SUCCEEDED(SHCreateItemFromParsingName(start.c_str(), nullptr, IID_PPV_ARGS(&at)))) {
            dlg->SetFolder(at);
            at->Release();
        }
    }
    if (SUCCEEDED(dlg->Show(a.hwnd))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                const std::wstring picked = path;
                CoTaskMemFree(path);
                const std::wstring dir = GameIn(picked);
                if (!dir.empty()) {
                    a.settings.game = dir;
                    a.game = dir;
                    WithEngine([](Engine& e) { e.SaveSettings(); });
                    Say(a, "Game folder set: " + rl::Utf8(dir) + ".");
                    Reload(false);
                } else {
                    Ask(a, "NOT THE GAME'S FOLDER",
                        rl::Utf8(picked) + " has no re5dx9.exe, nor a Resident Evil 5 folder in it. In Steam: right-click Resident Evil 5, "
                        "Manage, Browse local files: that window's folder is the one.",
                        {{"PICK AGAIN", []() { PickGameFolder(*g); }}, {"CANCEL", []() {}}});
                }
            }
            item->Release();
        }
    }
    dlg->Release();
}

void Open(const std::wstring& what) { ShellExecuteW(nullptr, L"open", what.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

void RunInstall(App& a, const std::string& version, L::Switches sw) {
    a.busy = true;
    a.cancel = false;
    a.step = "Starting";
    a.frac = 0;
    a.message.clear();
    const rl::Catalogue cat = a.cat;
    WithEngine([version, sw, cat](Engine& e) {
        std::string error;
        const auto m = e.FetchManifest(version, error);
        if (!m) {
            Ui([error](App& a) {
                a.busy = false;
                Say(a, "Could not get that version: " + error + ".", true);
            });
            return;
        }
        const rl::Installed inst = e.ReadInstalled(&cat);
        const rl::Result r = e.Install(*m, sw, inst, Reporter());
        Ui([r](App& a) {
            a.busy = false;
            a.selVersion.clear();
            Say(a, r.message, !r.ok);
        });
        Reload(false);
        if (r.ok) e.CheckIn(e.ReadInstalled(&cat));
    });
}

void InstallChecked(App& a, const std::string& target, L::Switches sw);

void DoMain(App& a) {
    const Action act = MainAction(a);
    switch (act.kind) {
        case Action::FindGame: PickGameFolder(a); return;
        case Action::Play: {
            a.playAt = static_cast<std::int64_t>(std::time(nullptr));
            a.sawGame = false;
            Open(L"steam://rungameid/21690");
            Say(a, "Starting Resident Evil 5 through Steam…");
            return;
        }
        case Action::Install: InstallChecked(a, Target(a), WantSwitches(a)); return;
        case Action::Retry:
            if (!a.fetching) ReloadNow(a, true);
            return;
        default: return;
    }
}

// An install from the main button or CHECK FILES: the game closed, and another mod's dinput8.dll asked about first.
void InstallChecked(App& a, const std::string& target, L::Switches sw) {
    if (Engine::GameRunning()) {
        Say(a, "Close Resident Evil 5 first: its files are in use.", true);
        return;
    }
    if (a.inst.foreignDinput && !sw.plugin) {
        Ask(a, "ANOTHER MOD'S DINPUT8.DLL",
            "The game folder has a dinput8.dll that is not Rogue Mercenaries' (Enhanced Movement, the QoL fix or an ASI loader?). "
            "As a plugin, Rogue Mercenaries runs beside it and that mod stays. Replacing it keeps a copy in the backups.",
            {{"INSTALL AS A PLUGIN",
              [target, sw]() {
                  L::Switches p = sw;
                  p.plugin = true;
                  g->settings.sw = p;
                  g->settings.swSet = true;
                  WithEngine([](Engine& e) { e.SaveSettings(); });
                  RunInstall(*g, target, p);
              }},
             {"REPLACE IT", [target, sw]() { RunInstall(*g, target, sw); }},
             {"CANCEL", []() {}}});
        return;
    }
    RunInstall(a, target, sw);
}

void ToggleSwitch(App& a, int id) {
    L::Switches sw = WantSwitches(a);
    if (id == kSwUnlocked) sw.unlocked = !sw.unlocked;
    if (id == kSwPlugin) sw.plugin = !sw.plugin;
    if (id == kSwFan) sw.fanMaps = !sw.fanMaps;
    a.settings.sw = sw;
    a.settings.swSet = true;
    WithEngine([](Engine& e) { e.SaveSettings(); });
    if (id == kSwUnlocked && sw.unlocked)
        Say(a, "Everything unlocked plays on a progress file of its own; your own progress waits, untouched, until you switch back.");
    else if (id == kSwPlugin && sw.plugin)
        Say(a, "As a plugin, another mod's dinput8.dll loads Rogue Mercenaries from the plugins folder.");
    else
        a.message.clear();
    WantPlans(a);
}

void SignIn(App& a) {
    if (!a.accountName.empty()) {
        Ask(a, "SIGNED IN AS " + Upper(a.accountName),
            a.cat.isTester ? "You are a Beta Tester: the tester builds are open to you. Signing out closes them on this PC."
                           : "Signing in shows the Discord's Beta Testers their builds. You are signed in, but not a Beta Tester.",
            {{"STAY SIGNED IN", []() {}},
             {"SIGN OUT", []() {
                  g->accountName.clear();
                  g->settings.channel = "public";
                  Post([]() { g->engine.Logout(); });
                  Reload(true);
              }}});
        return;
    }
    if (!a.nonce.empty()) {
        a.nonce.clear();
        Say(a, "Sign-in stopped.");
        return;
    }
    a.nonce = a.engine.NewNonce();
    a.signInPolls = 0;
    Open(W((a.serverUrl.empty() ? std::string(rl::kServers[0]) : a.serverUrl) + "/login/start?n=" + a.nonce));
    Say(a, "Your browser opened Discord's sign-in: allow it there, then come back here.");
}

void PollSignIn() {
    const std::string nonce = g->nonce;
    if (nonce.empty()) return;
    WithEngine([nonce](Engine& e) {
        std::string error;
        const int r = e.PollSignIn(nonce, error);
        const std::string name = e.name;
        Ui([r, error, name, nonce](App& a) {
            if (a.nonce != nonce) return;
            if (r == 1) {
                a.nonce.clear();
                a.accountName = name;
                Say(a, "Signed in as " + name + ".");
                Reload(true);
            } else if (r < 0 || ++a.signInPolls > 300) {
                a.nonce.clear();
                Say(a, r < 0 ? "Sign-in: " + error : "Sign-in: no answer from Discord in ten minutes.", true);
            }
        });
    });
}

void Click(App& a, int id, int arg) {
    if (a.dialog) {
        if (id == kDialogButton && arg >= 0 && arg < static_cast<int>(a.dialog->buttons.size())) {
            auto fn = a.dialog->buttons[static_cast<std::size_t>(arg)].second;
            a.dialog.reset();
            if (fn) fn();
        }
        Redraw();
        return;
    }
    switch (id) {
        case kClose: PostMessageW(a.hwnd, WM_CLOSE, 0, 0); return;
        case kMin: ShowWindow(a.hwnd, SW_MINIMIZE); return;
        case kTabPlay: case kTabVersions: case kTabMods: case kTabTools:
            a.tab = static_cast<Tab>(id - kTabPlay);
            a.scroll = 0;
            a.openNote = -1;
            if (a.tab == Tab::Play) a.selVersion.clear();
            WantPlans(a);
            break;
        case kAccount:
            // Offline and signed out, the chip is the way to try again (signing in needs the server).
            if (Offline(a) && a.accountName.empty() && a.nonce.empty()) ReloadNow(a, true);
            else SignIn(a);
            break;
        case kSignInTester: SignIn(a); break;
        case kRetry:
            if (!a.fetching) ReloadNow(a, true);
            break;
        case kMain: DoMain(a); break;
        case kCancel: a.cancel = true; break;
        case kSwUnlocked: case kSwPlugin: case kSwFan: ToggleSwitch(a, id); break;
        case kChannelPublic: case kChannelTester:
            a.settings.channel = id == kChannelTester ? "tester" : "public";
            a.selVersion.clear();
            WithEngine([](Engine& e) { e.SaveSettings(); });
            WantPlans(a);
            break;
        case kVersionTile: {
            const auto& l = WantList(a);
            if (arg >= 0 && arg < static_cast<int>(l.size())) a.selVersion = l[static_cast<std::size_t>(arg)].version;
            a.scroll = 0;
            a.openNote = -1;
            WantPlans(a);
            break;
        }
        case kNoteItem: a.openNote = a.openNote == arg ? -1 : arg; break;
        case kNewsItem:
            if (arg >= 0 && arg < static_cast<int>(a.cat.news.size()) && a.cat.news[static_cast<std::size_t>(arg)].url.rfind("https://discord.com/", 0) == 0)
                Open(W(a.cat.news[static_cast<std::size_t>(arg)].url));
            break;
        case kPackPage:
            if (arg >= 0 && arg < static_cast<int>(a.cat.packs.size()) && a.cat.packs[static_cast<std::size_t>(arg)].url.rfind("https://www.nexusmods.com/", 0) == 0)
                Open(W(a.cat.packs[static_cast<std::size_t>(arg)].url));
            break;
        case kPackInstall: case kPackRemove: {
            if (arg < 0 || arg >= static_cast<int>(a.cat.packs.size())) break;
            const rl::Pack pack = a.cat.packs[static_cast<std::size_t>(arg)];
            const bool install = id == kPackInstall;
            a.busy = true;
            a.cancel = false;
            a.step = install ? "Downloading" : "Removing";
            a.frac = 0;
            WithEngine([pack, install](Engine& e) {
                const rl::Result r = install ? e.InstallPack(pack, Reporter()) : e.RemovePack(pack);
                Ui([r](App& a) {
                    a.busy = false;
                    Say(a, r.message, !r.ok);
                });
                Reload(false);
            });
            break;
        }
        case kToolCheck: {
            a.busy = true;
            a.step = "Checking your files";
            a.frac = 0.5;
            const std::string v = a.inst.version;
            const L::Switches sw = a.inst.sw;
            const rl::Catalogue cat = a.cat;
            WithEngine([v, sw, cat](Engine& e) {
                std::string error;
                const auto m = e.FetchManifest(v, error);
                const rl::Installed inst = e.ReadInstalled(&cat);
                const rl::PlanInfo pi = m ? e.MakePlan(*m, sw, inst) : rl::PlanInfo{};
                Ui([pi, m, error, v, sw](App& a) {
                    a.busy = false;
                    if (!m) return Say(a, "Could not check: " + error + ".", true);
                    const std::size_t n = pi.plan.fetch.size() + pi.plan.copy.size() + pi.plan.remove.size();
                    if (n == 0) return Say(a, "All " + std::to_string(pi.files) + " files are as " + v + " has them.");
                    Ask(a, "FILES TO PUT RIGHT", std::to_string(n) + " file(s) differ from " + v + "'s. Putting them right downloads " +
                                                     rl::Megabytes(pi.plan.fetchBytes) + "; what they are now goes into a backup.",
                        {{"PUT THEM RIGHT", [v, sw]() { InstallChecked(*g, v, sw); }}, {"NOT NOW", []() {}}});
                });
            });
            break;
        }
        case kToolBackups: a.tool = "backups"; Reload(false); break;
        case kToolCopies: a.tool = "copies"; Reload(false); break;
        case kBackupRow:
            if (arg >= 0 && arg < static_cast<int>(a.backups.size())) {
                const rl::Backup b = a.backups[static_cast<std::size_t>(arg)];
                Ask(a, "PUT BACK?", "The game folder goes back to how it was before " + b.to + " went in (" + b.at + "): " + b.from + ".",
                    {{"PUT BACK", [b]() {
                          g->busy = true;
                          g->step = "Putting back";
                          WithEngine([b](Engine& e) {
                              const rl::Result r = e.PutBack(b, Reporter());
                              Ui([r](App& a) {
                                  a.busy = false;
                                  a.selVersion.clear();
                                  a.settings.swSet = false;
                                  Say(a, r.message, !r.ok);
                              });
                              Reload(false);
                          });
                      }},
                     {"CANCEL", []() {}}});
            }
            break;
        case kCopyRow:
            if (arg >= 0 && arg < static_cast<int>(a.copies.size())) {
                const rl::ProgressCopy c = a.copies[static_cast<std::size_t>(arg)];
                Ask(a, "PUT THIS PROGRESS BACK?",
                    "Your progress goes back to how it was on " + c.at + ". What it is now is copied first, so this can be undone.",
                    {{"PUT IT BACK", [c]() {
                          WithEngine([c](Engine& e) {
                              const rl::Result r = e.RestoreProgress(c);
                              Ui([r](App& a) { Say(a, r.message, !r.ok); });
                              Reload(false);
                          });
                      }},
                     {"CANCEL", []() {}}});
            }
            break;
        case kToolLogs:
            a.busy = true;
            a.step = "Sending the logs";
            a.frac = 0.5;
            WithEngine([cat = a.cat](Engine& e) {
                std::string code;
                const rl::Result r = e.SendLogs(e.ReadInstalled(&cat), code);
                Ui([r, code](App& a) {
                    a.busy = false;
                    if (r.ok) Ask(a, "LOGS SENT", "Your code is " + code + ". Say it on the Discord with what happened, so it can be found.", {{"OK", []() {}}});
                    else Say(a, r.message, true);
                });
            });
            break;
        case kToolGame: case kFootGame: PickGameFolder(a); break;
        case kToolModsFolder:
            if (Engine::IsGameDir(a.game)) Open(a.game + L"\\RogueMercenaries\\mods");
            break;
        default: break;
    }
    Redraw();
}

// The game started from PLAY: watched until it closes, then a crash dump written meanwhile is offered to the logs.
void WatchGame(App& a) {
    if (a.playAt == 0) return;
    const bool running = Engine::GameRunning();
    if (running && !a.sawGame) {
        a.sawGame = true;
        a.message.clear();
        Redraw();
    } else if (!running && a.sawGame) {
        a.sawGame = false;
        const std::int64_t since = a.playAt;
        a.playAt = 0;
        WithEngine([since](Engine& e) {
            const std::wstring dump = e.CrashSince(since);
            Ui([dump](App& a) {
                if (dump.empty()) return;
                Ask(a, "THE GAME CRASHED",
                    "Rogue Mercenaries wrote a crash report as the game closed. Send the logs, so its makers can see what happened?",
                    {{"SEND LOGS", []() { Click(*g, kToolLogs, 0); }}, {"NO", []() {}}});
            });
        });
        Redraw();
    } else if (!running && static_cast<std::int64_t>(std::time(nullptr)) - a.playAt > 180) {
        a.playAt = 0;  // never seen in three minutes: Steam did not start it
    }
}

int HitTest(const App& a, int x, int y) {
    for (int i = static_cast<int>(a.hots.size()) - 1; i >= 0; --i)
        if (a.hots[static_cast<std::size_t>(i)].r.Contains(static_cast<REAL>(x), static_cast<REAL>(y))) return i;
    return -1;
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    App& a = *g;
    switch (msg) {
        case WM_RUN: {
            std::unique_ptr<std::function<void(App&)>> fn(reinterpret_cast<std::function<void(App&)>*>(lp));
            (*fn)(a);
            Redraw();
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            Paint(a, hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_NCHITTEST: {
            POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(hwnd, &pt);
            if (pt.y < kTop * a.s && HitTest(a, pt.x, pt.y) < 0 && !a.dialog) return HTCAPTION;
            return HTCLIENT;
        }
        case WM_MOUSEMOVE: {
            if (!a.tracking) {
                TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&t);
                a.tracking = true;
            }
            const int h = HitTest(a, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (h != a.hover) {
                a.hover = h;
                Redraw();
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            a.tracking = false;
            if (a.hover != -1) {
                a.hover = -1;
                Redraw();
            }
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, a.hover >= 0 ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_LBUTTONDOWN:
            a.pressed = HitTest(a, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            SetCapture(hwnd);
            return 0;
        case WM_LBUTTONUP: {
            ReleaseCapture();
            const int h = HitTest(a, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (h >= 0 && h == a.pressed) {
                const Hot hot = a.hots[static_cast<std::size_t>(h)];
                Click(a, hot.id, hot.arg);
            }
            a.pressed = -1;
            return 0;
        }
        case WM_MOUSEWHEEL: {
            POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(hwnd, &pt);
            if (pt.x > (kW - kSide) * a.s) {
                a.scroll = std::max(0.0f, a.scroll - GET_WHEEL_DELTA_WPARAM(wp) / 120.0f * 60.0f);
                Redraw();
            }
            return 0;
        }
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE && a.dialog) {
                a.dialog.reset();
                Redraw();
            }
            return 0;
        case WM_TIMER:
            WatchGame(a);
            if (!a.nonce.empty()) PollSignIn();
            if (a.started && !a.busy && GetTickCount() - a.lastReload > 10 * 60 * 1000) ReloadNow(a, true);  // the lists and news, every ten minutes
            return 0;
        case WM_DPICHANGED: {
            a.s = HIWORD(wp) / 96.0f;
            a.fonts.cache.clear();
            const RECT* r = reinterpret_cast<const RECT*>(lp);
            SetWindowPos(hwnd, nullptr, r->left, r->top, static_cast<int>(kW * a.s), static_cast<int>(kH * a.s), SWP_NOZORDER | SWP_NOACTIVATE);
            Redraw();
            return 0;
        }
        case WM_CLOSE:
            if (a.busy) {
                Ask(a, "STILL WORKING", "An install is under way. Closing now stops it; the game folder is put back as it was.",
                    {{"KEEP GOING", []() {}}, {"STOP AND CLOSE", []() {
                         g->cancel = true;
                         DestroyWindow(g->hwnd);
                     }}});
                Redraw();
                return 0;
            }
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY: PostQuitMessage(0); return 0;
        default: break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---- resources -----------------------------------------------------------------------------------------------------------

std::pair<const void*, DWORD> Resource(int id) {
    HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
    if (!r) return {nullptr, 0};
    HGLOBAL h = LoadResource(nullptr, r);
    return {LockResource(h), SizeofResource(nullptr, r)};
}

std::unique_ptr<Bitmap> ImageResource(int id) {
    const auto [data, size] = Resource(id);
    if (!data) return nullptr;
    IStream* s = SHCreateMemStream(static_cast<const BYTE*>(data), size);
    if (!s) return nullptr;
    std::unique_ptr<Bitmap> src(Bitmap::FromStream(s));
    std::unique_ptr<Bitmap> out;
    if (src && src->GetLastStatus() == Ok) {
        out = std::make_unique<Bitmap>(static_cast<INT>(src->GetWidth()), static_cast<INT>(src->GetHeight()), PixelFormat32bppPARGB);
        Graphics gr(out.get());
        gr.DrawImage(src.get(), 0, 0, static_cast<INT>(src->GetWidth()), static_cast<INT>(src->GetHeight()));
    }
    src.reset();
    s->Release();
    return out;
}

// The menus' icons: res/icons.png's strip (scripts/make_icons.py --launcher), the badges' row over the drawings' row, cut
// into one bitmap each for Icon(): icon i's badge at 2i, its drawing at 2i + 1.
void LoadIcons(App& a) {
    const std::unique_ptr<Bitmap> strip = ImageResource(IDR_ICONS);
    if (!strip) return;
    const INT n = static_cast<INT>(strip->GetHeight()) / 2;
    if (n <= 0) return;
    for (INT i = 0; i < static_cast<INT>(strip->GetWidth()) / n; ++i)
        for (INT row = 0; row < 2; ++row) a.icons.emplace_back(strip->Clone(Rect(i * n, row * n, n, n), PixelFormat32bppPARGB));
}

void LoadFonts(App& a) {
    a.fonts.pfc = std::make_unique<PrivateFontCollection>();
    for (int id : {IDR_FONT_ANTON, IDR_FONT_SEMI, IDR_FONT_MEDIUM, IDR_FONT_BOLD}) {
        const auto [data, size] = Resource(id);
        if (data) a.fonts.pfc->AddMemoryFont(data, static_cast<INT>(size));
    }
    const INT n = a.fonts.pfc->GetFamilyCount();
    std::vector<FontFamily> fams(static_cast<std::size_t>(std::max(n, 1)));
    INT found = 0;
    a.fonts.pfc->GetFamilies(n, fams.data(), &found);
    for (INT i = 0; i < found; ++i) {
        wchar_t name[LF_FACESIZE] = {};
        fams[static_cast<std::size_t>(i)].GetFamilyName(name);
        const std::wstring nm = name;
        auto keep = [&](std::unique_ptr<FontFamily>& slot) { slot.reset(fams[static_cast<std::size_t>(i)].Clone()); };
        if (nm.find(L"Anton") != std::wstring::npos) keep(a.fonts.display);
        else if (nm.find(L"SemiBold") != std::wstring::npos) keep(a.fonts.semi);
        else if (nm.find(L"Medium") != std::wstring::npos) keep(a.fonts.medium);
        else if (nm.find(L"Barlow") != std::wstring::npos) keep(a.fonts.bold);
    }
    if (!a.fonts.semi && a.fonts.bold) a.fonts.semi.reset(a.fonts.bold->Clone());
    if (!a.fonts.medium && a.fonts.semi) a.fonts.medium.reset(a.fonts.semi->Clone());
    if (!a.fonts.bold && a.fonts.semi) a.fonts.bold.reset(a.fonts.semi->Clone());
}

float SystemScale() {
    using GetDpiForSystemFn = UINT(WINAPI*)();
    if (auto fn = reinterpret_cast<GetDpiForSystemFn>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForSystem"))) return fn() / 96.0f;
    HDC dc = GetDC(nullptr);
    const float s = GetDeviceCaps(dc, LOGPIXELSX) / 96.0f;
    ReleaseDC(nullptr, dc);
    return s;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> args;
    for (int i = 1; i < argc; ++i) args.push_back(argv[i]);
    LocalFree(argv);
    const bool cli = std::find(args.begin(), args.end(), L"--cli") != args.end();
    const bool updated = std::find(args.begin(), args.end(), L"--updated") != args.end();
    for (std::size_t i = 0; i + 1 < args.size(); ++i) {
        if (args[i] == L"--data") g_dataArg = args[i + 1];
        if (args[i] == L"--server") g_serverArg = args[i + 1];
        if (args[i] == L"--game") g_gameArg = args[i + 1];
        if (args[i] == L"--tab") g_tabArg = args[i + 1];
    }
    if (cli) {
        // A pipe or file given by the caller is used as it is; a console of the caller's is attached to.
        const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
        if (out == nullptr || out == INVALID_HANDLE_VALUE || GetFileType(out) == FILE_TYPE_UNKNOWN) {
            if (AttachConsole(ATTACH_PARENT_PROCESS)) {
                FILE* f = nullptr;
                freopen_s(&f, "CONOUT$", "w", stdout);
            }
        }
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        return rl::RunCli(args);
    }

    // One launcher at a time.
    HANDLE single = CreateMutexW(nullptr, TRUE, L"RogueLauncher.Single");
    if (GetLastError() == ERROR_ALREADY_EXISTS && !updated) {
        if (HWND other = FindWindowW(L"RogueLauncher", nullptr)) {
            ShowWindow(other, SW_RESTORE);
            SetForegroundWindow(other);
        }
        return 0;
    }
    if (updated) {
        wchar_t self[MAX_PATH * 2] = {};
        GetModuleFileNameW(nullptr, self, MAX_PATH * 2);
        const std::wstring old = std::wstring(self) + L".old";
        for (int i = 0; i < 20 && !DeleteFileW(old.c_str()) && GetFileAttributesW(old.c_str()) != INVALID_FILE_ATTRIBUTES; ++i) Sleep(250);
    }

    using SetCtxFn = BOOL(WINAPI*)(HANDLE);
    if (auto fn = reinterpret_cast<SetCtxFn>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext")))
        fn(reinterpret_cast<HANDLE>(-4) /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */);
    else
        SetProcessDPIAware();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    GdiplusStartupInput gsi;
    ULONG_PTR gdiToken = 0;
    GdiplusStartup(&gdiToken, &gsi, nullptr);

    int code = 0;
    {
        App app;
        g = &app;
        app.s = SystemScale();
        if (g_tabArg == L"versions") app.tab = Tab::Versions;
        if (g_tabArg == L"mods") app.tab = Tab::Mods;
        if (g_tabArg == L"tools") app.tab = Tab::Tools;
        LoadFonts(app);
        app.hero = ImageResource(IDR_HERO);
        app.icon = ImageResource(IDR_ICON_PNG);
        LoadIcons(app);

        WNDCLASSEXW wc{sizeof(wc)};
        wc.style = CS_DROPSHADOW;
        wc.lpfnWndProc = WndProc;
        wc.hInstance = inst;
        wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(IDI_LAUNCHER));
        wc.hIconSm = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(IDI_LAUNCHER), IMAGE_ICON, 16, 16, 0));
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"RogueLauncher";
        RegisterClassExW(&wc);
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        // Too big for the screen (a Steam Deck's 1280x800 at 1.5x): smaller, everything with it.
        const float fit = std::min((work.right - work.left) / (kW + 20), (work.bottom - work.top) / (kH + 20));
        if (app.s > fit) app.s = std::max(0.6f, fit);
        const int w = static_cast<int>(kW * app.s), h = static_cast<int>(kH * app.s);
        app.hwnd = CreateWindowExW(WS_EX_APPWINDOW, L"RogueLauncher", L"Rogue Launcher", WS_POPUP | WS_MINIMIZEBOX | WS_SYSMENU,
                                   work.left + (work.right - work.left - w) / 2, work.top + (work.bottom - work.top - h) / 2, w, h, nullptr, nullptr,
                                   inst, nullptr);
        using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
        if (auto fn = reinterpret_cast<GetDpiForWindowFn>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"))) {
            const float ws = fn(app.hwnd) / 96.0f;
            if (ws > 0 && ws <= fit && std::abs(ws - app.s) > 0.01f) {
                app.s = ws;
                SetWindowPos(app.hwnd, nullptr, 0, 0, static_cast<int>(kW * app.s), static_cast<int>(kH * app.s), SWP_NOMOVE | SWP_NOZORDER);
            }
        }
        ShowWindow(app.hwnd, show);
        UpdateWindow(app.hwnd);
        SetTimer(app.hwnd, kTimer, 2000, nullptr);
        app.worker = std::thread(WorkerLoop);
        Startup(updated);

        MSG m;
        while (GetMessageW(&m, nullptr, 0, 0) > 0) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        code = static_cast<int>(m.wParam);
        {
            std::lock_guard<std::mutex> lock(app.mutex);
            app.quitting = true;
            app.cancel = true;
        }
        app.wake.notify_all();
        // A download under way stops at its next piece; an install puts the folder back. Waited for, ten seconds at most.
        const DWORD until = GetTickCount() + 10000;
        while (!app.workerDone && GetTickCount() < until) Sleep(50);
        if (!app.workerDone) ExitProcess(static_cast<UINT>(code));
        app.worker.join();
        g = nullptr;
    }
    GdiplusShutdown(gdiToken);
    CoUninitialize();
    if (single) CloseHandle(single);
    return code;
}
