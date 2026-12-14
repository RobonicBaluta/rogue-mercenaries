// A call that a fault cannot take the game down with. See fault_guard.h.

#include "fault_guard.h"

#include <windows.h>

namespace rmre5 {
namespace {

// No calls in here: it runs while the fault's page may still be held (a system DLL's code among them).
int Filter(const EXCEPTION_POINTERS* info, FaultNote* note) {
    const EXCEPTION_RECORD* record = info->ExceptionRecord;
    switch (record->ExceptionCode) {
        case EXCEPTION_ACCESS_VIOLATION:
        case EXCEPTION_IN_PAGE_ERROR:
        case EXCEPTION_GUARD_PAGE:
        case EXCEPTION_ILLEGAL_INSTRUCTION:
        case EXCEPTION_PRIV_INSTRUCTION:
            break;
        default:
            return EXCEPTION_CONTINUE_SEARCH;
    }
    if (note != nullptr) {
        note->code = record->ExceptionCode;
        note->address = reinterpret_cast<std::uintptr_t>(record->ExceptionAddress);
        note->kind = record->NumberParameters > 0 ? static_cast<std::uintptr_t>(record->ExceptionInformation[0]) : 0;
        note->target = record->NumberParameters > 1 ? static_cast<std::uintptr_t>(record->ExceptionInformation[1]) : 0;
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

}  // namespace

bool RunCatchingFaults(void (*fn)(void*), void* arg, FaultNote* note) {
    __try {
        fn(arg);
        return true;
    } __except (Filter(GetExceptionInformation(), note)) {
        return false;
    }
}

// KUSER_SHARED_DATA.InterruptTime at +8, 100 ns units: LowPart, High1Time, High2Time; read High1, Low, High2 until the two
// highs agree (the kernel writes High2, Low, High1).
std::uint32_t QuietClockMs() {
    const volatile std::uint32_t* time = reinterpret_cast<const volatile std::uint32_t*>(static_cast<std::uintptr_t>(0x7FFE0008));
    std::uint64_t value = 0;
    for (int i = 0; i < 64; ++i) {
        const std::uint32_t high1 = time[1];
        const std::uint32_t low = time[0];
        value = (static_cast<std::uint64_t>(high1) << 32) | low;
        if (high1 == time[2]) break;
    }
    return static_cast<std::uint32_t>(value / 10000u);
}

const char* FaultKindText(std::uintptr_t kind) {
    switch (kind) {
        case 0: return "reading";
        case 1: return "writing";
        case 8: return "executing";
        default: return "touching";
    }
}

}  // namespace rmre5
