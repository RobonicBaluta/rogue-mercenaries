// Enhanced Movement beside Project Bingo: the watch that keeps the three game calls both change for Enhanced Movement's
// check, then chains them (em_bingo_chain.h says why and how; the user, 2026-12-19: "Enhanced movement doesn't work with
// bingo project, something we can do?").
#include "em_bingo_chain.h"

#include <windows.h>

#include <intrin.h>

#include <string>
#include <vector>

#include "bingo_plugin.h"
#include "bingo_versions.h"
#include "late_hooks.h"
#include "log.h"
#include "memory.h"
#include "plugin_mods.h"
#include "shared_hooks.h"

namespace rmre5::embingo {
namespace {

constexpr std::uint8_t kAddEax = 0x05;   // add eax, imm32: how Bingo reaches the game's functions from the base it read
constexpr DWORD kFindModulesMs = 15000;  // another loader may start the two mods after this DLL
constexpr DWORD kWatchAfterMs = 600000;  // the watch's slow part (diagnostic only) stops 10 minutes after the start

Range ModuleRange(HMODULE module) {
    if (module == nullptr) return {};
    const auto base = reinterpret_cast<std::uintptr_t>(module);
    const auto nt = base + ReadOr<std::uint32_t>(base + 0x3C, 0);
    return {base, base + ReadOr<std::uint32_t>(nt + 0x50, 0)};
}

// The 32-bit word at `at` from `from` to `to`, only if it still holds `from`: the two mods' threads write these places too.
// The page stays writable after: putting its old protection back could fault another mod that has just made it writable to
// write there itself (Bingo makes it writable, writes the opcode and the distance, then puts its protection back).
// No C++ objects here (__try).
bool SwapWord(std::uintptr_t at, std::uint32_t from, std::uint32_t to) {
    DWORD old = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(at), sizeof(std::uint32_t), PAGE_EXECUTE_READWRITE, &old)) return false;
    bool ok = false;
    __try {
        ok = static_cast<std::uint32_t>(_InterlockedCompareExchange(reinterpret_cast<volatile long*>(at), static_cast<long>(to),
                                                                    static_cast<long>(from))) == from;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = false;
    }
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(at), sizeof(std::uint32_t));
    return ok;
}

struct Reach {
    std::uintptr_t at;      // its `add eax, imm32` in Bingo's module
    std::uintptr_t callee;  // the game's function it reaches
};

// The version's reaches (bingo_versions.h), each as it is in memory; empty when the version is not known.
std::vector<Reach> Reaches(const bingoversions::Version* v, std::uintptr_t base) {
    std::vector<Reach> out;
    if (v == nullptr) return out;
    out.push_back({base + v->messageReach, bingoversions::kMessageLookup});
    for (std::uintptr_t at : v->cameraReaches) out.push_back({base + at, bingoversions::kCameraUpdate});
    return out;
}

bool ReachHolds(const Reach& r) {
    return ReadOr<std::uint8_t>(r.at, 0) == kAddEax &&
           ReadOr<std::uint32_t>(r.at + 1, 0) == static_cast<std::uint32_t>(r.callee - bingoversions::kGameBase);
}

// All of Bingo's reaches of `callee` to `to`, or none: the ones written are taken back when one fails.
bool PointAll(const std::vector<Reach>& reaches, std::uintptr_t callee, std::uintptr_t to) {
    const auto game = static_cast<std::uint32_t>(callee - bingoversions::kGameBase);
    const auto em = static_cast<std::uint32_t>(to - bingoversions::kGameBase);
    std::vector<std::uintptr_t> wrote;
    int of = 0;
    for (const Reach& r : reaches) {
        if (r.callee != callee) continue;
        ++of;
        if (SwapWord(r.at + 1, game, em)) wrote.push_back(r.at);
    }
    if (static_cast<int>(wrote.size()) == of) return true;
    int back = 0;
    for (std::uintptr_t at : wrote) back += SwapWord(at + 1, em, game) ? 1 : 0;
    RM_LOGE("em+bingo: %zu of Project Bingo's %d reaches of the game's %08X could be pointed at Enhanced Movement's %08X: %d of "
            "those taken back",
            wrote.size(), of, static_cast<unsigned>(callee), static_cast<unsigned>(to), back);
    return false;
}

// Bingo's [Camera] SharedView (gigante\camera.ini, read by its own path; 0 when the file is not there, 1 as it ships).
int SharedView(HMODULE bingo) {
    std::wstring root = bingoplugin::Now().module == bingo ? bingoplugin::Now().root : std::wstring();
    if (root.empty()) {
        wchar_t exe[MAX_PATH] = {};
        const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
        root.assign(exe, n);
        const std::size_t slash = root.find_last_of(L"\\/");
        root.resize(slash == std::wstring::npos ? 0 : slash);
    }
    const std::wstring ini = root + L"\\" + std::wstring(bingoplugin::kArchives) + L"gigante\\camera.ini";
    return static_cast<int>(GetPrivateProfileIntW(L"Camera", L"SharedView", 0, ini.c_str()));
}

const char* EmSaid(pluginmods::EmHooks h) {
    switch (h) {
        case pluginmods::EmHooks::Installed: return "its log: hooks installed";
        case pluginmods::EmHooks::Off: return "its log: it turned itself off";
        default: return "its log said nothing";
    }
}

DWORD WINAPI Watch(LPVOID) {
    const std::wstring emDll(pluginmods::kEmDll), emLog(pluginmods::kEmLog), bingoDll(bingoplugin::kDll);
    HMODULE em = nullptr, bingo = nullptr;
    const DWORD found = GetTickCount();
    while (true) {
        em = GetModuleHandleW(emDll.c_str());
        bingo = GetModuleHandleW(bingoDll.c_str());
        if ((em != nullptr && bingo != nullptr) || GetTickCount() - found >= kFindModulesMs) break;
        Sleep(100);
    }
    if (em == nullptr || bingo == nullptr) return 0;  // not both: nothing of this to do

    const Range emRange = ModuleRange(em), bingoRange = ModuleRange(bingo);
    const std::uintptr_t base = bingoRange.lo;
    const auto nt = base + ReadOr<std::uint32_t>(base + 0x3C, 0);
    const bingoversions::Version* version = bingoversions::Find(ReadOr<std::uint32_t>(nt + 8, 0), ReadOr<std::uint32_t>(nt + 0x50, 0));
    const std::vector<Reach> reaches = Reaches(version, base);
    int holding = 0;
    for (const Reach& r : reaches) holding += ReachHolds(r) ? 1 : 0;
    const bool chainable = !reaches.empty() && holding == static_cast<int>(reaches.size());
    if (!chainable) {
        // Hands off: Bingo's own functions would lose their way on to the game half way (its look-at in the camera's view
        // reads what update_mount_view writes), so the two are left as they would be without this.
        RM_LOGW("em+bingo: Enhanced Movement (%08X) and Project Bingo (%08X, %s) both run, and %s: the calls are left as the two "
                "mods put them (Enhanced Movement turns itself off when Project Bingo patched first)",
                static_cast<unsigned>(emRange.lo), static_cast<unsigned>(base), version != nullptr ? version->name : "a version not known",
                version != nullptr ? (std::to_string(holding) + " of its " + std::to_string(reaches.size()) +
                                      " calls of the game's are as its row says").c_str()
                                   : "its calls of the game's are not known (scripts/bingo_offsets.py finds them)");
        return 0;
    }
    RM_LOGI("em+bingo: Enhanced Movement (%08X) and Project Bingo (%08X, %s) both run: the %zu game calls both change are kept for "
            "Enhanced Movement's check, then chained one after the other",
            static_cast<unsigned>(emRange.lo), static_cast<unsigned>(base), version->name, kSiteCount);
    if (SharedView(bingo) == 0) {
        // It takes the camera's call later then (_install_warning, in a run with El Gigante), only while it is the game's.
        RM_LOGW("em+bingo: Project Bingo's camera.ini has SharedView 0: it would take the camera's call in a run, which "
                "Enhanced Movement holds then, so Bingo's warning view stays off (SharedView 1, as it comes, is chained)");
    }

    // RE5 Photo Mode checks the camera's call too (0x00842911, 14 bytes; research/photo_mode_signatures.txt) and turns all its
    // hooks off when it differs, so when it runs the calls stay the game's until it has checked as well.
    const bool photoMode = GetModuleHandleW(sharedhooks::kPhotoModeModule) != nullptr;
    bool photoChecked = !photoMode;

    Arbiter arbiter(chainable);
    const DWORD start = GetTickCount();
    DWORD logReadAt = 0, saidAt = 0;
    bool settled = false, logReadOnce = false;
    int unchained = 0;  // chained calls whose write found another mod's call there
    pluginmods::EmHooks said = pluginmods::EmHooks::Unknown;
    while (true) {
        const DWORD ms = GetTickCount() - start;
        if (!settled && (!logReadOnce || ms - logReadAt >= 100)) {
            logReadOnce = true;
            logReadAt = ms;
            if (!pluginmods::EmFinished(said)) {
                said = pluginmods::EmHookState(latehooks::ModuleLog(emDll.c_str(), emLog.c_str()));
                if (pluginmods::EmFinished(said)) saidAt = ms;
            }
            if (!photoChecked && sharedhooks::PhotoModeChecked(latehooks::ModuleLog(sharedhooks::kPhotoModeModule, sharedhooks::kPhotoModeLog))) {
                photoChecked = true;
                RM_LOGI("em+bingo: RE5 Photo Mode has checked after %lu ms (it checks the camera's call too)", static_cast<unsigned long>(ms));
            }
            // A moment after its word: it may still be turning on what it hooked (as latehooks waits too).
            if (pluginmods::EmFinished(said) && ms - saidAt >= 500 && photoChecked) {
                settled = true;
                RM_LOGI("em+bingo: Enhanced Movement has checked after %lu ms (%s)", static_cast<unsigned long>(ms), EmSaid(said));
            } else if (ms >= pluginmods::kEmLimitMs) {
                settled = true;
                RM_LOGW("em+bingo: %s said nothing in %lu s: the calls are settled as they are",
                        pluginmods::EmFinished(said) ? "RE5 Photo Mode" : "Enhanced Movement",
                        static_cast<unsigned long>(pluginmods::kEmLimitMs / 1000));
            }
        }
        Seen now[kSiteCount];
        for (std::size_t i = 0; i < kSiteCount; ++i) {
            now[i] = Classify(kSites[i], ReadOr<std::uint8_t>(kSites[i].at, 0), ReadOr<std::uint32_t>(kSites[i].at + 1, 0), bingoRange,
                              emRange);
        }
        const EmWord word = !settled                              ? EmWord::Checking
                            : said == pluginmods::EmHooks::Off ? EmWord::Off
                                                               : EmWord::Checked;
        const Stage before = arbiter.stage();
        const Plan plan = arbiter.Step(now, word, ms, [&reaches](std::uintptr_t callee, std::uintptr_t to) {
            return PointAll(reaches, callee, to);
        });
        for (const std::string& note : plan.notes) RM_LOGI("em+bingo: %s", note.c_str());
        for (const SiteWrite& w : plan.sites) {
            const Site& s = kSites[w.site];
            if (ReadOr<std::uint8_t>(s.at, 0) != kCallOpcode || !SwapWord(s.at + 1, w.from, w.to)) {
                if (w.toBingoInChain) ++unchained;
                RM_LOGW("em+bingo: %08X (%s) changed while it was being written: left as it is", static_cast<unsigned>(s.at), s.what);
            }
        }
        if (arbiter.stage() == Stage::Watch && before != Stage::Watch) {
            RM_LOGI("em+bingo: settled after %lu ms: %d of %zu calls chained (the game -> Project Bingo -> Enhanced Movement -> the game)",
                    static_cast<unsigned long>(ms), arbiter.chained() - unchained, kSiteCount);
        }
        if (arbiter.stage() == Stage::Watch) {
            if (ms >= kWatchAfterMs) break;
            Sleep(1000);
        } else {
            Sleep(1);  // Bingo's patch is given back before Enhanced Movement's next look (it looks every 250 ms)
        }
    }
    return 0;
}

}  // namespace

void StartWatch() {
    if (HANDLE thread = CreateThread(nullptr, 0, &Watch, nullptr, 0, nullptr)) CloseHandle(thread);
}

}  // namespace rmre5::embingo
