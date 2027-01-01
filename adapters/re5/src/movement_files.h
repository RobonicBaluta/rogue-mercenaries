#pragma once

// The launcher and the game must agree about which copy runs, including a manual install next to RE5.
// Both lists are in startup order. Ignore the launcher's temporary extraction folders until validated.
#include <windows.h>

#include <algorithm>
#include <string>
#include <vector>

#include "plugin_mods.h"

namespace rmre5::movementfiles {

// The subfolders of `dir` (a mod's own folder dropped in plugins\ as it comes), in name order.
inline std::vector<std::wstring> Folders(const std::wstring& dir) {
    std::vector<std::wstring> out;
    WIN32_FIND_DATAW found;
    HANDLE h = FindFirstFileW((dir + L"*").c_str(), &found);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        const std::wstring name = found.cFileName;
        if (name != L"." && name != L".." && name.rfind(L".rm-unpack-", 0) != 0) out.push_back(name);
    } while (FindNextFileW(h, &found));
    FindClose(h);
    std::sort(out.begin(), out.end(), [](const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
    return out;
}

inline std::wstring WithSlash(std::wstring dir) {
    if (!dir.empty() && dir.back() != L'\\' && dir.back() != L'/') dir += L'\\';
    return dir;
}

inline bool IsFile(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

inline bool IsFolder(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

inline std::vector<std::wstring> FindEnhancedMovement(const std::wstring& gameDir) {
    std::vector<std::wstring> out;
    const std::wstring dll(pluginmods::kEmDll);
    const auto look = [&](const std::wstring& folder) {  // <folder>\plugins\ (its download as it comes) or <folder> itself
        for (const std::wstring& at : {folder + L"plugins\\" + dll, folder + dll}) {
            if (IsFile(at) && std::find(out.begin(), out.end(), at) == out.end()) out.push_back(at);
        }
    };
    const std::wstring dir = WithSlash(gameDir);
    const std::wstring pluginDir = dir + L"plugins\\";
    if (IsFile(pluginDir + dll)) out.push_back(pluginDir + dll);
    for (const std::wstring& f : Folders(pluginDir)) look(pluginDir + f + L"\\");
    const std::wstring mods = dir + L"RogueMercenaries\\mods\\";
    const std::wstring drop = mods + std::wstring(pluginmods::kEmDropFolder) + L"\\";
    if (IsFolder(drop)) {
        look(drop);
        for (const std::wstring& a : Folders(drop)) {
            look(drop + a + L"\\");
            for (const std::wstring& b : Folders(drop + a + L"\\")) look(drop + a + L"\\" + b + L"\\");
        }
    }
    for (const std::wstring& top : Folders(mods)) {
        // The folders made for skins, guns and the player's own guns hold none (and many of their own).
        if (pluginmods::SameText(top, L"Skins") || pluginmods::SameText(top, L"Weapons") || pluginmods::SameText(top, L"Custom") ||
            pluginmods::SameText(top, L"Motions") || pluginmods::SameText(top, pluginmods::kEmDropFolder) ||
            pluginmods::SameText(top, pluginmods::kEmFixDropFolder))
            continue;
        look(mods + top + L"\\");
        for (const std::wstring& a : Folders(mods + top + L"\\")) look(mods + top + L"\\" + a + L"\\");
    }
    return out;
}

inline std::vector<std::wstring> FindEmFix(const std::wstring& gameDir) {
    // Nexus 1391 is a single DLL at the root of its ZIP. Prefer the maker's manual install, then the
    // launcher's separate folder (loose DLL or one extracted download). Never load from an unfinished unpack.
    const std::wstring dir = WithSlash(gameDir);
    const std::wstring drop = dir + L"RogueMercenaries\\mods\\" + std::wstring(pluginmods::kEmFixDropFolder) + L"\\";
    std::vector<std::wstring> copies;
    const auto look = [&](const std::wstring& folder) {
        const auto path = folder + std::wstring(pluginmods::kEmFixDll);
        if (IsFile(path)) copies.push_back(path);
    };
    look(dir + L"plugins\\");
    look(dir + L"plugins\\plugins\\");
    for (const auto& folder : Folders(dir + L"plugins\\")) look(dir + L"plugins\\" + folder + L"\\plugins\\");
    look(drop);
    for (const auto& folder : Folders(drop)) look(drop + folder + L"\\");
    return copies;
}

}  // namespace rmre5::movementfiles
