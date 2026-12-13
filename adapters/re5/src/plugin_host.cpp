#include "plugin_host.h"

#include <algorithm>
#include <cstdio>
#include <cwchar>

#include "plugin_mods.h"

#pragma comment(lib, "version.lib")

namespace rmre5::plugins {
namespace {

std::vector<Entry> g_entries;
bool g_loadedAll = false;
// Every plugin with DirectInput8Create, in load order: the game's call goes through the first, and its
// call to "dinput8.dll" (by name, this DLL) through the next, and so on, the last one's to the system's.
std::vector<CreateFn> g_chain;
thread_local int t_inChain = 0;

bool HasExtension(const std::wstring& name, const wchar_t* ext) {
    const std::size_t n = std::wcslen(ext);
    return name.size() > n && _wcsicmp(name.c_str() + name.size() - n, ext) == 0;
}

std::wstring Stem(const std::wstring& name) {
    const std::size_t dot = name.find_last_of(L'.');
    return dot == std::wstring::npos ? name : name.substr(0, dot);
}

// The files of `dir` matching `pattern` with exactly that extension (a short 8.3 name can make
// "*.dll" match "a.dllx"), in name order.
std::vector<std::wstring> Files(const std::wstring& dir, const wchar_t* pattern, const wchar_t* ext) {
    std::vector<std::wstring> out;
    WIN32_FIND_DATAW found;
    HANDLE h = FindFirstFileW((dir + pattern).c_str(), &found);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        const std::wstring name = found.cFileName;
        if (HasExtension(name, ext)) out.push_back(name);
    } while (FindNextFileW(h, &found));
    FindClose(h);
    std::sort(out.begin(), out.end(), [](const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
    return out;
}

// The subfolders of `dir` (a mod's own folder dropped in plugins\ as it comes), in name order.
std::vector<std::wstring> Folders(const std::wstring& dir) {
    std::vector<std::wstring> out;
    WIN32_FIND_DATAW found;
    HANDLE h = FindFirstFileW((dir + L"*").c_str(), &found);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        const std::wstring name = found.cFileName;
        if (name != L"." && name != L"..") out.push_back(name);
    } while (FindNextFileW(h, &found));
    FindClose(h);
    std::sort(out.begin(), out.end(), [](const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
    return out;
}

// No C++ objects here (__try): a plugin whose own start throws is a failed load, not the game's end.
// LOAD_WITH_ALTERED_SEARCH_PATH: the DLLs a plugin needs are looked for next to it first (in plugins\
// or its own folder), not only next to the game.
HMODULE LoadGuarded(const wchar_t* path, DWORD* error) {
    HMODULE module = nullptr;
    __try {
        module = LoadLibraryExW(path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        *error = module ? 0 : GetLastError();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        module = nullptr;
        *error = GetExceptionCode();
    }
    return module;
}

std::wstring WithSlash(std::wstring dir) {
    if (!dir.empty() && dir.back() != L'\\' && dir.back() != L'/') dir += L'\\';
    return dir;
}

bool IsFile(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool IsFolder(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

}  // namespace

bool IsPluginLoader(const std::wstring& path) {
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

std::vector<std::wstring> FindEnhancedMovement(const std::wstring& gameDir) {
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
            pluginmods::SameText(top, L"Motions") || pluginmods::SameText(top, pluginmods::kEmDropFolder))
            continue;
        look(mods + top + L"\\");
        for (const std::wstring& a : Folders(mods + top + L"\\")) look(mods + top + L"\\" + a + L"\\");
    }
    return out;
}

void LoadEnhancedMovement(const std::wstring& gameDir) {
    const std::wstring dll(pluginmods::kEmDll);
    if (GetModuleHandleW(dll.c_str()) != nullptr) return;  // it runs (from plugins\, or a folder there)
    // Each copy in turn until one starts; one LoadAll tried is not tried again. plugins\ itself first: under another
    // loader that has not reached it yet, the same file is the same module when that loader loads it.
    DWORD oldMode = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &oldMode);
    for (const std::wstring& path : FindEnhancedMovement(gameDir)) {
        if (std::any_of(g_entries.begin(), g_entries.end(), [&](const Entry& e) { return _wcsicmp(e.path.c_str(), path.c_str()) == 0; }))
            continue;
        Entry e;
        e.path = path;
        e.loaded = LoadGuarded(e.path.c_str(), &e.error) != nullptr;
        e.why = e.loaded ? "Enhanced Movement, from where it was put (its moves are read from beside it)" : "could not be loaded";
        const bool started = e.loaded;
        g_entries.push_back(std::move(e));
        if (started) break;
    }
    SetThreadErrorMode(oldMode, nullptr);
}

void LoadAll(HMODULE self, const std::wstring& gameDir) {
    if (g_loadedAll) return;  // once
    g_loadedAll = true;
    wchar_t selfPath[MAX_PATH] = {};
    GetModuleFileNameW(self, selfPath, MAX_PATH);
    std::wstring dir = gameDir;
    if (!dir.empty() && dir.back() != L'\\' && dir.back() != L'/') dir += L'\\';
    const std::wstring pluginDir = dir + L"plugins\\";
    struct Source {
        const std::wstring* dir;
        const wchar_t* pattern;
        const wchar_t* ext;
    };
    std::vector<Source> sources = {{&pluginDir, L"*.dll", L".dll"}, {&pluginDir, L"*.asi", L".asi"}};
    // A mod's own folder in plugins\ as it comes (its files beside it): its dinput8.dll and its .asi, and when it has a
    // plugins folder of its own (a download made for the plugin loader, Enhanced Movement's), what is in there: its
    // dinput8.dll is then the loader, left out below.
    std::vector<std::wstring> folders;
    for (const std::wstring& f : Folders(pluginDir)) {
        folders.push_back(pluginDir + f + L"\\");
        if (IsFolder(pluginDir + f + L"\\plugins")) folders.push_back(pluginDir + f + L"\\plugins\\");
    }
    for (const std::wstring& f : folders) {
        const bool own = f.size() > 9 && _wcsicmp(f.c_str() + f.size() - 9, L"\\plugins\\") == 0;
        sources.push_back({&f, own ? L"*.dll" : L"dinput8.dll", L".dll"});
        sources.push_back({&f, L"*.asi", L".asi"});
    }
    sources.push_back({&dir, L"*.asi", L".asi"});
    // A plugin that cannot load says so in the log, not in a message box at the game's start.
    DWORD oldMode = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &oldMode);
    for (const Source& source : sources) {
        for (const std::wstring& name : Files(*source.dir, source.pattern, source.ext)) {
            Entry e;
            e.path = *source.dir + name;
            if (_wcsicmp(e.path.c_str(), selfPath) == 0) {
                e.skipped = true;
                e.why = "this DLL";
            } else if (_wcsicmp(Stem(name).c_str(), L"RogueMercenaries") == 0) {
                e.skipped = true;
                e.why = "Rogue Mercenaries again, for the other loaders (this dinput8.dll is the one that runs)";
            } else if (pluginmods::SameText(name, pluginmods::kEmDll) && GetModuleHandleW(name.c_str()) != nullptr) {
                e.skipped = true;  // a second copy (plugins\ and a folder there): one runs
                e.why = "Enhanced Movement runs already (another copy of it)";
            } else if (HasExtension(name, L".dll") && IsPluginLoader(e.path)) {
                e.skipped = true;
                e.loader = true;
                e.why = "a plugin loader (Enhanced Movement's dinput8.dll is one): this DLL loads the plugins itself";
            } else {
                const HMODULE module = LoadGuarded(e.path.c_str(), &e.error);
                if (module == self) {
                    FreeLibrary(module);
                    e.skipped = true;
                    e.why = "this DLL";
                } else if (module != nullptr) {
                    e.loaded = true;
                    if (const FARPROC create = GetProcAddress(module, "DirectInput8Create")) {
                        e.directInput = true;
                        e.chained = true;
                        e.why = g_chain.empty() ? "a dinput8.dll of its own: the game's DirectInput goes through it"
                                                : "a dinput8.dll of its own too: the game's DirectInput goes through it after the one before";
                        g_chain.push_back(reinterpret_cast<CreateFn>(create));
                    }
                } else {
                    e.why = "could not be loaded";
                }
            }
            g_entries.push_back(std::move(e));
        }
    }
    SetThreadErrorMode(oldMode, nullptr);
}

const std::vector<Entry>& Entries() { return g_entries; }

HRESULT DirectInput8Create(CreateFn fallback, HINSTANCE instance, DWORD version, REFIID riid, LPVOID* out, LPUNKNOWN outer) {
    const int at = t_inChain;
    if (at >= 0 && static_cast<std::size_t>(at) < g_chain.size()) {
        ++t_inChain;
        const HRESULT result = g_chain[static_cast<std::size_t>(at)](instance, version, riid, out, outer);
        --t_inChain;
        return result;
    }
    return fallback ? fallback(instance, version, riid, out, outer) : E_FAIL;
}

}  // namespace rmre5::plugins
