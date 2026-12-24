// QOL Fixes held off in Rogue runs: the adapter's side of qol_limits.h (finding QOL.dll in the game, the game's code read and
// written under a guard, the log).
#include "qol_limits.h"

#include <windows.h>

#include <algorithm>
#include <mutex>
#include <string>
#include <vector>

#include "log.h"
#include "memory.h"

namespace rmre5::qollimits {
namespace {

std::mutex g_mutex;  // the game's tick and MOD SETTINGS' look (the same thread today; kept cheap)
Limiter g_limiter;
Module g_module;
std::string g_version;
bool g_looked = false;  // QOL.dll found and its header read
int g_wait = 0;         // ticks until the next look for it
std::vector<int> g_runNotHeld;  // the switches left on when the run began: not QOL's as it leaves them, or a write failed

struct GameMemory final : Memory {
    bool Read(std::uint32_t at, std::uint8_t* out, std::size_t n) override { return at >= 0x10000 && SafeCopy(out, at, n); }
    bool Write(std::uint32_t at, const std::uint8_t* bytes, std::size_t n) override {
        if (at < 0x10000) return false;
        auto* p = reinterpret_cast<void*>(static_cast<std::uintptr_t>(at));
        DWORD old = 0;
        if (!VirtualProtect(p, n, PAGE_EXECUTE_READWRITE, &old)) return false;
        const bool ok = SafeWrite(at, bytes, n);
        VirtualProtect(p, n, old, &old);
        FlushInstructionCache(GetCurrentProcess(), p, n);
        return ok;
    }
};

// QOL.dll in the game (the name it comes with and Enhanced Movement 4.0 loads): its place and version. False: not there.
bool Find() {
    if (g_looked) return true;
    if (g_wait-- > 0) return false;
    g_wait = 60;
    const HMODULE module = GetModuleHandleW(L"QOL.dll");
    if (module == nullptr) return false;
    const auto base = reinterpret_cast<std::uintptr_t>(module);
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS32 nt{};
    if (!SafeRead(base, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew <= 0 || dos.e_lfanew > 0x1000 ||
        !SafeRead(base + static_cast<std::uintptr_t>(dos.e_lfanew), nt) || nt.Signature != IMAGE_NT_SIGNATURE) {
        g_looked = true;
        g_version = "unreadable";
        RM_LOGW("qol: QOL.dll (QOL Fixes) is in the game but its headers could not be read; its switches are not limited in runs");
        return true;
    }
    const std::uint32_t linkTime = nt.FileHeader.TimeDateStamp, imageSize = nt.OptionalHeader.SizeOfImage;
    g_looked = true;
    g_version = VersionId(linkTime, imageSize);
    g_module = {static_cast<std::uint32_t>(base), imageSize, !KnownVersion(linkTime, imageSize).empty()};
    RM_LOGI("qol: QOL.dll (QOL Fixes) is in the game: version %s (%s, linked %08X, image %X at %08X); its game switches are held "
            "off in ranked runs",
            g_version.c_str(), g_module.known ? "checked" : "new to Rogue", static_cast<unsigned>(linkTime), static_cast<unsigned>(imageSize),
            static_cast<unsigned>(base));
    return true;
}

const char* StateWord(State s) { return s == State::On ? "on" : s == State::Off ? "off" : "NOT QOL'S"; }

}  // namespace

TickReport Drive(bool inRun) {
    std::lock_guard lock(g_mutex);
    if (!Find() || g_module.base == 0) return {};
    GameMemory mem;
    TickReport r = g_limiter.Tick(inRun, mem, g_module);
    if (r.began) {
        g_runNotHeld = r.failed;
        std::string states;
        for (int sw = 0; sw < kSwitches; ++sw) {
            const SwitchState& st = r.states[static_cast<std::size_t>(sw)];
            char odd[24] = "";
            if (st.state == State::Unknown) {
                std::snprintf(odd, sizeof(odd), " at %08X", static_cast<unsigned>(st.odd));
                g_runNotHeld.push_back(sw);
            }
            states += (sw == 0 ? "" : ", ") + std::string(kSwitchInfo[static_cast<std::size_t>(sw)].key) + " " + StateWord(st.state) + odd;
        }
        RM_LOGI("qol: in run: its switches: %s", states.c_str());
        RM_LOGI("qol: in run: holds %s off for the run (the game's own code back there)%s%s",
                r.taken.empty() ? "nothing" : Words(r.taken).c_str(), r.failed.empty() ? "" : "; NOT held (a write failed, left as QOL had it): ",
                Words(r.failed).c_str());
    }
    if (r.ended) {
        std::string left;
        for (const std::uint32_t at : r.leftChanged) {
            char buf[16];
            std::snprintf(buf, sizeof(buf), "%s%08X", left.empty() ? "" : ", ", static_cast<unsigned>(at));
            left += buf;
        }
        RM_LOGI("qol: in run: the run is over: QOL's switches are back as its QOL.ini says%s%s",
                left.empty() ? "" : "; changed meanwhile, left as they were: ", left.c_str());
    }
    return r;
}

Status Current() {
    std::lock_guard lock(g_mutex);
    Status s;
    s.loaded = g_looked;
    s.version = g_version;
    if (!g_looked || g_module.base == 0) return s;
    s.read = true;
    s.known = g_module.known;
    s.holding = g_limiter.Holding();
    if (s.holding) {  // the code shows the run's bytes now: what it holds off was on when the run began
        s.on = g_limiter.Taken();
        s.unknown = g_runNotHeld;
        std::sort(s.unknown.begin(), s.unknown.end());
        return s;
    }
    GameMemory mem;
    for (int sw = 0; sw < kSwitches; ++sw) {
        const State st = Survey(sw, mem, g_module).state;
        if (st == State::On) s.on.push_back(sw);
        if (st == State::Unknown) s.unknown.push_back(sw);
    }
    return s;
}

}  // namespace rmre5::qollimits
