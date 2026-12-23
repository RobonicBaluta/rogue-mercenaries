// Enhanced Movement limited in Rogue runs: the adapter's side of em_limits.h (finding EM in the game, its import of
// WritePrivateProfileStringW, holding its switches while a run is on).
#include "em_limits.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "log.h"
#include "memory.h"
#include "plugin_mods.h"

namespace rmre5::emlimits {
namespace {

std::mutex g_mutex;  // the limiter: the game's tick and EM's writes to its settings file (any thread)
Limiter g_limiter;
State g_state;
bool g_looked = false;  // its code read (once, the first tick it is there)
int g_wait = 0;         // ticks until the next look for its DLL
std::wstring g_iniPath;  // RE5EnhancedMovement.ini beside its DLL ("" unknown)
int g_changedTold = 0;   // "changed (EM's menu)" lines logged

using WriteProfileFn = BOOL(WINAPI*)(LPCWSTR section, LPCWSTR key, LPCWSTR value, LPCWSTR file);
WriteProfileFn g_origWrite = nullptr;

struct GameMemory final : Memory {
    bool Read32(std::uint32_t at, std::int32_t& out) override { return SafeRead(at, out); }
    bool Write32(std::uint32_t at, std::int32_t value) override { return SafeStore(at, value); }
    bool Read8(std::uint32_t at, std::uint8_t& out) override { return SafeRead(at, out); }
    bool Write8(std::uint32_t at, std::uint8_t value) override { return SafeStore(at, value); }
};

std::string Narrow(LPCWSTR text) {
    std::string out;
    for (const wchar_t* p = text; p && *p && out.size() < 64; ++p) out += *p < 0x80 ? static_cast<char>(*p) : '?';
    return out;
}

// EM's writes to RE5EnhancedMovement.ini: while a run holds a setting, the player's own value goes in place of Rogue's.
BOOL WINAPI WriteProfileDetour(LPCWSTR section, LPCWSTR key, LPCWSTR value, LPCWSTR file) {
    if (section != nullptr && key != nullptr && value != nullptr) {
        std::optional<std::string> own;
        {
            std::lock_guard lock(g_mutex);
            own = g_limiter.FileValue(Narrow(section), Narrow(key), Narrow(value));
        }
        if (own) {
            static int told = 0;
            if (told++ < 20) {
                RM_LOGI("enhanced movement: in run: its settings file gets [%s] %s=%s, the player's own (not the run's %s)", Narrow(section).c_str(),
                        Narrow(key).c_str(), own->c_str(), Narrow(value).c_str());
            }
            const std::wstring wide(own->begin(), own->end());
            return g_origWrite(section, key, wide.c_str(), file);
        }
    }
    return g_origWrite(section, key, value, file);
}

struct Image {
    std::uintptr_t base = 0;
    const IMAGE_NT_HEADERS32* nt = nullptr;
};

std::optional<Image> ImageOf(HMODULE module) {
    const auto base = reinterpret_cast<std::uintptr_t>(module);
    IMAGE_DOS_HEADER dos{};
    if (!SafeRead(base, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew <= 0 || dos.e_lfanew > 0x1000) return std::nullopt;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + static_cast<std::uintptr_t>(dos.e_lfanew));
    IMAGE_NT_HEADERS32 copy{};
    if (!SafeRead(reinterpret_cast<std::uintptr_t>(nt), copy) || copy.Signature != IMAGE_NT_SIGNATURE ||
        copy.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC) {
        return std::nullopt;
    }
    return Image{base, nt};
}

// Its import of WritePrivateProfileStringW (KERNEL32), pointed at WriteProfileDetour. False: not there.
bool HookFileWrites(const Image& img) {
    const IMAGE_DATA_DIRECTORY& dir = img.nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (dir.VirtualAddress == 0) return false;
    const FARPROC real = GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "WritePrivateProfileStringW");
    for (auto* desc = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(img.base + dir.VirtualAddress); desc->Name != 0; ++desc) {
        const char* dll = reinterpret_cast<const char*>(img.base + desc->Name);
        if (_stricmp(dll, "KERNEL32.dll") != 0) continue;
        auto* slot = reinterpret_cast<std::uintptr_t*>(img.base + desc->FirstThunk);
        const auto* names = desc->OriginalFirstThunk != 0 ? reinterpret_cast<const IMAGE_THUNK_DATA32*>(img.base + desc->OriginalFirstThunk) : nullptr;
        for (std::size_t i = 0; slot[i] != 0; ++i) {
            bool match = false;
            if (names != nullptr && names[i].u1.AddressOfData != 0 && !IMAGE_SNAP_BY_ORDINAL32(names[i].u1.Ordinal)) {
                const auto* byName = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(img.base + names[i].u1.AddressOfData);
                match = std::strcmp(reinterpret_cast<const char*>(byName->Name), "WritePrivateProfileStringW") == 0;
            } else {
                match = real != nullptr && slot[i] == reinterpret_cast<std::uintptr_t>(real);
            }
            if (!match) continue;
            DWORD old = 0;
            if (!VirtualProtect(&slot[i], sizeof(slot[i]), PAGE_READWRITE, &old)) return false;
            g_origWrite = reinterpret_cast<WriteProfileFn>(slot[i]);
            slot[i] = reinterpret_cast<std::uintptr_t>(&WriteProfileDetour);
            VirtualProtect(&slot[i], sizeof(slot[i]), old, &old);
            return true;
        }
    }
    return false;
}

std::string Names(const std::vector<int>& settings) {
    std::string out;
    for (const int s : settings) out += (out.empty() ? "" : ", ") + std::string(kSettingNames[static_cast<std::size_t>(s)]);
    return out;
}

// The first tick it is there: its version, its switches, its file writes.
void Look(HMODULE module) {
    g_looked = true;
    g_state.loaded = true;
    wchar_t path[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameW(module, path, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        std::wstring dir(path, n);
        const std::size_t slash = dir.find_last_of(L"\\/");
        if (slash != std::wstring::npos) g_iniPath = dir.substr(0, slash + 1) + L"RE5EnhancedMovement.ini";
    }
    const std::optional<Image> img = ImageOf(module);
    if (!img) {
        RM_LOGW("enhanced movement: limits: its DLL's headers could not be read; nothing of it is limited in runs");
        g_state.version = "unreadable";
        g_state.notFound = "all of it";
        return;
    }
    const std::uint32_t linkTime = img->nt->FileHeader.TimeDateStamp, imageSize = img->nt->OptionalHeader.SizeOfImage;
    g_state.version = VersionId(linkTime, imageSize);
    g_state.known = !KnownVersion(linkTime, imageSize).empty();
    // Its code read where it is (a copy loaded at another base has its addresses moved with it), each taken address checked to
    // lie in its own writable data.
    const auto* sections = IMAGE_FIRST_SECTION(img->nt);
    const WORD count = img->nt->FileHeader.NumberOfSections;
    const auto isData = [&](std::uint32_t a) {
        for (WORD i = 0; i < count; ++i) {
            const IMAGE_SECTION_HEADER& s = sections[i];
            const std::uintptr_t lo = img->base + s.VirtualAddress, hi = lo + std::max<DWORD>(s.Misc.VirtualSize, s.SizeOfRawData);
            if ((s.Characteristics & IMAGE_SCN_MEM_WRITE) != 0 && (s.Characteristics & IMAGE_SCN_MEM_EXECUTE) == 0 && a >= lo && a + 4 <= hi)
                return true;
        }
        return false;
    };
    Layout layout;
    for (WORD i = 0; i < count; ++i) {
        const IMAGE_SECTION_HEADER& s = sections[i];
        if ((s.Characteristics & IMAGE_SCN_MEM_EXECUTE) == 0 || s.Misc.VirtualSize == 0) continue;
        std::vector<std::uint8_t> code(s.Misc.VirtualSize);
        if (!SafeCopy(code.data(), img->base + s.VirtualAddress, code.size())) continue;
        const Layout found = FindLayout(code.data(), code.size(), isData);
        const auto take = [](std::uint32_t& into, std::uint32_t from) {
            if (into == 0) into = from;
        };
        take(layout.guns, found.guns);
        take(layout.dodge, found.dodge);
        if (layout.moveKeyboard == 0) {
            layout.moveKeyboard = found.moveKeyboard;
            layout.movePad = found.movePad;
        }
        if (layout.runKeyboard == 0) {
            layout.runKeyboard = found.runKeyboard;
            layout.runPad = found.runPad;
        }
        if (layout.drone == 0) {
            layout.drone = found.drone;
            layout.droneA = found.droneA;
            layout.droneB = found.droneB;
        }
    }
    g_limiter = Limiter(layout);
    g_state.hasDrone = layout.drone != 0;
    const bool droneExpected = KnownVersion(linkTime, imageSize) != "3.5";
    g_state.notFound = NotFound(g_limiter, droneExpected);
    const bool hooked = HookFileWrites(*img);
    RM_LOGI("enhanced movement: limits: version %s (%s, linked %08X, image %X at %08X): guns %08X, dodge %08X, movement %08X/%08X, running "
            "%08X/%08X, drone %08X; not found: %s; its settings file %s",
            g_state.version.c_str(), g_state.known ? "checked" : "new to Rogue", static_cast<unsigned>(linkTime), static_cast<unsigned>(imageSize),
            static_cast<unsigned>(img->base), layout.guns, layout.dodge, layout.moveKeyboard, layout.movePad, layout.runKeyboard, layout.runPad,
            layout.drone, g_state.notFound.empty() ? "nothing" : g_state.notFound.c_str(),
            hooked ? "kept from the run's values" : "NOT guarded (its import was not found): a save of EM's settings in a run would keep them");
}

}  // namespace

namespace {

constexpr INT kMissing = -0x5EED;  // GetPrivateProfileIntW's answer for a key that is not there (not a value of EM's)

std::optional<std::int32_t> ReadFileValue(int s) {
    const FileKey& fk = kFileKeys[static_cast<std::size_t>(s)];
    const std::wstring section(fk.section.begin(), fk.section.end()), key(fk.key.begin(), fk.key.end());
    const INT inFile = static_cast<INT>(GetPrivateProfileIntW(section.c_str(), key.c_str(), kMissing, g_iniPath.c_str()));
    if (inFile == kMissing) return std::nullopt;
    return inFile;
}

// When a run takes hold (readFile): what EM's settings file has for those settings, so the check after the run changes only
// what the run changed. Called without the lock.
void NoteFile(const std::vector<int>& settings) {
    if (settings.empty() || g_iniPath.empty()) return;
    for (const int s : settings) {
        const std::optional<std::int32_t> inFile = ReadFileValue(s);
        std::lock_guard lock(g_mutex);
        g_limiter.NoteFileBefore(s, inFile);
    }
}

// After a run's grace (checkFile): EM's settings file read for the settings the run held, and a run's value found there put back
// to the player's own (FileFix). Called without the lock: the file is written with the system's own function, not through EM's
// import.
void CheckFile(const std::vector<int>& settings) {
    if (settings.empty()) return;
    if (g_iniPath.empty()) {
        RM_LOGW("enhanced movement: after the run: its settings file was not found; not checked");
        return;
    }
    std::string fixed;
    for (const int s : settings) {
        const FileKey& fk = kFileKeys[static_cast<std::size_t>(s)];
        const std::wstring section(fk.section.begin(), fk.section.end()), key(fk.key.begin(), fk.key.end());
        const std::optional<std::int32_t> inFile = ReadFileValue(s);
        std::optional<std::int32_t> fix;
        {
            std::lock_guard lock(g_mutex);
            fix = g_limiter.FileFix(s, inFile);
        }
        if (!fix) continue;
        const std::wstring value = std::to_wstring(*fix);
        const bool ok = WritePrivateProfileStringW(section.c_str(), key.c_str(), value.c_str(), g_iniPath.c_str()) != FALSE;
        fixed += (fixed.empty() ? "" : ", ") + std::string(kSettingNames[static_cast<std::size_t>(s)]) + "=" + std::to_string(*fix) +
                 (ok ? "" : " (NOT written)");
    }
    RM_LOGI("enhanced movement: after the run: its settings file checked%s%s", fixed.empty() ? ", right as it was" : "; the run's values put back to the player's: ",
            fixed.c_str());
}

TickReport DriveLocked(bool inRun) {
    std::lock_guard lock(g_mutex);
    if (!g_looked) {
        if (g_wait-- > 0) return {};
        g_wait = 60;
        const HMODULE module = GetModuleHandleW(std::wstring(pluginmods::kEmDll).c_str());
        if (module == nullptr) return {};
        Look(module);
    }
    GameMemory mem;
    TickReport r = g_limiter.Tick(inRun, mem);
    g_state.holding = g_limiter.Holding();
    if (r.began) {
        RM_LOGI("enhanced movement: in run: holds %s off for the run%s%s", r.taken.empty() ? "nothing" : Names(r.taken).c_str(),
                r.insane.empty() ? "" : "; left alone (values EM would not have): ", Names(r.insane).c_str());
        if (!r.taken.empty()) {
            std::string own;
            for (const int s : r.taken) own += (own.empty() ? "" : ", ") + std::to_string(g_limiter.SlotOf(s).own);
            RM_LOGI("enhanced movement: in run: the player's own values, back after the run: %s", own.c_str());
        }
    }
    if (!r.changedBack.empty() && g_changedTold++ < 20) {
        RM_LOGI("enhanced movement: in run: %s changed (EM's menu): held off again, the new value kept for after the run", Names(r.changedBack).c_str());
    }
    if (r.droneOff) {
        static int told = 0;
        if (told++ < 10) RM_LOGI("enhanced movement: in run: its drone was on: turned off (off in runs)");
    }
    if (r.ended) {
        RM_LOGI("enhanced movement: in run: the run is over: the player's own values are back%s%s", r.leftChanged.empty() ? "" : "; changed meanwhile, left: ",
                Names(r.leftChanged).c_str());
    }
    return r;
}

}  // namespace

TickReport Drive(bool inRun) {
    TickReport r = DriveLocked(inRun);
    NoteFile(r.readFile);
    CheckFile(r.checkFile);
    return r;
}

State Current() {
    std::lock_guard lock(g_mutex);
    return g_state;
}

}  // namespace rmre5::emlimits
