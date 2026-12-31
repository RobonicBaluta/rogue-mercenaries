#include "late_hooks.h"

#include "hook_create.h"

#include <windows.h>

#include <psapi.h>

#include <algorithm>
#include <filesystem>
#include <iterator>
#include <string>
#include <vector>

#include "log.h"
#include "shared_hooks.h"

namespace rmre5::latehooks {
namespace {

struct Kept {
    std::uintptr_t target = 0;
    void* detour = nullptr;
    void** original = nullptr;
    std::string what;
    std::vector<const sharedhooks::Checker*> by;  // the loaded mods that check it
    bool* lateFailure;
};
std::vector<Kept> g_kept;  // the startup thread's only

bool Loaded(const sharedhooks::Checker& c) {
    if (GetModuleHandleW(c.module) == nullptr) return false;
    return !c.byLog || !ModuleLog(c.module, c.log).empty();
}

// Every loaded module of that file name, GetModuleHandle's first: a mod's xinput1_3.dll loaded from plugins\ stands behind
// Windows' own, which the game loaded.
std::vector<HMODULE> ModulesNamed(const wchar_t* name) {
    std::vector<HMODULE> out;
    if (HMODULE first = GetModuleHandleW(name)) out.push_back(first);
    if (out.empty()) return out;
    HMODULE all[1024];
    DWORD bytes = 0;
    if (!K32EnumProcessModules(GetCurrentProcess(), all, sizeof(all), &bytes)) return out;
    const std::size_t count = std::min<std::size_t>(bytes / sizeof(HMODULE), std::size(all));
    for (std::size_t i = 0; i < count; ++i) {
        wchar_t path[MAX_PATH] = {};
        if (all[i] == out.front() || GetModuleFileNameW(all[i], path, MAX_PATH) == 0) continue;
        if (_wcsicmp(std::filesystem::path(path).filename().c_str(), name) == 0) out.push_back(all[i]);
    }
    return out;
}

// A file's text as written since this process started (empty when it is older or unreadable).
std::string FileThisSession(const std::filesystem::path& file) {
    FILETIME created{}, exited{}, kernel{}, user{};
    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
    HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return {};
    std::string text;
    FILETIME written{};
    if (GetFileTime(h, nullptr, nullptr, &written) && CompareFileTime(&written, &created) >= 0) {
        text.resize(256 * 1024);
        DWORD got = 0;
        if (ReadFile(h, text.data(), static_cast<DWORD>(text.size()), &got, nullptr)) text.resize(got);
        else text.clear();
    }
    CloseHandle(h);
    return text;
}

}  // namespace

std::string ModuleLog(const wchar_t* module, const wchar_t* logName) {
    for (HMODULE mod : ModulesNamed(module)) {
        wchar_t path[MAX_PATH] = {};
        if (GetModuleFileNameW(mod, path, MAX_PATH) == 0) continue;
        std::string text = FileThisSession(std::filesystem::path(path).parent_path() / logName);
        if (!text.empty()) return text;
    }
    return {};
}

bool Waiting() {
    static const bool waiting = std::any_of(std::begin(sharedhooks::kCheckers), std::end(sharedhooks::kCheckers), Loaded);
    return waiting;
}

MH_STATUS Queue(std::uintptr_t target, void* detour, void** original, const char* what, bool* lateFailure) {
    std::vector<const sharedhooks::Checker*> by;
    for (const sharedhooks::Checker& c : sharedhooks::kCheckers) {
        if (sharedhooks::Checks(c, target) && Loaded(c)) by.push_back(&c);
    }
    if (!by.empty()) {
        std::string names;
        for (const sharedhooks::Checker* c : by) names += std::string(names.empty() ? "" : " and ") + c->name;
        RM_LOGI("compat: hook %s at 0x%08X waits for %s (it checks that function before it hooks)", what, static_cast<unsigned>(target),
                names.c_str());
        g_kept.push_back({target, detour, original, what, std::move(by), lateFailure});
        return MH_OK;
    }
    auto* fn = reinterpret_cast<void*>(target);
    MH_STATUS status = CreateHookWaiting(fn, detour, original);
    if (status == MH_OK) status = MH_QueueEnableHook(fn);
    return status;
}

void ApplyLate() {
    if (g_kept.empty()) return;
    std::vector<const sharedhooks::Checker*> waitFor;
    for (const Kept& k : g_kept) {
        for (const sharedhooks::Checker* c : k.by) {
            if (std::find(waitFor.begin(), waitFor.end(), c) == waitFor.end()) waitFor.push_back(c);
        }
    }
    const DWORD start = GetTickCount();
    for (const sharedhooks::Checker* c : waitFor) {
        bool checked = false;
        while (GetTickCount() - start < sharedhooks::kLateHookWaitMs) {
            if (c->checked(ModuleLog(c->module, c->log))) {
                checked = true;
                break;
            }
            Sleep(250);
        }
        // A mod that queues its hooks says so a moment before it turns them on (RE3Controls): ours come after, not between.
        if (checked) Sleep(500);
        RM_LOGI("compat: %s %s after %lu ms", c->name, checked ? "has checked its hooks" : "said nothing", GetTickCount() - start);
    }
    RM_LOGI("compat: our %zu hook(s) another mod checks go on now, after its own", g_kept.size());
    int made = 0;
    for (const Kept& k : g_kept) {
        auto* fn = reinterpret_cast<void*>(k.target);
        MH_STATUS status = CreateHookWaiting(fn, k.detour, k.original);
        if (status == MH_OK) status = MH_QueueEnableHook(fn);
        if (status == MH_OK) {
            ++made;
        } else {
            if (k.lateFailure) *k.lateFailure = true;
            RM_LOGE("compat: hook %s at 0x%08X failed: %s", k.what.c_str(), static_cast<unsigned>(k.target), MH_StatusToString(status));
        }
    }
    const MH_STATUS applied = MH_ApplyQueued();
    if (applied != MH_OK) {
        for (const Kept& k : g_kept) if (k.lateFailure) *k.lateFailure = true;
        RM_LOGE("compat: the late hooks could not be enabled: %s", MH_StatusToString(applied));
    } else RM_LOGI("compat: %d late hook(s) enabled", made);
    g_kept.clear();
}

}  // namespace rmre5::latehooks
