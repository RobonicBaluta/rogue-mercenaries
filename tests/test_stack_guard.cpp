// A thread's stack keeps its guard pages whatever another thread reads (adapters/re5/src/stack_guard.h; the user's crash of
// 2026-12-15 14:11: our HUD names' search read a physics worker's guard pages, and the worker ran off its stack).
#include <catch_amalgamated.hpp>

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstddef>
#include <memory>
#include <thread>
#include <vector>

#include "../adapters/re5/src/crash.h"
#include "../adapters/re5/src/memory.h"
#include "../adapters/re5/src/stack_guard.h"

using namespace rmre5;

// crash.cpp's, which memory.cpp tells of its reads: its vectored handler is not here, so the read's own filter is what is tested.
void rmre5::SetGuardedAccess(bool) {}

namespace {

// The adapter's own guarded read (memory.cpp, as it ships).
bool Read(std::uintptr_t at) {
    std::uint32_t v = 0;
    return SafeCopy(&v, at, sizeof(v));
}

// Uses about `kb` KB of the stack, page by page.
__declspec(noinline) int Deep(int kb) {
    volatile char room[1024];
    room[0] = static_cast<char>(kb);
    return kb <= 0 ? 0 : Deep(kb - 1) + (room[0] != 0 ? 1 : 0);
}

// A thread that waits with a fresh stack, uses 200 KB of it when told, and stays (its stack goes with it).
class Parked {
public:
    Parked() : thread_([this] {
        int here = 0;
        local_.store(reinterpret_cast<std::uintptr_t>(&here));
        while (go_.load() == 0) Sleep(1);
        if (go_.load() == 1) deep_.store(Deep(200));
        while (go_.load() != 2) Sleep(1);
    }) {
        while (local_.load() == 0) Sleep(1);
    }
    ~Parked() {
        go_.store(2);
        thread_.join();
    }
    int UseStack() {
        go_.store(1);
        while (deep_.load() < 0) Sleep(1);
        return deep_.load();
    }
    [[nodiscard]] std::uintptr_t local() const { return local_.load(); }
    // The pages of its stack that have the guard on.
    [[nodiscard]] std::vector<std::uintptr_t> Guards() const {
        std::vector<std::uintptr_t> out;
        MEMORY_BASIC_INFORMATION info{};
        VirtualQuery(reinterpret_cast<const void*>(local()), &info, sizeof(info));
        const void* stack = info.AllocationBase;
        for (auto at = reinterpret_cast<std::uintptr_t>(stack);;) {
            if (VirtualQuery(reinterpret_cast<const void*>(at), &info, sizeof(info)) == 0 || info.AllocationBase != stack) break;
            const auto end = reinterpret_cast<std::uintptr_t>(info.BaseAddress) + info.RegionSize;
            if (info.State == MEM_COMMIT && (info.Protect & PAGE_GUARD) != 0) {
                for (; at < end; at += 0x1000) out.push_back(at);
            }
            at = end;
        }
        return out;
    }

private:
    std::atomic<std::uintptr_t> local_{0};
    std::atomic<int> go_{0};
    std::atomic<int> deep_{-1};
    std::thread thread_;
};

}  // namespace

TEST_CASE("Stack guard: read by another thread, a stack's guard is put back and the stack still grows", "[stack-guard]") {
    Parked worker;
    const std::vector<std::uintptr_t> guards = worker.Guards();
    REQUIRE_FALSE(guards.empty());
    const int before = stackguard::PutBack();
    // Twice: a search comes back to the same address.
    for (int pass = 0; pass < 2; ++pass) {
        for (const std::uintptr_t page : guards) CHECK_FALSE(Read(page + 0x924));
    }
    CHECK(stackguard::PutBack() == before + 2 * static_cast<int>(guards.size()));
    REQUIRE(worker.Guards() == guards);  // without them the next line would end this program, as it did the game
    CHECK(worker.UseStack() == 200);
    CHECK(Read(worker.local()));
    // The pages it has grown past get no guard: it would stand in the owner's way.
    for (const std::uintptr_t page : guards) {
        CHECK(Read(page));
        CHECK_FALSE(stackguard::Rearm(page));
    }
}

TEST_CASE("Stack guard: the last guard a stack has left is put back too", "[stack-guard]") {
    Parked worker;
    const std::vector<std::uintptr_t> guards = worker.Guards();
    REQUIRE_FALSE(guards.empty());
    // The ones under it lost to somebody else's reads.
    DWORD old = 0;
    for (std::size_t i = 0; i + 1 < guards.size(); ++i) {
        REQUIRE(VirtualProtect(reinterpret_cast<void*>(guards[i]), 1, PAGE_READWRITE, &old));
    }
    CHECK_FALSE(Read(guards.back() + 0x924));
    REQUIRE(worker.Guards() == std::vector<std::uintptr_t>{guards.back()});
    CHECK(worker.UseStack() == 200);
}

TEST_CASE("Stack guard: nothing but a guard page's fault puts a guard anywhere", "[stack-guard]") {
    const int before = stackguard::PutBack();
    CHECK_FALSE(Read(0x10));
    auto* page = static_cast<char*>(VirtualAlloc(nullptr, 0x2000, MEM_RESERVE, PAGE_READWRITE));
    REQUIRE(page != nullptr);
    CHECK_FALSE(Read(reinterpret_cast<std::uintptr_t>(page)));  // reserved only
    CHECK_FALSE(stackguard::Rearm(reinterpret_cast<std::uintptr_t>(page)));
    EXCEPTION_RECORD other{};
    other.ExceptionCode = EXCEPTION_ACCESS_VIOLATION;
    other.NumberParameters = 2;
    other.ExceptionInformation[1] = reinterpret_cast<ULONG_PTR>(&other);
    CHECK_FALSE(stackguard::AfterFault(&other));
    CHECK_FALSE(stackguard::AfterFault(nullptr));
    CHECK(stackguard::PutBack() == before);
    VirtualFree(page, 0, MEM_RELEASE);
}

TEST_CASE("Stack guard: a walk over guessed pointers is kept off the threads' stacks and off what is not there", "[stack-guard]") {
    const Parked worker;
    const auto heap = std::make_unique<std::uint32_t[]>(1024);
    auto* reserved = static_cast<char*>(VirtualAlloc(nullptr, 0x10000, MEM_RESERVE, PAGE_READWRITE));
    REQUIRE(reserved != nullptr);
    REQUIRE(VirtualAlloc(reserved + 0x4000, 0x1000, MEM_COMMIT, PAGE_READWRITE) != nullptr);
    DWORD old = 0;
    auto* closed = static_cast<char*>(VirtualAlloc(nullptr, 0x3000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    REQUIRE(closed != nullptr);
    REQUIRE(VirtualProtect(closed + 0x1000, 0x1000, PAGE_NOACCESS, &old));

    // A guard somebody put in a module: its page is out, the module is not.
    alignas(0x1000) static char module[0x3000] = {1};
    REQUIRE(VirtualProtect(module + 0x1000, 0x1000, PAGE_READWRITE | PAGE_GUARD, &old));

    const stackguard::Readable now = stackguard::Readable::Now();
    REQUIRE(VirtualProtect(module + 0x1000, 0x1000, old, &old));
    const auto has = [&now](const void* p) { return now.Has(reinterpret_cast<std::uintptr_t>(p)); };
    CHECK(has(heap.get()));
    CHECK(has(heap.get() + 1023));
    CHECK(has("the program's own text"));
    static int global = 0;
    CHECK(has(&global));
    for (const std::uintptr_t page : worker.Guards()) CHECK_FALSE(now.Has(page + 0x924));
    CHECK_FALSE(now.Has(worker.local()));
    int mine = 0;
    CHECK_FALSE(has(&mine));
    CHECK_FALSE(has(reserved));
    CHECK(has(reserved + 0x4000));
    CHECK(has(reserved + 0x4FFF));
    CHECK_FALSE(has(reserved + 0x5000));
    CHECK(has(closed));
    CHECK_FALSE(has(closed + 0x1000));
    CHECK(has(closed + 0x2000));
    CHECK(has(module));
    CHECK_FALSE(has(module + 0x1000));
    CHECK(has(module + 0x2000));
    CHECK_FALSE(now.Has(0));
    CHECK_FALSE(now.Has(0x10));
    VirtualFree(reserved, 0, MEM_RELEASE);
    VirtualFree(closed, 0, MEM_RELEASE);
}
