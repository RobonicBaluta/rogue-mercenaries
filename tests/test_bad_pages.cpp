// A guarded read does not fault twice on the same page with nothing there (adapters/re5/src/bad_pages.h): the user's
// evening with Project Bingo, 2026-12-16, had some 1,000 to 2,500 faults a second of ours, each a line its observer wrote to
// the disk (473 MB). What it answers stays the same: no memory, no read; memory there since, the read works at once.
#include <catch_amalgamated.hpp>

#include <windows.h>

#include <cstdint>

#include "../adapters/re5/src/bad_pages.h"
#include "../adapters/re5/src/memory.h"

using namespace rmre5;

namespace {

volatile LONG g_faults = 0;
LONG CALLBACK Count(EXCEPTION_POINTERS* info) {
    if (info->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) InterlockedIncrement(&g_faults);
    return EXCEPTION_CONTINUE_SEARCH;
}

struct Counting {
    PVOID handler = AddVectoredExceptionHandler(1, &Count);
    Counting() { g_faults = 0; }
    ~Counting() { RemoveVectoredExceptionHandler(handler); }
    [[nodiscard]] long faults() const { return g_faults; }
};

}  // namespace

TEST_CASE("guarded reads: a page without memory faults once, not a thousand times a second", "[memory]") {
    const std::size_t pages = 4 * 4096;
    auto* const at = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, pages, MEM_RESERVE, PAGE_NOACCESS));
    REQUIRE(at != nullptr);
    const auto address = reinterpret_cast<std::uintptr_t>(at);
    for (auto& page : badpages::g_pages) page = 0;  // another case's fault may have been at this address
    const Counting count;
    int read = 0;
    for (std::uintptr_t i = 0; i < 1000; ++i) read += ReadOr<std::uint32_t>(address + 4 * i, 7u) == 7u ? 0 : 1;
    CHECK(read == 0);
    CHECK(count.faults() == 1);
    // A block that reaches into it from a page before.
    std::uint32_t value = 0;
    CHECK_FALSE(SafeCopy(&value, address + 4096 - 2, sizeof value));
    CHECK_FALSE(SafeWrite(address + 8, &value, sizeof value));
    CHECK(count.faults() == 1);

    // Memory there by now: read and written at once, without a fault.
    REQUIRE(VirtualAlloc(at, 4096, MEM_COMMIT, PAGE_READWRITE) != nullptr);
    CHECK(SafeStore<std::uint32_t>(address + 8, 0x12345678u));
    CHECK(ReadOr<std::uint32_t>(address + 8, 7u) == 0x12345678u);
    CHECK(count.faults() == 1);

    // Read-only memory is read; a write to it fails, and after the first without a fault; the page stays readable.
    DWORD old = 0;
    REQUIRE(VirtualProtect(at, 4096, PAGE_READONLY, &old));
    const long before = count.faults();
    for (int i = 0; i < 50; ++i) CHECK_FALSE(SafeStore<std::uint32_t>(address + 8, 1u));
    CHECK(count.faults() == before + 1);
    CHECK(ReadOr<std::uint32_t>(address + 8, 7u) == 0x12345678u);

    // Gone again: it fails, and one fault tells so.
    REQUIRE(VirtualProtect(at, 4096, PAGE_READWRITE, &old));
    CHECK(SafeStore<std::uint32_t>(address + 8, 2u));
    VirtualFree(at, 4096, MEM_DECOMMIT);
    const long gone = count.faults();
    for (int i = 0; i < 50; ++i) CHECK(ReadOr<std::uint32_t>(address + 8, 7u) == 7u);
    CHECK(count.faults() == gone + 1);
    VirtualFree(at, 0, MEM_RELEASE);
}
