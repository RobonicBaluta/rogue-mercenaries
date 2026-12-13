// The game's Resource heap: more room at start-up, and how full it is. See resource_heap.h and resource_heap_plan.h.

#include "resource_heap.h"

#include <windows.h>

#include <MinHook.h>

#include <atomic>
#include <cstdint>
#include <cstring>

#include "log.h"
#include "memory.h"
#include "re5_layout.h"
#include "resource_heap_plan.h"

namespace rmre5::resourceheap {
namespace {

// Steam build 11465250 (research/resource-heap.md). Kept here, not in re5_layout.h's signature table: the check runs in
// DllMain and at the game's first start-up calls, long before engine.cpp reads that table.
constexpr std::uintptr_t kSettings = 0x010E3F10;         // the ten heap sizes in MB (.data, packed on disk)
constexpr std::uintptr_t kResourceSetting = 0x010E3F18;  // the Resource heap's (140)
constexpr std::uintptr_t kFnHeapSetup = 0x0077DE90;      // sMain's heap set-up: reads the ten, makes the heaps
constexpr std::uintptr_t kResourceHeap = 0x011AF2C0;     // the Resource heap, null until the set-up made it
constexpr std::uintptr_t kThreadedFlag = 0x01249C2F;     // a heap with flag 4 locks while this byte is set
// The set-up's first instructions: mov eax,[0x010E3F10]; shl eax,0x14; sub esp,0xC; push esi; mov esi,ecx;
// mov [esi+0x103FC],eax; mov edx,[0x010E3F14]; shl edx,0x14; mov [esi+0x10400],edx; mov eax,[0x010E3F18]; shl eax,0x14;
// mov [esi+0x10404],eax (the Resource heap's size).
constexpr unsigned char kSetupBytes[] = {0xA1, 0x10, 0x3F, 0x0E, 0x01, 0xC1, 0xE0, 0x14, 0x83, 0xEC, 0x0C, 0x56, 0x8B, 0xF1,
                                         0x89, 0x86, 0xFC, 0x03, 0x01, 0x00, 0x8B, 0x15, 0x14, 0x3F, 0x0E, 0x01, 0xC1, 0xE2,
                                         0x14, 0x89, 0x96, 0x00, 0x04, 0x01, 0x00, 0xA1, 0x18, 0x3F, 0x0E, 0x01, 0xC1, 0xE0,
                                         0x14, 0x89, 0x86, 0x04, 0x04, 0x01, 0x00};
// The heap's alloc (vtable +0x14, 0x006DABF0): push ecx/ebx/ebp/esi; mov esi,ecx; movzx eax,word [esi+0x1A]; test al,2 ...
// (the layout below: +0x04 bytes in use, +0x0C its size, +0x1A flags, +0x20 its lock, +0x3C the first bucket node).
constexpr std::uintptr_t kFnHeapAlloc = 0x006DABF0;
constexpr unsigned char kAllocBytes[] = {0x51, 0x53, 0x55, 0x56, 0x8B, 0xF1, 0x0F, 0xB7, 0x46, 0x1A, 0xA8, 0x02,
                                         0x57, 0x89, 0x74, 0x24, 0x10, 0x75, 0x0D, 0xA8, 0x04, 0x74, 0x13, 0x80};
constexpr std::uintptr_t kHeapUsed = 0x04;
constexpr std::uintptr_t kHeapSize = 0x0C;
constexpr std::uintptr_t kHeapFlags = 0x1A;
constexpr std::uintptr_t kHeapLock = 0x20;
constexpr std::uintptr_t kHeapFirstNode = 0x3C;
constexpr std::uint32_t kMaxFreeSteps = 200000;

enum State : int {
    kNotTried = 0,
    kWaiting,       // the game's code or its settings still packed (or a check in progress elsewhere)
    kGrown,         // the setting was raised before the heaps were made
    kLeftTwoGb,     // 2 GB: left as the game has it
    kLeftChanged,   // the settings are not the game's, seen once the game is surely unpacked (or the heaps made)
    kTooLate,       // the heaps were made before the mod saw the unpacked settings
    kNotThisBuild,  // another re5dx9.exe
    kWriteFailed,   // the setting could not be written
    kNoSetup,       // the set-up's code was not found once the game is surely unpacked (another mod's change there?)
};

std::atomic<int> g_state{kNotTried};
std::atomic<int> g_deciding{0};
std::atomic<bool> g_hookFailed{false};
std::uint64_t g_top = 0;
std::uint32_t g_seen[10] = {};
void* g_timeTarget = nullptr;
void* g_commandTarget = nullptr;
using TimeFn = void(WINAPI*)(LPFILETIME);
using CommandFn = LPSTR(WINAPI*)();
TimeFn g_origTime = nullptr;
CommandFn g_origCommand = nullptr;
std::atomic<std::uint32_t> g_peak{0};
std::atomic<bool> g_watching{false};

bool CodeMatches(std::uintptr_t va, const unsigned char* bytes, std::size_t size) {
    unsigned char now[64] = {};
    return size <= sizeof(now) && SafeCopy(now, va, size) && std::memcmp(now, bytes, size) == 0;
}

bool SetupCodeThere() { return CodeMatches(kFnHeapSetup, kSetupBytes, sizeof(kSetupBytes)); }

bool HeapMade() { return ReadOr<std::uint32_t>(kResourceHeap, 0) != 0; }

bool WriteSetting(std::uint32_t mb) {
    DWORD old = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(kResourceSetting), sizeof(mb), PAGE_READWRITE, &old)) return false;
    const bool ok = SafeStore(kResourceSetting, mb);
    DWORD ignored = 0;
    VirtualProtect(reinterpret_cast<void*>(kResourceSetting), sizeof(mb), old, &ignored);
    return ok && ReadOr<std::uint32_t>(kResourceSetting, 0) == mb;
}

// The decision: the state it ends in, or kWaiting while it cannot be sure. The packer writes the game in chunks, so the
// set-up's code can be there while its settings (another section) are still packed or zero: settings that are not the
// game's are only final once the game is surely unpacked (`final`: the mod's start, after engine::VerifySignatures) or the
// heaps are made. No logging (it runs in the game's first calls, before the log is open).
int Decide(bool final) {
    if (!SetupCodeThere()) return final ? kNoSetup : kWaiting;
    std::uint32_t settings[10] = {};
    if (!SafeCopy(settings, kSettings, sizeof(settings))) return final ? kNoSetup : kWaiting;
    std::memcpy(g_seen, settings, sizeof(settings));
    const Plan plan = PlanFor(settings, g_top);
    if (HeapMade()) return plan == Plan::LeaveChanged ? kLeftChanged : plan == Plan::LeaveTwoGigabytes ? kLeftTwoGb : kTooLate;
    switch (plan) {
        case Plan::LeaveChanged: return final ? kLeftChanged : kWaiting;
        case Plan::LeaveTwoGigabytes: return kLeftTwoGb;
        case Plan::Grow: break;
    }
    return WriteSetting(kModResourceMb) ? kGrown : kWriteFailed;
}

// One thread decides; the others go on (the game's main thread is the one that matters: its first start-up calls).
void TryDecide(bool final) {
    if (g_state.load(std::memory_order_acquire) != kWaiting) return;
    int idle = 0;
    if (!g_deciding.compare_exchange_strong(idle, 1)) return;
    if (g_state.load(std::memory_order_acquire) == kWaiting) {
        const int result = Decide(final);
        if (result != kWaiting) g_state.store(result, std::memory_order_release);
    }
    g_deciding.store(0);
}

void WINAPI TimeDetour(LPFILETIME out) {
    TryDecide(false);
    g_origTime(out);
}

LPSTR WINAPI CommandDetour() {
    TryDecide(false);
    return g_origCommand();
}

bool Hook(const char* name, void* detour, void** original, void** target) {
    HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    void* fn = kernel ? reinterpret_cast<void*>(GetProcAddress(kernel, name)) : nullptr;
    if (!fn || MH_CreateHook(fn, detour, original) != MH_OK) return false;
    if (MH_EnableHook(fn) != MH_OK) {
        MH_RemoveHook(fn);
        return false;
    }
    *target = fn;
    return true;
}

DWORD WINAPI PeakWatch(LPVOID) {
    for (;;) {
        Sleep(250);
        const auto heap = ReadOr<std::uint32_t>(kResourceHeap, 0);
        const auto used = heap ? ReadOr<std::uint32_t>(heap + kHeapUsed, 0) : 0;
        std::uint32_t peak = g_peak.load();
        while (used > peak && !g_peak.compare_exchange_weak(peak, used)) {
        }
    }
}

struct Usage {
    std::uint32_t used = 0;
    std::uint32_t size = 0;
    FreeSummary free;
    bool read = false;
};

// The walk under the heap's own lock when the game takes it (0x006DABF0: flag 2, or flag 4 while the threaded byte is set).
Usage ReadUsage(std::uint32_t heap, bool lock) {
    Usage u;
    std::uint16_t flags = 0;
    if (!SafeRead(heap + kHeapFlags, flags)) return u;
    const bool locks = lock && ((flags & 2) != 0 || ((flags & 4) != 0 && ReadOr<std::uint8_t>(kThreadedFlag, 0) != 0));
    auto* section = reinterpret_cast<CRITICAL_SECTION*>(static_cast<std::uintptr_t>(heap) + kHeapLock);
    if (locks) EnterCriticalSection(section);
    u.read = SafeRead(heap + kHeapUsed, u.used) && SafeRead(heap + kHeapSize, u.size);
    if (u.read) {
        u.free = WalkFree(heap + kHeapFirstNode, [](std::uint32_t at, std::uint32_t& value) { return SafeRead(at, value); },
                          kMaxFreeSteps);
    }
    if (locks) LeaveCriticalSection(section);
    return u;
}

bool LayoutKnown() {
    static const bool known = CodeMatches(kFnHeapAlloc, kAllocBytes, sizeof(kAllocBytes));
    return known;
}

}  // namespace

void PrepareEarly() {
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS32 nt{};
    if (!SafeRead(re5::kImageBase, dos) || !SafeRead(re5::kImageBase + dos.e_lfanew, nt) ||
        nt.FileHeader.TimeDateStamp != re5::kExpectedTimeDateStamp || nt.OptionalHeader.SizeOfImage != re5::kExpectedSizeOfImage) {
        g_state.store(kNotThisBuild);
        return;
    }
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    g_top = reinterpret_cast<std::uintptr_t>(si.lpMaximumApplicationAddress);
    g_state.store(kWaiting);
    TryDecide(false);  // started by another loader after the unpack: decided now
    if (g_state.load() != kWaiting) return;
    const MH_STATUS init = MH_Initialize();
    if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) {
        g_hookFailed.store(true);
        return;
    }
    // They stay in for the whole session (one atomic read a call once decided): taking them out would put back the bytes
    // MinHook saved, over any hook another mod put on the same function after this one.
    const bool time = Hook("GetSystemTimeAsFileTime", reinterpret_cast<void*>(&TimeDetour), reinterpret_cast<void**>(&g_origTime),
                           &g_timeTarget);
    const bool command = Hook("GetCommandLineA", reinterpret_cast<void*>(&CommandDetour),
                              reinterpret_cast<void**>(&g_origCommand), &g_commandTarget);
    if (!time && !command) g_hookFailed.store(true);
}

void ReportStart() {
    // The game is surely unpacked by now (engine::VerifySignatures waited for it): a check in progress on another thread is
    // let finish, then what is still open is decided for good (in time only if the game has not made its heaps yet).
    for (int i = 0; i < 40 && g_deciding.load() != 0; ++i) Sleep(5);
    TryDecide(true);
    const int state = g_state.load();
    const double game = ScaledMb(kGameResourceMb);
    const double mod = ScaledMb(kModResourceMb);
    const unsigned topMb = static_cast<unsigned>((g_top >> 20) + 1);
    const char* hooks = g_hookFailed.load() ? " (no start-up hook could be put on GetSystemTimeAsFileTime or GetCommandLineA)" : "";
    switch (state) {
        case kGrown: {
            // Raised after the set-up had already read it (a late start on another thread): the heap says.
            const auto heap = ReadOr<std::uint32_t>(kResourceHeap, 0);
            const auto size = heap ? ReadOr<std::uint32_t>(heap + kHeapSize, 0) : 0;
            const auto want = static_cast<std::uint32_t>(mod * 1024.0 * 1024.0);
            if (size != 0 && size != want) {
                RM_LOGW("memory: the game's resource heap setting was raised too late: the heap was made %.1f MB%s", Mb(size), hooks);
            } else {
                RM_LOGI("memory: the game's resource heap %s %.0f MB instead of %.0f (the game may use %u MB)",
                        size != 0 ? "made" : "set to", mod, game, topMb);
            }
            break;
        }
        case kLeftTwoGb:
            RM_LOGI("memory: the game's resource heap stays %.0f MB (the game may use only %u MB: the 4GB Patch on re5dx9.exe lets "
                    "the mod make it %.0f MB)",
                    game, topMb, mod);
            break;
        case kLeftChanged:
            RM_LOGW("memory: the game's heap settings are not its own (%u %u %u %u %u %u %u %u %u %u MB): left as they are",
                    g_seen[0], g_seen[1], g_seen[2], g_seen[3], g_seen[4], g_seen[5], g_seen[6], g_seen[7], g_seen[8], g_seen[9]);
            break;
        case kTooLate:
            RM_LOGW("memory: the game made its heaps before the mod could change them: the resource heap stays %.0f MB%s", game, hooks);
            break;
        case kWriteFailed:
            RM_LOGW("memory: the game's resource heap setting could not be written: it stays %.0f MB", game);
            break;
        case kNotThisBuild:
            RM_LOGW("memory: another re5dx9.exe: the game's resource heap left as it is");
            break;
        case kNoSetup:
            RM_LOGW("memory: the game's heap set-up (0x0077DE90) is not as the mod knows it: the resource heap left as the game "
                    "makes it");
            break;
        default:
            RM_LOGW("memory: the resource heap's check was still running on another thread when the mod started (state %d)", state);
            break;
    }
    if (state != kNotThisBuild && LayoutKnown() && !g_watching.exchange(true)) {
        if (HANDLE thread = CreateThread(nullptr, 64 * 1024, &PeakWatch, nullptr, 0, nullptr)) CloseHandle(thread);
    }
}

std::string UsageText(bool lock) {
    if (g_state.load() == kNotThisBuild || !LayoutKnown()) return {};
    const auto heap = ReadOr<std::uint32_t>(kResourceHeap, 0);
    if (!heap) return {};
    const Usage u = ReadUsage(heap, lock);
    return u.read ? resourceheap::UsageText(u.used, u.size, u.free) : std::string();
}

std::uint64_t LargestFree() {
    if (g_state.load() == kNotThisBuild || !LayoutKnown()) return 0;
    const auto heap = ReadOr<std::uint32_t>(kResourceHeap, 0);
    if (!heap) return 0;
    const Usage u = ReadUsage(heap, true);
    return u.read && u.free.complete ? u.free.largest : 0;
}

double TakePeakMb() { return Mb(g_peak.exchange(0)); }

}  // namespace rmre5::resourceheap
