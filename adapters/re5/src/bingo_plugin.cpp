#include "bingo_plugin.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace rmre5::bingoplugin {

namespace {

State g_state;
std::wstring g_answer;  // what GetModuleFileNameW(NULL) says to it: "<root>\re5dx9.exe" (written before its thread runs)
std::mutex g_mutex;
std::string g_complaint;

bool IsFile(const std::wstring& path) {
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool IsFolder(const std::wstring& path) {
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

std::vector<std::wstring> Folders(const std::wstring& dir) {
    std::vector<std::wstring> out;
    WIN32_FIND_DATAW data{};
    const HANDLE h = FindFirstFileW((dir + L"*").c_str(), &data);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 && data.cFileName[0] != L'.') out.emplace_back(data.cFileName);
    } while (FindNextFileW(h, &data));
    FindClose(h);
    std::sort(out.begin(), out.end(), [](const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
    return out;
}

std::wstring WithSlash(std::wstring dir) {
    if (!dir.empty() && dir.back() != L'\\' && dir.back() != L'/') dir += L'\\';
    return dir;
}

HMODULE LoadGuarded(const wchar_t* path, DWORD* error) {
    __try {
        const HMODULE m = LoadLibraryW(path);
        *error = m != nullptr ? 0 : GetLastError();
        return m;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *error = GetExceptionCode();
        return nullptr;
    }
}

// Its imports as this mod answers them (stdcall, as Windows').
DWORD WINAPI AnswerModuleFileName(HMODULE module, LPWSTR out, DWORD size) {
    if (module != nullptr || g_answer.empty()) return GetModuleFileNameW(module, out, size);
    if (out == nullptr || size == 0) return 0;
    const DWORD n = static_cast<DWORD>(std::min<std::size_t>(g_answer.size(), size - 1));
    std::memcpy(out, g_answer.c_str(), n * sizeof(wchar_t));
    out[n] = L'\0';
    if (n < g_answer.size()) SetLastError(ERROR_INSUFFICIENT_BUFFER);
    return n;
}

int WINAPI AnswerMessageBox(HWND, LPCWSTR text, LPCWSTR, UINT) {
    std::string line;
    for (const wchar_t* p = text; p != nullptr && *p != L'\0' && line.size() < 700; ++p) line += *p == L'\n' ? ' ' : *p < 0x7F && *p >= 0x20 ? static_cast<char>(*p) : '?';
    const std::lock_guard lock(g_mutex);
    if (g_complaint.empty()) g_complaint = line.empty() ? "(no text)" : line;
    return IDOK;
}

SHORT WINAPI AnswerKeyState(int key) {
    // Ctrl is only its debug hotkeys' (Ctrl+D, Ctrl+R): never pressed for it. Its own keys (V, the Cut) are the game's players'.
    return key == VK_CONTROL || key == VK_LCONTROL || key == VK_RCONTROL ? 0 : GetAsyncKeyState(key);
}

// Its observer ("gigante exception observer") writes a line into its crash log for every fault in the process, our own guarded
// reads' too, which are no crash: 473 MB in 38 minutes on the user's PC (2026-12-16), each a write to the disk while the game
// waits. Those of this module are kept from it; the game's and its own it has as before.
std::atomic<PVECTORED_EXCEPTION_HANDLER> g_observer{nullptr};

LONG CALLBACK Observe(EXCEPTION_POINTERS* info) {
    const PVECTORED_EXCEPTION_HANDLER observer = g_observer.load();
    if (observer == nullptr || info == nullptr || info->ExceptionRecord == nullptr) return EXCEPTION_CONTINUE_SEARCH;
    return OurFault(info->ExceptionRecord->ExceptionAddress) ? EXCEPTION_CONTINUE_SEARCH : observer(info);
}

PVOID WINAPI AnswerVectoredHandler(ULONG first, PVECTORED_EXCEPTION_HANDLER handler) {
    PVECTORED_EXCEPTION_HANDLER none = nullptr;
    if (handler == nullptr || !g_observer.compare_exchange_strong(none, handler)) return AddVectoredExceptionHandler(first, handler);
    const PVOID made = AddVectoredExceptionHandler(first, &Observe);
    if (made == nullptr) g_observer = nullptr;
    return made;
}

bool Redirect(HMODULE module, const char* dll, const char* name, void* to) {
    void** const slot = ImportSlot(module, dll, name);
    if (slot == nullptr) return false;
    DWORD old = 0;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) return false;
    *slot = to;
    VirtualProtect(slot, sizeof(void*), old, &old);
    return true;
}

// A folder's short name when its own is too long for the mod's paths ("" when it has none).
std::wstring Shorter(const std::wstring& root) {
    wchar_t buffer[MAX_PATH] = {};
    const DWORD n = GetShortPathNameW(root.c_str(), buffer, MAX_PATH);
    return n > 0 && n < MAX_PATH ? std::wstring(buffer, n) : std::wstring();
}

}  // namespace

bool OurFault(const void* at) {
    const auto base = reinterpret_cast<std::uintptr_t>(&__ImageBase);
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + __ImageBase.e_lfanew);
    const auto where = reinterpret_cast<std::uintptr_t>(at);
    return where >= base && where - base < nt->OptionalHeader.SizeOfImage;
}

void** ImportSlot(HMODULE module, const char* dll, const char* name) {
    if (module == nullptr) return nullptr;
    const auto base = reinterpret_cast<std::uint8_t*>(module);
    const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return nullptr;
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (nt->Signature != IMAGE_NT_SIGNATURE || dir.VirtualAddress == 0) return nullptr;
    for (auto d = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); d->Name != 0; ++d) {
        if (_stricmp(reinterpret_cast<const char*>(base + d->Name), dll) != 0 || d->OriginalFirstThunk == 0) continue;
        auto names = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + d->OriginalFirstThunk);
        auto slots = reinterpret_cast<IMAGE_THUNK_DATA*>(base + d->FirstThunk);
        for (; names->u1.AddressOfData != 0; ++names, ++slots) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            const auto by = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);
            if (std::strcmp(by->Name, name) == 0) return reinterpret_cast<void**>(&slots->u1.Function);
        }
    }
    return nullptr;
}

std::vector<std::wstring> Find(const std::wstring& gameDir) {
    std::vector<std::wstring> out;
    const std::wstring dll(kDll);
    const std::wstring dir = WithSlash(gameDir);
    const auto look = [&](const std::wstring& folder) {
        for (const std::wstring& at : {folder + L"plugins\\" + dll, folder + dll}) {
            if (IsFile(at) && std::find(out.begin(), out.end(), at) == out.end()) out.push_back(at);
        }
    };
    const std::wstring pluginDir = dir + L"plugins\\";
    if (IsFile(pluginDir + dll)) out.push_back(pluginDir + dll);
    for (const std::wstring& f : Folders(pluginDir)) look(pluginDir + f + L"\\");
    const std::wstring drop = dir + L"RogueMercenaries\\mods\\Enemies\\" + std::wstring(kDropFolder) + L"\\";
    if (IsFolder(drop)) {
        look(drop);
        for (const std::wstring& a : Folders(drop)) {
            look(drop + a + L"\\");
            for (const std::wstring& b : Folders(drop + a + L"\\")) {
                look(drop + a + L"\\" + b + L"\\");
                for (const std::wstring& c : Folders(drop + a + L"\\" + b + L"\\")) look(drop + a + L"\\" + b + L"\\" + c + L"\\");
            }
        }
    }
    return out;
}

std::vector<std::wstring> MissingArchives(const std::wstring& root, std::string_view part) {
    std::vector<std::wstring> out;
    for (const Archive& a : kArchiveList) {
        if (!part.empty() && part != a.part) continue;
        if (!IsFile(root + L"\\" + std::wstring(kArchives) + a.path)) out.emplace_back(a.path);
    }
    return out;
}

void Load(const std::wstring& gameDir) {
    g_state = {};
    const std::vector<std::wstring> copies = Find(gameDir);
    g_state.found = !copies.empty();
    const auto take = [](HMODULE module) {
        (void)Redirect(module, "USER32.dll", "GetAsyncKeyState", reinterpret_cast<void*>(&AnswerKeyState));
        g_state.observer = Redirect(module, "KERNEL32.dll", "AddVectoredExceptionHandler", reinterpret_cast<void*>(&AnswerVectoredHandler));
        return Redirect(module, "USER32.dll", "MessageBoxW", reinterpret_cast<void*>(&AnswerMessageBox));
    };
    if (const HMODULE there = GetModuleHandleW(std::wstring(kDll).c_str())) {
        // It runs already (the game's plugins folder, or another loader): its own paths, from the game's folder.
        g_state.module = there;
        g_state.found = true;
        wchar_t path[MAX_PATH] = {};
        GetModuleFileNameW(there, path, MAX_PATH);
        g_state.path = path;
        g_state.root = WithSlash(gameDir);
        if (!g_state.root.empty()) g_state.root.pop_back();
        g_state.imports = take(there);
        g_state.observer = false;  // it may have made its observer before this
        return;
    }
    DWORD oldMode = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &oldMode);
    const std::wstring own = WithSlash(gameDir) + L"plugins\\" + std::wstring(kDll);
    for (const std::wstring& path : copies) {
        const bool installed = _wcsicmp(path.c_str(), own.c_str()) == 0;  // in the game's plugins folder: its paths are right
        std::wstring root = pluginmods::CopyRoot(path);
        if (!installed && !RootFits(root)) root = Shorter(root);
        if (root.empty() || (!installed && !RootFits(root))) {
            g_state.tooLong = true;
            continue;
        }
        // Where its logs go (plugins\debug): it makes the last folder only.
        if (!installed) CreateDirectoryW((root + L"\\plugins").c_str(), nullptr);
        DWORD error = 0;
        const HMODULE module = LoadGuarded(path.c_str(), &error);
        if (module == nullptr) {
            g_state.error = error;
            continue;
        }
        g_state.module = module;
        g_state.path = path;
        g_state.root = root;
        g_state.fromMods = !installed;
        g_state.tooLong = false;
        g_state.error = 0;
        g_state.imports = take(module);
        if (!installed) {
            g_answer = root + L"\\re5dx9.exe";
            g_state.imports = Redirect(module, "KERNEL32.dll", "GetModuleFileNameW", reinterpret_cast<void*>(&AnswerModuleFileName)) && g_state.imports;
        }
        break;
    }
    SetThreadErrorMode(oldMode, nullptr);
}

const State& Now() { return g_state; }

SetSpawnProfileFn SetSpawnProfile() {
    return g_state.module != nullptr ? reinterpret_cast<SetSpawnProfileFn>(GetProcAddress(g_state.module, "Re4SetSpawnProfile")) : nullptr;
}

ActorProfileFn ActorProfile() {
    return g_state.module != nullptr ? reinterpret_cast<ActorProfileFn>(GetProcAddress(g_state.module, "Re4ActorProfile")) : nullptr;
}

std::string Complaint() {
    const std::lock_guard lock(g_mutex);
    return g_complaint;
}

pluginmods::Status Judge(const Facts& f) {
    pluginmods::Status s;
    s.show = true;
    s.problem = true;
    if (f.running) {
        if (!f.supported) {
            s.value = "VERSION NOT KNOWN";
            s.help = "It runs, but this version of it is new to\nROGUE: no RE4 enemies come until an update.";
        } else if (f.archivesMissing) {
            s.value = "FILES MISSING";
            s.help = "Some of its enemies' files are not there. Put\nits whole download into mods\\Enemies\\Project Bingo.";
        } else if (f.lowMemory && f.largeAddress) {
            s.value = "NOT ENOUGH MEMORY";
            s.help = "An arena went without its enemies: the game ran\nshort of memory. Try it with fewer big mods.";
        } else if (!f.complaint.empty()) {
            s.value = "COULD NOT READ ITS FILES";
            s.help = "It said a file of its could not be read. Put its\nwhole download in again, then restart the game.";
        } else if (!f.largeAddress) {
            s.value = "NEEDS THE 4GB PATCH";
            s.help = "The Zealots need more memory than the game may use:\nput the 4GB Patch on re5dx9.exe. The others can come.";
        } else if (!f.giantSupported) {
            s.value = "RUNNING, NO EL GIGANTE";
            s.help = "This version of it is new to ROGUE: its Zealots and\nthe Bella Sisters come, El Gigante after an update.";
        } else {
            s.problem = false;
            s.value = "RUNNING";
            s.help = "RE4 enemies by Cixon64 join your solo runs: Los\nIluminados, the Bella Sisters and El Gigante.";
        }
        return s;
    }
    if (f.foundNow && !f.foundAtStart) {
        s.value = "RESTART THE GAME";
        s.help = "It is there now. Restart the game to start it.";
        return s;
    }
    if (f.tooLong) {
        s.value = "FOLDER NAME TOO LONG";
        s.help = "Its folder's path is too long for it. Give the\nfolder in mods\\Enemies\\Project Bingo a short name.";
        return s;
    }
    if (f.foundAtStart) {
        s.value = "COULD NOT START";
        s.help = f.startError != 0 ? "It did not start (error " + std::to_string(f.startError) + "). Send the\nadapter.log from the logs folder."
                                   : "It is there but did not start. Send the\nadapter.log from the logs folder.";
        return s;
    }
    if (f.unpacking) {
        s.value = "UNPACKING";
        s.help = "Its download is being unpacked. Then restart\nthe game to start it.";
        return s;
    }
    if (!f.unpackProblem.empty()) {
        s.value = "NOT UNPACKED";
        s.help = "Its download could not be unpacked:\n" + f.unpackProblem + ".\nExtract it into mods\\Enemies\\Project Bingo yourself.";
        return s;
    }
    if (f.loaderOnly) {
        s.value = "WRONG DOWNLOAD";
        s.help = "That is the MT Framework Extender, which ROGUE\ndoes not need. Put Project Bingo's own ZIP there.";
        return s;
    }
    return {};
}

}  // namespace rmre5::bingoplugin
