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
    kToolLogs, kToolGame, kToolModsFolder, kBackupRow, kCopyRow, kDialogButton, kFootGame, kNexus, kSignInTester, kNoteItem,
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
    std::unique_ptr<Bitmap> hero, icon;
    DWORD lastReload = 0;
    std::atomic<bool> workerDone{false};
    // What the worker last told.
    rl::Catalogue cat;
    rl::Installed inst;
    bool started = false, connected = false;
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

struct Action {
    enum Kind { None, Play, Install, FindGame, Running } kind = None;
    std::string label, sub;
    bool calm = false;
};

Action MainAction(const App& a) {
    if (!a.started) return {Action::None, "STARTING", "", true};
    if (!Engine::IsGameDir(a.game)) return {Action::FindGame, "FIND THE GAME", "Pick the Resident Evil 5 folder"};
    if (a.sawGame) return {Action::Running, "PLAYING", "Resident Evil 5 is running", true};
    const std::string target = Target(a);
    const L::Switches sw = WantSwitches(a);
    if (target.empty()) {
        if (a.inst.any) return {Action::Play, "PLAY", a.connected ? "Starts Resident Evil 5 through Steam" : "Offline: plays what is installed", true};
        return {Action::None, a.connected ? "NOTHING TO INSTALL" : "OFFLINE", a.connected ? "The server lists no version yet" : a.cat.error, true};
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

void Fill(Graphics& gr, const RectF& r, const Color& c) {
    SolidBrush b(c);
    gr.FillRectangle(&b, r);
}

void Frame(App& a, Graphics& gr, const RectF& r, const Color& c, float w = 1) {
    Pen p(c, w * a.s);
    p.SetAlignment(PenAlignmentInset);
    gr.DrawRectangle(&p, r);
}

enum Align { kLeft, kCenter, kRight };

void Text(App& a, Graphics& gr, const std::string& s, Font* font, const Color& c, const RectF& r, Align h = kLeft, bool middle = false,
          bool wrap = false) {
    StringFormat fmt;
    fmt.SetAlignment(h == kLeft ? StringAlignmentNear : h == kCenter ? StringAlignmentCenter : StringAlignmentFar);
    fmt.SetLineAlignment(middle ? StringAlignmentCenter : StringAlignmentNear);
    fmt.SetTrimming(wrap ? StringTrimmingEllipsisWord : StringTrimmingEllipsisCharacter);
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

void AddHot(App& a, const RectF& r, int id, int arg = 0) { a.hots.push_back({r, id, arg}); }

bool Hovered(const App& a, int id, int arg = 0) {
    return a.hover >= 0 && a.hover < static_cast<int>(a.hots.size()) && a.hots[a.hover].id == id && a.hots[a.hover].arg == arg;
}

Color Lift(const Color& c, int by) {
    auto f = [by](BYTE v) { return static_cast<BYTE>(std::min(255, v + by)); };
    return Color(c.GetA(), f(c.GetR()), f(c.GetG()), f(c.GetB()));
}

// A button: filled, its label centred. `enabled` false: drawn dim and not clickable.
void Button(App& a, Graphics& gr, const RectF& r, const std::string& label, int id, int arg, const Color& fill, const Color& ink, bool enabled = true,
            int font = kBold, float px = 16) {
    const bool hov = enabled && Hovered(a, id, arg);
    Fill(gr, r, enabled ? (hov ? Lift(fill, 22) : fill) : Color(120, fill.GetR(), fill.GetG(), fill.GetB()));
    Text(a, gr, label, F(a, font, px), enabled ? ink : Color(160, ink.GetR(), ink.GetG(), ink.GetB()), r, kCenter, true);
    if (enabled) AddHot(a, r, id, arg);
}

void GhostButton(App& a, Graphics& gr, const RectF& r, const std::string& label, int id, int arg = 0, bool enabled = true, float px = 15) {
    const bool hov = enabled && Hovered(a, id, arg);
    Fill(gr, r, hov ? kRow : kCell);
    Frame(a, gr, r, hov ? kGold : kRule);
    Text(a, gr, label, F(a, kBold, px), enabled ? (hov ? kGold : kPaper) : kFaint, r, kCenter, true);
    if (enabled) AddHot(a, r, id, arg);
}

void Badge(App& a, Graphics& gr, float x, float y, const std::string& text, const Color& fill, const Color& ink, float* right = nullptr) {
    Font* f = F(a, kBold, 12.5f);
    const float w = TextWidth(gr, text, f) / a.s + 12;
    const RectF r = R(a, x, y, w, 19);
    Fill(gr, r, fill);
    Text(a, gr, text, f, ink, r, kCenter, true);
    if (right) *right = x + w;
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

std::string SwitchSummary(const L::Switches& sw) {
    std::string s;
    if (sw.unlocked) s += ", everything unlocked";
    if (sw.plugin) s += ", as a plugin";
    if (sw.fanMaps) s += ", fan maps on";
    return s;
}

// ---- the parts of the window ---------------------------------------------------------------------------------------------

void DrawTopBar(App& a, Graphics& gr) {
    Fill(gr, R(a, 0, 0, kW, kTop), kCell);
    Fill(gr, R(a, 0, kTop - 1, kW, 1), kRule);
    if (a.icon) gr.DrawImage(a.icon.get(), R(a, 16, 13, 28, 28));
    Text(a, gr, "ROGUE LAUNCHER", F(a, kDisplay, 21), kPaper, R(a, 54, 0, 200, kTop), kLeft, true);
    const char* names[] = {"PLAY", "VERSIONS", "MODS", "TOOLS"};
    float x = 240;
    for (int i = 0; i < 4; ++i) {
        Font* f = F(a, kBold, 17);
        const float w = TextWidth(gr, names[i], f) / a.s + 28;
        const RectF r = R(a, x, 0, w, kTop);
        const bool on = static_cast<int>(a.tab) == i, hov = Hovered(a, kTabPlay + i);
        Text(a, gr, names[i], f, on ? kGold : hov ? kPaper : kMuted, r, kCenter, true);
        if (on) Fill(gr, R(a, x + 10, kTop - 4, w - 20, 3), kGold);
        AddHot(a, r, kTabPlay + i);
        x += w;
    }
    // The account, then the window's buttons.
    const float right = kW - 96;
    std::string who = a.accountName.empty() ? "SIGN IN WITH DISCORD" : Upper(a.accountName) + (a.cat.isTester ? "  ·  BETA TESTER" : "");
    if (!a.nonce.empty()) who = "WAITING FOR DISCORD…";
    Font* f = F(a, kBold, 14.5f);
    const float w = TextWidth(gr, who, f) / a.s + 40;
    const RectF chip = R(a, right - w - 8, 12, w, 30);
    const bool hov = Hovered(a, kAccount);
    Fill(gr, chip, a.accountName.empty() ? (hov ? Lift(kBlurple, 20) : kBlurple) : (hov ? kRow : kPanel));
    if (!a.accountName.empty()) Frame(a, gr, chip, a.cat.isTester ? kGold : kRule);
    SolidBrush dot(a.accountName.empty() ? kPaper : a.cat.isTester ? kGold : kOlive);
    gr.FillEllipse(&dot, R(a, right - w + 4, 23, 8, 8));
    Text(a, gr, who, f, a.accountName.empty() ? Color(255, 255, 255, 255) : kPaper, R(a, right - w + 16, 12, w - 20, 30), kLeft, true);
    AddHot(a, chip, kAccount);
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
    Fill(gr, R(a, 0, kH - kFoot, kW, kFoot), kCell);
    Fill(gr, R(a, 0, kH - kFoot, kW, 1), kRule);
    const std::string game = Engine::IsGameDir(a.game) ? "Game: " + rl::Utf8(a.game) : "Game: not found yet";
    const RectF gr1 = R(a, 14, kH - kFoot, 640, kFoot);
    Text(a, gr, game, F(a, kMedium, 13.5f), Hovered(a, kFootGame) ? kPaper : kFaint, gr1, kLeft, true);
    AddHot(a, gr1, kFootGame);
    std::string right = std::string("Launcher ") + RL_VERSION + (a.connected ? "  ·  online" : a.started ? "  ·  offline" : "");
    if (rl::UnderWine()) right = "Steam Deck  ·  " + right;
    Text(a, gr, right, F(a, kMedium, 13.5f), a.connected ? kFaint : kRust, R(a, kW - 420, kH - kFoot, 406, kFoot), kRight, true);
}

// The right column: the version's changelog, then the Discord's news.
void DrawSide(App& a, Graphics& gr, const rl::VersionInfo* v) {
    const float x = kW - kSide, y = kTop, h = kH - kTop - kFoot;
    Fill(gr, R(a, x, y, kSide, h), kPanel);
    Fill(gr, R(a, x, y, 1, h), kRule);
    const RectF clip = R(a, x + 1, y, kSide - 1, h);
    gr.SetClip(clip);
    float cy = y + 22 - a.scroll;
    const float tx = x + 24, tw = kSide - 48;
    auto heading = [&](const std::string& t, const Color& c) {
        Text(a, gr, t, F(a, kDisplay, 21), c, R(a, tx, cy, tw, 30));
        cy += 34;
    };
    if (v) {
        heading("NEW IN " + v->version, kGold);
        float bx = tx;
        Badge(a, gr, bx, cy, v->channel == "tester" ? "TESTER BUILD" : "PUBLIC", v->channel == "tester" ? kRust : kOliveDark,
              v->channel == "tester" ? Color(255, 255, 245, 236) : kOlive, &bx);
        if (!v->date.empty()) Text(a, gr, v->date, F(a, kMedium, 14), kFaint, R(a, bx + 10, cy, 200, 19), kLeft, true);
        cy += 30;
        if (v->notes.empty()) {
            Text(a, gr, "Fixes and changes: the README in the game folder has them.", F(a, kMedium, 15.5f), kMuted, R(a, tx, cy, tw, 40), kLeft, false, true);
            cy += 44;
        }
        Font* f = F(a, kMedium, 15.5f);
        const float line = TextHeight(gr, "Ag", f, 1000 * a.s) / a.s;
        for (std::size_t i = 0; i < v->notes.size(); ++i) {
            // Each line folds at three lines of text; a click shows it whole.
            const auto& n = v->notes[i];
            const float full = TextHeight(gr, n, f, (tw - 14) * a.s) / a.s;
            const bool folds = full > line * 3.5f, open = a.openNote == static_cast<int>(i);
            const float hgt = folds && !open ? line * 3 : full;
            const RectF row = R(a, tx - 8, cy - 4, tw + 16, hgt + 8);
            const bool hov = folds && Hovered(a, kNoteItem, static_cast<int>(i));
            if (hov) Fill(gr, row, kRow);
            SolidBrush dot(open ? kRust : kGold);
            gr.FillRectangle(&dot, R(a, tx, cy + 8, 5, 5));
            Text(a, gr, n, f, hov ? Color(255, 255, 250, 240) : kPaper, R(a, tx + 14, cy, tw - 14, hgt + 2), kLeft, false, true);
            if (folds) AddHot(a, row, kNoteItem, static_cast<int>(i));
            cy += hgt + 10;
        }
        cy += 10;
    }
    if (!a.cat.news.empty()) {
        Fill(gr, R(a, tx, cy, tw, 1), kRule);
        cy += 16;
        heading("FROM THE DISCORD", kPaper);
        Font* f = F(a, kMedium, 15);
        for (std::size_t i = 0; i < a.cat.news.size(); ++i) {
            const auto& n = a.cat.news[i];
            const float hgt = std::min(TextHeight(gr, n.text, f, (tw - 24) * a.s) / a.s, 140.0f);
            const RectF card = R(a, tx, cy, tw, hgt + 44);
            const bool hov = Hovered(a, kNewsItem, static_cast<int>(i));
            Fill(gr, card, hov ? kRow : kCell);
            Frame(a, gr, card, hov ? kGold : kRule);
            Text(a, gr, n.at + "  ·  #announcements", F(a, kBold, 13), kDust, R(a, tx + 12, cy + 9, tw - 24, 18));
            Text(a, gr, n.text, f, kMuted, R(a, tx + 12, cy + 30, tw - 24, hgt + 4), kLeft, false, true);
            AddHot(a, card, kNewsItem, static_cast<int>(i));
            cy += hgt + 54;
        }
    } else if (!a.connected && a.started) {
        Text(a, gr, "Offline: the news comes back with the connection.", F(a, kMedium, 15), kFaint, R(a, tx, cy, tw, 40), kLeft, false, true);
    }
    const float total = cy + a.scroll - y + 20;
    if (total > h) {
        // More below (or above): the column fades out and a thin bar shows where the wheel has it.
        const float under = total - h - a.scroll;
        if (under > 1) {
            LinearGradientBrush fade(PointF(0, (y + h - 40) * a.s - 1), PointF(0, (y + h) * a.s + 1), Color(0, 0x1c, 0x12, 0x0b), kPanel);
            gr.FillRectangle(&fade, R(a, x + 1, y + h - 40, kSide - 1, 40));
        }
        const float bar = std::max(40.0f, h * h / total), at = y + (h - bar) * std::clamp(a.scroll / (total - h), 0.0f, 1.0f);
        Fill(gr, R(a, kW - 5, at + 4, 3, bar - 8), kRule);
    }
    gr.ResetClip();
    a.scroll = std::max(0.0f, std::min(a.scroll, total - h));
}

// A switch as a tile: its name, its state, what it means.
void SwitchTile(App& a, Graphics& gr, float x, float y, float w, const std::string& name, bool on, const std::string& onText, const std::string& offText,
                int id, bool enabled, const std::string& why = {}) {
    const RectF r = R(a, x, y, w, 62);
    const bool hov = enabled && Hovered(a, id);
    Fill(gr, r, on ? (hov ? Lift(kRust, 16) : kRust) : hov ? kRow : kCell);
    Frame(a, gr, r, on ? kRust : hov ? kGold : kRule);
    Text(a, gr, name, F(a, kBold, 13), on ? Color(230, 255, 236, 220) : kFaint, R(a, x + 12, y + 8, w - 24, 16));
    Text(a, gr, enabled ? (on ? onText : offText) : why, F(a, enabled ? kDisplay : kMedium, enabled ? 19.0f : 14.0f), on ? Color(255, 255, 245, 236) : enabled ? kPaper : kFaint,
         R(a, x + 12, y + 26, w - 24, 30), kLeft, false);
    if (enabled) AddHot(a, r, id);
}

void DrawProgressAndMessage(App& a, Graphics& gr, float x, float y, float w) {
    if (a.busy) {
        Fill(gr, R(a, x, y, w, 10), Color(255, 0x2c, 0x1a, 0x10));
        Fill(gr, R(a, x, y, static_cast<float>(w * std::clamp(a.frac, 0.0, 1.0)), 10), kGold);
        Text(a, gr, a.step + (a.detail.empty() ? "" : "  ·  " + a.detail), F(a, kMedium, 14.5f), kMuted, R(a, x, y + 16, w - 90, 20));
        if (a.step == "Downloading") GhostButton(a, gr, R(a, x + w - 80, y + 14, 80, 24), "STOP", kCancel, 0, true, 13);
    } else if (!a.message.empty()) {
        Text(a, gr, a.message, F(a, kSemi, 15.5f), a.messageBad ? Color(255, 0xff, 0xb4, 0xa0) : kOlive, R(a, x, y, w, 44), kLeft, false, true);
    }
}

void MainButton(App& a, Graphics& gr, float x, float y, float w) {
    const Action act = MainAction(a);
    const RectF r = R(a, x, y, w, 76);
    const bool enabled = !a.busy && act.kind != Action::None && act.kind != Action::Running;
    const bool hov = enabled && Hovered(a, kMain);
    const Color fill = act.calm ? kOliveDark : kGold, ink = act.calm ? Color(255, 0xea, 0xf7, 0xd8) : kInk;
    Fill(gr, r, a.busy ? kRow : hov ? Lift(fill, 22) : fill);
    if (a.busy) Frame(a, gr, r, kRule);
    Text(a, gr, a.busy ? Upper(a.step) : act.label, F(a, kDisplay, 29), a.busy ? kPaper : ink, R(a, x, y + 9, w, 38), kCenter);
    Text(a, gr, a.busy ? std::to_string(static_cast<int>(a.frac * 100)) + "%" : act.sub, F(a, kBold, 14.5f), a.busy ? kMuted : ink, R(a, x + 8, y + 48, w - 16, 20),
         kCenter);
    if (enabled) AddHot(a, r, kMain);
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
    LinearGradientBrush shade(PointF(-1, 0), PointF(area.Width * 0.78f + 1, 0), Color(250, 0x14, 0x0c, 0x07), Color(30, 0x14, 0x0c, 0x07));
    gr.FillRectangle(&shade, RectF(area.X, area.Y, area.Width * 0.78f, area.Height));
    Fill(gr, RectF(area.X + area.Width * 0.78f, area.Y, area.Width * 0.22f + 1, area.Height), Color(30, 0x14, 0x0c, 0x07));
    LinearGradientBrush low(PointF(0, area.Y + area.Height * 0.55f), PointF(0, area.Y + area.Height + 1), Color(0, 0x14, 0x0c, 0x07), Color(255, 0x14, 0x0c, 0x07));
    gr.FillRectangle(&low, RectF(area.X, area.Y + area.Height * 0.55f, area.Width, area.Height * 0.45f + 1));

    const float x = 44, cw = 380;
    float y = top + 34;
    Text(a, gr, "RESIDENT EVIL 5  ·  THE MERCENARIES", F(a, kSemi, 14.5f), kDust, R(a, x, y, 400, 20));
    y += 24;
    Text(a, gr, "ROGUE", F(a, kDisplay, 70), kGold, R(a, x - 3, y - 6, 420, 84));
    y += 72;
    Text(a, gr, "MERCENARIES", F(a, kDisplay, 46), kPaper, R(a, x - 2, y - 4, 420, 60));
    y += 62;
    Stripes(a, gr, R(a, x, y, 150, 7));
    y += 22;

    // What is installed.
    std::string installed = !Engine::IsGameDir(a.game) ? "No game folder yet"
                            : !a.inst.any            ? "Not installed in this game folder"
                            : a.inst.version.empty() ? "A version this launcher does not know"
                                                     : a.inst.version + (a.inst.channel == "tester" ? " tester build" : "") + SwitchSummary(a.inst.sw);
    Text(a, gr, "INSTALLED", F(a, kBold, 12.5f), kFaint, R(a, x, y, 200, 16));
    y += 17;
    Font* f = F(a, kSemi, 19);
    Text(a, gr, installed, f, kPaper, R(a, x, y, cw + 40, 26));
    const auto& list = WantList(a);
    if (a.inst.any && !list.empty()) {
        const float tw = std::min(TextWidth(gr, installed, f) / a.s, cw);
        if (a.inst.version == list.front().version) Badge(a, gr, x + tw + 10, y + 4, "NEWEST", kOliveDark, kOlive);
        else if (!a.inst.version.empty() && L::IsNewer(list.front().version, a.inst.version))
            Badge(a, gr, x + tw + 10, y + 4, list.front().version + " IS OUT", kRust, Color(255, 255, 245, 236));
    }
    if (a.inst.byHand && a.inst.any) {
        y += 26;
        Text(a, gr, "Copied in by hand: the launcher takes it over at the next install.", F(a, kMedium, 14), kMuted, R(a, x, y, cw + 60, 20));
    }
    y += 40;
    MainButton(a, gr, x, y, cw);
    y += 90;

    // The switches, as tiles (the user's note: "buttons instead of so many lines").
    const L::Switches sw = WantSwitches(a);
    const auto pit = a.plans.find(PlanKey(Target(a), sw));
    const bool fanKnown = pit != a.plans.end() && pit->second.known;
    const bool fanThere = !fanKnown || pit->second.fanMaps;
    const float tw = (cw - 16) / 3;
    const bool can = !a.busy && Engine::IsGameDir(a.game);
    SwitchTile(a, gr, x, y, tw, "PROGRESS", sw.unlocked, "UNLOCKED", "MY OWN", kSwUnlocked, can);
    SwitchTile(a, gr, x + tw + 8, y, tw, "LOADS AS", sw.plugin, "PLUGIN", "DINPUT8.DLL", kSwPlugin, can);
    SwitchTile(a, gr, x + 2 * (tw + 8), y, tw, "FAN-MADE MAPS", sw.fanMaps && fanThere, "ON", "OFF", kSwFan, can && fanThere, "not in this one");
    y += 76;
    DrawProgressAndMessage(a, gr, x, y, cw + 40);
    DrawSide(a, gr, a.cat.Find(Target(a)) ? a.cat.Find(Target(a)) : (a.inst.version.empty() ? nullptr : a.cat.Find(a.inst.version)));
}

void PageHeading(App& a, Graphics& gr, const std::string& title, const std::string& sub, float& y) {
    Text(a, gr, title, F(a, kDisplay, 34), kGold, R(a, 40, y, 640, 44));
    y += 44;
    if (!sub.empty()) {
        const float h = TextHeight(gr, sub, F(a, kMedium, 15.5f), 640 * a.s) / a.s;
        Text(a, gr, sub, F(a, kMedium, 15.5f), kMuted, R(a, 40, y, 650, h + 4), kLeft, false, true);
        y += h + 14;
    }
}

void DrawVersions(App& a, Graphics& gr) {
    Fill(gr, R(a, 0, kTop, kW - kSide, kH - kTop - kFoot), kBg);
    float y = kTop + 24;
    PageHeading(a, gr, "VERSIONS", "The newest five of each list. Pick one: going back is as quick as going forward, and only the files that differ come down.", y);
    const std::string ch = WantChannel(a);
    if (a.cat.isTester) {
        // Two halves of one switch: the list shown is filled in its own colour.
        auto half = [&](float hx, float hw, const char* label, int id, bool on, const Color& fill) {
            const RectF r = R(a, hx, y, hw, 36);
            const bool hov = !on && Hovered(a, id);
            Fill(gr, r, on ? fill : hov ? kRow : kCell);
            Text(a, gr, label, F(a, kBold, 15), on ? Color(255, 255, 245, 236) : hov ? kGold : kMuted, r, kCenter, true);
            if (!on) AddHot(a, r, id);
        };
        half(40, 170, "PUBLIC", kChannelPublic, ch == "public", kOliveDark);
        half(210, 170, "TESTER BUILDS", kChannelTester, ch == "tester", kRust);
        Frame(a, gr, R(a, 40, y, 340, 36), kRule);
        y += 52;
    } else if (a.cat.testerCount > 0) {
        const RectF r = R(a, 40, y, 640, 34);
        const bool hov = Hovered(a, kSignInTester);
        Fill(gr, r, hov ? kRow : kCell);
        Frame(a, gr, r, hov ? kGold : kRule);
        Text(a, gr, a.accountName.empty() ? "Beta Tester? Sign in with Discord for the tester builds." : "Tester builds are for the Discord's Beta Testers.",
             F(a, kSemi, 15), kDust, R(a, 52, y, 620, 34), kLeft, true);
        if (a.accountName.empty()) AddHot(a, r, kSignInTester);
        y += 50;
    }
    const auto& list = WantList(a);
    const std::string target = Target(a);
    const float tw = 206, th = 112, gap = 11;
    for (std::size_t i = 0; i < list.size(); ++i) {
        const auto& v = list[i];
        const float tx = 40 + (i % 3) * (tw + gap), ty = y + (i / 3) * (th + gap);
        const RectF r = R(a, tx, ty, tw, th);
        const bool sel = v.version == target, hov = Hovered(a, kVersionTile, static_cast<int>(i));
        Fill(gr, r, sel ? kRow : hov ? kPanel : kCell);
        Frame(a, gr, r, sel ? kGold : hov ? kMuted : kRule, sel ? 2.0f : 1.0f);
        Text(a, gr, v.version, F(a, kDisplay, 32), sel ? kGold : kPaper, R(a, tx + 14, ty + 8, tw - 28, 42));
        Text(a, gr, v.date, F(a, kMedium, 13.5f), kFaint, R(a, tx + 14, ty + 52, tw - 28, 18));
        std::string state;
        Color sc = kMuted;
        if (v.version == a.inst.version) {
            state = "INSTALLED";
            sc = kOlive;
        } else {
            const auto p = a.plans.find(PlanKey(v.version, WantSwitches(a)));
            state = p == a.plans.end() || !p->second.known ? (i == 0 ? "NEWEST" : "") : p->second.bytes ? "DOWNLOADS " + Upper(rl::Megabytes(p->second.bytes)) : "NOTHING TO DOWNLOAD";
            if (i == 0 && state.empty()) state = "NEWEST";
        }
        Text(a, gr, state, F(a, kBold, 13.5f), sc, R(a, tx + 14, ty + 78, tw - 28, 20));
        AddHot(a, r, kVersionTile, static_cast<int>(i));
    }
    if (list.empty())
        Text(a, gr, a.connected ? "Nothing on this list yet." : "Offline: the lists come back with the connection.", F(a, kMedium, 16), kFaint,
             R(a, 40, y, 600, 30));
    y += ((list.size() + 2) / 3) * (th + gap) + 12;
    MainButton(a, gr, 40, y, 400);
    DrawProgressAndMessage(a, gr, 458, y + 4, 240);
    DrawSide(a, gr, a.cat.Find(target));
}

void DrawMods(App& a, Graphics& gr) {
    Fill(gr, R(a, 0, kTop, kW - kSide, kH - kTop - kFoot), kBg);
    float y = kTop + 24;
    PageHeading(a, gr, "WEAPON PACKS",
                "Their makers said yes to these coming with Rogue Mercenaries. Each one gives its guns a new look in your runs; "
                "the mod finds them in its mods folder.",
                y);
    if (a.cat.packs.empty()) {
        Text(a, gr, a.connected ? "No packs on the server yet." : "Offline: the packs come back with the connection.", F(a, kMedium, 16), kFaint, R(a, 40, y, 600, 30));
    }
    const float tw = 324, th = 120, gap = 12;
    for (std::size_t i = 0; i < a.cat.packs.size(); ++i) {
        const auto& p = a.cat.packs[i];
        const float tx = 40 + (i % 2) * (tw + gap), ty = y + (i / 2) * (th + gap);
        const RectF r = R(a, tx, ty, tw, th);
        const int state = i < a.packStates.size() ? a.packStates[i] : 0;
        Fill(gr, r, kCell);
        Frame(a, gr, r, state == 2 ? kOliveDark : kRule);
        const RectF title = R(a, tx + 14, ty + 10, tw - 28, 26);
        Text(a, gr, Upper(p.name), F(a, kDisplay, 19), Hovered(a, kPackPage, static_cast<int>(i)) ? kGold : kPaper, title);
        AddHot(a, title, kPackPage, static_cast<int>(i));
        Text(a, gr, "by " + p.author, F(a, kMedium, 13.5f), kDust, R(a, tx + 14, ty + 36, tw - 28, 18));
        std::string guns;
        for (const auto& gname : p.guns) guns += (guns.empty() ? "" : ", ") + gname;
        Text(a, gr, guns, F(a, kMedium, 14), kMuted, R(a, tx + 14, ty + 56, tw - 28, 20));
        const RectF b = R(a, tx + 14, ty + 82, 150, 28);
        if (state == 2) {
            Text(a, gr, "INSTALLED", F(a, kBold, 14), kOlive, R(a, tx + 176, ty + 82, 140, 28), kLeft, true);
            GhostButton(a, gr, b, "REMOVE", kPackRemove, static_cast<int>(i), !a.busy, 14);
        } else if (state == 1) {
            Text(a, gr, "Found in your mods folder", F(a, kSemi, 14.5f), kOlive, R(a, tx + 14, ty + 82, tw - 28, 28), kLeft, true);
        } else {
            Button(a, gr, b, "INSTALL  ·  " + rl::Megabytes(p.Bytes()), kPackInstall, static_cast<int>(i), kGold, kInk, !a.busy && Engine::IsGameDir(a.game), kBold, 14);
        }
    }
    y += ((a.cat.packs.size() + 1) / 2) * (th + gap);
    DrawProgressAndMessage(a, gr, 40, y + 4, 660);
    // The side: skins.
    const float x = kW - kSide, h = kH - kTop - kFoot;
    Fill(gr, R(a, x, kTop, kSide, h), kPanel);
    Fill(gr, R(a, x, kTop, 1, h), kRule);
    float cy = kTop + 22;
    Text(a, gr, "SKINS AND COSTUMES", F(a, kDisplay, 21), kGold, R(a, x + 24, cy, kSide - 48, 30));
    cy += 36;
    const std::string t = "Costume mods stay on their makers' pages: get them from Nexus Mods and drop the download in the mods folder's "
                          "Skins folder, or open MOD SETTINGS in the game, which lists every one the mod knows with its page.";
    const float th2 = TextHeight(gr, t, F(a, kMedium, 15.5f), (kSide - 48) * a.s) / a.s;
    Text(a, gr, t, F(a, kMedium, 15.5f), kMuted, R(a, x + 24, cy, kSide - 48, th2 + 4), kLeft, false, true);
    cy += th2 + 18;
    GhostButton(a, gr, R(a, x + 24, cy, kSide - 48, 36), "OPEN THE MODS FOLDER", kToolModsFolder, 0, Engine::IsGameDir(a.game));
}

void ToolTile(App& a, Graphics& gr, float x, float y, float w, float h, const std::string& title, const std::string& text, const std::string& button, int id,
              bool enabled) {
    const RectF r = R(a, x, y, w, h);
    Fill(gr, r, kCell);
    Frame(a, gr, r, a.tool.size() && ((a.tool == "backups" && id == kToolBackups) || (a.tool == "copies" && id == kToolCopies)) ? kGold : kRule);
    Text(a, gr, title, F(a, kDisplay, 19), kPaper, R(a, x + 14, y + 10, w - 28, 26));
    Text(a, gr, text, F(a, kMedium, 14), kMuted, R(a, x + 14, y + 38, w - 28, h - 84), kLeft, false, true);
    GhostButton(a, gr, R(a, x + 14, y + h - 40, w - 28, 30), button, id, 0, enabled, 14);
}

void DrawTools(App& a, Graphics& gr) {
    Fill(gr, R(a, 0, kTop, kW - kSide, kH - kTop - kFoot), kBg);
    float y = kTop + 24;
    PageHeading(a, gr, "TOOLS", "", y);
    const bool game = Engine::IsGameDir(a.game), free = !a.busy;
    const float tw = 214, th = 150, gap = 11;
    ToolTile(a, gr, 40, y, tw, th, "CHECK FILES", "Every file of the installed version, checked. A changed or missing one is put right.", "CHECK", kToolCheck,
             free && game && a.inst.any && !a.inst.version.empty());
    ToolTile(a, gr, 40 + tw + gap, y, tw, th, "PUT BACK", "Each install keeps the files it replaced. Put the folder back as it was before one.",
             "SHOW THE LAST THREE", kToolBackups, free && game);
    ToolTile(a, gr, 40 + 2 * (tw + gap), y, tw, th, "PROGRESS COPIES",
             "Your progress is copied before every install: the last ten. Put one back if a version spoiled it.", "SHOW THE COPIES", kToolCopies, free);
    y += th + gap;
    ToolTile(a, gr, 40, y, tw, th, "SEND LOGS", "Something went wrong? Your logs go to the mod's makers; say the code you get on Discord.", "SEND LOGS", kToolLogs,
             free);
    ToolTile(a, gr, 40 + tw + gap, y, tw, th, "GAME FOLDER", game ? rl::Utf8(a.game) : "Not found yet.", "CHANGE", kToolGame, free);
    ToolTile(a, gr, 40 + 2 * (tw + gap), y, tw, th, "MODS FOLDER", "Where skins, guns, enemies and the fans' maps go: one folder each.", "OPEN", kToolModsFolder,
             game);
    y += th + gap + 6;
    DrawProgressAndMessage(a, gr, 40, y, 660);

    // The side: the list a tile opened.
    const float x = kW - kSide, h = kH - kTop - kFoot;
    Fill(gr, R(a, x, kTop, kSide, h), kPanel);
    Fill(gr, R(a, x, kTop, 1, h), kRule);
    float cy = kTop + 22;
    auto row = [&](const std::string& top, const std::string& sub, int id, int arg) {
        const RectF r = R(a, x + 24, cy, kSide - 48, 58);
        const bool hov = Hovered(a, id, arg);
        Fill(gr, r, hov ? kRow : kCell);
        Frame(a, gr, r, hov ? kGold : kRule);
        Text(a, gr, top, F(a, kBold, 15), kPaper, R(a, x + 36, cy + 8, kSide - 72, 20));
        Text(a, gr, sub, F(a, kMedium, 13.5f), kMuted, R(a, x + 36, cy + 30, kSide - 72, 20));
        AddHot(a, r, id, arg);
        cy += 66;
    };
    if (a.tool == "backups") {
        Text(a, gr, "PUT BACK", F(a, kDisplay, 21), kGold, R(a, x + 24, cy, kSide - 48, 30));
        cy += 38;
        if (a.backups.empty()) Text(a, gr, "No installs yet.", F(a, kMedium, 15), kFaint, R(a, x + 24, cy, kSide - 48, 24));
        for (std::size_t i = 0; i < a.backups.size(); ++i)
            row("Before " + a.backups[i].to + "  ·  " + a.backups[i].at, "Back to " + a.backups[i].from + " (" + std::to_string(a.backups[i].files) + " files)",
                kBackupRow, static_cast<int>(i));
    } else if (a.tool == "copies") {
        Text(a, gr, "PROGRESS COPIES", F(a, kDisplay, 21), kGold, R(a, x + 24, cy, kSide - 48, 30));
        cy += 38;
        if (a.copies.empty()) Text(a, gr, "No copies yet: the first comes with the first install.", F(a, kMedium, 15), kFaint, R(a, x + 24, cy, kSide - 48, 24));
        for (std::size_t i = 0; i < a.copies.size(); ++i)
            row(a.copies[i].at, a.copies[i].why.empty() ? std::to_string(a.copies[i].files) + " files" : a.copies[i].why, kCopyRow, static_cast<int>(i));
    } else {
        Text(a, gr, "WHERE THINGS ARE", F(a, kDisplay, 21), kGold, R(a, x + 24, cy, kSide - 48, 30));
        cy += 38;
        const std::string t = "Backups and progress copies stay on this PC, in your AppData\\Local\\RogueLauncher folder. The mod's own progress is "
                              "in AppData\\Local\\RogueMercenaries. Nothing here touches the game's own files.";
        const float th2 = TextHeight(gr, t, F(a, kMedium, 15), (kSide - 48) * a.s) / a.s;
        Text(a, gr, t, F(a, kMedium, 15), kMuted, R(a, x + 24, cy, kSide - 48, th2 + 4), kLeft, false, true);
    }
}

void DrawDialog(App& a, Graphics& gr) {
    if (!a.dialog) return;
    a.hots.clear();  // only the dialog's buttons answer
    SolidBrush dim(Color(170, 0, 0, 0));
    gr.FillRectangle(&dim, R(a, 0, 0, kW, kH));
    const float w = 520;
    const float th = TextHeight(gr, a.dialog->text, F(a, kMedium, 16), (w - 56) * a.s) / a.s;
    const float h = 128 + th;
    const float x = (kW - w) / 2, y = (kH - h) / 2;
    Fill(gr, R(a, x, y, w, h), kPanel);
    Frame(a, gr, R(a, x, y, w, h), kGold);
    Stripes(a, gr, R(a, x, y, w, 6));
    Text(a, gr, a.dialog->title, F(a, kDisplay, 24), kGold, R(a, x + 28, y + 22, w - 56, 34));
    Text(a, gr, a.dialog->text, F(a, kMedium, 16), kPaper, R(a, x + 28, y + 60, w - 56, th + 6), kLeft, false, true);
    float bx = x + w - 28;
    for (int i = static_cast<int>(a.dialog->buttons.size()) - 1; i >= 0; --i) {
        const std::string& label = a.dialog->buttons[static_cast<std::size_t>(i)].first;
        const float bw = TextWidth(gr, label, F(a, kBold, 15)) / a.s + 36;
        bx -= bw;
        if (i == 0) Button(a, gr, R(a, bx, y + h - 54, bw, 36), label, kDialogButton, i, kGold, kInk);
        else GhostButton(a, gr, R(a, bx, y + h - 54, bw, 36), label, kDialogButton, i);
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
        Frame(a, gr, RectF(0, 0, static_cast<REAL>(w), static_cast<REAL>(h)), Color(255, 0x5a, 0x3a, 0x26));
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
    const rl::Catalogue snapshot = a.cat;
    WithEngine([catalogueToo, snapshot](Engine& e) {
        rl::Catalogue cat = snapshot;
        if (catalogueToo) cat = e.FetchCatalogue();
        const std::string account = e.name;
        Ui([cat, account, catalogueToo](App& a) {
            if (catalogueToo) {
                a.cat = cat;
                a.connected = cat.loaded;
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
        const std::string account = e.name;
        Ui([s, account, updated](App& a) {
            a.settings = s;
            a.game = s.game;
            a.accountName = account;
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
        Ui([cat](App& a) {
            a.cat = cat;
            a.connected = cat.loaded;
            if (!cat.loaded) Say(a, "Offline: " + cat.error + ". What is installed still plays.", true);
        });
        Reload(false);
        if (cat.loaded && !e.token.empty()) e.CheckIn(e.ReadInstalled(&cat));
    });
}

void PickGameFolder(App& a) {
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return;
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    dlg->SetTitle(L"The Resident Evil 5 folder (the one with re5dx9.exe)");
    if (SUCCEEDED(dlg->Show(a.hwnd))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                const std::wstring dir = path;
                CoTaskMemFree(path);
                if (Engine::IsGameDir(dir)) {
                    a.settings.game = dir;
                    a.game = dir;
                    WithEngine([](Engine& e) { e.SaveSettings(); });
                    Say(a, "Game folder set.");
                    Reload(false);
                } else {
                    Say(a, "That folder has no re5dx9.exe: pick the folder Steam installed Resident Evil 5 in.", true);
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
    Open(W(a.settings.server.empty() ? std::string(rl::kDefaultServer) + "/login/start?n=" + a.nonce
                                     : a.settings.server + "/login/start?n=" + a.nonce));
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
        case kAccount: case kSignInTester: SignIn(a); break;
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
