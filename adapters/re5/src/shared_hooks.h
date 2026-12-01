// Hooks another RE5 mod checks before it hooks (2026-12-01, a player's report the user passed on: "I can't use the photo mode
// when I have your mod installed, it said something like asset didn't meet the signature"). RE5 Photo Mode (an .asi, built
// with MinHook) reads the first bytes of 112 game functions once the game runs and leaves out all its hooks when one differs
// ("Game signatures did not match."); ours were already on three of them: the camera view (the scene camera), the cockpit's
// rings check and the pause screen's move (the match screens). With it loaded, those three are made only once it has checked
// (its log says so, or after kLateHookWaitSeconds), so they chain after its own (MinHook takes its jump into our trampoline);
// and our own signature check of the three takes another mod's jump at their start (re5::Signature::shared).
#pragma once

#include <initializer_list>
#include <string>
#include <string_view>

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

}  // namespace rmre5::sharedhooks
