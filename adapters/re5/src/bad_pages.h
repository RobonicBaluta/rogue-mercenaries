#pragma once

// Pages a guarded copy (memory.cpp) faulted on. A scan of a character's 16 KB for what hangs on them (the finishes' dressing,
// the guns out of sight) takes every number there for an address, and a 1.0 (3F800000) is one: some 1,000 to 2,500 faults a
// second in the user's runs, most of them on the same few dozen pages (2026-12-16). Alone that is a little time lost; with
// Project Bingo's plugin, whose observer writes a line into its log for every fault of the game's process, each was a write to
// the disk, 473 MB of them in 38 minutes. So a page that faulted once is asked about (VirtualQuery) before it is touched
// again: still no memory there, the copy fails as it did, without a fault; memory there by now, it is read as ever.

#include <windows.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace rmre5::badpages {

constexpr std::size_t kSlots = 1024;  // one page a slot, the last one that faulted there
inline std::array<std::atomic<std::uintptr_t>, kSlots> g_pages{};

inline std::atomic<std::uintptr_t>& Slot(std::uintptr_t page) { return g_pages[(page ^ (page >> 10)) & (kSlots - 1)]; }

/// A copy's fault: its page is asked about from now on. Page 0 is none of them (it marks a free slot).
inline void Note(const EXCEPTION_RECORD* record) {
    if (record == nullptr || record->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || record->NumberParameters < 2) return;
    const std::uintptr_t page = static_cast<std::uintptr_t>(record->ExceptionInformation[1]) >> 12;
    if (page != 0) Slot(page).store(page, std::memory_order_relaxed);
}

/// Whether a copy of `size` bytes at `at` would fault on a page that did before.
inline bool Refuses(std::uintptr_t at, std::size_t size, bool write) {
    if (size == 0) return false;
    const std::uintptr_t last = (at + size - 1) >> 12;
    for (std::uintptr_t page = at >> 12; page <= last; ++page) {
        std::atomic<std::uintptr_t>& slot = Slot(page);
        if (page == 0 || slot.load(std::memory_order_relaxed) != page) continue;
        constexpr DWORD kWritable = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        constexpr DWORD kReadable = kWritable | PAGE_READONLY | PAGE_EXECUTE_READ;
        MEMORY_BASIC_INFORMATION info{};
        if (VirtualQuery(reinterpret_cast<const void*>(page << 12), &info, sizeof(info)) == 0 || info.State != MEM_COMMIT ||
            (info.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0 || (info.Protect & (write ? kWritable : kReadable)) == 0) {
            return true;
        }
        if (write || (info.Protect & kWritable) != 0) {  // memory one may read and write: nothing to ask any more
            std::uintptr_t was = page;
            slot.compare_exchange_strong(was, 0, std::memory_order_relaxed);
        }
    }
    return false;
}

}  // namespace rmre5::badpages
