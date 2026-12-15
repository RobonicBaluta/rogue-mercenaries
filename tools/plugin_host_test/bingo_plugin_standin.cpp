// Developer test only, never shipped: a stand-in for Project Bingo's re4_enemies.dll (tools/plugin_host_test). Like it, it
// builds its paths from GetModuleFileNameW(NULL) on a thread of its own, says an error in a message box, asks for its hotkeys
// with GetAsyncKeyState, and exports the two helpers bingo_plugin.h reads.
#include <windows.h>

namespace {
HANDLE g_thread = nullptr;
wchar_t g_path[MAX_PATH] = {};
DWORD g_small = 0;       // what a 4-character buffer gets
DWORD g_own = 0;         // its own module's path length: never answered for
int g_box = -1;
int g_profile = 0;

DWORD WINAPI Work(LPVOID self) {
    GetModuleFileNameW(nullptr, g_path, MAX_PATH);
    wchar_t tiny[4] = {};
    g_small = GetModuleFileNameW(nullptr, tiny, 4);
    wchar_t own[MAX_PATH] = {};
    g_own = GetModuleFileNameW(static_cast<HMODULE>(self), own, MAX_PATH);
    (void)GetAsyncKeyState(VK_CONTROL);
    g_box = MessageBoxW(nullptr, L"Missing file:\nzealot.arc", L"RE4 Enemies", MB_OK);
    return 0;
}
}  // namespace

extern "C" {
__declspec(dllexport) void StandinWait() {
    if (g_thread != nullptr) WaitForSingleObject(g_thread, 5000);
}
__declspec(dllexport) const wchar_t* StandinPath() { return g_path; }
__declspec(dllexport) DWORD StandinSmall() { return g_small; }
__declspec(dllexport) DWORD StandinOwn() { return g_own; }
__declspec(dllexport) int StandinBox() { return g_box; }
__declspec(dllexport) int Re4SetSpawnProfile(int profile) {
    const int before = g_profile;
    g_profile = profile;
    return before;
}
__declspec(dllexport) int Re4ActorProfile(void*) { return 2; }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) g_thread = CreateThread(nullptr, 0, &Work, module, 0, nullptr);
    return TRUE;
}
