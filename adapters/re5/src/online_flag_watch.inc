// RE5's online flag watched (online_flag_watch.h; 2026-12-21, the Deck's session closed in arena 1's intermission with nothing
// in either log saying why). Included inside rmre5 in mod.cpp after online_gun_looks.inc. Test builds only; slot 0 of the debug
// registers, left alone where another tool holds it. DriveOnlineFlagWatch (in the mod's tick, under its lock) decides;
// ApplyOnlineFlagWatch (in Tick, after the lock is let go) switches the watch on or off, so no other thread is ever stopped
// while the mod's lock is held.

namespace flagwatchrt {
constexpr std::size_t kHits = 16;
constexpr std::size_t kPast = 8;
std::atomic<std::uintptr_t> g_address{0};                  // the flag's byte while watched; 0 when not
std::array<std::atomic<std::uintptr_t>, kPast> g_past{};   // every byte ever watched: a leftover watch on one is ours to clear
std::atomic<std::uint32_t> g_pastCount{0};
std::array<flag_watch::Hit, kHits> g_hits{};
std::array<std::atomic<bool>, kHits> g_ready{};
std::atomic<std::uint32_t> g_hitCount{0};    // changes of the flag trapped since the watch came on
std::atomic<std::uint32_t> g_sameWrites{0};  // writes that left it as it was
std::atomic<int> g_lastValue{1};
std::atomic<DWORD> g_selfTestThread{0};
std::atomic<bool> g_selfTestHit{false};
std::atomic<bool> g_selfTestBlind{false};  // the test write's trap came without our watch in its context (Wine)
bool g_wineTold = false;
std::uint32_t g_logged = 0;
PVOID g_handler = nullptr;
int g_armedGeneration = -1;
bool g_armed = false;
enum class Request { None, Arm, Disarm };
Request g_request = Request::None;
std::uintptr_t g_requestAddress = 0;
std::string g_disarmWhy;
double g_rateSince = 0;
std::uint32_t g_rateSame = 0;

bool Ours(std::uintptr_t dr0) {
    if (dr0 == 0) return false;
    const std::uint32_t n = std::min<std::uint32_t>(g_pastCount.load(), static_cast<std::uint32_t>(kPast));
    for (std::uint32_t i = 0; i < n; ++i) {
        if (g_past[i].load() == dr0) return true;
    }
    return false;
}

void Remember(std::uintptr_t address) {
    if (Ours(address)) return;
    const std::uint32_t n = g_pastCount.load();
    g_past[n % kPast] = address;
    g_pastCount = n + 1;
}

// The trap: the change noted (no lock, no allocation, nothing logged here: the writer may hold anything; every read bounded so
// nothing in here faults).
LONG CALLBACK Trap(EXCEPTION_POINTERS* info) {
    if (!info || !info->ExceptionRecord || info->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP) return EXCEPTION_CONTINUE_SEARCH;
    CONTEXT* c = info->ContextRecord;
    if (!c) return EXCEPTION_CONTINUE_SEARCH;
    // The test write's trap (this thread, between ApplyOnlineFlagWatch's two lines around it): ours whatever its context says.
    // A context without our watch in it means the game's own traps could not be told apart either (2026-12-21: on the Steam
    // Deck, Proton handed the trap over without the debug registers, nobody claimed it and the game closed at every match's
    // start); the watch then comes off at once.
    if (g_selfTestThread.load() == GetCurrentThreadId() && g_address.load() != 0) {
        g_selfTestBlind = !(flag_watch::OurTrap(c->Dr6, c->Dr7) && Ours(c->Dr0));
        g_selfTestHit = true;
        c->Dr6 &= ~1u;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (!flag_watch::OurTrap(c->Dr6, c->Dr7) || !Ours(c->Dr0)) return EXCEPTION_CONTINUE_SEARCH;
    c->Dr6 &= ~1u;
    const LONG after = flag_watch::OthersHit(c->Dr6, c->Dr7) ? EXCEPTION_CONTINUE_SEARCH : EXCEPTION_CONTINUE_EXECUTION;
    const std::uintptr_t address = g_address.load();
    if (address == 0 || c->Dr0 != address) {
        // A watch left over (a trap under way while the watch came off, or a thread the switch-off missed): off on this thread.
        c->Dr7 = flag_watch::Dr7Free(c->Dr7);
        c->Dr0 = 0;
        return after;
    }
    const int value = *reinterpret_cast<volatile const std::uint8_t*>(address);  // game work: the write just went there
    if (g_lastValue.exchange(value) == value) {
        g_sameWrites.fetch_add(1);
        return after;
    }
    const std::uint32_t n = g_hitCount.fetch_add(1);
    if (n < kHits) {
        flag_watch::Hit& h = g_hits[n];
        h.at = c->Eip;
        h.thread = GetCurrentThreadId();
        h.value = value;
        const auto* tib = reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
        const std::size_t words =
            flag_watch::StackWords(c->Esp, static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(tib->StackBase)), 256);
        const auto* sp = reinterpret_cast<const volatile std::uint32_t*>(c->Esp);
        for (std::size_t i = 0; i < words && h.depth < h.callers.size(); ++i) {
            const std::uint32_t v = sp[i];
            if (v >= flag_watch::kCodeBegin && v < flag_watch::kCodeEnd) h.callers[h.depth++] = v;
        }
        g_ready[n] = true;
    }
    return after;
}

struct SetResult {
    int threads = 0, set = 0, taken = 0, failed = 0;
};
struct Job {
    std::uintptr_t address = 0;
    bool on = false;
    SetResult r;
};
Job g_job;
HANDLE g_worker = nullptr;

// Debug register 0 on (or off) on each of the process's other threads. A thread cannot set its own, so a worker does it while
// the game's thread waits for it; nothing allocated, logged or locked while a thread is stopped.
DWORD WINAPI SetWorker(LPVOID) {
    Job& j = g_job;
    const DWORD self = GetCurrentThreadId(), pid = GetCurrentProcessId();
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) {
        j.r.failed = -1;
        return 0;
    }
    THREADENTRY32 te{};
    te.dwSize = sizeof te;
    for (BOOL more = Thread32First(snap, &te); more; more = Thread32Next(snap, &te)) {
        if (te.th32OwnerProcessID != pid || te.th32ThreadID == self) continue;
        ++j.r.threads;
        const HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_SET_CONTEXT, FALSE, te.th32ThreadID);
        if (!t) {
            ++j.r.failed;
            continue;
        }
        if (SuspendThread(t) == static_cast<DWORD>(-1)) {
            CloseHandle(t);
            ++j.r.failed;
            continue;
        }
        CONTEXT ctx{};
        ctx.ContextFlags = CONTEXT_DEBUG_REGISTERS;
        bool write = false;
        if (!GetThreadContext(t, &ctx)) {
            ++j.r.failed;
        } else if (j.on) {
            if (flag_watch::Slot0Taken(ctx.Dr7, ctx.Dr0, static_cast<std::uint32_t>(j.address)) && !Ours(ctx.Dr0)) {
                ++j.r.taken;
            } else {
                ctx.Dr0 = j.address;
                ctx.Dr7 = flag_watch::Dr7Watching(ctx.Dr7);
                write = true;
            }
        } else if ((ctx.Dr7 & 3u) != 0 && Ours(ctx.Dr0)) {
            ctx.Dr0 = 0;
            ctx.Dr7 = flag_watch::Dr7Free(ctx.Dr7);
            write = true;
        }
        if (write) {
            ctx.ContextFlags = CONTEXT_DEBUG_REGISTERS;
            if (SetThreadContext(t, &ctx)) ++j.r.set;
            else ++j.r.failed;
        }
        ResumeThread(t);
        CloseHandle(t);
    }
    CloseHandle(snap);
    return 0;
}

// False when no worker ran to its end (one could not start, or an earlier one or this one has not finished in 10 s: left
// to finish on its own, its result not read).
bool SetOnThreads(std::uintptr_t address, bool on, SetResult& out) {
    if (g_worker) {
        if (WaitForSingleObject(g_worker, 0) != WAIT_OBJECT_0) return false;
        CloseHandle(g_worker);
        g_worker = nullptr;
    }
    g_job = Job{address, on, {}};
    g_worker = CreateThread(nullptr, 64 * 1024, &SetWorker, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (!g_worker) return false;
    if (WaitForSingleObject(g_worker, 10000) != WAIT_OBJECT_0) return false;
    CloseHandle(g_worker);
    g_worker = nullptr;
    out = g_job.r;
    return true;
}

std::string Counts(const SetResult& r) {
    std::string s;
    if (r.taken) s += ", " + std::to_string(r.taken) + " left to another tool's watch";
    if (r.failed) s += ", " + std::to_string(r.failed) + " could not be set";
    return s;
}
}  // namespace flagwatchrt

// In the mod's tick, under its lock: the hits logged, and whether the watch should come on or off.
void DriveOnlineFlagWatch() {
    using namespace flagwatchrt;
    const std::uint32_t count = std::min<std::uint32_t>(g_hitCount.load(), static_cast<std::uint32_t>(kHits));
    while (g_logged < count && g_ready[g_logged].load()) {
        const auto& h = g_hits[g_logged];
        RM_LOGW("online flag watch: %s", flag_watch::Describe(h, h.thread == GetCurrentThreadId()).c_str());
        ++g_logged;
    }
    if (g_armed) {
        if (!g->match.inMatch) {
            g_request = Request::Disarm;
            g_disarmWhy = "at the match's end";
            return;
        }
        const double now = Now();
        if (g_rateSince <= 0) g_rateSince = now;
        if (now - g_rateSince >= 1.0) {
            const std::uint32_t same = g_sameWrites.load();
            const std::uint32_t inSecond = same - g_rateSame;
            g_rateSame = same;
            g_rateSince = now;
            if (inSecond > flag_watch::kMostSameWritesPerSecond) {
                g_request = Request::Disarm;
                g_disarmWhy = "early: RE5 wrote the flag " + std::to_string(inSecond) + " times in a second";
            }
        }
        return;
    }
    if (!g->settings.TestBuild() || !g->match.inMatch || !InRogueOnlineMatch() || g_armedGeneration == g->matchGeneration) return;
    // Never under Wine/Proton (its ntdll has wine_get_version): its traps come without the debug registers, so the game's own
    // writes could not be told from anything else's, and an unclaimed trap ends the game (the Deck, 2026-12-21). The other
    // PC's watch names the writer.
    if (const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll"); ntdll && GetProcAddress(ntdll, "wine_get_version")) {
        if (!g_wineTold) RM_LOGI("online flag watch: off on this machine (Wine/Proton): its traps come without the debug registers; the other PC's watch names the writer");
        g_wineTold = true;
        return;
    }
    const auto root = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
    const auto gw = root ? ReadOr<std::uintptr_t>(root + re5::off::kGameWork, 0) : 0;
    if (!gw || ReadOr<std::uint8_t>(gw + 0x56C, 0) != 1) return;
    g_armedGeneration = g->matchGeneration;
    g_request = Request::Arm;
    g_requestAddress = gw + 0x56C;
}

// In Tick, with the mod's lock let go: the watch switched as DriveOnlineFlagWatch asked.
void ApplyOnlineFlagWatch() {
    using namespace flagwatchrt;
    const Request request = std::exchange(g_request, Request::None);
    if (request == Request::None) return;
    if (request == Request::Disarm) {
        if (!g_armed) return;
        g_armed = false;
        g_address = 0;  // from here a trap on any thread switches its own watch off
        SetResult r;
        const bool ran = SetOnThreads(0, false, r);
        const std::uint32_t changes = g_hitCount.load();
        RM_LOGI("online flag watch: off %s (%s); %u changes of the flag trapped%s, %u writes left it as it was", g_disarmWhy.c_str(),
                ran ? (std::to_string(r.set) + " of " + std::to_string(r.threads) + " threads" + Counts(r)).c_str()
                    : "the switch-off did not run; each thread's trap switches its own off",
                static_cast<unsigned>(changes),
                changes > kHits ? (" (" + std::to_string(changes - kHits) + " past the first " + std::to_string(kHits) + " not listed)").c_str() : "",
                static_cast<unsigned>(g_sameWrites.load()));
        return;
    }
    const std::uintptr_t address = g_requestAddress;
    if (!g_handler) {
        g_handler = AddVectoredExceptionHandler(1, &Trap);
        if (!g_handler) {
            RM_LOGW("online flag watch: no exception handler; RE5's online flag is not watched");
            return;
        }
    }
    for (auto& ready : g_ready) ready = false;
    g_hits = {};
    g_hitCount = 0;
    g_sameWrites = 0;
    g_logged = 0;
    g_rateSince = 0;
    g_rateSame = 0;
    g_lastValue = ReadOr<std::uint8_t>(address, 1);
    Remember(address);
    g_address = address;
    SetResult r;
    if (!SetOnThreads(address, true, r)) {
        g_address = 0;  // any thread the worker did reach switches its own watch off at its first trap
        RM_LOGW("online flag watch: the worker that sets the threads' watch did not run to its end; RE5's online flag is not watched");
        return;
    }
    g_armed = r.set > 0;
    if (!g_armed) {
        g_address = 0;
        RM_LOGW("online flag watch: set on none of %d threads%s; RE5's online flag is not watched", r.threads, Counts(r).c_str());
        return;
    }
    // A write of the flag's own value from this thread (its watch was set while it waited): does the trap work here (Wine)?
    g_selfTestHit = false;
    g_selfTestBlind = false;
    g_selfTestThread = GetCurrentThreadId();
    InterlockedOr8(reinterpret_cast<volatile char*>(address), 0);
    g_selfTestThread = 0;
    const bool works = g_selfTestHit.load() && !g_selfTestBlind.load();
    RM_LOGI("online flag watch: RE5's online flag (game work +0x56C at %08X) watched on %d of %d threads%s; a test write %s",
            static_cast<unsigned>(address), r.set, r.threads, Counts(r).c_str(),
            works                  ? "trapped (the watch works)"
            : g_selfTestHit.load() ? "trapped without the debug registers (Wine?): the watch comes off"
                                   : "was NOT trapped (the watch does not work on this system): the watch comes off");
    if (!works) {
        g_armed = false;
        g_address = 0;  // from here a trap on any thread switches its own watch off
        SetResult off;
        const bool ran = SetOnThreads(0, false, off);
        RM_LOGI("online flag watch: off (%s)", ran ? (std::to_string(off.set) + " of " + std::to_string(off.threads) + " threads").c_str()
                                                   : "the switch-off did not run; each thread's trap switches its own off");
    }
}
