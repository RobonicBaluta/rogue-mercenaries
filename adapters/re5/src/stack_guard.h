#pragma once

// A thread's stack grows by its guard pages: the first touch below the part in use takes the guard off, and Windows gives the
// thread more stack, but only when the thread itself touched it. Read by another thread, the guard goes off all the same (the
// reader gets 0x80000001) and nothing grows: the owner later runs over the pages that lost it into pages that are not there,
// with no stack left for any handler, and the game is gone without a line in our log. The user's crash of 2026-12-15 14:11 (a
// physics worker, re5dx9.exe+0xA4381C writing 0x3846BE58, its stack's limit still 0x3846E000): the HUD names' search follows
// what looks like a pointer through objects, their tables and the game's code, and there "D9 46 38" and "C7 46 38" (fld and
// mov on [esi+38h], two of the commonest instructions) read as 0x3846D9xx and 0x3846C7xx, the two guard pages of a stack that
// Windows had put at 0x38270000.
//
// So: a walk over guessed pointers asks Readable first, and a guard one of our reads took off all the same is put back
// (crash.cpp's vectored handler, memory.cpp's filter).

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <utility>
#include <vector>

namespace rmre5::stackguard {

inline std::atomic<int> g_putBack{0};

/// Guards put back since the start.
inline int PutBack() { return g_putBack.load(std::memory_order_relaxed); }

/// After a guard page's fault that is not the owner's: the guard put back on the page `address` is in. Nothing but system calls
/// (it runs inside exception handlers). False when there was nothing to put back.
inline bool Rearm(std::uintptr_t address) {
    MEMORY_BASIC_INFORMATION info{};
    if (VirtualQuery(reinterpret_cast<const void*>(address), &info, sizeof(info)) == 0) return false;
    if (info.State != MEM_COMMIT || info.Type != MEM_PRIVATE || (info.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0) return false;
    // Pages in use and then a guard under this one: the owner has grown past it in the meantime, and a guard here would be in its
    // way. With no guard left under it this one is the last, and goes back whatever is below.
    bool inUse = false;
    for (std::uintptr_t page = address & ~std::uintptr_t{0xFFF};;) {
        MEMORY_BASIC_INFORMATION below{};
        if (VirtualQuery(reinterpret_cast<const void*>(page - 1), &below, sizeof(below)) == 0 ||
            below.AllocationBase != info.AllocationBase || below.State != MEM_COMMIT) {
            break;
        }
        if ((below.Protect & PAGE_GUARD) != 0) {
            if (inUse) return false;
            break;
        }
        inUse = true;
        page = reinterpret_cast<std::uintptr_t>(below.BaseAddress);
    }
    DWORD old = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(address), 1, info.Protect | PAGE_GUARD, &old)) return false;
    g_putBack.fetch_add(1, std::memory_order_relaxed);
    return true;
}

/// For an exception handler: Rearm when `record` is a guard page's fault.
inline bool AfterFault(const EXCEPTION_RECORD* record) {
    if (record == nullptr || record->ExceptionCode != EXCEPTION_GUARD_PAGE || record->NumberParameters < 2) return false;
    return Rearm(static_cast<std::uintptr_t>(record->ExceptionInformation[1]));
}

/// The memory a walk over guessed pointers may read, as it is now: committed, readable, and no thread's stack (an allocation
/// of its own, no module, with a guard page in it). Pages can still go away while the walk runs: its reads stay guarded.
class Readable {
public:
    static Readable Now() {
        Readable out;
        SYSTEM_INFO si{};
        GetSystemInfo(&si);
        const auto high = reinterpret_cast<std::uintptr_t>(si.lpMaximumApplicationAddress);
        std::uintptr_t allocation = 0;
        std::size_t first = 0;  // the allocation's first range in `out`
        bool guarded = false;
        const auto close = [&] {
            if (guarded) out.ranges_.resize(first);
            first = out.ranges_.size();
            guarded = false;
        };
        for (auto at = reinterpret_cast<std::uintptr_t>(si.lpMinimumApplicationAddress); at < high;) {
            MEMORY_BASIC_INFORMATION info{};
            if (VirtualQuery(reinterpret_cast<const void*>(at), &info, sizeof(info)) == 0) break;
            const auto base = reinterpret_cast<std::uintptr_t>(info.BaseAddress);
            const std::uintptr_t end = base + info.RegionSize;
            if (end <= at) break;
            const std::uintptr_t owner = info.State == MEM_FREE ? 0 : reinterpret_cast<std::uintptr_t>(info.AllocationBase);
            if (owner != allocation) {
                close();
                allocation = owner;
            }
            if (info.State == MEM_COMMIT) {
                if ((info.Protect & PAGE_GUARD) != 0) {
                    guarded = guarded || info.Type == MEM_PRIVATE;
                } else if ((info.Protect & PAGE_NOACCESS) == 0) {
                    out.ranges_.emplace_back(base, end);
                }
            }
            at = end;
        }
        close();
        return out;
    }

    [[nodiscard]] bool Has(std::uintptr_t address) const {
        const auto after = std::upper_bound(ranges_.begin(), ranges_.end(), address,
                                            [](std::uintptr_t a, const std::pair<std::uintptr_t, std::uintptr_t>& r) { return a < r.first; });
        return after != ranges_.begin() && address < std::prev(after)->second;
    }

private:
    std::vector<std::pair<std::uintptr_t, std::uintptr_t>> ranges_;  // begin, end; in order
};

}  // namespace rmre5::stackguard
