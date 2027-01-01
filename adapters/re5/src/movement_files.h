#pragma once

// The launcher and the game must agree about which copy runs, including a manual install next to RE5.
// Both lists are in startup order. Ignore the launcher's temporary extraction folders until validated.
#include <windows.h>

#include <algorithm>
#include <cwchar>
#include <string>
#include <vector>

#include "plugin_mods.h"

#pragma comment(lib, "version.lib")

namespace rmre5::movementfiles {

inline bool IsPluginLoader(const std::wstring& path) {
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    if (size == 0 || size > (1u << 20)) return false;
    std::vector<unsigned char> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data())) return false;
    struct Translation {
        WORD language, codepage;
    };
    std::vector<Translation> translations;
    Translation* listed = nullptr;
    UINT bytes = 0;
    if (VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<LPVOID*>(&listed), &bytes) && listed) {
        translations.assign(listed, listed + bytes / sizeof(Translation));
    }
    translations.push_back({0x0409, 0x04B0});  // US English, Unicode: what the loader's own resource carries
    for (const Translation& t : translations) {
        wchar_t key[64];
        std::swprintf(key, 64, L"\\StringFileInfo\\%04x%04x\\ProductName", t.language, t.codepage);
        wchar_t* value = nullptr;
        UINT chars = 0;
        if (VerQueryValueW(data.data(), key, reinterpret_cast<LPVOID*>(&value), &chars) && value && chars > 0) {
            std::wstring_view name(value, wcsnlen(value, chars));
            while (!name.empty() && name.back() == L' ') name.remove_suffix(1);
            if (pluginmods::SameText(name, pluginmods::kLoaderProduct)) return true;
        }
    }
    return false;
}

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

// LoadAll starts plugins\*.dll and each folder's own plugins\*.dll before the base mod's loose
// fallback copies. The launcher must show the same first copy when more than one exists.
inline std::vector<std::wstring> PluginCopies(const std::wstring& game, const std::wstring& dll, bool loose) {
    std::vector<std::wstring> out;
    const auto add = [&](const std::wstring& path) {
        if (IsFile(path)) out.push_back(path);
    };
    const std::wstring plugins = game + L"plugins\\";
    add(plugins + dll);
    const auto folders = Folders(plugins);
    for (const auto& f : folders) {
        const auto top = plugins + f + L"\\";
        if (pluginmods::SameText(f, L"plugins")) add(top + dll);
        add(top + L"plugins\\" + dll);
    }
    if (loose)
        for (const auto& f : folders)
            if (!pluginmods::SameText(f, L"plugins")) add(plugins + f + L"\\" + dll);
    return out;
}

inline std::vector<std::wstring> FindEnhancedMovement(const std::wstring& gameDir) {
    const std::wstring dir = WithSlash(gameDir);
    const std::wstring dll(pluginmods::kEmDll);
    auto out = PluginCopies(dir, dll, true);
    const auto look = [&](const std::wstring& folder) {  // <folder>\plugins\ (its download as it comes) or <folder> itself
        for (const std::wstring& at : {folder + L"plugins\\" + dll, folder + dll}) {
            if (IsFile(at) && std::find(out.begin(), out.end(), at) == out.end()) out.push_back(at);
        }
    };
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
    auto copies = PluginCopies(dir, std::wstring(pluginmods::kEmFixDll), false);
    const auto look = [&](const std::wstring& folder) {
        const auto path = folder + std::wstring(pluginmods::kEmFixDll);
        if (IsFile(path)) copies.push_back(path);
    };
    look(drop);
    for (const auto& folder : Folders(drop)) look(drop + folder + L"\\");
    return copies;
}

}  // namespace rmre5::movementfiles
