// Archive preloading. See resources.h.

#include "hook_create.h"
#include "resources.h"

#include <windows.h>

#include <MinHook.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <mutex>
#include <string>

#include "engine.h"
#include "file_redirect.h"
#include "file_redirect_match.h"
#include "log.h"
#include "majini_look.h"
#include "memory.h"
#include "re5_layout.h"
#include "resource_heap.h"
#include "stage_files.h"

namespace rmre5::resources {
namespace {

using CommitFn = int(__thiscall*)(std::uintptr_t loader);
using LoadClassFn = void(__thiscall*)(std::uintptr_t loader, std::uintptr_t dti, int flag);
using LoadUnitFn = void(__thiscall*)(std::uintptr_t loader, int category, unsigned id, unsigned variant, int flag);
using LookupFn = std::uintptr_t(__cdecl*)(const char* name, std::uintptr_t baseDti);
using ByIdFn = std::uintptr_t(__cdecl*)(std::uint32_t classId);
using RequestFn = void(__thiscall*)(std::uintptr_t loader, const char* path, std::uintptr_t dti, int flag);

// Loader ([kResourceLoader]): list n has its request count at +0x2070C + n*0x14 and its
// request array at +0x20718 + n*0x14; +0x207D0 is the list being built. A request (0x54
// bytes) holds the path at +4, the loaded resource at +0x44, its state at +0x48 (0 not asked
// for this time, 1/4 new, 3 kept) and the class at +0x4C.
constexpr std::size_t kListCount = 9;
constexpr std::size_t kListSize = 0x2070C;
constexpr std::size_t kListArray = 0x20718;
constexpr std::size_t kListStride = 0x14;
constexpr std::size_t kCurrentList = 0x207D0;
constexpr std::size_t kRequestPath = 0x4;
constexpr std::size_t kRequestResource = 0x44;
constexpr std::size_t kRequestState = 0x48;
constexpr std::size_t kRequestClass = 0x4C;
constexpr std::size_t kResourceRefs = 0x44;  // a loaded resource's count of who holds it (FUN_00447020 lets go of it at 0)
constexpr int kPlayerList = 3;
constexpr int kEnemyList = 4;
constexpr int kStageList = 6;  // the stage's archive (FUN_007D5050)
// Category 7, id = the item id: guns uWpNN (0x01NN), other items uItNNNN (the spray 0x0304:
// uIt0304); the game's area load queues every item of a Mercenaries loadout this way.
constexpr int kItemCategory = 7;

CommitFn g_origCommit = nullptr;
std::atomic<bool> g_available{false};
std::mutex g_mutex;
Extras g_run;
Extras g_dev;

bool InMercenaries() {
    const auto app = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
    const auto work = app ? ReadOr<std::uintptr_t>(app + re5::off::kGameWork, 0) : 0;
    const int mode = work ? ReadOr<std::int32_t>(work + re5::off::kGameMode, -1) : -1;
    return mode == 2 || mode == 5;
}

bool QueueClass(std::uintptr_t loader, const char* name) {
    __try {
        const auto lookup = reinterpret_cast<LookupFn>(re5::addr::kFnClassLookup);
        const std::uintptr_t dti = lookup(name, re5::addr::kDtiLookupUnitBase);
        if (!dti) return false;
        reinterpret_cast<LoadClassFn>(re5::addr::kFnLoadClassArchive)(loader, dti, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool QueueUnit(std::uintptr_t loader, int category, unsigned id) {
    __try {
        reinterpret_cast<LoadUnitFn>(re5::addr::kFnLoadUnitArchive)(loader, category, id, 0, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool QueueRequest(std::uintptr_t loader, const char* path, std::uintptr_t dti = 0) {
    __try {
        reinterpret_cast<RequestFn>(re5::addr::kFnLoadRequest)(loader, path, dti, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The game ends with "Failed open file" when an archive it was asked for does not exist, so
// archives are queued only when <game>\nativePC_MT\Image\Archive\<name>.arc is there.
bool ArchiveFileExists(const std::string& name) {
    char exe[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameA(nullptr, exe, MAX_PATH);
    std::string path(exe, n);
    path = path.substr(0, path.find_last_of("\\/") + 1) + "nativePC_MT\\Image\\Archive\\" + name + ".arc";
    const DWORD attributes = GetFileAttributesA(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool QueueArchive(std::uintptr_t loader, const std::string& name) {
    if (!ArchiveFileExists(name)) return false;
    const std::string path = "Image\\Archive\\" + name;
    return QueueRequest(loader, path.c_str());
}

template <typename T>
void AddUnique(std::vector<T>& to, const std::vector<T>& from) {
    for (const T& v : from) {
        if (std::find(to.begin(), to.end(), v) == to.end()) to.push_back(v);
    }
}

std::mutex g_stageMutex;
stagefiles::Files g_stageFiles;

std::wstring Widen(const std::string& ascii) { return std::wstring(ascii.begin(), ascii.end()); }

// Not known which file it is: asked for again at the next commit, whichever is wanted then.
void ForgetStageFile(const std::string& path) {
    std::lock_guard lock(g_stageMutex);
    for (auto& [held, file] : g_stageFiles) {
        if (_stricmp(held.c_str(), path.c_str()) == 0) file = L"?";
    }
}

// The stage's list is about to be committed: an archive the game would keep though another file is wanted for its name now
// (stage_files.h) is let go of with the commit, like one not asked for, and asked for again as a new one.
void ReadStageAgain(std::uintptr_t loader) {
    const int count = ReadOr<std::int32_t>(loader + kListSize + kStageList * kListStride, 0);
    const auto array = ReadOr<std::uintptr_t>(loader + kListArray + kStageList * kListStride, 0);
    if (count <= 0 || count > 1024 || !array) return;
    std::vector<std::uintptr_t> requests;
    std::vector<stagefiles::Request> list;
    for (int i = 0; i < count; ++i) {
        const auto request = ReadOr<std::uintptr_t>(array + static_cast<std::size_t>(i) * 4, 0);
        if (!request) continue;
        requests.push_back(request);
        list.push_back({ReadCString(request + kRequestPath, 64), ReadOr<std::int32_t>(request + kRequestState, 0)});
    }
    const std::vector<fileredirect::Redirect> redirects = fileredirect::Redirects();
    const auto wanted = [&redirects](const std::string& path) {
        const fileredirect::Redirect* r = fileredirect::FileRedirectFor(fileredirect::LowerPath(Widen(path) + L".arc"), redirects, L"");
        return r != nullptr ? r->target : std::wstring();
    };
    std::vector<std::size_t> again;
    {
        std::lock_guard lock(g_stageMutex);
        again = stagefiles::ToReadAgain(list, wanted, g_stageFiles);
    }
    for (const std::size_t i : again) {
        const std::uintptr_t old = requests[i];
        const std::string& path = list[i].path;
        const auto resource = ReadOr<std::uintptr_t>(old + kRequestResource, 0);
        const int refs = resource ? ReadOr<std::int32_t>(resource + kResourceRefs, -1) : 0;
        // Under a name nothing asks for, so the new request is not taken for it; state 0, the game's own "not asked for".
        SafeStore<char>(old + kRequestPath + path.size() - 1, '~');
        SafeStore<std::int32_t>(old + kRequestState, 0);
        const bool queued = QueueRequest(loader, path.c_str(), ReadOr<std::uintptr_t>(old + kRequestClass, 0));
        if (!queued) {  // the one it holds stays: another map's, never none
            SafeStore<char>(old + kRequestPath + path.size() - 1, path.back());
            SafeStore<std::int32_t>(old + kRequestState, 3);
            ForgetStageFile(path);
        }
        const std::wstring file = wanted(path);
        RM_LOGI("resources: %s is another file now (%s): %s (it was held by %d)", path.c_str(),
                file.empty() ? "the game's own" : "a fan map's", queued ? "read again" : "could not be asked for again, the last one stays", refs);
        if (queued && refs > 1) {
            // Somebody else has the archive too: the game finds it by its name and may hand out the same one again.
            RM_LOGW("resources: %s is held by %d, not the loader alone: the last map may stay; it is asked for again at the next load", path.c_str(), refs);
            ForgetStageFile(path);
        }
    }
}

int __fastcall CommitDetour(std::uintptr_t loader, void*) {
    const int list = ReadOr<std::int32_t>(loader + kCurrentList, -1);
    if (list == kStageList) ReadStageAgain(loader);
    if ((list == kPlayerList || list == kEnemyList) && InMercenaries()) {
        Extras extras;
        {
            std::lock_guard lock(g_mutex);
            extras = g_run;
            AddUnique(extras.enemyClasses, g_dev.enemyClasses);
            AddUnique(extras.enemyWeapons, g_dev.enemyWeapons);
            AddUnique(extras.playerItems, g_dev.playerItems);
            AddUnique(extras.enemyArchives, g_dev.enemyArchives);
            AddUnique(extras.uiArchives, g_dev.uiArchives);
        }
        // A Kijuju look fights with its Majini's motions and sounds (majini_look.h): that class comes with it.
        AddLookFighters(extras.enemyClasses);
        // Requests already in the list are only kept (the loader skips duplicates).
        std::string done;
        int failed = 0;
        if (list == kEnemyList) {
            // Screen archives too: the screens' own list (1) is released when a match starts.
            for (const std::string& name : extras.uiArchives) {
                if (QueueArchive(loader, name)) done += " " + name;
                else ++failed;
            }
            // Only classes whose archive exists; a name that is no class (an effect, a boss's
            // parts) loads as its archive.
            for (const std::string& name : extras.enemyClasses) {
                if (!ArchiveFileExists(name)) ++failed;
                else if (QueueClass(loader, name.c_str())) done += " " + name;
                else if (QueueArchive(loader, name)) done += " " + name + "(archive)";
                else ++failed;
            }
            for (const std::uint32_t weapon : extras.enemyWeapons) {
                char buf[16];
                std::snprintf(buf, sizeof(buf), " %X", weapon);
                if (QueueUnit(loader, static_cast<int>(weapon >> 16), weapon & 0xFFFF)) done += buf;
                else ++failed;
            }
            for (const std::string& name : extras.enemyArchives) {
                if (QueueArchive(loader, name)) done += " " + name;
                else ++failed;
            }
        } else {
            for (const std::uint16_t item : extras.playerItems) {
                char buf[16];
                std::snprintf(buf, sizeof(buf), " %04X", item);
                if (QueueUnit(loader, kItemCategory, item)) done += buf;
                else ++failed;
            }
        }
        if (!done.empty() || failed) {
            RM_LOGI("resources: list %d (%s) extras queued:%s%s", list, list == kEnemyList ? "enemies" : "player items",
                    done.c_str(), failed ? " (some unknown or without an archive)" : "");
        }
        // The stage's load starts: how much room the game's resource heap has for it, and the most the last stage took
        // (a full heap stops the game with "inflate: ??? : -2"; resource_heap.h).
        if (list == kEnemyList) {
            const std::string heap = resourceheap::UsageText(true);
            if (!heap.empty()) {
                RM_LOGI("memory: the game's resource heap as the stage loads: %s; the most since the last load %.1f MB", heap.c_str(),
                        resourceheap::TakePeakMb());
            }
        }
    }
    return g_origCommit(loader);
}

std::uintptr_t Loader() { return ReadOr<std::uintptr_t>(re5::addr::kResourceLoader, 0); }

template <typename Visit>
void ForEachRequest(Visit&& visit) {
    const std::uintptr_t loader = Loader();
    if (!loader) return;
    for (std::size_t n = 0; n < kListCount; ++n) {
        const int count = ReadOr<std::int32_t>(loader + kListSize + n * kListStride, 0);
        const auto array = ReadOr<std::uintptr_t>(loader + kListArray + n * kListStride, 0);
        if (count <= 0 || count > 1024 || !array) continue;
        for (int i = 0; i < count; ++i) {
            const auto request = ReadOr<std::uintptr_t>(array + static_cast<std::size_t>(i) * 4, 0);
            if (request) visit(static_cast<int>(n), request);
        }
    }
}

}  // namespace

bool Install() {
    if (!engine::Caps().resources) {
        RM_LOGW("resources: loader signatures missing; no preloading");
        return false;
    }
    auto* target = reinterpret_cast<void*>(re5::addr::kFnLoadListCommit);
    MH_STATUS status = CreateHookWaiting(target, reinterpret_cast<void*>(&CommitDetour), reinterpret_cast<void**>(&g_origCommit));
    if (status == MH_OK) status = MH_QueueEnableHook(target);
    if (status != MH_OK) {
        RM_LOGE("resources: hook on the load list commit failed: %s", MH_StatusToString(status));
        return false;
    }
    g_available = true;
    RM_LOGI("resources: hook on the load list commit queued");
    return true;
}

bool Available() { return g_available.load(); }

void SetRunExtras(Extras extras) {
    std::lock_guard lock(g_mutex);
    g_run = std::move(extras);
}

void SetDevExtras(Extras extras) {
    std::lock_guard lock(g_mutex);
    g_dev = std::move(extras);
}

namespace {
std::uintptr_t ClassById(std::uint32_t classId) {
    __try {
        return reinterpret_cast<ByIdFn>(re5::addr::kFnClassById)(classId);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
}  // namespace

std::string ClassNameById(std::uint32_t classId) {
    const std::uintptr_t dti = ClassById(classId);
    const auto name = dti ? ReadOr<std::uintptr_t>(dti + 4, 0) : 0;
    return name ? ReadCString(name, 64) : std::string();
}

bool WeaponLoaded(std::uint16_t item) {
    const std::string name = ClassNameById(static_cast<std::uint32_t>(kItemCategory) << 24 | static_cast<std::uint32_t>(item) << 8);
    return !name.empty() && ArchiveLoaded(name);
}

std::set<std::string> LoadedArchiveNames() {
    std::set<std::string> out;
    constexpr char kPrefix[] = "image\\archive\\";
    constexpr std::size_t kPrefixSize = sizeof(kPrefix) - 1;
    ForEachRequest([&](int, std::uintptr_t request) {
        if (!ReadOr<std::uintptr_t>(request + kRequestResource, 0)) return;
        std::string path = ReadCString(request + kRequestPath, 64);
        std::transform(path.begin(), path.end(), path.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (path.size() > kPrefixSize && path.compare(0, kPrefixSize, kPrefix) == 0) out.insert(path.substr(kPrefixSize));
    });
    return out;
}

bool EnemyWeaponLoaded(std::uint32_t arm) {
    if (arm <= 0xFFFF) return false;
    const std::string name = ClassNameById((arm >> 16) << 24 | (arm & 0xFFFFu) << 8);
    return !name.empty() && ArchiveLoaded(name);
}

bool ArchiveLoaded(const std::string& name) {
    // A Kijuju look without its Majini's archive has no motions to fight with (majini_look.h): it counts as not loaded.
    if (const char* fighter = LookFighter(name); fighter != nullptr && !ArchiveLoaded(fighter)) return false;
    const std::string path = "Image\\Archive\\" + name;
    bool loaded = false;
    ForEachRequest([&](int, std::uintptr_t request) {
        if (!loaded && _stricmp(ReadCString(request + kRequestPath, 64).c_str(), path.c_str()) == 0) {
            loaded = ReadOr<std::uintptr_t>(request + kRequestResource, 0) != 0;
        }
    });
    return loaded;
}

std::string RequestText(const std::string& name) {
    const std::string path = "Image\\Archive\\" + name;
    std::string out;
    ForEachRequest([&](int list, std::uintptr_t request) {
        if (_stricmp(ReadCString(request + kRequestPath, 64).c_str(), path.c_str()) != 0) return;
        char part[80];
        std::snprintf(part, sizeof part, "%slist %d, state %d, resource %08X", out.empty() ? "" : "; ", list,
                      ReadOr<std::int32_t>(request + kRequestState, -1), static_cast<unsigned>(ReadOr<std::uintptr_t>(request + kRequestResource, 0)));
        out += part;
    });
    return out.empty() ? std::string("no request") : out;
}

bool ArchiveFileThere(const std::string& name) { return ArchiveFileExists(name); }

void LogLists() {
    const std::uintptr_t loader = Loader();
    RM_LOGI("resources: loader %08X, list being built %d", static_cast<unsigned>(loader),
            loader ? ReadOr<std::int32_t>(loader + kCurrentList, -1) : -1);
    ForEachRequest([](int list, std::uintptr_t request) {
        RM_LOGI("resources: list %d %-40s state %d resource %08X", list, ReadCString(request + kRequestPath, 64).c_str(),
                ReadOr<std::int32_t>(request + kRequestState, -1),
                static_cast<unsigned>(ReadOr<std::uintptr_t>(request + kRequestResource, 0)));
    });
}

}  // namespace rmre5::resources
