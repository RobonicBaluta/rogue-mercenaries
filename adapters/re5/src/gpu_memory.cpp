// The graphics card's memory and the PC's, for the logs (gpu_memory.h).
#include <windows.h>

#include <dxgi1_4.h>

#include <cstdio>
#include <cwchar>
#include <mutex>
#include <string>

#include "gpu_memory.h"
#include "log.h"

namespace rmre5::gpumem {

namespace {

// Every hardware adapter (a laptop's integrated one shows the screen while the other draws the game: both are read), kept
// for the session; each keeps its factory and dxgi.dll.
constexpr int kMaxCards = 4;
std::mutex g_mutex;
IDXGIAdapter3* g_cards[kMaxCards] = {};
int g_cardCount = 0;
bool g_tried = false;

bool UnderWine() {
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    return ntdll && GetProcAddress(ntdll, "wine_get_version") != nullptr;
}

unsigned Mb(unsigned long long bytes) { return static_cast<unsigned>(bytes >> 20); }
double Gb(unsigned long long bytes) { return static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0); }

// A laptop's power: "; on battery (63%)", "; plugged in", with "battery saver on"; nothing for a PC with no battery. A
// laptop tester's Mercenaries ran 100-120 fps one afternoon and 35-55 the same evening, the game's own matches too
// (Discord "Low fps during split screen" 1582396284608974959): the log could not tell what had changed.
std::string PowerText() {
    SYSTEM_POWER_STATUS p{};
    if (!GetSystemPowerStatus(&p) || p.BatteryFlag == 255 || (p.BatteryFlag & 128) != 0) return {};
    char text[64];
    if (p.ACLineStatus == 0) {
        if (p.BatteryLifePercent <= 100) std::snprintf(text, sizeof(text), "; on battery (%u%%)", p.BatteryLifePercent);
        else std::snprintf(text, sizeof(text), "; on battery");
    } else {
        std::snprintf(text, sizeof(text), p.ACLineStatus == 1 ? "; plugged in" : "; power unknown");
    }
    std::string out = text;
    if (p.SystemStatusFlag == 1) out += ", battery saver on";
    return out;
}

std::string SystemText() {
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof(m);
    if (!GlobalMemoryStatusEx(&m)) return "the PC's memory unknown" + PowerText();
    char text[128];
    std::snprintf(text, sizeof(text), "RAM %.1f of %.1f GB free, commit %.1f of %.1f GB free", Gb(m.ullAvailPhys),
                  Gb(m.ullTotalPhys), Gb(m.ullAvailPageFile), Gb(m.ullTotalPageFile));
    return text + PowerText();
}

// "this game uses 1830 of a 2900 MB budget on card 1 and 120 of 8000 MB shared; " (Windows 10 on: IDXGIAdapter3).
std::string CardText(int index) {
    IDXGIAdapter3* card = g_cards[index];
    DXGI_QUERY_VIDEO_MEMORY_INFO local{}, shared{};
    if (!card || FAILED(card->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local)) ||
        FAILED(card->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &shared))) {
        return {};
    }
    char text[160];
    std::snprintf(text, sizeof(text), "this game uses %u of a %u MB budget on card %d and %u of %u MB shared; ",
                  Mb(local.CurrentUsage), Mb(local.Budget), index + 1, Mb(shared.CurrentUsage), Mb(shared.Budget));
    return text;
}

std::string CardsText() {
    std::string out;
    for (int i = 0; i < g_cardCount; ++i) out += CardText(i);
    return out;
}

}  // namespace

void Init() {
    std::lock_guard lock(g_mutex);
    if (g_tried) return;
    g_tried = true;
    if (UnderWine()) {
        RM_LOGI("gpu: not read under Wine/Proton; %s", SystemText().c_str());
        return;
    }
    // Windows' own dxgi.dll by its full path: a ReShade or DXVK dxgi.dll left in the game folder is not loaded for a log line.
    wchar_t path[MAX_PATH] = {};
    const UINT length = GetSystemDirectoryW(path, MAX_PATH);
    if (length == 0 || length + 10 >= MAX_PATH) return;
    wcscat_s(path, L"\\dxgi.dll");
    using CreateFn = HRESULT(WINAPI*)(REFIID, void**);
    const HMODULE dxgi = LoadLibraryW(path);
    const auto create = dxgi ? reinterpret_cast<CreateFn>(GetProcAddress(dxgi, "CreateDXGIFactory1")) : nullptr;
    IDXGIFactory1* factory = nullptr;
    if (!create || FAILED(create(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory))) || !factory) {
        RM_LOGW("gpu: DXGI not available; %s", SystemText().c_str());
        return;
    }
    for (UINT i = 0; g_cardCount < kMaxCards; ++i) {
        IDXGIAdapter1* adapter = nullptr;
        if (factory->EnumAdapters1(i, &adapter) == DXGI_ERROR_NOT_FOUND || !adapter) break;
        DXGI_ADAPTER_DESC1 desc{};
        if (FAILED(adapter->GetDesc1(&desc)) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0) {
            adapter->Release();
            continue;
        }
        IDXGIAdapter3* card = nullptr;
        if (FAILED(adapter->QueryInterface(__uuidof(IDXGIAdapter3), reinterpret_cast<void**>(&card)))) card = nullptr;
        adapter->Release();
        const int index = g_cardCount++;
        g_cards[index] = card;
        char name[128] = {};
        WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof(name) - 1, nullptr, nullptr);
        // A 32-bit game reads the card's own memory in 32 bits: 4 GB or more shows as 4095 at most.
        const unsigned own = Mb(desc.DedicatedVideoMemory);
        RM_LOGI("gpu: card %d %s (vendor %04X device %04X), %u MB of its own%s; %s", index + 1, name, desc.VendorId, desc.DeviceId,
                own, own >= 4095 ? " or more" : "", CardText(index).c_str());
    }
    factory->Release();
    RM_LOGI("gpu: %d card(s); %s", g_cardCount, SystemText().c_str());
}

std::string Now() {
    std::string cards;
    {
        // Never waits: the game's fatal error and a failed Present read this too.
        std::unique_lock lock(g_mutex, std::try_to_lock);
        if (lock.owns_lock()) cards = CardsText();
    }
    return cards + SystemText();
}

}  // namespace rmre5::gpumem
