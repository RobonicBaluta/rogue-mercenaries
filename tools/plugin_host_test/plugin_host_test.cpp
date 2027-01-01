// Developer test only, never shipped: the plugin host (adapters/re5/src/plugin_host.cpp) on a stand-in
// game folder in %TEMP%: what it loads, what it leaves out, which plugin the game's DirectInput goes
// through, and that a plugin calling back into "dinput8.dll" cannot loop. Exit code 0 when all pass.
//   build\win32\tools\plugin_host_test\Release\rm_plugin_host_test.exe
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "bingo_plugin.h"
#include "plugin_host.h"

namespace {

int g_failures = 0;
void Check(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_failures;
}

std::wstring Here() {
    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring dir(exe);
    return dir.substr(0, dir.find_last_of(L"\\/") + 1);
}

bool Copy(const std::wstring& from, const std::wstring& to) { return CopyFileW(from.c_str(), to.c_str(), FALSE) != 0; }

void WriteText(const std::wstring& path, const char* text) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD written = 0;
    WriteFile(h, text, static_cast<DWORD>(std::strlen(text)), &written, nullptr);
    CloseHandle(h);
}

const rmre5::plugins::Entry* Find(const wchar_t* name) {
    for (const auto& e : rmre5::plugins::Entries()) {
        const std::size_t slash = e.path.find_last_of(L"\\/");
        if (_wcsicmp(e.path.c_str() + slash + 1, name) == 0) return &e;
    }
    return nullptr;
}

int g_fallbackCalls = 0;
HRESULT WINAPI Fallback(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN) {
    ++g_fallbackCalls;
    return 0x00000011;
}

// The chained plugin calling back into "dinput8.dll": the host's own export again.
HRESULT WINAPI CallBack() {
    LPVOID out = nullptr;
    return rmre5::plugins::DirectInput8Create(&Fallback, nullptr, 0x0800, IID_IUnknown, &out, nullptr);
}

long Calls(const wchar_t* name) {
    const std::wstring path = std::wstring(L"plugins\\") + name;
    for (const auto& e : rmre5::plugins::Entries()) {
        if (e.path.size() >= path.size() && _wcsicmp(e.path.c_str() + e.path.size() - path.size(), path.c_str()) == 0) {
            const HMODULE m = GetModuleHandleW(e.path.c_str());
            const auto fn = m ? reinterpret_cast<long (*)()>(GetProcAddress(m, "DummyCalls")) : nullptr;
            return fn ? fn() : -1;
        }
    }
    return -1;
}

}  // namespace

// What memory.cpp's guarded read does with an address that is none.
bool GuardedRead(std::uintptr_t at) {
    __try {
        return *reinterpret_cast<volatile int*>(at) != 0x12345678;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int wmain() {
    const std::wstring here = Here();
    const std::wstring fix = here + L"dummy_plugin.dll";
    const std::wstring plain = here + L"plain_plugin.dll";
    const std::wstring loader = here + L"loader_plugin.dll";  // the scene's plugin loader's version info
    wchar_t temp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, temp);
    const std::wstring game = std::wstring(temp) + L"rm_plugin_host_test_" + std::to_wstring(GetCurrentProcessId()) + L"\\";
    const std::wstring plugins = game + L"plugins\\";
    const std::wstring folder = plugins + L"SomeMod\\";
    CreateDirectoryW(game.c_str(), nullptr);
    CreateDirectoryW(plugins.c_str(), nullptr);
    CreateDirectoryW(folder.c_str(), nullptr);
    // Enhanced Movement (plugin_mods.h): its folder put into plugins as it comes (its loader, its own plugins folder),
    // its loader alone under another name, and copies in the mods folder (its drop folder, a download at the top, and one
    // in Skins, where none is looked for).
    const auto makeDirs = [](const std::wstring& path) {
        for (std::size_t at = path.find(L'\\', 3); at != std::wstring::npos; at = path.find(L'\\', at + 1))
            CreateDirectoryW(path.substr(0, at).c_str(), nullptr);
    };
    const std::wstring emFolder = plugins + L"ENHANCED MOVEMENT\\";
    const std::wstring mods = game + L"RogueMercenaries\\mods\\";
    const std::wstring emDrop = mods + L"Enhanced Movement\\EM 3.5\\ENHANCED MOVEMENT\\plugins\\";
    const std::wstring emTop = mods + L"ENHANCED MOVEMENT 1142 3.5\\ENHANCED MOVEMENT\\plugins\\";
    const std::wstring emSkins = mods + L"Skins\\Leon\\plugins\\";
    for (const std::wstring* d : {&emFolder, &emDrop, &emTop, &emSkins}) makeDirs(*d);
    makeDirs(emFolder + L"plugins\\");
    const bool emReady = Copy(loader, emFolder + L"dinput8.dll") && Copy(plain, emFolder + L"plugins\\RE5EnhancedMovement.dll") &&
                         Copy(loader, plugins + L"EnchancedMovement.dll") && Copy(plain, emDrop + L"RE5EnhancedMovement.dll") &&
                         Copy(plain, emTop + L"RE5EnhancedMovement.dll") && Copy(plain, emSkins + L"RE5EnhancedMovement.dll");
    Check(emReady, "Enhanced Movement's stand-ins made");
    const std::wstring fps = L"RE5EnhancedMovement_FpsFix.dll";
    const std::wstring fpsDrop = L"RogueMercenaries\\mods\\EM FPS Fix\\";
    makeDirs(game + fpsDrop);
    Check(Copy(plain, plugins + fps) && Copy(plain, game + fpsDrop + fps), "manual and loose copies of EM FPS Fix");
    bool ready = Copy(plain, plugins + L"a_plain.dll") && Copy(fix, plugins + L"b_fix.dll") && Copy(fix, plugins + L"c_fix2.dll") &&
                 Copy(fix, plugins + L"RogueMercenaries.dll") && Copy(plain, plugins + L"x.asi") && Copy(plain, game + L"y.asi") &&
                 Copy(plain, game + L"z.dll") &&          // a DLL next to the game: not a plugin
                 Copy(plain, game + L"dinput8.dll") &&    // the host itself, as the game loads it
                 Copy(plain, plugins + L"dinput8.dll") && // another mod's dinput8.dll under its own name
                 Copy(plain, folder + L"dinput8.dll") &&  // a mod's own folder as it comes
                 Copy(plain, folder + L"helper.dll") &&   // its other DLLs: not plugins
                 Copy(plain, folder + L"m.asi");
    WriteText(plugins + L"broken.dll", "not a DLL");
    WriteText(plugins + L"README.txt", "notes");
    WriteText(folder + L"dinput8.ini", "[settings]");
    Check(ready, "stand-in game folder made");

    // The host is the game folder's dinput8.dll: a module of that name is loaded already.
    const HMODULE self = LoadLibraryW((game + L"dinput8.dll").c_str());
    Check(self != nullptr, "the stand-in host (the game folder's dinput8.dll) is loaded");
    rmre5::plugins::LoadAll(self, game);
    const auto& entries = rmre5::plugins::Entries();
    for (const auto& e : entries) {
        std::wprintf(L"      %ls: %ls%ls %hs\n", e.path.c_str(), e.loaded ? L"loaded" : e.skipped ? L"left out" : L"NOT loaded",
                     e.chained ? L" (chained)" : L"", e.why);
    }
    const wchar_t* order[] = {L"plugins\\a_plain.dll", L"plugins\\b_fix.dll", L"plugins\\broken.dll", L"plugins\\c_fix2.dll",
                              L"plugins\\dinput8.dll", L"plugins\\EnchancedMovement.dll", L"plugins\\RogueMercenaries.dll",
                              L"plugins\\x.asi", L"ENHANCED MOVEMENT\\dinput8.dll", L"ENHANCED MOVEMENT\\plugins\\RE5EnhancedMovement.dll",
                              L"SomeMod\\dinput8.dll", L"SomeMod\\m.asi", L"_plugin_host_test_"};
    constexpr std::size_t kLooked = sizeof(order) / sizeof(order[0]);
    Check(entries.size() == kLooked,
          "13 files looked at (7 .dll and 1 .asi in plugins, two folders' dinput8.dll, one's own plugins, one's .asi, 1 .asi next to the game)");
    bool inOrder = entries.size() == kLooked;
    for (std::size_t i = 0; inOrder && i < kLooked - 1; ++i) {
        const std::wstring want = order[i];
        inOrder = entries[i].path.size() >= want.size() &&
                  _wcsicmp(entries[i].path.c_str() + entries[i].path.size() - want.size(), want.c_str()) == 0;
    }
    inOrder = inOrder && entries.back().path == game + L"y.asi";
    Check(inOrder, "plugins' .dll in name order, then their .asi, then each folder's dinput8.dll and .asi (and its own plugins), then the game folder's .asi");
    // Enhanced Movement: the loader is left out under any name, the plugin from its folder's own plugins folder starts.
    const auto* renamedLoader = Find(L"EnchancedMovement.dll");
    Check(renamedLoader && renamedLoader->skipped && renamedLoader->loader && !renamedLoader->loaded &&
              GetModuleHandleW((plugins + L"EnchancedMovement.dll").c_str()) == nullptr,
          "the plugin loader renamed in plugins is left out as a loader, never loaded");
    bool folderLoaderOut = false, emStarted = false;
    for (const auto& e : entries) {
        if (e.path == emFolder + L"dinput8.dll") folderLoaderOut = e.skipped && e.loader && !e.loaded;
        if (e.path == emFolder + L"plugins\\RE5EnhancedMovement.dll") emStarted = e.loaded;
    }
    Check(folderLoaderOut, "Enhanced Movement's folder in plugins: its dinput8.dll (the loader) is left out");
    Check(emStarted && GetModuleHandleW(L"RE5EnhancedMovement.dll") != nullptr, "and its plugins\\RE5EnhancedMovement.dll starts");
    Check(rmre5::plugins::IsPluginLoader(loader) && !rmre5::plugins::IsPluginLoader(plain) && !rmre5::plugins::IsPluginLoader(fix),
          "the loader is told by its version info, nothing else");
    const auto copies = rmre5::plugins::FindEnhancedMovement(game);
    Check(copies.size() == 3 && copies[0] == emFolder + L"plugins\\RE5EnhancedMovement.dll" && copies[1] == emDrop + L"RE5EnhancedMovement.dll" &&
              copies[2] == emTop + L"RE5EnhancedMovement.dll",
          "its copies: the one in plugins first, then mods\\Enhanced Movement's, then the mods folder's top's; none in Skins");
    Check(!GetModuleHandleW(fps.c_str()), "the fix waits for the Enhanced Movement pass");
    rmre5::plugins::LoadEnhancedMovement(game);
    Check(entries.size() == kLooked + 1 && entries.back().path == plugins + fps && entries.back().loaded,
          "Enhanced Movement running already: only the manual copy of the fix starts");
    rmre5::plugins::LoadEnhancedMovement(game);
    Check(entries.size() == kLooked + 1, "neither plugin starts twice");
    const auto* a = Find(L"a_plain.dll");
    const auto* b = Find(L"b_fix.dll");
    const auto* c = Find(L"c_fix2.dll");
    const auto* broken = Find(L"broken.dll");
    const auto* rm = Find(L"RogueMercenaries.dll");
    Check(a && a->loaded && !a->directInput, "a plain plugin loads");
    Check(b && b->loaded && b->directInput && b->chained, "the first plugin with DirectInput8Create is chained");
    Check(c && c->loaded && c->directInput && c->chained, "a second one is chained too, after it");
    Check(broken && !broken->loaded && !broken->skipped && broken->error != 0, "a file that is no DLL fails with its error, nothing else happens");
    Check(rm && rm->skipped && !rm->loaded && GetModuleHandleW((plugins + L"RogueMercenaries.dll").c_str()) == nullptr,
          "an old RogueMercenaries.dll in plugins is left out, never loaded");
    Check(Find(L"x.asi") && Find(L"x.asi")->loaded && Find(L"y.asi") && Find(L"y.asi")->loaded, "the .asi files load");
    Check(Find(L"z.dll") == nullptr, "a DLL next to the game is not a plugin");
    // plugins\dinput8.dll under its own name: its own module, not the host's.
    const HMODULE own = GetModuleHandleW((plugins + L"dinput8.dll").c_str());
    bool ownLoaded = false;
    for (const auto& e : entries) {
        if (e.path == plugins + L"dinput8.dll") ownLoaded = e.loaded;
    }
    Check(ownLoaded && own != nullptr && own != self, "another mod's plugins\\dinput8.dll keeps its name and loads as its own module");
    bool folderLoaded = false, folderAsi = false;
    for (const auto& e : entries) {
        if (e.path == folder + L"dinput8.dll") folderLoaded = e.loaded;
        if (e.path == folder + L"m.asi") folderAsi = e.loaded;
    }
    Check(folderLoaded && folderAsi, "a mod's own folder in plugins: its dinput8.dll and its .asi load");
    Check(Find(L"helper.dll") == nullptr && GetModuleHandleW((folder + L"helper.dll").c_str()) == nullptr,
          "that folder's other DLLs are not plugins");

    LPVOID out = nullptr;
    HRESULT hr = rmre5::plugins::DirectInput8Create(&Fallback, nullptr, 0x0800, IID_IUnknown, &out, nullptr);
    Check(hr == 0x00000022 && Calls(L"b_fix.dll") == 1 && Calls(L"c_fix2.dll") == 0 && g_fallbackCalls == 0,
          "the game's DirectInput8Create goes through the first chained plugin");

    // The first calls back into the host: on to the second; the second calls back: on to the system's.
    const auto setter = [&](const wchar_t* name) {
        const HMODULE m = GetModuleHandleW((plugins + name).c_str());
        return m ? reinterpret_cast<void (*)(HRESULT(WINAPI*)())>(GetProcAddress(m, "DummySetCallback")) : nullptr;
    };
    const auto setB = setter(L"b_fix.dll");
    const auto setC = setter(L"c_fix2.dll");
    Check(setB != nullptr && setC != nullptr, "the dummies take a callback");
    if (setB) setB(&CallBack);
    hr = rmre5::plugins::DirectInput8Create(&Fallback, nullptr, 0x0800, IID_IUnknown, &out, nullptr);
    Check(hr == 0x00000022 && Calls(L"b_fix.dll") == 2 && Calls(L"c_fix2.dll") == 1 && g_fallbackCalls == 0,
          "a call back into the host from the first goes on to the second");
    if (setC) setC(&CallBack);
    hr = rmre5::plugins::DirectInput8Create(&Fallback, nullptr, 0x0800, IID_IUnknown, &out, nullptr);
    Check(hr == 0x00000011 && Calls(L"b_fix.dll") == 3 && Calls(L"c_fix2.dll") == 2 && g_fallbackCalls == 1,
          "from the last, to the system's, once: no loop");
    if (setB) setB(nullptr);
    if (setC) setC(nullptr);
    hr = rmre5::plugins::DirectInput8Create(&Fallback, nullptr, 0x0800, IID_IUnknown, &out, nullptr);
    Check(hr == 0x00000022 && Calls(L"b_fix.dll") == 4, "and the next call goes through the first again");

    // Another game with Enhanced Movement only in mods\Enhanced Movement (the one rule for players): it starts from there,
    // once (the first copy stopped, as if this were a new game).
    if (const HMODULE em = GetModuleHandleW(L"RE5EnhancedMovement.dll")) FreeLibrary(em);
    if (const HMODULE loaded = GetModuleHandleW(fps.c_str())) FreeLibrary(loaded);
    const std::wstring game2 = std::wstring(temp) + L"rm_plugin_host_test2_" + std::to_wstring(GetCurrentProcessId()) + L"\\";
    const std::wstring drop2 = game2 + L"RogueMercenaries\\mods\\Enhanced Movement\\ENHANCED MOVEMENT 3.5\\ENHANCED MOVEMENT\\plugins\\";
    makeDirs(drop2);
    makeDirs(game2 + L"plugins\\");
    const std::wstring unpacked = game2 + fpsDrop + L"RE5EnhancedMovement FpsFix 1391\\";
    makeDirs(unpacked);
    Check(Copy(plain, unpacked + fps), "the launcher unpacked the fix without Enhanced Movement");
    rmre5::plugins::LoadEnhancedMovement(game2);
    Check(!GetModuleHandleW(fps.c_str()), "the fix alone starts nothing");
    makeDirs(game2 + fpsDrop + L".rm-unpack-123\\");
    Check(Copy(plain, game2 + fpsDrop + L".rm-unpack-123\\" + fps), "an unfinished download sits beside the fix");
    Check(Copy(loader, game2 + L"plugins\\" + fps), "a plugin loader renamed as the fix must be skipped");
    Check(GetModuleHandleW(L"RE5EnhancedMovement.dll") == nullptr && Copy(plain, drop2 + L"RE5EnhancedMovement.dll"),
          "a second stand-in game, Enhanced Movement only in its mods folder");
    const std::size_t before = entries.size();
    rmre5::plugins::LoadEnhancedMovement(game2);
    const HMODULE fromMods = GetModuleHandleW((drop2 + L"RE5EnhancedMovement.dll").c_str());
    Check(entries.size() == before + 2 && entries[before].path == drop2 + L"RE5EnhancedMovement.dll" && entries[before].loaded &&
              fromMods != nullptr && GetModuleHandleW(L"RE5EnhancedMovement.dll") == fromMods,
          "only in mods\\Enhanced Movement: it starts from there");
    Check(entries.back().path == unpacked + fps && entries.back().loaded && GetModuleHandleW(fps.c_str()),
          "then the separately unpacked EM FPS Fix, ignoring unfinished downloads");
    rmre5::plugins::LoadEnhancedMovement(game2);
    Check(entries.size() == before + 2, "and only once");
    if (const HMODULE loaded = GetModuleHandleW(fps.c_str())) FreeLibrary(loaded);
    makeDirs(game2 + L"plugins\\plugins\\");
    const std::wstring nested = game2 + L"plugins\\plugins\\" + fps;
    Check(Copy(plain, nested), "manual fix under a second plugins folder");
    rmre5::plugins::LoadEnhancedMovement(game2);
    Check(entries.back().path == nested && entries.back().loaded, "the nested manual fix precedes the managed copy");

    // Project Bingo (bingo_plugin.h): its download as it comes in mods\\Enemies\\Project Bingo, started from there with its own
    // folder answered for the game's, its message box kept as a line, and nothing written into the game's own folders.
    namespace bp = rmre5::bingoplugin;
    const std::wstring game3 = std::wstring(temp) + L"rm_plugin_host_test3_" + std::to_wstring(GetCurrentProcessId()) + L"\\";
    const std::wstring dropped = game3 + L"RogueMercenaries\\mods\\Enemies\\Project Bingo\\RE4 Enemies 1326 V2";
    makeDirs(dropped + L"\\plugins\\");
    makeDirs(dropped + L"\\mods\\re4 enemies\\cultist\\");
    makeDirs(game3 + L"plugins\\");
    bp::Load(game3);
    Check(!bp::Now().found && bp::Now().module == nullptr && bp::Judge({}).show == false, "no Project Bingo: nothing started, no line in MOD SETTINGS");
    Check(Copy(here + L"bingo_plugin.dll", dropped + L"\\plugins\\re4_enemies.dll"), "Project Bingo's stand-in put in its mods folder");
    WriteText(dropped + L"\\mods\\re4 enemies\\cultist\\zealot.arc", "ARC");
    const auto found = bp::Find(game3);
    Check(found.size() == 1 && found[0] == dropped + L"\\plugins\\re4_enemies.dll", "found one folder down in mods\\Enemies\\Project Bingo");
    bp::Load(game3);
    const HMODULE bingo = GetModuleHandleW(L"re4_enemies.dll");
    Check(bingo != nullptr && bp::Now().module == bingo && bp::Now().fromMods && bp::Now().imports && bp::Now().root == dropped,
          "it starts from there, its imports answered");
    if (bingo != nullptr) {
        const auto wait = reinterpret_cast<void (*)()>(GetProcAddress(bingo, "StandinWait"));
        const auto path = reinterpret_cast<const wchar_t* (*)()>(GetProcAddress(bingo, "StandinPath"));
        const auto number = [&](const char* name) { return reinterpret_cast<int (*)()>(GetProcAddress(bingo, name))(); };
        wait();
        Check(std::wstring(path()) == dropped + L"\\re5dx9.exe", "its own folder is what it takes for the game's");
        Check(number("StandinSmall") == 3 && number("StandinOwn") == static_cast<int>((dropped + L"\\plugins\\re4_enemies.dll").size()),
              "a short buffer is filled as Windows fills it, and another module's path is its own");
        Check(number("StandinBox") == IDOK && bp::Complaint() == "Missing file: zealot.arc", "its message box is a line of ours, never a box");
        const auto set = bp::SetSpawnProfile();
        Check(set != nullptr && set(6) == 0 && set(0) == 6 && bp::ActorProfile() != nullptr, "its two helpers are there");
        // Its exception observer (a line into its log for each fault): the mod's own guarded reads are none of its business.
        Check(bp::Now().observer && number("StandinFaults") == 0, "its observer is asked for through us");
        for (int i = 0; i < 100; ++i) (void)GuardedRead(0x3F800018);
        Check(number("StandinFaults") == 0, "a hundred guarded reads of ours at no memory: it hears of none");
        const auto own = reinterpret_cast<void (*)()>(GetProcAddress(bingo, "StandinFault"));
        own();
        Check(number("StandinFaults") == 1, "a fault that is not ours it hears of, as before");
    }
    Check(bp::MissingArchives(bp::Now().root, "cult").size() == 1 && bp::MissingArchives(bp::Now().root, "sisters").size() == 3 &&
              bp::MissingArchives(bp::Now().root, "").size() == 5,
          "the archives that are not there, by part");
    Check(!bp::RootFits(std::wstring(220, L'a')) && bp::RootFits(dropped), "a folder too long for its paths is told");

    std::printf(g_failures == 0 ? "ALL PASSED\n" : "%d FAILED\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
