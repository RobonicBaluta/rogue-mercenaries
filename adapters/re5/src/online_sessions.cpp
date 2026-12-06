#include "online_sessions.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <utility>

#include <windows.h>
#include <MinHook.h>

#include "engine.h"
#include "autopilot.h"
#include "log.h"
#include "memory.h"
#include "online_handshake_codec.h"
#include "online_maps.h"
#include "re5_layout.h"

namespace rmre5::online_sessions {
namespace {

using CreateSessionFn = int(__thiscall*)(std::uintptr_t manager, std::uintptr_t request);
using RequestSessionFn = int(__thiscall*)(std::uintptr_t manager, std::uintptr_t request);
using RequestHostFn = void(__thiscall*)(std::uintptr_t manager, int totalSlots, int privateSlots);
using InviteCallbackFn = void(__thiscall*)(std::uintptr_t listener, const void* event);
using LobbyEnterFn = void(__thiscall*)(std::uintptr_t transport, const void* event, bool ioFailure);
using InvitePromptFn = void(__thiscall*)(std::uintptr_t prompt);
using LobbyCallbackFn = void(__cdecl*)(std::uint32_t event, std::uint32_t zero, std::uint32_t index,
                                       std::uint32_t size, const void* data, std::uintptr_t user);

CreateSessionFn g_originalCreate = nullptr;
RequestSessionFn g_originalInquire = nullptr;
RequestSessionFn g_originalSearch = nullptr;
RequestSessionFn g_originalPing = nullptr;
RequestHostFn g_originalRequestHost = nullptr;

std::atomic<bool> g_installed{false};
std::mutex g_statusMutex;
Status g_status;
std::uintptr_t g_lastRequest = 0;
Operation g_lastOperation = Operation::None;
std::uint32_t g_lastState = 0xFFFFFFFF;
std::atomic<LobbyCallbackFn> g_originalLobbyCallback{nullptr};
std::atomic<bool> g_privateHostIntent{false};
std::atomic<std::uint64_t> g_privateLobby{0};
std::string g_discoveryTag; // protected by g_statusMutex
std::atomic<bool> g_discoveryLayout{false};
std::atomic<bool> g_searchFiltered{false};
std::atomic<bool> g_worldwideHook{false}, g_inviteHooks{false};
thread_local bool t_worldwideSearch = false;
void* g_originalDistance = nullptr;
InviteCallbackFn g_originalInvite = nullptr;
InviteCallbackFn g_originalLobbyDataUpdate = nullptr;
LobbyEnterFn g_originalLobbyEnter = nullptr;
InvitePromptFn g_originalInvitePrompt = nullptr;
std::atomic<bool> g_waitForInvite{false}, g_inviteQueued{false};
std::atomic<std::uint64_t> g_invitedLobby{0};
std::atomic<bool> g_requestedInviteDataAgain{false};
std::atomic<DWORD> g_inviteReceivedAt{0};
std::atomic<InviteStatus> g_inviteProgress{InviteStatus::Waiting};
std::mutex g_inviteMetadataMutex;
std::uint64_t g_metadataLobby = 0;
std::string g_inviteTag;
// The invited lobby's Rogue values (its map, run length, saved run and its arena), read with its tag before RE5 released it:
// the guest's lobby reads them when the lobby it joined no longer answers (2026-11-30: the Deck's CONTINUE lobby named no
// saved run, so it was "not your saved run" and READY stayed shut).
std::map<std::string, std::string> g_inviteValues;

constexpr char kLobbyKey[] = "RogueMercenariesBuild";
constexpr std::uintptr_t kSteamMatchmakingImport = 0x00F4A46C;
constexpr std::uintptr_t kLobbyId = 0x131E8, kSteamResult = 0x141BC;
using MatchmakingAccessor = std::uintptr_t(__cdecl*)();
using FilterFn = void(__thiscall*)(std::uintptr_t, const char*, const char*, int);
using SetLobbyDataFn = bool(__thiscall*)(std::uintptr_t, std::uint64_t, const char*, const char*);
using GetLobbyDataFn = const char*(__thiscall*)(std::uintptr_t, std::uint64_t, const char*);
using RequestLobbyDataFn = bool(__thiscall*)(std::uintptr_t, std::uint64_t);
constexpr std::uintptr_t kInviteListener = 0x01249C24;
constexpr std::uintptr_t kInviteListenerVtable = 0x010A5DCC;
constexpr std::uintptr_t kNativeInviteJoin = 0x00797290;

int __cdecl LobbyDistance(int nativeDistance) {
    constexpr int kWorldwide = 3;
    return t_worldwideSearch ? kWorldwide : nativeDistance;
}

// RE5 has just chosen its distance in EDX, immediately before its last
// Steam distance filter. Replay the call with only the argument changed.
__declspec(naked) void LobbyDistanceDetour() {
    __asm {
        pushfd
        pushad
        push edx
        call LobbyDistance
        add esp, 4
        mov [esp + 20], eax
        popad
        popfd
        jmp dword ptr [g_originalDistance]
    }
}

std::string DiscoveryTag() {
    std::lock_guard lock(g_statusMutex);
    return g_discoveryTag;
}

std::uintptr_t Matchmaking() {
    if (!g_discoveryLayout.load()) return 0;
    const auto get = ReadOr<MatchmakingAccessor>(kSteamMatchmakingImport, nullptr);
    return get ? get() : 0;
}

bool FilterRogueSearch() {
    const auto tag = DiscoveryTag();
    const auto matchmaking = Matchmaking();
    const auto methods = ReadOr<std::uintptr_t>(matchmaking, 0);
    const auto filter = ReadOr<FilterFn>(methods + 0x14, nullptr);
    if (!filter || tag.empty()) return false;
    filter(matchmaking, kLobbyKey, tag.c_str(), 0); // k_ELobbyComparisonEqual
    return true;
}

// The host's starting arena beside the build tag (2026-11-29): the joined player's Rogue lobby shows its picture.
constexpr char kLobbyMapKey[] = "RogueMercenariesMap";
// The host's run length in arenas (0: endless; M11b B1): the guest's lobby and HUD show it.
constexpr char kLobbyArenasKey[] = "RogueMercenariesArenas";
std::atomic<int> g_hostRunArenas{4};
// The saved run this host goes on with (M11b B9, CONTINUE ONLINE RUN; 0: a new run): its partner's lobby checks it.
constexpr char kLobbyContinueKey[] = "RogueMercenariesContinue";
std::atomic<std::uint64_t> g_hostContinue{0};
// That saved run's arena (2026-11-30): the guest goes on with its own part for it (it may hold the arena after it too).
constexpr char kLobbyContinueArenaKey[] = "RogueMercenariesContinueArena";
std::atomic<int> g_hostContinueArena{0};
// The developer's boss probe (M11b B8, 2026-11-30): its boss arena's stage key, so the guest loads that boss with its stage.
constexpr char kLobbyBossProbeKey[] = "RogueMercenariesBossProbe";
std::atomic<int> g_hostBossProbe{-1};

bool AdvertiseRogueLobby(std::uint64_t lobby) {
    const auto tag = DiscoveryTag();
    const auto matchmaking = Matchmaking();
    const auto methods = ReadOr<std::uintptr_t>(matchmaking, 0);
    const auto set = ReadOr<SetLobbyDataFn>(methods + 0x50, nullptr);
    if (!set || !lobby || tag.empty() || !set(matchmaking, lobby, kLobbyKey, tag.c_str())) return false;
    const std::string map = std::to_string(autopilot::OnlineHostStage());
    if (!set(matchmaking, lobby, kLobbyMapKey, map.c_str())) RM_LOGW("online lobby: the arena could not be published (%s)", map.c_str());
    const std::string arenas = std::to_string(g_hostRunArenas.load());
    if (!set(matchmaking, lobby, kLobbyArenasKey, arenas.c_str())) RM_LOGW("online lobby: the run length could not be published (%s)", arenas.c_str());
    if (const int probe = g_hostBossProbe.load(); probe >= 0) {
        const std::string stage = std::to_string(probe);
        if (set(matchmaking, lobby, kLobbyBossProbeKey, stage.c_str())) RM_LOGI("online lobby: the boss probe %s published for the guest", stage.c_str());
        else RM_LOGW("online lobby: the boss probe could not be published (%s)", stage.c_str());
    }
    if (const auto run = g_hostContinue.load()) {
        const std::string id = std::to_string(run);
        const std::string arena = std::to_string(g_hostContinueArena.load());
        if (!set(matchmaking, lobby, kLobbyContinueKey, id.c_str()) || !set(matchmaking, lobby, kLobbyContinueArenaKey, arena.c_str()))
            RM_LOGW("online lobby: the saved run could not be published (%s, arena %s)", id.c_str(), arena.c_str());
        else RM_LOGI("online lobby: goes on with the saved run %s at arena %s", id.c_str(), arena.c_str());
    }
    return true;
}

// A Rogue value of `lobby` (digits only, at most 24; empty when it has none or it is not one of ours).
std::string ReadLobbyDigits(std::uint64_t lobby, const char* key) {
    const auto matchmaking = lobby ? Matchmaking() : 0;
    const auto methods = matchmaking ? ReadOr<std::uintptr_t>(matchmaking, 0) : 0;
    const auto get = methods ? ReadOr<GetLobbyDataFn>(methods + 0x4C, nullptr) : nullptr;
    const auto value = get ? reinterpret_cast<std::uintptr_t>(get(matchmaking, lobby, key)) : 0;
    if (!value) return {};
    std::string text;
    for (unsigned i = 0; i <= 24; ++i) {
        char c = 0;
        if (!SafeRead(value + i, c)) return {};
        if (!c) return text;
        if (c < '0' || c > '9') return {};
        text.push_back(c);
    }
    return {};
}

constexpr const char* kInviteValueKeys[] = {kLobbyMapKey, kLobbyArenasKey, kLobbyContinueKey, kLobbyContinueArenaKey, kLobbyBossProbeKey};

std::string ReadLobbyTag(std::uint64_t lobby) {
    const auto matchmaking = Matchmaking();
    const auto methods = ReadOr<std::uintptr_t>(matchmaking, 0);
    const auto get = methods ? ReadOr<GetLobbyDataFn>(methods + 0x4C, nullptr) : nullptr;
    const auto value = get ? reinterpret_cast<std::uintptr_t>(get(matchmaking, lobby, kLobbyKey)) : 0;
    if (!value) return {};
    std::string tag;
    for (unsigned i = 0; i < 192; ++i) {
        char c = 0;
        if (!SafeRead(value + i, c)) return {};
        if (!c) return tag;
        if ((c < '0' || c > '9') && (c < 'A' || c > 'F') && c != '-') return {};
        tag.push_back(c);
    }
    return {};
}

void CaptureInviteTag(std::uint64_t lobby) {
    const auto tag = ReadLobbyTag(lobby);
    if (tag.empty()) return;
    std::map<std::string, std::string> values;
    for (const char* key : kInviteValueKeys) {
        if (auto text = ReadLobbyDigits(lobby, key); !text.empty()) values[key] = std::move(text);
    }
    std::lock_guard lock(g_inviteMetadataMutex);
    if (g_metadataLobby != lobby) return;
    for (auto& [key, text] : values) g_inviteValues[key] = std::move(text);  // a later update adds, never erases
    if (tag != g_inviteTag) {
        g_inviteTag = tag;
        const auto run = g_inviteValues.find(kLobbyContinueKey);
        RM_LOGI("online invite: captured lobby metadata before RE5 released it (tag=%s; %zu Rogue values%s%s)", tag.c_str(),
                g_inviteValues.size(), run != g_inviteValues.end() ? ", saved run " : "",
                run != g_inviteValues.end() ? run->second.c_str() : "");
    }
}

// Forget an earlier invite's lobby and values (a new invite or search begins).
void ForgetInviteValues() {
    std::lock_guard lock(g_inviteMetadataMutex);
    g_metadataLobby = 0;
    g_inviteTag.clear();
    g_inviteValues.clear();
}

bool NativeInviteReady(std::uint64_t lobby) {
    const auto listener = ReadOr<std::uintptr_t>(kInviteListener, 0);
    return listener && ReadOr<std::uintptr_t>(listener, 0) == kInviteListenerVtable &&
           ReadOr<std::uint32_t>(listener + 8, 0) == 3 &&
           ReadOr<std::uint64_t>(listener + 0x10, 0) == lobby &&
           ReadOr<std::uint8_t>(listener + 0x20, 0) == 1;
}

void __fastcall InviteAcceptedDetour(std::uintptr_t listener, void*, const void* event) {
    const bool managed = g_waitForInvite.load() && listener == ReadOr<std::uintptr_t>(kInviteListener, 0);
    const auto lobby = managed ? ReadOr<std::uint64_t>(reinterpret_cast<std::uintptr_t>(event), 0) : 0;
    if (lobby) {
        {
            std::lock_guard lock(g_inviteMetadataMutex);
            g_metadataLobby = lobby;
            g_inviteTag.clear();
            g_inviteValues.clear();
        }
        g_inviteReceivedAt = GetTickCount();
        g_requestedInviteDataAgain = false;
        g_invitedLobby = lobby;
        g_inviteProgress = InviteStatus::Loading;
        RM_LOGI("online invite: Steam accepted an invitation, waiting for native lobby data");
        CaptureInviteTag(lobby);
    }
    g_originalInvite(listener, event); // RE5 fetches data and prepares its invitation record
}

void __fastcall InviteLobbyDataDetour(std::uintptr_t listener, void*, const void* event) {
    const auto address = reinterpret_cast<std::uintptr_t>(event);
    const auto lobby = ReadOr<std::uint64_t>(address, 0);
    if (lobby && g_invitedLobby.load() == lobby && listener == ReadOr<std::uintptr_t>(kInviteListener, 0)) {
        // Once RE5 consumes the ready record it clears the listener fields.
        // Its data callback remains registered and unconditionally leaves the
        // lobby, including when Steam updates it during the actual join.
        if (g_inviteQueued.load()) return;
        if (g_waitForInvite.load()) {
            // Read the tag before RE5 leaves and Steam can discard the cache.
            if (ReadOr<std::uint8_t>(address + 0x10, 0) == 1) CaptureInviteTag(lobby);
            // Preserve the prepared record and its invitation flag on duplicate updates.
            if (NativeInviteReady(lobby)) return;
        }
    }
    g_originalLobbyDataUpdate(listener, event);
}

void __fastcall LobbyEnterDetour(std::uintptr_t transport, void*, const void* event, bool ioFailure) {
    const auto expected = g_invitedLobby.load();
    const auto address = reinterpret_cast<std::uintptr_t>(event);
    if (g_inviteQueued.load() && expected && ReadOr<std::uint64_t>(address, 0) == expected) {
        RM_LOGI("online invite: Steam lobby entry response=%d io_failure=%d",
                ReadOr<int>(address + 0x10, -1), static_cast<int>(ioFailure));
    }
    g_originalLobbyEnter(transport, event, ioFailure);
}

void __fastcall InvitePromptDetour(std::uintptr_t prompt, void*) {
    if (g_waitForInvite.load() || g_inviteQueued.load()) return;
    // A late Steam callback for the lobby just cancelled should not pull the
    // player into RE5's stock invite dialog after Rogue has returned.
    const auto lobby = g_invitedLobby.load();
    if (lobby && GetTickCount() - g_inviteReceivedAt.load() <= 30000u && NativeInviteReady(lobby)) return;
    g_originalInvitePrompt(prompt);
}

constexpr std::uintptr_t kCallbackOffset = 4;
constexpr std::uint32_t kLobbyResultEvent = 9;
constexpr std::uint32_t kLobbySearchCompleteEvent = 10;
constexpr std::uint32_t kMaximumCandidates = 32;
constexpr std::uint32_t kMaximumCandidateBytes = 0x1000;

void __cdecl LobbySearchCallback(std::uint32_t event, std::uint32_t zero, std::uint32_t index,
                                 std::uint32_t size, const void* data, std::uintptr_t user) {
    try {
        if (event == kLobbySearchCompleteEvent) {
            std::lock_guard lock(g_statusMutex);
            g_status.searchComplete = true;
        } else if (event == kLobbyResultEvent && data && size > 0 && size <= kMaximumCandidateBytes) {
            Candidate candidate;
            candidate.index = index;
            candidate.payload.resize(size);
            if (SafeCopy(candidate.payload.data(), reinterpret_cast<std::uintptr_t>(data), size)) {
                std::lock_guard lock(g_statusMutex);
                auto found = std::find_if(g_status.candidates.begin(), g_status.candidates.end(),
                                          [index](const Candidate& row) { return row.index == index; });
                if (found != g_status.candidates.end()) {
                    *found = std::move(candidate);
                } else if (g_status.candidates.size() < kMaximumCandidates) {
                    g_status.candidates.push_back(std::move(candidate));
                }
            }
        }
    } catch (...) {
        // A diagnostic capture must never throw through RE5's callback boundary.
    }

    const LobbyCallbackFn original = g_originalLobbyCallback.load(std::memory_order_acquire);
    if (original) {
        original(event, zero, index, size, data, user);
    }
    if (event == kLobbySearchCompleteEvent) {
        g_originalLobbyCallback.store(nullptr, std::memory_order_release);
    }
}

const char* Name(Operation operation) {
    switch (operation) {
        case Operation::Create: return "create";
        case Operation::Join: return "join";
        case Operation::Search: return "search";
        case Operation::Results: return "search results";
        case Operation::Ping: return "ping";
        default: return "none";
    }
}

void Observe(Operation operation, std::uintptr_t owner, std::uintptr_t request, bool isManager) {
    if (owner < 0x10000 || owner >= 0x80000000) return;

    std::uint32_t state = 0;
    std::uint32_t argumentCount = 0;
    std::uint32_t argument0 = 0;
    std::uint32_t argument1 = 0;
    const bool requestReadable = request >= 0x10000 && request < 0x80000000 &&
                                 SafeRead(request, state) &&
                                 SafeRead(request + 0x28, argumentCount);
    if (requestReadable) {
        if (argumentCount > 0) SafeRead(request + 0x2C, argument0);
        if (argumentCount > 1) SafeRead(request + 0x30, argument1);
    }

    bool changed = false;
    {
        std::lock_guard lock(g_statusMutex);
        if (isManager) {
            g_status.managerSeen = true;
            g_status.manager = owner;
        }
        g_status.operation = operation;
        g_status.requestState = requestReadable ? state : 0xFFFFFFFF;
        g_status.argumentCount = requestReadable ? argumentCount : 0;
        g_status.argument0 = requestReadable ? argument0 : 0;
        g_status.argument1 = requestReadable ? argument1 : 0;
        ++g_status.observedCalls;
        changed = operation != g_lastOperation || request != g_lastRequest ||
                  (requestReadable && state != g_lastState);
        g_lastOperation = operation;
        g_lastRequest = request;
        if (requestReadable) g_lastState = state;
    }

    if (changed) {
        if (requestReadable) {
            RM_LOGI("online sessions: %s request state=%u args=%u [%08X, %08X]",
                    Name(operation), state, argumentCount, argument0, argument1);
        } else {
            RM_LOGI("online sessions: %s request observed (request fields unreadable)", Name(operation));
        }
    }
}

int __fastcall CreateSessionDetour(std::uintptr_t manager, void*, std::uintptr_t request) {
    Observe(Operation::Create, manager, request, true);
    // RE5's create coroutine publishes its standard lobby keys only on the state 1
    // success branch. This ID belongs to that completed create, never an older room.
    const bool rogueCreated = autopilot::OnlineEntryRole() == 0 && g_discoveryLayout.load() &&
        ReadOr<std::uint32_t>(request, UINT32_MAX) == 1 && ReadOr<std::uint32_t>(manager + kSteamResult, 0) == 1;
    const auto lobby = rogueCreated ? ReadOr<std::uint64_t>(manager + kLobbyId, 0) : 0;
    const int result = g_originalCreate(manager, request);
    if (rogueCreated && result == 1) {
        if (AdvertiseRogueLobby(lobby)) {
            if (g_privateHostIntent.load()) g_privateLobby = lobby;
            RM_LOGI("online lobby: published Rogue build and gameplay match filter");
        } else {
            RM_LOGW("online lobby: Steam could not advertise the Rogue lobby");
            autopilot::FailOnlineEntry();
        }
    }
    Observe(Operation::Create, manager, request, true);
    return result;
}

int __fastcall SearchSessionsDetour(std::uintptr_t manager, void*, std::uintptr_t request) {
    std::uint32_t state = 0xFFFFFFFF;
    if (request >= 0x10000 && SafeRead(request, state) && state == 0) {
        const bool rogue = autopilot::OnlineEntryRole() == 1;
        const bool filtered = rogue && g_worldwideHook.load() && FilterRogueSearch();
        g_searchFiltered = filtered;
        if (rogue) {
            if (filtered) RM_LOGI("online lobby: searching Steam worldwide for matching Rogue hosts");
            else RM_LOGW("online lobby: compatibility filter unavailable, public selection disabled");
        }
        std::lock_guard lock(g_statusMutex);
        g_status.searchComplete = false;
        g_status.candidates.clear();
    }
    Observe(Operation::Search, manager, request, true);
    const auto previous = std::exchange(t_worldwideSearch, state == 0 && g_searchFiltered.load());
    const int result = g_originalSearch(manager, request);
    t_worldwideSearch = previous;
    Observe(Operation::Search, manager, request, true);
    return result;
}

int __fastcall InquireSessionsDetour(std::uintptr_t context, void*, std::uintptr_t request) {
    std::uint32_t state = 0xFFFFFFFF;
    const bool newRequest = request >= 0x10000 && SafeRead(request, state) && state == 0;
    if (newRequest) {
        std::lock_guard lock(g_statusMutex);
        g_status.searchComplete = false;
        g_status.candidates.clear();
    }

    Observe(Operation::Results, context, request, false);

    const std::uintptr_t callbackAddress = context + kCallbackOffset;
    const LobbyCallbackFn originalCallback = ReadOr<LobbyCallbackFn>(callbackAddress, nullptr);
    const bool callbackReplaceable = context >= 0x10000 && context < 0x80000000 && originalCallback &&
        reinterpret_cast<std::uintptr_t>(originalCallback) >= re5::kImageBase &&
        reinterpret_cast<std::uintptr_t>(originalCallback) < re5::kImageBase + re5::kExpectedSizeOfImage;
    bool callbackInstalled = false;
    if (callbackReplaceable) {
        g_originalLobbyCallback.store(originalCallback, std::memory_order_release);
        callbackInstalled = SafeStore<LobbyCallbackFn>(callbackAddress, &LobbySearchCallback);
        if (!callbackInstalled) g_originalLobbyCallback.store(nullptr, std::memory_order_release);
    }

    int result = 0;
    try {
        result = g_originalInquire(context, request);
    } catch (...) {
        if (callbackInstalled && ReadOr<LobbyCallbackFn>(callbackAddress, nullptr) == &LobbySearchCallback) {
            SafeStore<LobbyCallbackFn>(callbackAddress, originalCallback);
        }
        throw;
    }

    if (callbackInstalled) {
        if (ReadOr<LobbyCallbackFn>(callbackAddress, nullptr) == &LobbySearchCallback) {
            SafeStore<LobbyCallbackFn>(callbackAddress, originalCallback);
        }
    }
    Observe(Operation::Results, context, request, false);
    return result;
}

int __fastcall PingSessionsDetour(std::uintptr_t context, void*, std::uintptr_t request) {
    Observe(Operation::Ping, context, request, false);
    const int result = g_originalPing(context, request);
    Observe(Operation::Ping, context, request, false);
    return result;
}

void __fastcall RequestHostDetour(std::uintptr_t manager, void*, int totalSlots, int privateSlots) {
    if (autopilot::OnlineEntryRole() == 0 && g_privateHostIntent.load()) {
        privateSlots = totalSlots;
        // The game's own seats go private too (game work +0x630 + 4 * seat: 1 public, 2 private; the host slots screen
        // writes them and 0x00A19D70 counts them into this call). A joiner gets only a free seat of its own kind
        // (0x00C42EE0 from the host's reply 0x00787840): an invited guest is private, so with the seats left public the
        // host answered -2 and the guest's join showed dialog 14 (2026-11-29, after Steam had let the Deck in).
        const auto gw = ReadOr<std::uintptr_t>(ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0) + re5::off::kGameWork, 0);
        int changed = 0;
        for (std::size_t seat = 0; gw && seat < 2; ++seat) {
            const auto at = gw + re5::off::kGameWorkSeatKind + seat * 4;
            if (ReadOr<std::int32_t>(at, 0) == 1 && SafeStore<std::int32_t>(at, 2)) ++changed;
        }
        RM_LOGI("online sessions: native Host flow changed to invite-only slots (%d), %d game seat(s) made private", privateSlots, changed);
    }
    g_originalRequestHost(manager, totalSlots, privateSlots);
}

struct HookSpec {
    std::uintptr_t address;
    void* detour;
    void** original;
    const char* name;
};

}  // namespace

bool Install() {
    if (g_installed.load()) return true;
    if (!engine::Caps().onlineSessions || !engine::Caps().onlineSessionActions) {
        RM_LOGW("online sessions: lobby or manager-action signatures unavailable; hooks skipped");
        return false;
    }
    // Verify the same ISteamMatchmaking accessor in both native callers, the
    // success field, lobby ID and SetLobbyData slot before using that ABI.
    g_discoveryLayout = BytesMatch(0x0040EC46, "8B 35 6C A4 F4 00 FF D6") &&
        BytesMatch(0x0040E87E, "8B 3D 6C A4 F4 00 8B 83 BC 41 01 00 85 C0") &&
        BytesMatch(0x0040EA55, "52 8B 93 EC 31 01 00 68 88 34 0A 01 52 51 8B C8 8B 46 50 FF D0") &&
        BytesMatch(0x0040EA49, "8B 8B E8 31 01 00");

    const std::array<HookSpec, 5> hooks{{
        {re5::addr::kFnNetworkCreateSession, reinterpret_cast<void*>(&CreateSessionDetour),
         reinterpret_cast<void**>(&g_originalCreate), "create"},
        {re5::addr::kFnNetworkSearchSessions, reinterpret_cast<void*>(&SearchSessionsDetour),
         reinterpret_cast<void**>(&g_originalSearch), "search"},
        {re5::addr::kFnNetworkInquireSessions, reinterpret_cast<void*>(&InquireSessionsDetour),
         reinterpret_cast<void**>(&g_originalInquire), "search"},
        {re5::addr::kFnNetworkPingSessions, reinterpret_cast<void*>(&PingSessionsDetour),
         reinterpret_cast<void**>(&g_originalPing), "ping"},
        {re5::addr::kFnNetworkRequestHost, reinterpret_cast<void*>(&RequestHostDetour),
         reinterpret_cast<void**>(&g_originalRequestHost), "host request"},
    }};

    std::size_t created = 0;
    for (const HookSpec& hook : hooks) {
        MH_STATUS status = MH_CreateHook(reinterpret_cast<void*>(hook.address), hook.detour, hook.original);
        const bool currentCreated = status == MH_OK;
        if (currentCreated) status = MH_QueueEnableHook(reinterpret_cast<void*>(hook.address));
        if (status != MH_OK) {
            RM_LOGW("online sessions: %s observer hook failed (%s)", hook.name, MH_StatusToString(status));
            if (currentCreated) MH_RemoveHook(reinterpret_cast<void*>(hook.address));
            for (std::size_t i = 0; i < created; ++i) {
                MH_RemoveHook(reinterpret_cast<void*>(hooks[i].address));
                *hooks[i].original = nullptr;
            }
            return false;
        }
        ++created;
    }

    {
        std::lock_guard lock(g_statusMutex);
        g_status.hookInstalled = true;
    }
    g_installed = true;
    RM_LOGI("online sessions: lobby observers and host-privacy hook queued");
    const auto queueOptional = [](std::uintptr_t address, void* detour, void** original) {
        auto* target = reinterpret_cast<void*>(address);
        if (MH_CreateHook(target, detour, original) != MH_OK) return false;
        if (MH_QueueEnableHook(target) == MH_OK) return true;
        MH_RemoveHook(target);
        return false;
    };
    // A tester's game (2026-11-28, the mod loaded as another loader's plugin) logged "worldwide search unavailable": the
    // bytes found there go in the log, so the next one shows what changed them.
    std::string distanceBytes, distanceCallBytes;
    const bool distanceSite = BytesMatch(0x0040ED02, "8B 47 24 1B D2 83 C2 02 52 FF D0 C7 83 BC 41 01 00", &distanceBytes);
    const bool distanceCall = distanceSite && BytesMatch(0x0040ED17, "FF D6 8B 10 8B C8 8B 42 10 FF D0", &distanceCallBytes);
    g_worldwideHook = distanceSite && distanceCall &&
        queueOptional(0x0040ED0A, reinterpret_cast<void*>(&LobbyDistanceDetour), &g_originalDistance);
    if (!distanceSite || !distanceCall) {
        RM_LOGW("online sessions: the lobby distance code is not the Steam build's (0x0040ED02: %s; 0x0040ED17: %s): "
                "another mod may have changed it; Rogue's host search keeps the game's own distance",
                distanceBytes.c_str(), distanceSite ? distanceCallBytes.c_str() : "not checked");
    }
    g_inviteHooks = BytesMatch(0x00414DDD, "68 4D 01 00 00 56 89 7E 0C C7 46 10 50 4D 41 00") &&
        BytesMatch(0x00414D50, "55 8B EC 83 E4 F8 51 8B 45 08 53 8B 1D 6C A4 F4 00") &&
        BytesMatch(0x00414D76, "8B 42 70 56 FF D0") &&
        BytesMatch(0x00414CD0, "55 8B EC 83 E4 F8 83 EC 0C 53 56 8B 75 08 8B 46 04") &&
        BytesMatch(0x00414CF0, "8B 4C 24 14 8B 10 8B 52 44 51 53 8B C8 FF D2 80 7E 10 00") &&
        BytesMatch(0x00414D18, "8B 44 24 10 8B 4E 04 8B 16 50 51 52 E8 77 FE FF FF C7 47 08 03 00 00 00") &&
        BytesMatch(kNativeInviteJoin, "80 B9 18 13 00 00 00 B8 01 00 00 00 74 33") &&
        BytesMatch(0x007972EB, "C7 81 20 13 00 00 FF FF FF FF 88 81 1C 13 00 00") &&
        BytesMatch(0x00416BF2, "8B 4C 24 08 83 F9 FF 89 47 28 75 10") &&
        BytesMatch(0x007F0FE0, "57 8B F9 80 7F 2B 00 75 2B 80 7F 2A 00 75 25") &&
        queueOptional(0x00414D50, reinterpret_cast<void*>(&InviteAcceptedDetour), reinterpret_cast<void**>(&g_originalInvite)) &&
        queueOptional(0x00414CD0, reinterpret_cast<void*>(&InviteLobbyDataDetour), reinterpret_cast<void**>(&g_originalLobbyDataUpdate)) &&
        queueOptional(0x007F0FE0, reinterpret_cast<void*>(&InvitePromptDetour), reinterpret_cast<void**>(&g_originalInvitePrompt));
    if (g_inviteHooks && BytesMatch(0x00414240, "55 8B EC 83 E4 F8 83 EC 0C 53 8B 5D 08 83 7B 10 01")) {
        queueOptional(0x00414240, reinterpret_cast<void*>(&LobbyEnterDetour), reinterpret_cast<void**>(&g_originalLobbyEnter));
    }
    RM_LOGI("online sessions: worldwide search %s, managed invites %s",
            g_worldwideHook ? "ready" : "unavailable", g_inviteHooks ? "ready" : "unavailable");
    return true;
}

Status GetStatus() {
    std::lock_guard lock(g_statusMutex);
    return g_status;
}

void SetDiscoveryIdentity(const online::Identity& identity) {
    std::lock_guard lock(g_statusMutex);
    g_discoveryTag = netprobe::wire::LobbyCompatibilityTag(identity);
}

bool RogueDiscoveryAvailable() {
    return g_installed.load() && g_discoveryLayout.load() && !DiscoveryTag().empty();
}

bool RogueWorldwideSearchAvailable() { return RogueDiscoveryAvailable() && g_worldwideHook.load(); }
bool RogueInvitesAvailable() { return RogueDiscoveryAvailable() && g_inviteHooks.load(); }

void WaitForInvite(bool waiting) {
    g_waitForInvite = false;
    g_inviteQueued = false;
    g_inviteProgress = InviteStatus::Waiting;
    if (waiting) {
        ForgetInviteValues();
        g_invitedLobby = 0;
        g_waitForInvite = true;
    }
}

InviteStatus PollInvite() {
    const auto lobby = g_invitedLobby.load();
    if (!g_waitForInvite.load() || !lobby) return InviteStatus::Waiting;
    const auto elapsed = GetTickCount() - g_inviteReceivedAt.load();
    const bool nativeReady = NativeInviteReady(lobby);
    const std::string expected = DiscoveryTag();
    std::string advertised;
    {
        std::lock_guard lock(g_inviteMetadataMutex);
        if (g_metadataLobby == lobby) advertised = g_inviteTag;
    }
    auto status = InviteStatus::Loading;
    if (nativeReady && !expected.empty() && !advertised.empty()) {
        status = advertised == expected ? InviteStatus::Ready : InviteStatus::Incompatible;
    } else if (elapsed >= 30000u) {
        status = InviteStatus::Unavailable;
    } else if (nativeReady && advertised.empty() && elapsed >= 1500u && !g_requestedInviteDataAgain.exchange(true)) {
        const auto matchmaking = Matchmaking();
        const auto methods = ReadOr<std::uintptr_t>(matchmaking, 0);
        const auto request = methods ? ReadOr<RequestLobbyDataFn>(methods + 0x70, nullptr) : nullptr;
        RM_LOGI("online invite: requested missing Rogue metadata again (%s)",
                request && request(matchmaking, lobby) ? "queued" : "refused by Steam");
    }
    const auto previous = g_inviteProgress.exchange(status);
    if (status != previous) {
        if (status == InviteStatus::Incompatible)
            RM_LOGW("online invite: incompatible lobby tag, host=%s, local=%s", advertised.c_str(), expected.c_str());
        else if (status == InviteStatus::Unavailable)
            RM_LOGW("online invite: timed out (native record %s, Rogue metadata %s)",
                    nativeReady ? "ready" : "missing", advertised.empty() ? "missing" : "present");
        else if (status == InviteStatus::Ready)
            RM_LOGI("online invite: accepted lobby and compatibility verified");
    }
    return status;
}

InviteStatus InviteProgress() { return g_inviteProgress.load(); }

bool QueueInviteJoin(std::uintptr_t manager) {
    if (!manager || manager != ReadOr<std::uintptr_t>(re5::addr::kNetworkManagerGlobal, 0) ||
        ReadOr<std::uintptr_t>(manager, 0) != 0x00F5F8B8 ||
        ReadOr<std::uint8_t>(manager + 0x131C, 0xFF) != 0) return false;
    const auto transport = ReadOr<std::uintptr_t>(manager + 0x38, 0);
    // A fresh guest can still need the native state-1 Steam transport setup.
    if ((transport && ReadOr<std::uintptr_t>(transport, 0) != 0x010A5B88) ||
        (!transport && ReadOr<std::uint8_t>(manager + 0x1318, 1) != 0) ||
        PollInvite() != InviteStatus::Ready) return false;
    using NativeInviteJoin = void(__thiscall*)(std::uintptr_t);
    g_inviteQueued = true;
    reinterpret_cast<NativeInviteJoin>(kNativeInviteJoin)(manager);
    const bool queued = ReadOr<std::uint8_t>(manager + 0x131C, 0) == 1 &&
                        ReadOr<int>(manager + 0x1320, 0) == -1;
    if (queued) {
        g_waitForInvite = false;
        RM_LOGI("online invite: queued RE5's native invitation join");
    } else g_inviteQueued = false;
    return queued;
}

bool RogueSearchFiltered() { return g_searchFiltered.load(); }

// A Rogue value of the host's lobby as this machine sees it: read from the lobby RE5 joined, else the invited lobby's as it
// was captured before RE5 released it (an invite's join: the live lobby can answer nothing after it). Empty when neither has it.
std::string HostLobbyValue(const char* key) {
    const auto manager = ReadOr<std::uintptr_t>(re5::addr::kNetworkManagerGlobal, 0);
    const auto lobby = manager ? ReadOr<std::uint64_t>(manager + kLobbyId, 0) : 0;
    std::string text = ReadLobbyDigits(lobby, key);
    if (!text.empty()) return text;
    std::lock_guard lock(g_inviteMetadataMutex);
    if (!g_metadataLobby || (lobby && lobby != g_metadataLobby)) return {};
    const auto it = g_inviteValues.find(key);
    return it != g_inviteValues.end() ? it->second : std::string();
}

// `text` as a number of at most `digits` digits (none: nullopt).
std::optional<std::uint64_t> Digits(const std::string& text, std::size_t digits) {
    if (text.empty() || text.size() > digits) return std::nullopt;
    std::uint64_t value = 0;
    for (const char c : text) {
        if (c < '0' || c > '9' || value > (UINT64_MAX - static_cast<std::uint64_t>(c - '0')) / 10) return std::nullopt;
        value = value * 10 + static_cast<std::uint64_t>(c - '0');
    }
    return value;
}

std::optional<int> HostLobbyStage() {
    // A Duo stage's row (one digit) or, for a saved run going on at one (2026-12-06), a campaign area's stage number.
    const auto stage = Digits(HostLobbyValue(kLobbyMapKey), 3);
    return stage && online_maps::Supported(static_cast<int>(*stage)) ? std::optional<int>(static_cast<int>(*stage)) : std::nullopt;
}

void SetHostRunArenas(int arenas) { g_hostRunArenas = std::clamp(arenas, 0, 99); }

std::optional<int> HostLobbyRunArenas() {
    const auto arenas = Digits(HostLobbyValue(kLobbyArenasKey), 2);  // one or two digits
    return arenas ? std::optional<int>(static_cast<int>(*arenas)) : std::nullopt;
}

void SetHostContinue(std::uint64_t run, int arena) {
    g_hostContinue = run;
    g_hostContinueArena = run ? std::clamp(arena, 0, 999) : 0;
}

std::optional<std::uint64_t> HostLobbyContinue() {
    const auto run = Digits(HostLobbyValue(kLobbyContinueKey), 20);
    return run && *run ? run : std::nullopt;
}

std::optional<int> HostLobbyContinueArena() {
    const auto arena = Digits(HostLobbyValue(kLobbyContinueArenaKey), 3);
    return arena && *arena ? std::optional<int>(static_cast<int>(*arena)) : std::nullopt;
}

void SetHostBossProbe(int stage) { g_hostBossProbe = stage >= 0 && stage <= 9999 ? stage : -1; }

std::optional<int> HostLobbyBossProbe() {
    const auto stage = Digits(HostLobbyValue(kLobbyBossProbeKey), 4);
    return stage ? std::optional<int>(static_cast<int>(*stage)) : std::nullopt;
}

std::uint64_t RoguePrivateLobbyId() {
    return autopilot::OnlineEntryRole() == 0 && g_privateHostIntent.load() ? g_privateLobby.load() : 0;
}

void ResetSearchStatus() {
    ForgetInviteValues();  // a public search's lobby answers for itself
    std::lock_guard lock(g_statusMutex);
    g_searchFiltered = false;
    g_status.searchComplete = false;
    g_status.candidates.clear();
}

bool ArmPrivateHost() {
    if (!RogueDiscoveryAvailable()) {
        RM_LOGW("online sessions: private host intent rejected; native session hooks unavailable");
        return false;
    }
    g_privateLobby = 0;
    g_privateHostIntent = true;
    RM_LOGI("online sessions: private-host intent armed for RE5's native Host route");
    return true;
}

void ClearPrivateHostIntent() {
    g_privateHostIntent = false;
    g_privateLobby = 0;
}

}  // namespace rmre5::online_sessions
