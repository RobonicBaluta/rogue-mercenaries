// Hooks another RE5 mod checks before it hooks (2026-12-01, a player's report the user passed on: "I can't use the photo mode
// when I have your mod installed, it said something like asset didn't meet the signature"). RE5 Photo Mode (an .asi, built
// with MinHook) reads the first bytes of 112 game functions once the game runs and leaves out all its hooks when one differs
// ("Game signatures did not match."); ours were already on three of them: the camera view (the scene camera), the cockpit's
// rings check and the pause screen's move (the match screens). Enhanced Movement does the same (2026-12-04, the user: "check
// why EM doesn't work on my deck right now"; its log: "ERROR: hook install failed; rollback attempted."): before it hooks it
// wants the camera view's first bytes as the game has them (55 8B EC 83 E4 F0, and the camera's vtable slot 0x00F6CA64 on
// it), and our hook on it had gone on first. With such a mod loaded, our hooks on the functions it checks are made only once
// it has checked (its log says so, or after kLateHookWaitMs), so they chain after its own (MinHook takes its jump into our
// trampoline); and our own signature check of them takes another mod's jump at their start (re5::Signature::shared).
// RE3Controls (2026-12-17, a Nexus player through the user, desk bug-from-nexus; its source, v1.9) checks each function it
// hooks by its first bytes too; of ours, the action prompts' check, where it puts prompts on A in place of X (its X
// reloads). Its DLL is an xinput1_3.dll, a name Windows' own and RE5Fix's have too: its log beside it tells it apart.
#pragma once

#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>

#include "plugin_mods.h"

namespace rmre5::sharedhooks {

inline constexpr const wchar_t* kPhotoModeModule = L"RE5.PhotoMode.asi";
inline constexpr const wchar_t* kPhotoModeLog = L"RE5.PhotoMode.log";
inline constexpr unsigned kLateHookWaitMs = 60000;

/// `hexPattern` ("55 8B EC ...") with its first `count` bytes as "??": another mod's jump and what it overwrote.
inline std::string WildcardPrefix(std::string_view hexPattern, unsigned count) {
    std::string out;
    unsigned index = 0;
    std::size_t at = 0;
    while (at < hexPattern.size()) {
        while (at < hexPattern.size() && hexPattern[at] == ' ') ++at;
        if (at >= hexPattern.size()) break;
        std::size_t end = at;
        while (end < hexPattern.size() && hexPattern[end] != ' ') ++end;
        if (!out.empty()) out += ' ';
        out += index < count ? std::string_view("??") : hexPattern.substr(at, end - at);
        ++index;
        at = end;
    }
    return out;
}

/// Whether RE5 Photo Mode's log says its signature checks are over: it hooked, left its hooks out or gave up.
inline bool PhotoModeChecked(std::string_view log) {
    for (std::string_view marker : {std::string_view("Hook installed @"), std::string_view("Hook installation skipped"),
                                    std::string_view("Hook installation failed"), std::string_view("Hook setup failed"),
                                    std::string_view("Game signatures did not match"), std::string_view("Game entry point not reached"),
                                    std::string_view("Image base mismatch")}) {
        if (log.find(marker) != std::string_view::npos) return true;
    }
    return false;
}

/// Whether RE3Controls' log says its checks are over: its last hook, the action prompts' (made, or not), or it stays off.
inline bool Re3ControlsChecked(std::string_view log) {
    return log.find("ActionSlot::Check") != std::string_view::npos || log.find("the mod stays off") != std::string_view::npos;
}

/// Whether Enhanced Movement's log says its checks are over: it hooked, or left everything out.
inline bool EnhancedMovementChecked(std::string_view log) { return pluginmods::EmHookState(log) != pluginmods::EmHooks::Unknown; }

/// A mod that checks game functions before it hooks them: its module, its log beside it, when the log says it has
/// checked, and which of our hook targets it checks (0: every one queued through latehooks).
struct Checker {
    const char* name;
    const wchar_t* module;
    const wchar_t* log;
    bool (*checked)(std::string_view log);
    std::uintptr_t target;
    /// The module's file name is not its own (other mods and Windows have one too): it counts only with `log`, written since
    /// the game started, beside it.
    bool byLog = false;
};

inline constexpr std::uintptr_t kCameraView = 0x00835C20;         // re5::addr::kFnCameraView
inline constexpr std::uintptr_t kActionPromptCheck = 0x00766F00;  // re5::addr::kFnActionPromptCheck

inline constexpr Checker kCheckers[] = {
    // Photo Mode: the camera view, the cockpit's rings check and the pause screen's move (each queued through latehooks).
    {"RE5 Photo Mode", kPhotoModeModule, kPhotoModeLog, &PhotoModeChecked, 0},
    // Enhanced Movement (0.3.37; its check function's byte compares read statically, 2026-12-04): of ours, the camera view.
    {"Enhanced Movement", L"RE5EnhancedMovement.dll", L"RE5EnhancedMovement.log", &EnhancedMovementChecked, kCameraView},
    // RE3Controls: of ours, the action prompts' check.
    {"RE3Controls", L"xinput1_3.dll", L"RE3Controls.log", &Re3ControlsChecked, kActionPromptCheck, true},
};

/// Whether `checker` checks our hook on `target`.
inline bool Checks(const Checker& checker, std::uintptr_t target) { return checker.target == 0 || checker.target == target; }

}  // namespace rmre5::sharedhooks
