#include "crash.h"
#include "hook_create.h"

#include <windows.h>
#include <tlhelp32.h>

#include <MinHook.h>

#include <cstdarg>
#include <intrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <iterator>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "address_space.h"
#include "gpu_memory.h"
#include "engine.h"
#include "file_redirect.h"
#include "hooks.h"
#include "log.h"
#include "memory.h"
#include "re5_layout.h"
#include "resource_heap.h"
#include "resource_heap_plan.h"
#include "rm/common.h"
#include "rm/inflate.h"
#include "stack_guard.h"

extern "C" IMAGE_DOS_HEADER __ImageBase;  // this DLL

namespace rmre5 {
namespace {

thread_local bool t_guarded = false;
thread_local bool t_quiet = false;  // SetQuietFaults
std::atomic<int> g_reported{0};
LPTOP_LEVEL_EXCEPTION_FILTER g_previousFilter = nullptr;

bool IsFatalClass(DWORD code) {
    switch (code) {
        case EXCEPTION_ACCESS_VIOLATION:
        case EXCEPTION_ILLEGAL_INSTRUCTION:
        case EXCEPTION_PRIV_INSTRUCTION:
        case EXCEPTION_STACK_OVERFLOW:
        case EXCEPTION_INT_DIVIDE_BY_ZERO:
        case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
        case 0xC0000409:  // STATUS_STACK_BUFFER_OVERRUN (fast fail)
            return true;
        default:
            return false;
    }
}

void Describe(const EXCEPTION_POINTERS* info, const char* kind) {
    const auto* record = info->ExceptionRecord;
    const auto address = reinterpret_cast<std::uintptr_t>(record->ExceptionAddress);
    HMODULE module = nullptr;
    char name[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(record->ExceptionAddress), &module)) {
        GetModuleFileNameA(module, name, MAX_PATH);
    }
    const char* base = std::strrchr(name, '\\');
    const auto* ctx = info->ContextRecord;
    RM_LOGE("%s exception 0x%08lX at %08X (%s+0x%X) info=[%08X %08X] eax=%08lX ecx=%08lX edx=%08lX esi=%08lX "
            "edi=%08lX esp=%08lX",
            kind, record->ExceptionCode, static_cast<unsigned>(address), base ? base + 1 : name,
            static_cast<unsigned>(address - reinterpret_cast<std::uintptr_t>(module)),
            record->NumberParameters > 0 ? static_cast<unsigned>(record->ExceptionInformation[0]) : 0u,
            record->NumberParameters > 1 ? static_cast<unsigned>(record->ExceptionInformation[1]) : 0u, ctx->Eax,
            ctx->Ecx, ctx->Edx, ctx->Esi, ctx->Edi, ctx->Esp);
}

// The executable's packer stub (section at VA 0x0137F000, size 0x764000)
// raises divide-by-zero and illegal-instruction exceptions on purpose during
// startup and handles them itself; they are not faults.
bool IsPackerTrick(const EXCEPTION_RECORD* record) {
    const auto address = reinterpret_cast<std::uintptr_t>(record->ExceptionAddress);
    return address >= 0x0137F000 && address < 0x01AE3000 && record->ExceptionCode != EXCEPTION_ACCESS_VIOLATION;
}

constexpr DWORD kCppException = 0xE06D7363;
std::atomic<int> g_cppReported{0};

// Whether `address` is this DLL's own code.
bool InThisDll(const void* address) {
    const auto base = reinterpret_cast<std::uintptr_t>(&__ImageBase);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + static_cast<std::uintptr_t>(__ImageBase.e_lfanew));
    const auto at = reinterpret_cast<std::uintptr_t>(address);
    return at >= base && at < base + nt->OptionalHeader.SizeOfImage;
}

LONG CALLBACK Vectored(EXCEPTION_POINTERS* info) {
    const DWORD code = info->ExceptionRecord->ExceptionCode;
    // Another thread's stack guard, read by us through a pointer that was none: put back before whoever guards the read goes
    // on (stack_guard.h). Counted, not logged: the reader may hold a lock the log waits on.
    if (code == EXCEPTION_GUARD_PAGE && (t_guarded || InThisDll(info->ExceptionRecord->ExceptionAddress))) {
        stackguard::AfterFault(info->ExceptionRecord);
        return EXCEPTION_CONTINUE_SEARCH;
    }
    if (t_quiet) return EXCEPTION_CONTINUE_SEARCH;
    if (!t_guarded && IsFatalClass(code) && !IsPackerTrick(info->ExceptionRecord) && g_reported.fetch_add(1) < 40) {
        Describe(info, "first-chance");
    } else if (code == kCppException && g_cppReported.fetch_add(1) < 10) {
        // Usually caught by our own guards; logged so an escaping one is visible.
        Describe(info, "c++ throw");
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

// ---- The crash dump (the Next Improvements workshop, 2026-12-10, T1: "the crash reader first") ----------------------------
// MiniDumpWriteDump from dbghelp.dll, loaded from System32 when the diagnostics are installed (never inside a crash, where the
// loader's lock may be held). Written by a thread made at install that waits for the crash (a thread made inside one could
// wait on the loader's lock the crashing thread holds); it opens the file with kernelbase's CreateFileW, past our own
// file_redirect detour (which builds strings on a heap the crash may have broken). The crashing thread waits up to 20 s;
// after that it goes on and leaves the job (static: nothing of it is freed) and the file to the writer.
// Stacks, registers and the module list only (no heap: nothing of the leaderboards' secret or the player's files beyond what a
// stack holds); scripts/crash_read.py names its addresses.
using MiniDumpWriteDumpFn = BOOL(WINAPI*)(HANDLE, DWORD, HANDLE, int, void*, void*, void*);
using CreateFileWFn = HANDLE(WINAPI*)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
MiniDumpWriteDumpFn g_writeDump = nullptr;
CreateFileWFn g_createFile = nullptr;
wchar_t g_dumpDir[MAX_PATH] = {};
std::atomic<int> g_dumps{0};
HANDLE g_dumpGo = nullptr;    // set by the crashing thread
HANDLE g_dumpDone = nullptr;  // set by the writer
DWORD g_writerThread = 0;     // the writer's thread id
std::atomic<DWORD> g_firstCrash{0};  // the thread whose crash is being dumped

struct DumpJob {
    EXCEPTION_POINTERS* info = nullptr;
    DWORD thread = 0;
    wchar_t path[MAX_PATH + 64] = {};
    BOOL opened = FALSE;
    BOOL ok = FALSE;
    DWORD error = 0;
    LONGLONG bytes = 0;
};
DumpJob g_job;  // one crash a start: static, so a writer past the 20 s writes nothing freed

// MINIDUMP_EXCEPTION_INFORMATION (dbghelp.h, packed to 4 on x86).
#pragma pack(push, 4)
struct DumpException {
    DWORD ThreadId;
    EXCEPTION_POINTERS* ExceptionPointers;
    BOOL ClientPointers;
};
#pragma pack(pop)

DWORD WINAPI DumpWriter(LPVOID) {
    WaitForSingleObject(g_dumpGo, INFINITE);
    DumpJob& job = g_job;
    HANDLE file = g_createFile(job.path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        job.error = GetLastError();
    } else {
        job.opened = TRUE;
        DumpException ex{job.thread, job.info, FALSE};
        // MiniDumpNormal | MiniDumpWithUnloadedModules (0x20) | MiniDumpWithThreadInfo (0x1000)
        constexpr int kType = 0x00000000 | 0x00000020 | 0x00001000;
        job.ok = g_writeDump(GetCurrentProcess(), GetCurrentProcessId(), file, kType, job.info ? &ex : nullptr, nullptr, nullptr);
        job.error = job.ok ? 0 : GetLastError();
        LARGE_INTEGER size{};
        if (GetFileSizeEx(file, &size)) job.bytes = size.QuadPart;
        CloseHandle(file);
        if (!job.ok) DeleteFileW(job.path);
    }
    SetEvent(g_dumpDone);
    return 0;
}

// Once per start (the first crash says the most): crash-<local time>.dmp in the logs folder, and its name in the log.
// A second thread's crash waits (up to 20 s) for the first one's dump: going on, it ended the game before the dump was
// written (2026-12-21, the WANC log: the sound thread's crash 54 ms after the main thread's, no dump; Doro's 2026-12-11
// dump 0 bytes).
void WriteCrashDump(EXCEPTION_POINTERS* info, const char* why) {
    if (!g_writeDump || !g_dumpGo || !g_dumpDir[0]) return;
    if (g_dumps.fetch_add(1) != 0) {
        // The writer itself crashed, or the first crash's own thread again (before its dump began): nothing to wait for.
        if (GetCurrentThreadId() == g_writerThread || GetCurrentThreadId() == g_firstCrash.load()) return;
        const DWORD from = GetTickCount();
        const DWORD waited = WaitForSingleObject(g_dumpDone, 20000);
        RM_LOGE("crash dump (%s): another thread's crash came first; %s after %lu ms", why,
                waited == WAIT_OBJECT_0 ? "its dump finished" : "its dump still not finished", GetTickCount() - from);
        return;
    }
    g_firstCrash = GetCurrentThreadId();
    SYSTEMTIME t{};
    GetLocalTime(&t);
    wchar_t name[64];
    _snwprintf_s(name, _TRUNCATE, L"crash-%04u%02u%02u-%02u%02u%02u.dmp", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    _snwprintf_s(g_job.path, _TRUNCATE, L"%s\\%s", g_dumpDir, name);
    g_job.info = info;
    g_job.thread = GetCurrentThreadId();
    SetEvent(g_dumpGo);
    const DWORD waited = WaitForSingleObject(g_dumpDone, 20000);
    char text[64];
    WideCharToMultiByte(CP_UTF8, 0, name, -1, text, sizeof(text), nullptr, nullptr);
    if (waited != WAIT_OBJECT_0) {
        RM_LOGE("crash dump (%s): %s not finished after 20 s (left to its writer)", why, text);
    } else if (g_job.ok) {
        RM_LOGE("crash dump (%s) written: %s (%lld KB): scripts/crash_read.py names its addresses", why, text, g_job.bytes / 1024);
    } else {
        RM_LOGE("crash dump (%s) failed: %s (%s, error %lu)", why, text, g_job.opened ? "not written" : "the file could not be made",
                g_job.error);
    }
}

// The three newest dumps stay (each start's first crash makes one).
void PruneCrashDumps(const std::filesystem::path& dir) {
    std::error_code ec;
    std::vector<std::filesystem::path> dumps;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        const std::wstring file = entry.path().filename().wstring();
        if (file.rfind(L"crash-", 0) == 0 && entry.path().extension() == L".dmp") dumps.push_back(entry.path());
    }
    std::sort(dumps.begin(), dumps.end());  // crash-YYYYMMDD-HHMMSS: by name is by time
    while (dumps.size() > 3) {
        std::filesystem::remove(dumps.front(), ec);
        dumps.erase(dumps.begin());
    }
}

LONG WINAPI Unhandled(EXCEPTION_POINTERS* info) {
    Describe(info, "UNHANDLED");
    WriteCrashDump(info, "unhandled exception");
    if (info->ExceptionRecord->ExceptionCode != EXCEPTION_STACK_OVERFLOW) {
        // After the dump (a fault in here must not cost it), and not on a stack overflow (no room to format). A full resource
        // heap may also end in an access violation: the game takes buffers unchecked (Discord "wesker midnight"
        // 1582013993936232630: a HUD layout's element null, 0x00A54B4A, as stage 204 began on the resumed run whose first load
        // of it ended in inflate -2). Read without its lock, as in the fatal error.
        try {
            const std::string heap = resourceheap::UsageText(false);
            if (!heap.empty()) RM_LOGE("UNHANDLED: the game's resource heap: %s", heap.c_str());
        } catch (...) {
        }
    }
    return g_previousFilter ? g_previousFilter(info) : EXCEPTION_CONTINUE_SEARCH;
}

// ---- Every thread at a hang (Discord "Froze after rejoining in co-op", 2026-12-25) ----------------------------------------
// Where the main thread is need not be where the game is stuck: both of that report's hangs sampled it in the message pump,
// RE5's Steam P2P loop and the packer's code, never at one place, while no frame came (a frame waits for RE5's job threads,
// where the menus run: the lobby's first update never came). So at a hang every thread's CPU time is read twice, half a second
// apart: the ones that used the CPU in between are going round, the rest wait. Each one logged says where it started, where
// it is, and the game's and this mod's code on its stack.
// Only a thread going round is suspended while it is read (six at most, one at a time, nothing allocated, locked or logged
// meanwhile: it might hold the heap's or the log's lock), never the crash dump writer, and none once a crash dump has
// begun. A waiting one is read as it waits, unsuspended: a thread that suspends others (MinHook's freeze, a dump writer)
// suspended by us at the moment it suspends us would leave both stopped for good. Modules are named from their export
// directories (no loader lock).
constexpr int kCensusMost = 192;  // threads counted at most
constexpr int kCodeMost = 12;     // code addresses kept from each stack
struct ThreadRead {
    DWORD id = 0;
    unsigned long long cpu = 0;      // kernel and user time, 100 ns units
    unsigned long long created = 0;  // when it began (FILETIME)
    bool timed = false;              // cpu and created were read
    bool read = false;               // its registers and stack were read
    std::uint32_t start = 0;         // where it began (its start address; 0: not known)
    std::uint32_t eip = 0;
    std::uint32_t esp = 0;
    std::array<std::uint32_t, kCodeMost> game{};  // the game's code addresses on its stack, nearest first
    std::array<std::uint32_t, kCodeMost> mod{};   // this DLL's, as offsets from its base
    int games = 0;
    int mods = 0;
};
std::array<ThreadRead, kCensusMost> g_censusBefore;  // the watchdog thread's only
std::array<ThreadRead, kCensusMost> g_censusAfter;
std::uint32_t g_censusStack[2048];  // one thread's stack at a time (8 KB from its stack pointer)

// ntdll's NtQueryInformationThread (found when the watchdog starts), for a thread's start address (class 9,
// ThreadQuerySetWin32StartAddress).
using QueryThreadFn = LONG(NTAPI*)(HANDLE, int, void*, ULONG, ULONG*);
QueryThreadFn g_queryThread = nullptr;

unsigned long long Ticks(const FILETIME& t) { return (static_cast<unsigned long long>(t.dwHighDateTime) << 32) | t.dwLowDateTime; }

// This DLL's code: its executable sections (its data and strings left out: a pointer to them on a stack is no frame).
struct CodeRange {
    std::uintptr_t begin = 0;
    std::uintptr_t end = 0;
    bool Has(std::uintptr_t v) const { return v >= begin && v < end; }
};
CodeRange ModCode() {
    const auto base = reinterpret_cast<std::uintptr_t>(&__ImageBase);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + static_cast<std::uintptr_t>(__ImageBase.e_lfanew));
    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    CodeRange range;
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
        if ((section->Characteristics & IMAGE_SCN_MEM_EXECUTE) == 0) continue;
        const std::uintptr_t begin = base + section->VirtualAddress;
        const std::uintptr_t end = begin + section->Misc.VirtualSize;
        if (range.begin == 0 || begin < range.begin) range.begin = begin;
        if (end > range.end) range.end = end;
    }
    return range;
}

// One thread's start address, registers and stack, then the code addresses on that stack. `hold`: suspended while its
// registers and stack are copied (a thread going round); else read as it waits.
void ReadThread(DWORD id, bool hold, const CodeRange& mod, ThreadRead& out) {
    HANDLE thread = OpenThread(THREAD_QUERY_INFORMATION | THREAD_GET_CONTEXT | (hold ? THREAD_SUSPEND_RESUME : 0), FALSE, id);
    if (!thread) return;
    if (g_queryThread) {
        void* start = nullptr;
        if (g_queryThread(thread, 9, &start, sizeof(start), nullptr) >= 0)
            out.start = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(start));
    }
    CONTEXT context{};
    context.ContextFlags = CONTEXT_CONTROL;
    std::size_t bytes = 0;
    const bool held = hold && SuspendThread(thread) != static_cast<DWORD>(-1);
    const bool got = (held || !hold) && GetThreadContext(thread, &context) != FALSE;
    if (got) {
        // Up to the end of the stack pointer's region (the stack's base), 8 KB at most.
        MEMORY_BASIC_INFORMATION region{};
        std::uintptr_t end = context.Esp;
        if (VirtualQuery(reinterpret_cast<const void*>(context.Esp), &region, sizeof(region)) != 0 && region.State == MEM_COMMIT &&
            (region.Protect & (PAGE_GUARD | PAGE_NOACCESS)) == 0)
            end = reinterpret_cast<std::uintptr_t>(region.BaseAddress) + region.RegionSize;
        bytes = std::min<std::size_t>(end > context.Esp ? end - context.Esp : 0, sizeof(g_censusStack)) & ~std::size_t{3};
        if (bytes != 0 && !SafeCopy(g_censusStack, context.Esp, bytes)) bytes = 0;
    }
    if (held) ResumeThread(thread);
    CloseHandle(thread);
    if (!got) return;
    out.read = true;
    out.eip = context.Eip;
    out.esp = context.Esp;
    const auto dll = reinterpret_cast<std::uintptr_t>(&__ImageBase);
    for (std::size_t i = 0; i < bytes / 4; ++i) {
        const std::uint32_t v = g_censusStack[i];
        if (v >= 0x00401000 && v < 0x00F4A000 && out.games < kCodeMost) out.game[static_cast<std::size_t>(out.games++)] = v;
        else if (mod.Has(v) && out.mods < kCodeMost) out.mod[static_cast<std::size_t>(out.mods++)] = static_cast<std::uint32_t>(v - dll);
    }
}

// Every thread of this process but the caller, and its CPU time so far.
int CensusThreads(std::array<ThreadRead, kCensusMost>& out) {
    const DWORD self = GetCurrentThreadId();
    const DWORD process = GetCurrentProcessId();
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return 0;
    THREADENTRY32 entry{};
    entry.dwSize = sizeof(entry);
    int count = 0;
    for (BOOL more = Thread32First(snapshot, &entry); more && count < kCensusMost; more = Thread32Next(snapshot, &entry)) {
        if (entry.th32OwnerProcessID != process || entry.th32ThreadID == self) continue;
        ThreadRead& t = out[static_cast<std::size_t>(count)];
        t = ThreadRead{};
        t.id = entry.th32ThreadID;
        if (HANDLE thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, t.id)) {
            FILETIME created{}, exited{}, kernel{}, user{};
            if (GetThreadTimes(thread, &created, &exited, &kernel, &user)) {
                t.cpu = Ticks(kernel) + Ticks(user);
                t.created = Ticks(created);
                t.timed = true;
            }
            CloseHandle(thread);
        }
        ++count;
    }
    CloseHandle(snapshot);
    return count;
}

// "re5dx9.exe+0x5C1B6D", "mod+0x1234", "steamclient.dll+0x2F00": the module an address is in, by its export directory's name.
std::string CodeAt(std::uintptr_t address) {
    char buf[96];
    MEMORY_BASIC_INFORMATION region{};
    if (VirtualQuery(reinterpret_cast<const void*>(address), &region, sizeof(region)) == 0 || region.Type != MEM_IMAGE) {
        std::snprintf(buf, sizeof(buf), "%08X", static_cast<unsigned>(address));
        return buf;
    }
    const auto base = reinterpret_cast<std::uintptr_t>(region.AllocationBase);
    char name[48] = {};
    if (base == reinterpret_cast<std::uintptr_t>(&__ImageBase)) {
        std::snprintf(name, sizeof(name), "mod");
    } else if (base == 0x00400000) {
        std::snprintf(name, sizeof(name), "re5dx9.exe");
    } else {
        std::int32_t lfanew = 0;
        std::uint16_t magic = 0;
        std::uint32_t exports = 0, nameAt = 0;
        if (SafeRead(base + 0x3C, lfanew) && lfanew > 0 && lfanew < 0x1000 && SafeRead(base + lfanew + 0x18, magic) && magic == 0x10B &&
            SafeRead(base + lfanew + 0x78, exports) && exports != 0 && SafeRead(base + exports + 0x0C, nameAt) && nameAt != 0) {
            for (std::size_t i = 0; i + 1 < sizeof(name); ++i) {
                char c = 0;
                if (!SafeRead(base + nameAt + i, c) || c < 0x20 || c > 0x7E) break;
                name[i] = c;
            }
        }
        if (!name[0]) std::snprintf(name, sizeof(name), "%08X", static_cast<unsigned>(base));
    }
    std::snprintf(buf, sizeof(buf), "%s+0x%X", name, static_cast<unsigned>(address - base));
    return buf;
}

// The census after the first sample (`firstAt`, FILETIME): the threads that used the CPU since then (going round), else the
// ones not begun in this mod with its code on their stacks (waiting in a detour: a deadlock), the game's thread first; a few
// lines at most. A thread's use is known only against its first reading, or when it began after it.
void LogThreadCensus(int beforeCount, int afterCount, DWORD elapsedMs, unsigned long long firstAt, DWORD gameThread) {
    struct Seen {
        int index;
        unsigned long long used;  // 100 ns units
    };
    std::vector<Seen> busy, waiting;
    busy.reserve(static_cast<std::size_t>(afterCount));
    waiting.reserve(static_cast<std::size_t>(afterCount));
    for (int i = 0; i < afterCount; ++i) {
        const ThreadRead& t = g_censusAfter[static_cast<std::size_t>(i)];
        bool known = false;
        unsigned long long was = 0;
        for (int j = 0; j < beforeCount; ++j) {
            const ThreadRead& b = g_censusBefore[static_cast<std::size_t>(j)];
            if (b.id != t.id) continue;
            known = b.timed;
            was = b.cpu;
            break;
        }
        if (!known && t.timed && t.created >= firstAt) known = true;  // begun since: all its time is in the span
        const unsigned long long used = known && t.timed && t.cpu > was ? t.cpu - was : 0;
        if (used * 4 >= static_cast<unsigned long long>(elapsedMs) * 10000ULL) busy.push_back({i, used});  // a quarter of the time
        else waiting.push_back({i, used});
    }
    std::sort(busy.begin(), busy.end(), [](const Seen& a, const Seen& b) { return a.used > b.used; });
    RM_LOGW("hang watchdog: %d threads; %zu used the CPU for a quarter or more of the %lu ms after the first sample%s", afterCount,
            busy.size(), elapsedMs,
            busy.empty() ? " (all waiting: the ones with this mod's code on their stacks follow, its own threads left out)"
                         : " (going round: they follow)");
    const CodeRange mod = ModCode();
    const auto describe = [&](const Seen& seen) {
        const ThreadRead& t = g_censusAfter[static_cast<std::size_t>(seen.index)];
        const std::string from = t.start != 0 ? CodeAt(t.start) : std::string("?");
        if (!t.read) {
            RM_LOGW("hang watchdog: thread t%05lu (from %s) used %llu ms (not read)", t.id, from.c_str(), seen.used / 10000ULL);
            return;
        }
        std::string game, code;
        char buf[16];
        for (int k = 0; k < t.games; ++k) {
            std::snprintf(buf, sizeof(buf), " %08X", t.game[static_cast<std::size_t>(k)]);
            game += buf;
        }
        for (int k = 0; k < t.mods; ++k) {
            std::snprintf(buf, sizeof(buf), " +0x%X", t.mod[static_cast<std::size_t>(k)]);
            code += buf;
        }
        RM_LOGW("hang watchdog: thread t%05lu (from %s) used %llu ms; at %s (esp %08X); game code:%s; mod code:%s", t.id,
                from.c_str(), seen.used / 10000ULL, CodeAt(t.eip).c_str(), t.esp, game.empty() ? " none" : game.c_str(),
                code.empty() ? " none" : code.c_str());
    };
    if (!busy.empty()) {
        for (std::size_t k = 0; k < busy.size() && k < 6; ++k) {
            ThreadRead& t = g_censusAfter[static_cast<std::size_t>(busy[k].index)];
            ReadThread(t.id, t.id != g_writerThread, mod, t);
            describe(busy[k]);
        }
        return;
    }
    // All waiting: each read as it waits; the game's thread first.
    std::stable_partition(waiting.begin(), waiting.end(),
                          [&](const Seen& s) { return g_censusAfter[static_cast<std::size_t>(s.index)].id == gameThread; });
    int told = 0;
    for (const Seen& seen : waiting) {
        if (told >= 8) break;
        ThreadRead& t = g_censusAfter[static_cast<std::size_t>(seen.index)];
        ReadThread(t.id, false, mod, t);
        if (!t.read || t.mods == 0 || mod.Has(t.start)) continue;
        describe(seen);
        ++told;
    }
}

// The game's main thread stopped presenting frames. Up to six samples of where it is (instruction pointer and the game
// code addresses on its stack), read while the thread is briefly suspended and logged after it runs again (it might hold
// the log's lock). For everyone since 2026-12-09 (the Smaller Improvements page: "a player's hang leaves no trace"), log
// only: a player's after 10 s with three samples (a long load or a minimised game stays quiet), a developer's after 4 s.
// With the first sample every thread's CPU time is noted, with the second the ones going round are read (LogThreadCensus).
DWORD WINAPI HangWatchdog(LPVOID developer) {
    const DWORD after = developer ? 4000 : 10000;
    const int most = developer ? 6 : 3;
    unsigned long long lastPresents = 0;
    DWORD lastChange = GetTickCount();
    int samples = 0;
    int censusBefore = 0;      // threads noted with the first sample (their CPU time)
    DWORD censusBeforeAt = 0;
    unsigned long long censusBeforeTime = 0;  // FILETIME
    for (;;) {
        Sleep(500);
        const HookStatus& status = Status();
        if (status.presents != lastPresents) {
            if (samples > 0) RM_LOGW("hang watchdog: frames again after %lu ms", GetTickCount() - lastChange);
            lastPresents = status.presents;
            lastChange = GetTickCount();
            samples = 0;
            continue;
        }
        const DWORD stalled = GetTickCount() - lastChange;
        if (lastPresents == 0 || stalled < after || samples >= most || !status.gameThreadId) continue;
        ++samples;
        if (samples == 1) {
            FILETIME now{};
            GetSystemTimeAsFileTime(&now);
            censusBeforeTime = Ticks(now);
            censusBefore = g_dumps.load() == 0 ? CensusThreads(g_censusBefore) : 0;  // none once a crash dump began
            censusBeforeAt = GetTickCount();
        } else if (samples == 2 && censusBefore > 0 && g_dumps.load() == 0) {
            const int censusAfter = CensusThreads(g_censusAfter);
            LogThreadCensus(censusBefore, censusAfter, std::max<DWORD>(1, GetTickCount() - censusBeforeAt), censusBeforeTime,
                            status.gameThreadId);
        }
        HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, status.gameThreadId);
        if (!thread) continue;
        CONTEXT context{};
        context.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
        bool read = false;
        static std::uint32_t stack[2048];  // 8 KB from the stack pointer (this thread only)
        std::fill(std::begin(stack), std::end(stack), 0u);
        if (SuspendThread(thread) != static_cast<DWORD>(-1)) {
            read = GetThreadContext(thread, &context) != FALSE;
            for (int i = 0; read && i < 2048; ++i) {
                if (!SafeRead(context.Esp + static_cast<std::uintptr_t>(i) * 4, stack[i])) break;
            }
            ResumeThread(thread);
        }
        CloseHandle(thread);
        if (!read) continue;
        std::string code;
        int found = 0;
        for (int i = 0; i < 512 && found < 24; ++i) {
            if (stack[i] >= 0x00401000 && stack[i] < 0x00F4A000) {
                char buf[12];
                std::snprintf(buf, sizeof(buf), " %08X", stack[i]);
                code += buf;
                ++found;
            }
        }
        RM_LOGW("hang watchdog: no frame for %lu ms; main thread eip %08lX esp %08lX eax %08lX ecx %08lX; stack code:%s",
                stalled, context.Eip, context.Esp, context.Eax, context.Ecx, code.c_str());
        // Text on the stack (the engine's fatal error handler formats its message there).
        if (samples == 1) {
            const auto* bytes = reinterpret_cast<const unsigned char*>(stack);
            std::string run;
            int texts = 0;
            for (std::size_t i = 0; i < sizeof(stack) && texts < 6; ++i) {
                const unsigned char c = bytes[i];
                if (c >= 0x20 && c < 0x7F) {
                    run += static_cast<char>(c);
                    continue;
                }
                if (run.size() >= 16) {
                    RM_LOGW("hang watchdog: text on the stack: %s", run.c_str());
                    ++texts;
                }
                run.clear();
            }
        }
    }
}

// The engine's fatal error handler formats its message, shows it (FatalAppExit) and exits;
// the message goes to our log first, with the game code on the stack (who raised it).
using FatalFn = void(__cdecl*)(void* context, const char* format, ...);
FatalFn g_origFatal = nullptr;

// An archive (MT Framework ARC: "ARC" and a zero byte, version, entry count, 80-byte entries of a 64-byte
// name, type, packed size, size and flags, offset; zlib entries) unpacked entry by entry, as
// the game's loader does: the first entry that does not unpack, or that every one does.
std::string CheckArchive(const std::wstring& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return "cannot be read";
    std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (data.size() < 8 || data[0] != 'A' || data[1] != 'R' || data[2] != 'C' || data[3] != 0) return "no ARC header";
    const auto u16 = [&](std::size_t at) { return static_cast<unsigned>(data[at] | (data[at + 1] << 8)); };
    const auto u32 = [&](std::size_t at) {
        return static_cast<std::uint32_t>(data[at]) | (static_cast<std::uint32_t>(data[at + 1]) << 8) |
               (static_cast<std::uint32_t>(data[at + 2]) << 16) | (static_cast<std::uint32_t>(data[at + 3]) << 24);
    };
    const unsigned count = u16(6);
    std::vector<std::uint8_t> out;
    for (unsigned i = 0; i < count; ++i) {
        const std::size_t entry = 8 + static_cast<std::size_t>(i) * 80;
        if (entry + 80 > data.size()) return "its entry table is cut short";
        char name[65] = {};
        std::memcpy(name, &data[entry], 64);
        const std::uint32_t packed = u32(entry + 68);
        const std::uint32_t size = u32(entry + 72) & 0x1FFFFFFFu;  // the top bits are flags
        const std::uint32_t offset = u32(entry + 76);
        if (static_cast<std::size_t>(offset) + packed > data.size()) return std::string("entry ") + name + " lies past the end of the file";
        if (packed == size && (packed < 2 || data[offset] != 0x78)) continue;  // stored as is
        if (!rm::ZlibInflate(&data[offset], packed, out, size + 16u) || out.size() != size) {
            return std::string("entry ") + name + " does not unpack (the file on disk is damaged)";
        }
    }
    return "all " + std::to_string(count) + " entries unpack";
}

void LogRecentArchives(bool check) {
    const std::vector<std::wstring> recent = fileredirect::RecentArchives();
    if (recent.empty()) return;
    std::string names;
    for (const std::wstring& path : recent) names += " " + rm::PathText(std::filesystem::path(path).filename());
    RM_LOGE("game fatal error: archives opened last (newest first):%s", names.c_str());
    if (!check) return;
    // "inflate: ..." names no file: the newest few are unpacked again from the disk. A damaged one
    // is the player's copy (Steam's "Verify integrity of game files" restores it); all whole means
    // the bytes went wrong in memory.
    for (std::size_t i = 0; i < recent.size() && i < 6; ++i) {
        RM_LOGE("game fatal error: %s: %s", rm::PathText(recent[i]).c_str(), CheckArchive(recent[i]).c_str());
    }
}

void __cdecl FatalDetour(void* context, const char* format, ...) {
    char text[1024] = "(no message)";
    if (format) {
        va_list args;
        va_start(args, format);
        _vsnprintf_s(text, sizeof(text), _TRUNCATE, format, args);
        va_end(args);
    }
    RM_LOGE("game fatal error (the game shows it and exits): %s", text);
    const auto top = reinterpret_cast<std::uintptr_t>(_AddressOfReturnAddress());
    std::string code;
    int found = 0;
    for (std::uintptr_t at = top; at < top + 0x4000 && found < 32; at += 4) {
        std::uint32_t value = 0;
        if (!SafeRead(at, value)) break;
        if (value >= 0x00401000 && value < 0x00F4A000) {
            char buf[12];
            std::snprintf(buf, sizeof(buf), " %08X", value);
            code += buf;
            ++found;
        }
    }
    RM_LOGE("game fatal error: stack code:%s", code.c_str());
    try {
        // How full the game's resource heap is, without its lock: another thread may hold it while the game is dying.
        const std::string heap = resourceheap::UsageText(false);
        if (!heap.empty()) RM_LOGE("game fatal error: the game's resource heap: %s", heap.c_str());
        if (resourceheap::IsOutOfRoomInflate(text)) {
            RM_LOGE("game fatal error: \"inflate: ??? : -2\" is most likely a file unpacked into no memory: the game's resource "
                    "heap without room for it (its largest free block above); the files below are checked all the same");
        }
        // ERR08 is the game's out of memory (address_space.h): what was left of its address space, and of the card's and
        // the PC's (gpu_memory.h; ERR08 with the address space half free, Discord "Sherry crash overrun", 2026-12-13).
        RM_LOGE("game fatal error: memory: %s; %s", addrspace::Now().c_str(), gpumem::Now().c_str());
        LogRecentArchives(std::strncmp(text, "inflate", 7) == 0);
    } catch (...) {
    }
    {
        // The dump's crashing thread is this one, here: a made-up exception (0xE0000F47, "the game's fatal error") with
        // this thread's registers, so the reader walks the stack that called the handler.
        CONTEXT here{};
        RtlCaptureContext(&here);
        EXCEPTION_RECORD record{};
        record.ExceptionCode = 0xE0000F47;
        record.ExceptionAddress = _ReturnAddress();
        EXCEPTION_POINTERS pointers{&record, &here};
        WriteCrashDump(&pointers, "the game's fatal error");
    }
    g_origFatal(context, "%s", text);
}

}  // namespace

void SetGuardedAccess(bool active) { t_guarded = active; }

bool SetQuietFaults(bool quiet) {
    const bool was = t_quiet;
    t_quiet = quiet;
    return was;
}

bool InstallFatalErrorHook() {
    if (!engine::Caps().fatalHandler) return false;
    auto* target = reinterpret_cast<void*>(re5::addr::kFnGameFatalError);
    MH_STATUS status = CreateHookWaiting(target, reinterpret_cast<void*>(&FatalDetour), reinterpret_cast<void**>(&g_origFatal));
    if (status == MH_OK) status = MH_QueueEnableHook(target);
    if (status != MH_OK) {
        RM_LOGE("hook on the game's fatal error handler failed: %s", MH_StatusToString(status));
        return false;
    }
    RM_LOGI("hook on the game's fatal error handler queued");
    return true;
}

void StartHangWatchdog(bool developer) {
    if (HMODULE ntdll = GetModuleHandleW(L"ntdll.dll"))
        g_queryThread = reinterpret_cast<QueryThreadFn>(GetProcAddress(ntdll, "NtQueryInformationThread"));
    if (HANDLE thread = CreateThread(nullptr, 0, &HangWatchdog, developer ? reinterpret_cast<LPVOID>(1) : nullptr, 0, nullptr)) {
        CloseHandle(thread);
        RM_LOGI("hang watchdog started (log only, %s)", developer ? "developer: 4 s" : "10 s");
    }
}

void InstallCrashDiagnostics(const std::filesystem::path& dumpDir) {
    AddVectoredExceptionHandler(1, &Vectored);
    g_previousFilter = SetUnhandledExceptionFilter(&Unhandled);
    wchar_t system[MAX_PATH] = {};
    const UINT n = GetSystemDirectoryW(system, MAX_PATH);
    HMODULE dbghelp = n > 0 && n < MAX_PATH - 16 ? LoadLibraryW((std::wstring(system) + L"\\dbghelp.dll").c_str()) : nullptr;
    g_writeDump = dbghelp ? reinterpret_cast<MiniDumpWriteDumpFn>(GetProcAddress(dbghelp, "MiniDumpWriteDump")) : nullptr;
    // kernelbase's CreateFileW: file_redirect detours kernel32's (Windows 7 has no kernelbase export of it: kernel32's then).
    HMODULE base = GetModuleHandleW(L"kernelbase.dll");
    g_createFile = base ? reinterpret_cast<CreateFileWFn>(GetProcAddress(base, "CreateFileW")) : nullptr;
    if (!g_createFile) g_createFile = reinterpret_cast<CreateFileWFn>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "CreateFileW"));
    if (!dumpDir.empty() && dumpDir.wstring().size() < MAX_PATH) {
        wcsncpy_s(g_dumpDir, dumpDir.c_str(), _TRUNCATE);
        PruneCrashDumps(dumpDir);
    }
    const char* off = !g_writeDump ? "OFF: no dbghelp.dll" : !g_dumpDir[0] ? "OFF: no logs folder" : nullptr;
    if (!off && g_createFile) {
        g_dumpGo = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        g_dumpDone = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        HANDLE writer = g_dumpGo && g_dumpDone ? CreateThread(nullptr, 64 * 1024, &DumpWriter, nullptr, 0, &g_writerThread) : nullptr;
        if (writer) {
            CloseHandle(writer);
        } else {
            g_dumpGo = nullptr;  // WriteCrashDump does nothing
            off = "OFF: no writer thread";
        }
    } else if (!off) {
        off = "OFF: no CreateFileW";
    }
    RM_LOGI("crash diagnostics installed (crash dumps %s)", off ? off : "on");
}

}  // namespace rmre5
