#include "hook_create.h"

#include <windows.h>

#include <atomic>
#include <cstdint>

#include "code_pages.h"
#include "log.h"
#include "re5_layout.h"

namespace rmre5 {
namespace {

std::atomic<int> g_waited{0};
std::atomic<int> g_madeAfter{0};

// Whether `p` lies in a code section of the game's own image (re5dx9.exe: .text, not the data sections that keep an execute
// flag): code the game itself runs, which the mod may give its execute back.
bool InGameCodeUnguarded(const void* p) {
    const auto* base = reinterpret_cast<const std::uint8_t*>(GetModuleHandleW(nullptr));
    if (!base) return false;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
    const auto at = reinterpret_cast<std::uintptr_t>(p);
    const auto start = reinterpret_cast<std::uintptr_t>(base);
    if (at < start || at - start >= nt->OptionalHeader.SizeOfImage) return false;
    const auto rva = static_cast<std::uint32_t>(at - start);
    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
        const std::uint32_t size = section->Misc.VirtualSize ? section->Misc.VirtualSize : section->SizeOfRawData;
        if (rva >= section->VirtualAddress && rva - section->VirtualAddress < size) {
            constexpr DWORD kCode = IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_EXECUTE;
            return (section->Characteristics & kCode) == kCode;
        }
    }
    return false;
}

// The image's headers can be made unreadable by a protector: a fault there is "not the game's code".
bool InGameCode(const void* p) {
    __try {
        return InGameCodeUnguarded(p);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Whether DEP is on for the game (re5dx9.exe has no NX_COMPAT: off unless the PC forces it). Unknown counts as on.
bool DepOn() {
    using DepPolicyFn = BOOL(WINAPI*)(HANDLE, LPDWORD, PBOOL);
    const HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    const auto depPolicy = kernel ? reinterpret_cast<DepPolicyFn>(GetProcAddress(kernel, "GetProcessDEPPolicy")) : nullptr;
    DWORD flags = 0;
    BOOL permanent = FALSE;
    return !depPolicy || !depPolicy(GetCurrentProcess(), &flags, &permanent) || (flags & PROCESS_DEP_ENABLE) != 0;
}

std::uint32_t ProtectionOf(const void* p) {
    MEMORY_BASIC_INFORMATION mi{};
    if (VirtualQuery(p, &mi, sizeof(mi)) != sizeof(mi) || mi.State != MEM_COMMIT) return 0;
    return mi.Protect;
}

}  // namespace

MH_STATUS CreateHookWaiting(LPVOID target, LPVOID detour, LPVOID* original) {
    MH_STATUS status = MH_CreateHook(target, detour, original);
    if (status != MH_ERROR_NOT_EXECUTABLE || !target) return status;
    ++g_waited;
    const bool gameCode = InGameCode(target);
    const bool depOn = gameCode && DepOn();
    const codepages::Waited w = codepages::WaitForCode(
        [&] {
            status = MH_CreateHook(target, detour, original);
            return status == MH_OK ? 0 : status == MH_ERROR_NOT_EXECUTABLE ? 1 : 2;
        },
        [&] { return ProtectionOf(target); }, gameCode && !depOn,
        [&](std::uint32_t protect) {
            DWORD old = 0;
            return VirtualProtect(target, 1, protect, &old) != FALSE;
        },
        [](std::uint32_t ms) { Sleep(ms); }, [] { return GetTickCount64(); });
    const char* seen = codepages::ProtectName(w.protectSeen);
    if (w.made) {
        ++g_madeAfter;
        if (w.gaveExecute) {
            RM_LOGW("hooks: the code at %p stayed without execute (%s) for %lu ms, another program's doing; the mod gave the "
                    "game's code its execute back (now %s) and hooked it",
                    target, seen, static_cast<unsigned long>(w.waitedMs), codepages::ProtectName(ProtectionOf(target)));
        } else {
            RM_LOGI("hooks: the code at %p could not run code for a moment (%s: another program changing it); hooked after %lu ms",
                    target, seen, static_cast<unsigned long>(w.waitedMs));
        }
    } else if (!w.refused) {
        RM_LOGE("hooks: the code at %p could not run code for a moment (%s); after %lu ms its hook failed for another reason: %s",
                target, seen, static_cast<unsigned long>(w.waitedMs), MH_StatusToString(status));
    } else {
        RM_LOGE("hooks: the code at %p could not run code (%s at first, %s now, %s) and the wait of %lu ms did not change that: %s",
                target, seen, codepages::ProtectName(ProtectionOf(target)),
                !gameCode ? "not the game's code" : depOn ? "the game's code, left so: with DEP on someone keeps it so on purpose"
                                                          : "the game's own code",
                static_cast<unsigned long>(w.waitedMs), MH_StatusToString(status));
    }
    return status;
}

int HooksThatWaited() { return g_waited.load(); }
int HooksMadeAfterWaiting() { return g_madeAfter.load(); }

void TestOtherProgramsPatch(const std::filesystem::path& dataDir) {
    std::error_code error;
    if (!std::filesystem::exists(dataDir / L"test_hook_pages.txt", error)) return;
    if (DepOn()) {
        RM_LOGW("hooks: TEST (test_hook_pages.txt) not run: DEP is on for the game here (its code on a page without execute "
                "would stop it); delete the file");
        return;
    }
    static void* const moment = reinterpret_cast<void*>(re5::addr::kFnCharacterSubHp);
    void* const forGood = reinterpret_cast<void*>(re5::addr::kFnMercUpdateCountdown);
    static DWORD momentWas = 0;
    DWORD forGoodWas = 0;
    const bool tookMoment = VirtualProtect(moment, 1, PAGE_READWRITE, &momentWas) != FALSE;
    const bool tookForGood = VirtualProtect(forGood, 1, PAGE_READWRITE, &forGoodWas) != FALSE;
    if (tookMoment) {
        if (HANDLE t = CreateThread(nullptr, 0, [](LPVOID) -> DWORD {
                Sleep(60);
                DWORD was = 0;
                VirtualProtect(moment, 1, momentWas, &was);
                return 0;
            }, nullptr, 0, nullptr)) {
            CloseHandle(t);
        } else {
            DWORD was = 0;
            VirtualProtect(moment, 1, momentWas, &was);
        }
    }
    RM_LOGW("hooks: TEST (test_hook_pages.txt): as another program's patch, execute taken off the code at %p (%s, %s; put back "
            "60 ms on) and at %p (%s, %s; left so); delete the file after the test",
            moment, tookMoment ? "done" : "refused", codepages::ProtectName(momentWas), forGood, tookForGood ? "done" : "refused",
            codepages::ProtectName(forGoodWas));
}

}  // namespace rmre5
