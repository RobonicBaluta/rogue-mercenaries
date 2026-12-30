#include "hook_create.h"
#include "online_sessions.h"
#include "online_save_mark.h"
#include "online_try.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <climits>
#include <map>
#include <mutex>
#include <string>
#include <utility>

#include <windows.h>
#include <MinHook.h>

#include "engine.h"
#include "autopilot.h"
#include "lobby_seats.h"
#include "log.h"
#include "memory.h"
#include "online_bingo.h"
#include "online_daily_two.h"
#include "online_fan_maps.h"
#include "online_handshake_codec.h"
#include "online_invite.h"
#include "online_maps.h"
#include "online_rejoin.h"
#include "online_start_at.h"
#include "re5_layout.h"
#include "steam_ping.h"
#include "test_proof.h"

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
// The Steam lobby this machine's Rogue online flow made (a host's create) or entered (a guest's join, Steam's answer a
// success), as Steam named it; 0 none. On 2026-12-09 CurrentLobby read 0 all through the lobbies on both PCs (it read the
// facade, see there), so no pick was ever published or read and the host named its HUNK RE2R guest by costume slot 2 alone
// (Chris S.T.A.R.S.). CurrentLobby falls back to this one where the Steam manager has no lobby (a guest's join is not
// known to fill it); DriveWear forgets it once the online menus are left.
std::atomic<std::uint64_t> g_joinedLobby{0};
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
// Better join (online_invite.h): the invites heard outside the invite screen (this mod's own Steam callbacks and RE5's listener),
// for the game tick's box (TakeHeardInvites); the kept invite's JOIN, queued for the invite wait (ReplayQueuedInvite); and the
// lobby handed back to RE5's own invite prompt (not a Rogue lobby: HandInviteToRe5).
std::mutex g_heardMutex;
std::vector<HeardInvite> g_heard;  // g_heardMutex
std::atomic<std::uint64_t> g_replayLobby{0}, g_replayFrom{0};
std::atomic<std::uint64_t> g_stockLobby{0};
std::atomic<bool> g_stockPromptOffSaid{false};

constexpr char kLobbyKey[] = "RogueMercenariesBuild";
// Browse Hosts as the workshop drew it (the user's answers, 2026-12-10, B5 "grey"): every Rogue lobby open to a search says
// "1" here, whatever its version, so a search lists a host of another version too and its row says why it cannot be joined
// (its build value, above, against this machine's). A rejoin's lobby says nothing: its partner's search finds it alone.
constexpr char kLobbyListedKey[] = "RogueMercenariesListed";
// Each player's perks ("id,id,..."; q-perks, f-perks): the player's lobby member data, the host's in the lobby's data too.
constexpr char kLobbyPerksKey[] = "RogueMercenariesPerks";
constexpr std::size_t kPerksLimit = 400;
constexpr std::size_t kBuildLimit = 220;  // two versions in hex and a SHA-256 (and a rejoin's run)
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

// One-press rejoin (N5 "press"): the run a host's next lobby goes on with for its partner alone, and the run a partner's next
// searches look for (0: none). Their lobby's build value is the run's own (online_rejoin::RejoinTag).
std::atomic<std::uint64_t> g_hostRejoin{0};
std::atomic<std::uint64_t> g_rejoinSearch{0};

bool FilterRogueSearch() {
    // A rejoin's search asks for its run's lobby alone: the equal filter on the run's own build value lets nothing else through.
    const auto rejoin = g_rejoinSearch.load();
    const auto tag = online_rejoin::RejoinTag(DiscoveryTag(), rejoin);
    const auto matchmaking = Matchmaking();
    const auto methods = ReadOr<std::uintptr_t>(matchmaking, 0);
    const auto filter = ReadOr<FilterFn>(methods + 0x14, nullptr);
    if (!filter || tag.empty()) return false;
    // Every Rogue lobby, of any version (B5 "grey": the others are listed greyed and cannot be joined, online_lobby::FitOf).
    if (rejoin) filter(matchmaking, kLobbyKey, tag.c_str(), 0);  // k_ELobbyComparisonEqual
    else filter(matchmaking, kLobbyListedKey, "1", 0);
    if (rejoin) RM_LOGI("online rejoin: searching Steam for the saved run %llu's lobby only", static_cast<unsigned long long>(rejoin));
    return true;
}

// ---- Rogue lobbies out of RE5's own search (V1 "hide", 2026-12-19; the rules and what the dump says: lobby_seats.h) -------
// The host's side and every read: ISteamMatchmaking's GetLobbyData (+0x4C) and SetLobbyData (+0x50), taken over in Steam's
// own table of them, so every caller (RE5's three seat writes and its seat count, the mod's own calls) goes through the
// rules: a Rogue host's seats move to RogueMercenariesOpen, every read of SlotPublicOpen gives them back. A host whose game
// could not take them over keeps RE5's seats and says them under RogueMercenariesOpen as well (MirrorSeats), so Rogue
// searches still find it (RE5's own search too, then). The search's side needs no takeover: SearchSessionsDetour lowers
// RE5's own floor in its search conditions and asks for RogueMercenariesOpen itself.
using NumericalFilterFn = void(__thiscall*)(std::uintptr_t, const char*, int, int);
std::atomic<GetLobbyDataFn> g_steamGetLobbyData{nullptr};
std::atomic<SetLobbyDataFn> g_steamSetLobbyData{nullptr};
std::atomic<int> g_seatHooks{0};                // 0 not yet (Steam not up), 1 in place, -1 could not
std::atomic<std::uint64_t> g_hiddenLobby{0};    // the Rogue lobby this game made: its seats under RogueMercenariesOpen
std::atomic<std::uint64_t> g_mirroredLobby{0};  // the Rogue lobby this game made without the takeover: its seats copied
std::atomic<bool> g_seatFloor{false};           // RE5's search reads its floor where the Steam build does (0x0040EC5C)
// RE5's search conditions in the session manager (0x00413820 copies them; 0x0040EC5C reads the floor): flag 8 makes the
// value after it the floor of "SlotPublicOpen", else 1.
constexpr std::uintptr_t kSearchFlags = 0x13230, kSearchFloor = 0x13234;
constexpr std::uint8_t kSearchFloorFlag = 0x08;

const char* __fastcall SeatGetLobbyData(std::uintptr_t self, void*, std::uint64_t lobby, const char* key) {
    const auto steam = g_steamGetLobbyData.load();
    if (key && lobbyseats::ReadsRogueSeats(key)) {
        const char* seats = steam(self, lobby, lobbyseats::kRogueSeatKey);
        if (seats && *seats) return seats;
    }
    return steam(self, lobby, key);
}

bool __fastcall SeatSetLobbyData(std::uintptr_t self, void*, std::uint64_t lobby, const char* key, const char* value) {
    const auto steam = g_steamSetLobbyData.load();
    const bool hidden = lobby != 0 && lobby == g_hiddenLobby.load();
    const auto writes = lobbyseats::HostWrites(key ? std::string_view(key) : std::string_view(),
                                               value ? std::string_view(value) : std::string_view(), hidden);
    if (writes.empty()) return steam(self, lobby, key, value);
    bool ok = true;
    for (const auto& w : writes) ok = steam(self, lobby, w.key.c_str(), w.value.c_str()) && ok;
    return ok;
}

HMODULE ModuleOf(const void* address) {
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       static_cast<LPCWSTR>(address), &module);
    return module;
}

// Steam's table taken over once Steam is up (KeepRogueLobbiesHidden each tick until then, and before a create or a search).
// The three calls must be in one module that isn't this one (steamclient.dll, or Proton's lsteamclient), else nothing moves.
bool HookSeats() {
    const int state = g_seatHooks.load();
    if (state != 0) return state > 0;
    const auto matchmaking = Matchmaking();
    const auto table = matchmaking ? ReadOr<std::uintptr_t>(matchmaking, 0) : 0;
    if (!table) return false;  // Steam not up yet
    constexpr std::uintptr_t kGetSlot = 0x4C, kSetSlot = 0x50;
    const auto get = ReadOr<GetLobbyDataFn>(table + kGetSlot, nullptr);
    const auto set = ReadOr<SetLobbyDataFn>(table + kSetSlot, nullptr);
    const HMODULE steam = get ? ModuleOf(reinterpret_cast<const void*>(get)) : nullptr;
    const HMODULE self = ModuleOf(reinterpret_cast<const void*>(&HookSeats));
    if (!get || !set || !steam || steam == self || ModuleOf(reinterpret_cast<const void*>(set)) != steam) {
        g_seatHooks = -1;
        RM_LOGW("online lobby: Steam's matchmaking calls are not where they should be; Rogue lobbies stay in RE5's own search");
        onlinetry::Note("Rogue lobbies not hidden from RE5's search");
        return false;
    }
    g_steamGetLobbyData = get;
    g_steamSetLobbyData = set;
    auto* first = reinterpret_cast<void*>(table + kGetSlot);
    const SIZE_T span = kSetSlot + sizeof(void*) - kGetSlot;
    DWORD old = 0;
    if (!VirtualProtect(first, span, PAGE_EXECUTE_READWRITE, &old)) {
        g_seatHooks = -1;
        RM_LOGW("online lobby: Steam's matchmaking table could not be written (%lu); Rogue lobbies stay in RE5's own search",
                GetLastError());
        onlinetry::Note("Rogue lobbies not hidden from RE5's search");
        return false;
    }
    *reinterpret_cast<void**>(table + kGetSlot) = reinterpret_cast<void*>(&SeatGetLobbyData);
    *reinterpret_cast<void**>(table + kSetSlot) = reinterpret_cast<void*>(&SeatSetLobbyData);
    DWORD unused = 0;
    VirtualProtect(first, span, old, &unused);
    g_seatHooks = 1;
    RM_LOGI("online lobby: Rogue lobbies' seats are kept out of RE5's own search (Steam's matchmaking calls taken over)");
    return true;
}

// A Rogue search (RE5's state-0 call, its Rogue filter on): RE5's own floor on SlotPublicOpen goes to 0 for this call (every
// Rogue lobby says 0 there) and the floor RE5 meant is asked of RogueMercenariesOpen (lobby_seats.h SearchFilters). Returns
// whether the conditions were changed (put back after the call).
struct SeatSearch {
    bool changed = false;
    std::uint8_t flags = 0;
    int floor = 0;
};
SeatSearch BeginRogueSeatSearch(std::uintptr_t manager) {
    SeatSearch s;
    std::uint8_t flags = 0;
    int floor = 1;
    if (!g_seatFloor.load() || !SafeRead(manager + kSearchFlags, flags) || !SafeRead(manager + kSearchFloor, floor)) return s;
    const auto matchmaking = Matchmaking();
    const auto methods = ReadOr<std::uintptr_t>(matchmaking, 0);
    const auto filter = ReadOr<NumericalFilterFn>(methods + 0x18, nullptr);
    if (!filter) return s;
    const int meant = (flags & kSearchFloorFlag) ? floor : 1;
    const auto filters = lobbyseats::SearchFilters(lobbyseats::kSeatKey, meant, lobbyseats::kAtLeast, true);
    if (filters.size() != 2 || !SafeStore<std::uint8_t>(manager + kSearchFlags, static_cast<std::uint8_t>(flags | kSearchFloorFlag)))
        return s;
    if (!SafeStore<int>(manager + kSearchFloor, filters[0].value)) {
        SafeStore<std::uint8_t>(manager + kSearchFlags, flags);
        return s;
    }
    filter(matchmaking, filters[1].key.c_str(), filters[1].value, filters[1].comparison);
    s.changed = true;
    s.flags = flags;
    s.floor = floor;
    return s;
}
void EndRogueSeatSearch(std::uintptr_t manager, const SeatSearch& s) {
    if (!s.changed) return;
    SafeStore<std::uint8_t>(manager + kSearchFlags, s.flags);
    SafeStore<int>(manager + kSearchFloor, s.floor);
}

// A host whose game could not take Steam's calls over: its lobby's seats, as RE5 says them, copied to RogueMercenariesOpen
// once a second while this game is in it.
void MirrorSeats(std::uint64_t current) {
    static std::uint64_t lastLobby = 0;
    static std::string last;
    static ULONGLONG nextAt = 0;
    const auto lobby = g_mirroredLobby.load();
    if (!lobby || lobby != current) return;
    const ULONGLONG now = GetTickCount64();
    if (now < nextAt) return;
    nextAt = now + 1000;
    const auto matchmaking = Matchmaking();
    const auto methods = ReadOr<std::uintptr_t>(matchmaking, 0);
    const auto get = ReadOr<GetLobbyDataFn>(methods + 0x4C, nullptr);
    const auto set = ReadOr<SetLobbyDataFn>(methods + 0x50, nullptr);
    if (!get || !set) return;
    const char* seats = get(matchmaking, lobby, lobbyseats::kSeatKey);
    const std::string value = seats ? seats : "";
    if (value.empty() || (lobby == lastLobby && value == last)) return;
    if (set(matchmaking, lobby, lobbyseats::kRogueSeatKey, value.c_str())) {
        lastLobby = lobby;
        last = value;
    }
}

// The host's starting arena beside the build tag (2026-11-29): the joined player's Rogue lobby shows its picture.
constexpr char kLobbyMapKey[] = "RogueMercenariesMap";
// The host's run length in arenas (0: endless; M11b B1): the guest's lobby and HUD show it.
constexpr char kLobbyArenasKey[] = "RogueMercenariesArenas";
std::atomic<int> g_hostRunArenas{4};
// The host's Ascension level (the user's Ascension Workshop, 2026-12-07, co-op: "The host's"; 0 none): the guest shows it, checks
// the shop's heal by it and banks the run at it.
constexpr char kLobbyAscensionKey[] = "RogueMercenariesAscension";
std::atomic<int> g_hostAscension{0};
// UNRANKED (2026-12-24): "1" when the host's runs are unranked, "0" when ranked; Browse Hosts and the lobby show it.
constexpr char kLobbyUnrankedKey[] = "RogueMercenariesUnranked";
std::atomic<bool> g_hostUnranked{false};
// The saved run this host goes on with (M11b B9, CONTINUE ONLINE RUN; 0: a new run): its partner's lobby checks it.
constexpr char kLobbyContinueKey[] = "RogueMercenariesContinue";
std::atomic<std::uint64_t> g_hostContinue{0};
// That saved run's arena (2026-11-30): the guest goes on with its own part for it (it may hold the arena after it too).
constexpr char kLobbyContinueArenaKey[] = "RogueMercenariesContinueArena";
std::atomic<int> g_hostContinueArena{0};
std::atomic<int> g_savedPlayers{2}, g_againPlayers{2};
// ... and whether the host goes on from its fight kept in that arena (card E, 2026-12-22, online_fight_keep.h): "1", its partner
// goes on from its own then; "0", from its part before the arena.
constexpr char kLobbyContinueFightKey[] = "RogueMercenariesContinueFight";
std::atomic<bool> g_hostContinueFight{false};
// The developer's boss probe (M11b B8, 2026-11-30): its boss arena's stage key, so the guest loads that boss with its stage.
constexpr char kLobbyBossProbeKey[] = "RogueMercenariesBossProbe";
std::atomic<int> g_hostBossProbe{-1};
// A test build's TEST BUILD row ON (the user's T1 "beta", 2026-12-09): "1" in the host's lobby, for the guest's lobby card.
constexpr char kLobbyTrialKey[] = "RogueMercenariesTrial";
constexpr char kSavedSeatsKey[] = "RogueMercenariesSavedSeats";
constexpr char kLobbyTestBuildKey[] = "RogueMercenariesTestBuild";
std::atomic<bool> g_hostTestBuild{false};
std::atomic<bool> g_trialHost{false};
std::atomic<std::uint64_t> g_pendingSeatLobby{0};
// A test build's START AT (2026-12-11): the arena the host's runs open at, published only past arena 1 ("4", "8" or "12").
constexpr char kLobbyStartAtKey[] = "RogueMercenariesStartAt";
std::atomic<int> g_hostStartAt{1};
// ... as its boss's Nightmare (NIGHTMARE online, 2026-12-23): "1"; absent: the boss as it is.
constexpr char kLobbyStartAtNightmareKey[] = "RogueMercenariesStartAtNightmare";
std::atomic<bool> g_hostStartAtNightmare{false};
// DAILY FOR TWO (2026-12-20, online_daily_two.h): the day this host's runs play as the co-op daily, as digits ("20261220"),
// published only while ONLINE CO-OP's DAILY FOR TWO row is on.
constexpr char kLobbyDailyKey[] = "RogueMercenariesDaily";
std::atomic<std::uint32_t> g_hostDaily{0};

// ---- The Online view workshop (2026-12-24, https://claude.ai/artifact/Qvk9ryiebWrmuRoYzDcVds) --------------------------------
// The run's settings as the host's lobby last published them (RunSettingsText): the host changes them in the lobby's strip and
// DriveWear publishes them again, so the guest's lobby (which reads them live) follows.
std::string g_runPublished;
// g_runPublished and the *Published values below: AdvertiseRogueLobby (RE5's create) and DriveOnlineView (DriveWear) both
// write them.
std::mutex g_viewMutex;
// FRIENDS ONLY (the View button in the host's lobby while nobody has joined): its listing value "0", out of every search; a
// friend still comes in through Steam's invite (RB).
std::atomic<bool> g_lobbyListed{true};
int g_listedPublished = -1;  // what this lobby says now (1, 0; -1 not known)
// STARTING IN 5 (q-countdown): the seconds the host's start still waits, for the guest's lobby ("0": not counting).
constexpr char kLobbyCountdownKey[] = "RogueMercenariesStartIn";
std::atomic<int> g_hostCountdown{0};
int g_countdownPublished = -1;
constexpr char kTrialClosedKey[] = "RogueMercenariesTrialClosed";
std::atomic<bool> g_trialClosed{false};
bool g_trialClosedPublished = false;  // g_viewMutex
// Remove the partner (q-remove): the removed player's Steam id; the guest whose id it is leaves the lobby.
constexpr char kLobbyRemovedKey[] = "RogueMercenariesRemoved";
std::atomic<std::uint64_t> g_partnerMember{0};  // the host's: its lobby's other member; the guest's: itself
// Better join's Discord half (2026-12-24): the other player's Steam id (the host's guest, the guest's host) and the lobby's owner.
std::atomic<std::uint64_t> g_partnerPerson{0};
std::atomic<std::uint64_t> g_lobbyOwner{0};
std::atomic<std::uint64_t> g_removeWanted{0};
std::uint64_t g_removedPublished = 0;
std::atomic<bool> g_removedMe{false};
// Each player's record (q-record): "highest,runs,best" in their member data (online_lobby_run::RecordValue).
constexpr char kLobbyRecordKey[] = "RogueMercenariesRecord";
constexpr std::size_t kRecordLimit = 40;
// Project Bingo online (2026-12-25, desk project-bingo-online, online_bingo.h): each player's word as member data ("V3:7": its
// version and the parts it may run online; "" none), the host's also as digits for BROWSE HOSTS' tag (online_bingo::LobbyDigits).
constexpr char kLobbyBingoKey[] = "RogueMercenariesBingo";
constexpr char kLobbyBingoHostKey[] = "RogueMercenariesBingoHost";
constexpr std::size_t kBingoLimit = 12;
// The pack guns each PC can show (desk next-things-for-online, G, 2026-12-28; online_gunwire::EncodePacks): "P1:" and the ids.
constexpr char kLobbyPacksKey[] = "RogueMercenariesPacks";
constexpr std::size_t kPacksLimit = 600;
// Fan maps online (2026-12-28, online_fan_maps.h): each player's fan maps as member data (their identities, sorted), and the
// digest of the ones both have as that PC reads the two words; the host's routes take them once the two digests are one.
constexpr char kLobbyFanMapsKey[] = "RogueMercenariesFanMaps";
constexpr char kLobbyFanBothKey[] = "RogueMercenariesFanMapsBoth";
// AGAIN TOGETHER (q-again): the new lobby's id (online_rejoin::AgainId) as one player chose it, the host's in its lobby's data,
// the guest's in its member data; each PC reads the other's on its way back to ONLINE CO-OP.
constexpr char kLobbyAgainKey[] = "RogueMercenariesAgain";

// ---- Each player's pick and Steam's relay network (2026-12-06) ----------------------------------------------------------
// The pick ("character/skin", online_character_pick.h WearText): the player's lobby member data, the host's in the lobby's
// data as well, so a searching guest's Browse Hosts lists it. The relay network's place ("ams=31+3/30+3,fra=..."): the host's
// in its lobby's data, from which a guest's Steam estimates the ping between the two (no packet sent).
constexpr char kLobbyWearKey[] = "RogueMercenariesWear";
constexpr char kLobbyPingKey[] = "RogueMercenariesPing";
constexpr std::size_t kWearLimit = 100;    // two ids of at most 48 and the slash
constexpr std::size_t kPingLimit = 1100;   // Steam's k_cchMaxSteamNetworkingPingLocationString is 1024
// The Season Shop's look on the name (rm::season::LookWire; the user's answers on the Season Shop and VIP workshop, 2026-12-10:
// the boards, the lobby, Browse Hosts and the partner's HUD): each player's in their member data, the host's in its listing too.
// A partner on an older version publishes none and reads none: plain names both ways.
constexpr char kLobbyLookKey[] = "RogueMercenariesLook";
constexpr std::size_t kLookLimit = 240;
// The Credits crate's finishes worn and the stage clear pose (rm::crates::WornWire; the Credits Shop and Crate workshop,
// 2026-12-27): each player's in their member data, so the partner's PC paints their guns and plays their pose. A partner on an
// older version publishes none and reads none: their guns and taunt as the game has them.
constexpr char kLobbyCrateKey[] = "RogueMercenariesCrate";
constexpr std::size_t kCrateLimit = 400;

// ISteamMatchmaking009's slots past the ones above (RE5's own calls use 0x30, 0x44, 0x4C, 0x50, 0x70, 0x80 and 0x8C the same
// way: 0x00410515, 0x0041074A, 0x004107A7, 0x00414311). A CSteamID comes back through a hidden pointer (MSVC member functions).
using GetLobbyByIndexFn = std::uint64_t*(__thiscall*)(std::uintptr_t, std::uint64_t* out, int index);
using GetMemberCountFn = int(__thiscall*)(std::uintptr_t, std::uint64_t lobby);
using GetMemberByIndexFn = std::uint64_t*(__thiscall*)(std::uintptr_t, std::uint64_t* out, std::uint64_t lobby, int index);
using GetMemberDataFn = const char*(__thiscall*)(std::uintptr_t, std::uint64_t lobby, std::uint64_t user, const char* key);
using SetMemberDataFn = void(__thiscall*)(std::uintptr_t, std::uint64_t lobby, const char* key, const char* value);
using GetLobbyOwnerFn = std::uint64_t*(__thiscall*)(std::uintptr_t, std::uint64_t* out, std::uint64_t lobby);

// A Steam string read whole (printable ASCII, at most `limit` characters; empty for anything else).
std::string ReadSteamText(std::uintptr_t value, std::size_t limit) {
    if (!value) return {};
    std::string text;
    for (std::size_t i = 0; i <= limit; ++i) {
        char c = 0;
        if (!SafeRead(value + i, c)) return {};
        if (!c) return text;
        if (c < 0x20 || c > 0x7E) return {};
        text.push_back(c);
    }
    return {};
}

std::string ReadLobbyText(std::uint64_t lobby, const char* key, std::size_t limit) {
    const auto matchmaking = lobby ? Matchmaking() : 0;
    const auto methods = matchmaking ? ReadOr<std::uintptr_t>(matchmaking, 0) : 0;
    const auto get = methods ? ReadOr<GetLobbyDataFn>(methods + 0x4C, nullptr) : nullptr;
    return get ? ReadSteamText(reinterpret_cast<std::uintptr_t>(get(matchmaking, lobby, key)), limit) : std::string();
}

// The Steam lobby RE5 is in. The global at kNetworkManagerGlobal holds the game's network facade (vtable 0x00F5F8B8), not
// the Steam session manager: that one is the facade's +0x38 (vtable 0x010A5B88), the object the create coroutine
// (0x0040E580) is called on and reads kLobbyId and kSteamResult from, and the one net_probe reads the session (+0x0C) and
// the local member (+0x13190) from. Up to 0.3.7d this read kLobbyId on the facade, which held 0 in every lobby, so no
// player's pick was ever published or read through the lobby.
std::uint64_t CurrentLobby() {
    const auto facade = ReadOr<std::uintptr_t>(re5::addr::kNetworkManagerGlobal, 0);
    const auto steam = facade && ReadOr<std::uintptr_t>(facade, 0) == 0x00F5F8B8 ? ReadOr<std::uintptr_t>(facade + 0x38, 0) : 0;
    const auto native = steam && ReadOr<std::uintptr_t>(steam, 0) == 0x010A5B88 ? ReadOr<std::uint64_t>(steam + kLobbyId, 0) : 0;
    return native ? native : g_joinedLobby.load();
}

// Steam's networking utilities (ISteamNetworkingUtils004, 003 else) from steamclient's own CreateInterface: RE5's Steam module
// is older than them. Its user and pipe come from that module's exports, found from one of RE5's Steam imports.
//
// The virtual slots, as steamclient's vtable for 003/004 has them (each slot's `ret N` read from steamclient.dll, 2026-12-07):
//   0 AllocateMessage(int)            1 GetRelayNetworkStatus(status*)       2 GetLocalPingLocation(place&) -> float age
//   3 EstimatePingTimeBetweenTwoLocations(a&, b&)  4 EstimatePingTimeFromLocalHost(place&)  5 ConvertPingLocationToString(place&, text, size)
//   6 ParsePingLocationString(text, place&)        7 CheckPingDataUpToDate(float max age)
// InitRelayNetworkAccess is NOT virtual: Valve's header makes it an inline CheckPingDataUpToDate(1e10f). Treating slot 1 as
// InitRelayNetworkAccess called GetRelayNetworkStatus with a stack word as its pointer: steamclient faulted holding its
// 'NetworkAndCachedRoutes' lock, and RE5's next Steam call (create or search a lobby) aborted the game with "Runtime Error!".
struct PingLocation {
    unsigned char data[512];
};
struct RelayStatus {                // SteamRelayNetworkStatus_t (272 bytes), with room to spare
    int avail;                      // ESteamNetworkingAvailability
    int pingMeasurementInProgress;
    int availNetworkConfig;
    int availAnyRelay;
    char debugMsg[256];
    unsigned char spare[256];
};
// The slots and the rules for trusting slot 1: steam_ping.h (so the tests pin them, 2026-12-09).
using namespace steamping;
using CreateInterfaceFn = void*(__cdecl*)(const char* version, int* result);
using HandleFn = int(__cdecl*)();
using GenericInterfaceFn = void*(__thiscall*)(void* client, int user, int pipe, const char* version);
using RelayStatusFn = int(__thiscall*)(void* utils, RelayStatus* out);
using CheckPingDataFn = bool(__thiscall*)(void* utils, float maxAgeSeconds);
using LocalPingFn = float(__thiscall*)(void* utils, PingLocation* out);
using EstimatePingFn = int(__thiscall*)(void* utils, const PingLocation* remote);
using PingToTextFn = void(__thiscall*)(void* utils, const PingLocation* location, char* text, int size);
using PingFromTextFn = bool(__thiscall*)(void* utils, const char* text, PingLocation* out);

void* VirtualAt(void* object, int slot) { return (*reinterpret_cast<void***>(object))[slot]; }

// A fault inside steamclient leaves whatever lock it held taken, so a caught one is not harmless: the game can still abort on
// its next Steam call. Each guard below therefore stops every later ping call for the session (g_netFaulted) and logs it.
std::atomic<bool> g_netFaulted{false};
void NoteSteamFault(const char* call) {
    if (!g_netFaulted.exchange(true)) RM_LOGE("online ping: Steam's %s faulted; no more ping calls this session", call);
}

void* CallGeneric(void* client, int user, int pipe, const char* version) {
    __try {
        return reinterpret_cast<GenericInterfaceFn>(VirtualAt(client, 12))(client, user, pipe, version);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        NoteSteamFault("GetISteamGenericInterface");
        return nullptr;
    }
}
int CallRelayStatus(void* utils, RelayStatus* out) {
    __try {
        return reinterpret_cast<RelayStatusFn>(VirtualAt(utils, kSlotRelayStatus))(utils, out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        NoteSteamFault("GetRelayNetworkStatus");
        return INT_MIN;
    }
}
bool CallInitRelay(void* utils) {   // Valve's inline InitRelayNetworkAccess
    __try {
        reinterpret_cast<CheckPingDataFn>(VirtualAt(utils, kSlotCheckPingData))(utils, kInitRelayMaxAge);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        NoteSteamFault("CheckPingDataUpToDate");
        return false;
    }
}
float CallLocalPing(void* utils, PingLocation* out) {
    __try {
        return reinterpret_cast<LocalPingFn>(VirtualAt(utils, kSlotLocalPing))(utils, out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        NoteSteamFault("GetLocalPingLocation");
        return -2.0f;
    }
}
int CallEstimatePing(void* utils, const PingLocation* remote) {
    __try {
        return reinterpret_cast<EstimatePingFn>(VirtualAt(utils, kSlotEstimateFromHere))(utils, remote);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        NoteSteamFault("EstimatePingTimeFromLocalHost");
        return -3;
    }
}
bool CallPingToText(void* utils, const PingLocation* location, char* text, int size) {
    __try {
        reinterpret_cast<PingToTextFn>(VirtualAt(utils, kSlotPingToText))(utils, location, text, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        NoteSteamFault("ConvertPingLocationToString");
        return false;
    }
}
bool CallPingFromText(void* utils, const char* text, PingLocation* out) {
    __try {
        return reinterpret_cast<PingFromTextFn>(VirtualAt(utils, kSlotPingFromText))(utils, text, out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        NoteSteamFault("ParsePingLocationString");
        return false;
    }
}

std::mutex g_wearMutex;
std::string g_localWear;            // this player's pick (g_wearMutex)
std::array<std::string, 4> g_partyWear;
std::array<LobbySeat, 4> g_partySeats;
std::string g_partyPublished, g_kitsPublished;
constexpr char kPartyKitsKey[] = "RogueMercenariesPartyKits";
constexpr char kPartyBuildKey[] = "RogueMercenariesSeatBuild";
constexpr char kPartyPickKey[] = "RogueMercenariesSeatPick";
constexpr char kPartyReadyKey[] = "RogueMercenariesSeatReady";
constexpr char kLobbyNameKey[] = "RogueMercenariesName";
constexpr std::size_t kNameLimit = 400;  // 128 bytes of a name, each as %XX at most
struct LobbyDisplay {
    std::uint64_t lobby = 0;
    int mine = -1;
    int capacity = 2;
    std::array<LobbySeat, 4> seats{};
};
LobbyDisplay g_display;  // g_wearMutex
int g_readyPublished = -1;  // game thread, slot and ready bit
std::string g_partnerWear;          // the other player's as last read (g_wearMutex)
std::string g_localPerks;           // this player's perk ids (g_wearMutex)
std::string g_partnerPerks;         // the other player's as last read (g_wearMutex)
int g_partnerPing = -1;             // Steam's estimate to the other player in ms (g_wearMutex; -1 not known)
std::string g_perksPublished;
std::string g_localLook;            // this player's look (g_wearMutex)
std::string g_partnerLook;          // the other player's as last read (g_wearMutex)
std::string g_lookPublished = "-";
std::string g_localCrate;           // this player's crate drops and pose (g_wearMutex)
std::string g_partnerCrate;         // the other player's as last read (g_wearMutex)
std::string g_cratePublished = "-";
bool g_memberPingPublished = false;
std::uint64_t g_wearLobby = 0;      // the lobby the pick and place were last published in
std::uint64_t g_wearEntered = 0;    // the lobby a guest published in again once Steam's entry landed (DriveWear)
std::string g_wearPublished;
bool g_pingPublished = false;
std::string g_localRecord;          // this player's record (g_wearMutex; online_lobby_run::RecordValue, "" none)
std::string g_partnerRecord;        // the other player's as last read (g_wearMutex)
std::string g_recordPublished = "-";
std::string g_localBingo;               // this player's Project Bingo word (g_wearMutex; online_bingo::Encode, "" none)
std::string g_partnerBingo;             // the other player's as last read (g_wearMutex)
bool g_partnerBingoRead = false;        // ... read at all from this lobby's partner (g_wearMutex)
std::string g_bingoPublished = "-";
std::string g_bingoHostPublished = "-";
std::string g_localPacks;               // this PC's pack guns' word (g_wearMutex; online_gunwire::EncodePacks, "" none yet)
std::string g_partnerPacks;             // the other player's as last read (g_wearMutex)
bool g_partnerPacksRead = false;        // ... read at all from this lobby's partner (g_wearMutex)
std::string g_packsPublished = "-";
std::string g_localFanMaps, g_localFanBoth;      // this player's fan maps and digest (g_wearMutex; online_fan_maps.h)
std::string g_partnerFanMaps, g_partnerFanBoth;  // the other player's as last read (g_wearMutex)
bool g_partnerFanRead = false;                   // ... read at all from this lobby's partner (g_wearMutex)
std::string g_fanMapsPublished = "-", g_fanBothPublished = "-";
void* g_netUtils = nullptr;
std::atomic<int> g_netState{0};     // 0 not tried, 1 ready, -1 unavailable
std::string g_localPing;            // this machine's place on the relay network (g_wearMutex; empty: not measured yet)
DWORD g_netStartedAt = 0;

// Steam's networking utilities, once (the relay network's measuring starts with them).
void StartRelayNetwork() {
    if (g_netState.load() != 0) return;
    g_netState = -1;
    const auto import = ReadOr<std::uintptr_t>(kSteamMatchmakingImport, 0);
    HMODULE api = nullptr;
    if (!import || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                       reinterpret_cast<LPCWSTR>(import), &api)) {
        RM_LOGW("online ping: RE5's Steam module not found; Browse Hosts shows no ping");
        return;
    }
    const auto getUser = reinterpret_cast<HandleFn>(GetProcAddress(api, "SteamAPI_GetHSteamUser"));
    const auto getPipe = reinterpret_cast<HandleFn>(GetProcAddress(api, "SteamAPI_GetHSteamPipe"));
    const HMODULE steamClient = GetModuleHandleW(L"steamclient.dll");
    const auto create = steamClient ? reinterpret_cast<CreateInterfaceFn>(GetProcAddress(steamClient, "CreateInterface")) : nullptr;
    const int user = getUser ? getUser() : 0, pipe = getPipe ? getPipe() : 0;
    void* client = create ? create("SteamClient017", nullptr) : nullptr;
    if (!client || !user || !pipe) {
        RM_LOGW("online ping: Steam's client is not reachable (user %d, pipe %d, client %s); Browse Hosts shows no ping", user, pipe,
                client ? "found" : create ? "refused" : "no steamclient.dll");
        return;
    }
    const char* version = "SteamNetworkingUtils004";
    void* utils = CallGeneric(client, user, pipe, version);
    if (!utils) utils = CallGeneric(client, user, pipe, version = "SteamNetworkingUtils003");
    if (!utils) {
        RM_LOGW("online ping: Steam's networking utilities are not offered; Browse Hosts shows no ping");
        return;
    }
    // Slot 1 returns the status's first field: both must be an availability, or the slots are not the ones above.
    RelayStatus status{};
    status.avail = INT_MIN;
    const int avail = CallRelayStatus(utils, &status);
    if (!RelayStatusTrusted(g_netFaulted.load(), avail, status.avail)) {
        RM_LOGW("online ping: %s does not answer as expected (relay status %d, field %d); Browse Hosts shows no ping", version, avail,
                status.avail);
        testproof::Prove("relay_measuring", false, std::string(version) + " does not answer as expected");  // online-browse-hosts#1
        return;
    }
    if (!CallInitRelay(utils)) {
        RM_LOGW("online ping: Steam's relay network would not start; Browse Hosts shows no ping");
        testproof::Prove("relay_measuring", false, "Steam's relay network would not start");
        return;
    }
    g_netUtils = utils;
    g_netStartedAt = GetTickCount();
    g_netState = 1;
    RM_LOGI("online ping: Steam's relay network measuring (%s, relay status %d)", version, avail);
    // The test guide's proof for online-browse-hosts#1 (the Online: The Next Level workshop, T6 "desk").
    testproof::Prove("relay_measuring", true, "Steam's relay network measuring (" + std::string(version) + ", relay status " + std::to_string(avail) + ")");
}

// This machine's place on the relay network once Steam has measured it ("" not yet).
std::string LocalPingText() {
    {
        std::lock_guard lock(g_wearMutex);
        if (!g_localPing.empty()) return g_localPing;
    }
    if (g_netState.load() != 1 || g_netFaulted.load()) return {};
    PingLocation location{};
    const float age = CallLocalPing(g_netUtils, &location);
    if (age < 0.0f) return {};
    char text[1024] = {};
    if (!CallPingToText(g_netUtils, &location, text, static_cast<int>(sizeof(text)))) return {};
    text[sizeof(text) - 1] = 0;
    std::string place = ReadSteamText(reinterpret_cast<std::uintptr_t>(text), kPingLimit);
    if (place.find('=') == std::string::npos) return {};
    RM_LOGI("online ping: this machine's place on Steam's relay network known after %.1f s (%zu characters)",
            static_cast<double>(GetTickCount() - g_netStartedAt) / 1000.0, place.size());
    std::lock_guard lock(g_wearMutex);
    g_localPing = place;
    return place;
}

// The estimate from here to a published place (ms; -1 unknown).
int EstimatePing(const std::string& place) {
    if (place.empty() || g_netState.load() != 1 || g_netFaulted.load()) return -1;
    PingLocation remote{};
    if (!CallPingFromText(g_netUtils, place.c_str(), &remote)) return -1;
    const int ms = CallEstimatePing(g_netUtils, &remote);
    return ms >= 0 && ms < 10000 ? ms : -1;
}

// The run's settings the host's lobby says, as one text (what DriveWear compares to publish them again).
std::string RunSettingsText() {
    return std::to_string(autopilot::OnlineHostStage()) + "|" + std::to_string(g_hostRunArenas.load()) + "|" +
           std::to_string(g_hostAscension.load()) + "|" + (g_hostUnranked.load() ? "1" : "0") + "|" + std::to_string(g_hostStartAt.load()) +
           (g_hostStartAtNightmare.load() ? "n" : "");
}

// A saved group's seats are reserved for its own players. Only a fresh trial is listed as open.
bool PublishGroupSeats(SetLobbyDataFn set, std::uintptr_t matchmaking, std::uint64_t lobby) {
    if (!g_trialHost.load()) return true;
    if (!g_hostRejoin.load()) return set(matchmaking, lobby, kLobbyTrialKey, "4");
    const int saved = SavedPartySize();
    return saved <= 2 || set(matchmaking, lobby, kSavedSeatsKey, saved == 3 ? "3" : "4");
}

bool AdvertiseRogueLobby(std::uint64_t lobby) {
    // A rejoin's lobby publishes its run's own build value: other players' searches (the plain tag) never list it, its
    // partner's (SetRejoinSearch) lists nothing else.
    const auto rejoin = g_hostRejoin.load();
    const auto tag = online_rejoin::RejoinTag(DiscoveryTag(), rejoin);
    const auto matchmaking = Matchmaking();
    const auto methods = ReadOr<std::uintptr_t>(matchmaking, 0);
    const auto set = ReadOr<SetLobbyDataFn>(methods + 0x50, nullptr);
    if (!set || !lobby || tag.empty() || !set(matchmaking, lobby, kLobbyKey, tag.c_str())) return false;
    if (!rejoin && !set(matchmaking, lobby, kLobbyListedKey, "1")) RM_LOGW("online lobby: the lobby could not be listed for searches");
    {
        std::lock_guard view(g_viewMutex);
        g_lobbyListed = true;  // FRIENDS ONLY is the lobby's own: each one opens listed
        g_listedPublished = rejoin ? 0 : 1;
        g_hostCountdown = 0;
        g_countdownPublished = 0;
        g_trialClosed = false;
        g_trialClosedPublished = false;
        g_removeWanted = 0;
        g_removedPublished = 0;
        g_runPublished = RunSettingsText();
    }
    if (rejoin)
        RM_LOGI("online rejoin: this lobby goes on with the saved run %llu for the partner's rejoin search only",
                static_cast<unsigned long long>(rejoin));
    {
        // The host's pick and place, for a searching guest's Browse Hosts (DriveWear keeps them current).
        std::string wear, place, perks, look;
        {
            std::lock_guard lock(g_wearMutex);
            wear = g_localWear;
            place = g_localPing;
            perks = g_localPerks;
            look = g_localLook;
        }
        if (!wear.empty()) set(matchmaking, lobby, kLobbyWearKey, wear.c_str());
        if (!place.empty()) set(matchmaking, lobby, kLobbyPingKey, place.c_str());
        if (!perks.empty()) set(matchmaking, lobby, kLobbyPerksKey, perks.c_str());
        if (!look.empty()) set(matchmaking, lobby, kLobbyLookKey, look.c_str());
    }
    const std::string map = std::to_string(autopilot::OnlineHostStage());
    if (!set(matchmaking, lobby, kLobbyMapKey, map.c_str())) RM_LOGW("online lobby: the arena could not be published (%s)", map.c_str());
    const std::string arenas = std::to_string(g_hostRunArenas.load());
    if (!set(matchmaking, lobby, kLobbyArenasKey, arenas.c_str())) RM_LOGW("online lobby: the run length could not be published (%s)", arenas.c_str());
    const std::string ascension = std::to_string(g_hostAscension.load());
    if (!set(matchmaking, lobby, kLobbyAscensionKey, ascension.c_str())) RM_LOGW("online lobby: the Ascension level could not be published (%s)", ascension.c_str());
    {
        const bool unranked = g_hostUnranked.load();
        if (!set(matchmaking, lobby, kLobbyUnrankedKey, unranked ? "1" : "0"))
            RM_LOGW("online unranked: the lobby's RANKING could not be published (%s)", unranked ? "UNRANKED" : "RANKED");
        else if (unranked)
            RM_LOGI("online unranked: the lobby says UNRANKED for the guest (each PC's mods free, neither record sent to the boards)");
    }
    if (const int probe = g_hostBossProbe.load(); probe >= 0) {
        const std::string stage = std::to_string(probe);
        if (set(matchmaking, lobby, kLobbyBossProbeKey, stage.c_str())) RM_LOGI("online lobby: the boss probe %s published for the guest", stage.c_str());
        else RM_LOGW("online lobby: the boss probe could not be published (%s)", stage.c_str());
    }
    g_pendingSeatLobby = PublishGroupSeats(set, matchmaking, lobby) ? 0 : lobby;
    if (g_pendingSeatLobby.load()) RM_LOGW("online trial: Steam could not show the group size, retrying in the lobby");
    if (g_hostTestBuild.load()) {
        if (set(matchmaking, lobby, kLobbyTestBuildKey, "1")) RM_LOGI("test build: the lobby says bosses and champion fights (TEST BUILD ON) for the guest");
        else RM_LOGW("test build: the lobby's TEST BUILD could not be published");
    }
    if (const int startAt = g_hostStartAt.load(); startAt > 1) {
        const std::string arena = std::to_string(startAt);
        if (set(matchmaking, lobby, kLobbyStartAtKey, arena.c_str()))
            RM_LOGI("start at: the lobby says the run opens at arena %d for the guest", startAt);
        else RM_LOGW("start at: the lobby's START AT could not be published (%d)", startAt);
        if (g_hostStartAtNightmare.load()) {
            if (set(matchmaking, lobby, kLobbyStartAtNightmareKey, "1")) RM_LOGI("start at: ... as its boss's Nightmare");
            else RM_LOGW("start at: the lobby's START AT Nightmare could not be published");
        }
    }
    if (const std::uint32_t day = g_hostDaily.load()) {
        const std::string value = std::to_string(day);
        if (set(matchmaking, lobby, kLobbyDailyKey, value.c_str()))
            RM_LOGI("online daily: the lobby says DAILY FOR TWO of %s for the guest", online_daily::DateOf(day).c_str());
        else RM_LOGW("online daily: the lobby's DAILY FOR TWO could not be published (%s)", value.c_str());
    }
    if (const auto run = g_hostContinue.load()) {
        const std::string id = std::to_string(run);
        const std::string arena = std::to_string(g_hostContinueArena.load());
        const bool fight = g_hostContinueFight.load();
        if (!set(matchmaking, lobby, kLobbyContinueKey, id.c_str()) || !set(matchmaking, lobby, kLobbyContinueArenaKey, arena.c_str()) ||
            !set(matchmaking, lobby, kLobbyContinueFightKey, fight ? "1" : "0"))
            RM_LOGW("online lobby: the saved run could not be published (%s, arena %s)", id.c_str(), arena.c_str());
        else RM_LOGI("online lobby: goes on with the saved run %s at arena %s%s", id.c_str(), arena.c_str(),
                     fight ? ", from the fight kept in it (each player's health and bag of then)" : "");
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

constexpr const char* kInviteValueKeys[] = {kLobbyMapKey, kLobbyArenasKey, kLobbyContinueKey, kLobbyContinueArenaKey, kLobbyContinueFightKey, kLobbyBossProbeKey,
                                            kLobbyAscensionKey, kLobbyTestBuildKey, kLobbyStartAtKey, kLobbyStartAtNightmareKey, kLobbyDailyKey,
                                            kLobbyUnrankedKey, kLobbyBingoHostKey, kLobbyTrialKey, kSavedSeatsKey, kTrialClosedKey};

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
    if (auto wear = ReadLobbyText(lobby, kLobbyWearKey, kWearLimit); !wear.empty()) values[kLobbyWearKey] = std::move(wear);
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

// An invite heard outside the invite screen (better join), kept for the game tick's box. Steam's thread of callbacks or the
// game's own: only the list is touched here.
void NoteHeard(std::uint64_t lobby, std::uint64_t from, bool accepted, const char* by) {
    if (!onlineinvite::LobbyId(lobby)) {
        RM_LOGW("online invite: %s named no lobby (%llu): nothing to join", by, static_cast<unsigned long long>(lobby));
        return;
    }
    // The lobby this game is joining or in (the overlay's Accept after A FRIEND'S INVITE took the first invite, or the
    // host's INVITE pressed again): not a new invite (the second read, 2026-12-24).
    if (lobby == g_invitedLobby.load() || lobby == g_joinedLobby.load() || lobby == CurrentLobby()) {
        RM_LOGI("online invite: %s: lobby %llu is the one this game is in or joining: not a new invite", by,
                static_cast<unsigned long long>(lobby));
        return;
    }
    {
        std::lock_guard lock(g_heardMutex);
        if (g_heard.size() >= 16) g_heard.erase(g_heard.begin());
        g_heard.push_back(HeardInvite{lobby, from, accepted});
    }
    RM_LOGI("online invite: %s: %s for lobby %llu (%s)", by, accepted ? "accepted in Steam (an invite or JOIN GAME)" : "a friend's invite",
            static_cast<unsigned long long>(lobby), from ? "the friend named" : "no friend named");
}

void __fastcall InviteAcceptedDetour(std::uintptr_t listener, void*, const void* event) {
    const bool ours = listener == ReadOr<std::uintptr_t>(kInviteListener, 0);
    const bool managed = g_waitForInvite.load() && ours;
    const auto heard = reinterpret_cast<std::uintptr_t>(event);
    if (!managed && ours && RogueInvitesAvailable() && ReadOr<std::uint64_t>(heard, 0) != g_stockLobby.load()) {
        // Better join: an accept outside the invite screen. RE5's own prompt would take the player into its stock join (no Rogue
        // lobby, no run): the mod's box answers it (this mod's own callback hears it as well; the box keeps one).
        NoteHeard(ReadOr<std::uint64_t>(heard, 0), ReadOr<std::uint64_t>(heard + 8, 0), true, "RE5's invite listener");
        return;
    }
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
    // A member's own data changed in the lobby this flow is in (LobbyDataUpdate_t's member at +8 is not the lobby): only this
    // mod writes member data (the picks and the names, DriveWear and DriveNames), and RE5's invitation listener leaves a
    // lobby it sees updated (below), so those updates stop here, for a host's lobby and a Quick Join guest's too.
    const auto member = ReadOr<std::uint64_t>(address + 8, 0);
    if (lobby && member && member != lobby && lobby == g_joinedLobby.load() && listener == ReadOr<std::uintptr_t>(kInviteListener, 0))
        return;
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

// Steam's last answer to a lobby entry and when (o-why: a join that fails says why; LastEnterResponse).
std::atomic<int> g_lastEnterResponse{-1};
std::atomic<ULONGLONG> g_lastEnterAt{0};

void __fastcall LobbyEnterDetour(std::uintptr_t transport, void*, const void* event, bool ioFailure) {
    const auto expected = g_invitedLobby.load();
    const auto address = reinterpret_cast<std::uintptr_t>(event);
    const auto entered = ReadOr<std::uint64_t>(address, 0);
    const int response = ReadOr<int>(address + 0x10, -1);  // LobbyEnter_t's m_EChatRoomEnterResponse, 1 a success
    g_lastEnterResponse = ioFailure ? -1 : response;
    g_lastEnterAt = GetTickCount64();
    if (response != 1 || ioFailure)
        RM_LOGI("online lobby: Steam refused the lobby entry (response %d, io_failure %d)", response, static_cast<int>(ioFailure));
    if (g_inviteQueued.load() && expected && entered == expected) {
        RM_LOGI("online invite: Steam lobby entry response=%d io_failure=%d", response, static_cast<int>(ioFailure));
    }
    // A Rogue guest's lobby, whichever way it came (an invitation, Quick Join, Browse Hosts): the picks cross through it.
    if (entered && response == 1 && !ioFailure && autopilot::OnlineEntryRole() == 1 && g_joinedLobby.exchange(entered) != entered) {
        RM_LOGI("online lobby: this guest is in the host's Steam lobby (the players' picks cross through it)");
        // The first lobby frame can precede the next half-second member poll.
        const int capacity = lobby_roster::Capacity(ReadLobbyDigits(entered, kLobbyTrialKey), ReadLobbyDigits(entered, kSavedSeatsKey));
        std::lock_guard lock(g_wearMutex);
        if (g_display.lobby != entered) g_display = {entered, -1, capacity, {}};
        else if (capacity > 2) g_display.capacity = capacity;
    }
    g_originalLobbyEnter(transport, event, ioFailure);
}

void __fastcall InvitePromptDetour(std::uintptr_t prompt, void*) {
    if (g_waitForInvite.load() || g_inviteQueued.load()) return;
    // Better join: the mod's box answers every invite while Rogue's invites are available; RE5's own prompt (its stock join, no
    // Rogue lobby) runs only for a lobby handed back to it (HandInviteToRe5: not a Rogue lobby).
    if (RogueInvitesAvailable()) {
        const auto listener = ReadOr<std::uintptr_t>(kInviteListener, 0);
        const auto stock = g_stockLobby.load();
        if (!stock || !listener || ReadOr<std::uint64_t>(listener + 0x10, 0) != stock) {
            if (!g_stockPromptOffSaid.exchange(true)) RM_LOGI("online invite: RE5's own invite prompt is off (the mod's invite box answers invites)");
            return;
        }
    }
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
    // V1 "hide": RE5 writes the lobby's seats in this very call; a Rogue lobby's go where only Rogue searches look. Without
    // the takeover they stay RE5's and are copied where Rogue searches look (MirrorSeats).
    if (lobby && HookSeats()) {
        if (g_hiddenLobby.exchange(lobby) != lobby)
            RM_LOGI("online lobby: lobby %llu's seats are hidden from RE5's own search", static_cast<unsigned long long>(lobby));
    } else if (lobby && g_mirroredLobby.exchange(lobby) != lobby) {
        RM_LOGW("online lobby: lobby %llu stays in RE5's own search (its seats copied for Rogue searches)",
                static_cast<unsigned long long>(lobby));
    }
    const int result = g_originalCreate(manager, request);
    if (rogueCreated && result == 1) {
        if (AdvertiseRogueLobby(lobby)) {
            if (g_privateHostIntent.load()) g_privateLobby = lobby;
            g_joinedLobby = lobby;  // the picks cross through it (DriveWear)
            RM_LOGI("online lobby: published Rogue build and gameplay match filter");
        } else {
            RM_LOGW("online lobby: Steam could not advertise the Rogue lobby");
            onlinetry::Note("Steam could not list the lobby");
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
            else {
                RM_LOGW("online lobby: compatibility filter unavailable, public selection disabled");
                onlinetry::Note("the search's version filter unavailable");
            }
        }
        std::lock_guard lock(g_statusMutex);
        g_status.searchComplete = false;
        g_status.candidates.clear();
    }
    Observe(Operation::Search, manager, request, true);
    const auto previous = std::exchange(t_worldwideSearch, state == 0 && g_searchFiltered.load());
    // V1 "hide": a Rogue search asks for the seats where Rogue lobbies keep them (lobby_seats.h SearchFilters).
    const SeatSearch seats = state == 0 && g_searchFiltered.load() ? BeginRogueSeatSearch(manager) : SeatSearch{};
    if (state == 0 && g_searchFiltered.load() && !seats.changed) {
        RM_LOGW("online lobby: the search's seat floor could not be moved; Rogue hosts of this version may not be listed");
        onlinetry::Note("the search's seat floor unavailable");
    }
    const int result = g_originalSearch(manager, request);
    EndRogueSeatSearch(manager, seats);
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
    const bool hosting = autopilot::OnlineEntryRole() == 0;
    g_trialHost = false;
    if (hosting && (g_hostTestBuild.load() || SavedPartySize() > 2)) {
        const auto root = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
        const auto work = root ? ReadOr<std::uintptr_t>(root + re5::off::kGameWork, 0) : 0;
        const bool duo = work && ReadOr<int>(work + re5::off::kGameWorkMercMode, -1) == 1;
        const int slots = autopilot::entry::HostCapacity(totalSlots, true, g_hostDaily.load() != 0, g_hostRejoin.load() != 0,
                                                          duo && engine::PartySupported(), SavedPartySize());
        if (slots > 2 && totalSlots < slots) {
            const auto extra = work + re5::off::kGameWorkSeatKind + 8;
            const int kind = g_privateHostIntent.load() ? 2 : 1;
            const int old = ReadOr<int>(extra, -1);
            if (old >= 0 && old <= 3 && SafeStore<int>(extra, kind)) {
                if (SafeStore<int>(extra + 4, slots == 4 ? kind : 0)) {
                    totalSlots = slots;
                    g_trialHost = true;
                } else SafeStore<int>(extra, old);
            }
        }
        RM_LOGI("online trial: host requested %d slots (%s)", totalSlots, g_trialHost.load() ? "group test" : "native pair");
    }
    if (hosting && g_privateHostIntent.load()) {
        privateSlots = totalSlots;
        // The game's own seats go private too (game work +0x630 + 4 * seat: 1 public, 2 private; the host slots screen
        // writes them and 0x00A19D70 counts them into this call). A joiner gets only a free seat of its own kind
        // (0x00C42EE0 from the host's reply 0x00787840): an invited guest is private, so with the seats left public the
        // host answered -2 and the guest's join showed dialog 14 (2026-11-29, after Steam had let the Deck in).
        const auto gw = ReadOr<std::uintptr_t>(ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0) + re5::off::kGameWork, 0);
        int changed = 0;
        for (std::size_t seat = 0; gw && seat < (g_trialHost.load() ? 4u : 2u); ++seat) {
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
    // RE5's search reads its seat floor from its conditions (V1 "hide": a Rogue search lowers it for its own call).
    g_seatFloor = g_discoveryLayout.load() &&
        BytesMatch(0x0040EC5C, "F6 83 30 32 01 00 08 74 08 8B BB 34 32 01 00 EB 05 BF 01 00 00 00 FF D6 8B 10 6A 02 57 8B C8 8B 42 18 "
                               "68 68 34 0A 01 FF D0");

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
        MH_STATUS status = CreateHookWaiting(reinterpret_cast<void*>(hook.address), hook.detour, hook.original);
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
        if (CreateHookWaiting(target, detour, original) != MH_OK) return false;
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
    g_replayLobby = 0;  // a kept invite's JOIN is queued after this (QueueInviteReplay)
    g_replayFrom = 0;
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
    bool closed = false;
    {
        std::lock_guard lock(g_inviteMetadataMutex);
        if (g_metadataLobby == lobby) {
            advertised = g_inviteTag;
            const auto it = g_inviteValues.find(kTrialClosedKey);
            closed = it != g_inviteValues.end() && it->second == "1";
        }
    }
    auto status = InviteStatus::Loading;
    if (nativeReady && !expected.empty() && !advertised.empty()) {
        // A Steam invite can predate the countdown or bypass the Rogue invite card.
        // Prefer live data after a cancellation. RE5 may already have released it.
        if (const auto value = ReadLobbyDigits(lobby, kTrialClosedKey); !value.empty()) closed = value == "1";
        status = advertised != expected ? InviteStatus::Incompatible : closed ? InviteStatus::Unavailable : InviteStatus::Ready;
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
        else if (status == InviteStatus::Unavailable && closed)
            RM_LOGI("online invite: this trial is starting, extra seats closed");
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
    const auto lobby = CurrentLobby();  // RE5's record of it, else the one this guest entered (g_joinedLobby)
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
    // Never a fan map's key (2026-12-28): it is the host's own number, another map's or none on this PC.
    return stage && online_maps::Supported(static_cast<int>(*stage)) && !online_maps::IsFan(static_cast<int>(*stage))
               ? std::optional<int>(static_cast<int>(*stage)) : std::nullopt;
}

void SetHostRunArenas(int arenas) { g_hostRunArenas = std::clamp(arenas, 0, 99); }
int HostRunArenas() { return g_hostRunArenas.load(); }

std::optional<int> HostLobbyRunArenas() {
    const auto arenas = Digits(HostLobbyValue(kLobbyArenasKey), 2);  // one or two digits
    return arenas ? std::optional<int>(static_cast<int>(*arenas)) : std::nullopt;
}

void SetHostRunAscension(int level) { g_hostAscension = std::clamp(level, 0, 99); }
int HostRunAscension() { return g_hostAscension.load(); }

int HostLobbyAscension() {
    const auto level = Digits(HostLobbyValue(kLobbyAscensionKey), 2);  // a host before 0.3.7 publishes none: level 0
    return level ? static_cast<int>(*level) : 0;
}

void SetHostRunUnranked(bool unranked) { g_hostUnranked = unranked; }
bool HostRunUnranked() { return g_hostUnranked.load(); }

bool HostLobbyUnranked() {
    const auto unranked = Digits(HostLobbyValue(kLobbyUnrankedKey), 1);  // a host before UNRANKED publishes none: ranked
    return unranked && *unranked == 1;
}

int SavedPartySize() {
    if (g_hostRejoin.load() && g_againPlayers.load() > 2) return g_againPlayers.load();
    return g_hostRejoin.load() && g_hostRejoin.load() == g_hostContinue.load() ? g_savedPlayers.load() : 2;
}

void SetHostContinue(std::uint64_t run, int arena, bool fight, int players) {
    g_savedPlayers = run && players >= 2 && players <= 4 ? players : 2;
    g_hostContinue = run;
    g_hostContinueArena = run ? std::clamp(arena, 0, 999) : 0;
    g_hostContinueFight = run && fight;
}

std::optional<std::uint64_t> HostLobbyContinue() {
    const auto run = Digits(HostLobbyValue(kLobbyContinueKey), 20);
    return run && *run ? run : std::nullopt;
}

std::optional<int> HostLobbyContinueArena() {
    const auto arena = Digits(HostLobbyValue(kLobbyContinueArenaKey), 3);
    return arena && *arena ? std::optional<int>(static_cast<int>(*arena)) : std::nullopt;
}

bool HostLobbyContinueFight() {
    const auto fight = Digits(HostLobbyValue(kLobbyContinueFightKey), 1);
    return fight && *fight == 1;
}

void SetHostRejoin(std::uint64_t run, int againPlayers) {
    g_againPlayers = run && online_rejoin::IsAgainId(run) ? std::clamp(againPlayers, 2, 4) : 2;
    g_hostRejoin = run;
}
std::uint64_t HostRejoin() { return g_hostRejoin.load(); }
void SetRejoinSearch(std::uint64_t run) { g_rejoinSearch = run; }
std::uint64_t RejoinSearch() { return g_rejoinSearch.load(); }

void SetHostBossProbe(int stage) { g_hostBossProbe = stage >= 0 && stage <= 9999 ? stage : -1; }

std::optional<int> HostLobbyBossProbe() {
    const auto stage = Digits(HostLobbyValue(kLobbyBossProbeKey), 4);
    return stage ? std::optional<int>(static_cast<int>(*stage)) : std::nullopt;
}

// The lobby's other member: the host's guest, or the guest itself (a lobby holds two); 0 none.
std::uint64_t OtherMember(std::uintptr_t matchmaking, std::uint64_t lobby, std::uint64_t owner) {
    const auto methods = ReadOr<std::uintptr_t>(matchmaking, 0);
    const auto memberCount = methods ? ReadOr<GetMemberCountFn>(methods + 0x44, nullptr) : nullptr;
    const auto memberAt = methods ? ReadOr<GetMemberByIndexFn>(methods + 0x48, nullptr) : nullptr;
    if (!memberCount || !memberAt || !owner) return 0;
    const int members = std::clamp(memberCount(matchmaking, lobby), 0, 8);
    for (int i = 0; i < members; ++i) {
        std::uint64_t member = 0;
        memberAt(matchmaking, &member, lobby, i);
        if (member && member != owner) return member;
    }
    return 0;
}

// The Online view's lobby values (2026-12-24), from DriveWear: the host publishes the run's settings again as they change, its
// FRIENDS ONLY, its countdown and a removal; each player its record (member data); the guest reads its own removal; both read
// the other's record.
void DriveOnlineView(std::uintptr_t matchmaking, std::uint64_t lobby, int role, std::uint64_t owner) {
    const auto methods = ReadOr<std::uintptr_t>(matchmaking, 0);
    const auto setLobby = methods ? ReadOr<SetLobbyDataFn>(methods + 0x50, nullptr) : nullptr;
    const auto setMember = methods ? ReadOr<SetMemberDataFn>(methods + 0x64, nullptr) : nullptr;
    const auto getMember = methods ? ReadOr<GetMemberDataFn>(methods + 0x60, nullptr) : nullptr;
    if (!setLobby || !setMember || !getMember || role < 0) return;
    const std::uint64_t other = OtherMember(matchmaking, lobby, owner);
    g_partnerMember = other;
    g_lobbyOwner = owner;
    if (const std::uint64_t person = role == 0 ? other : owner) g_partnerPerson = person;  // kept once they leave (the last partner)
    if (role == 0 && lobby == g_joinedLobby.load()) {
        if (g_pendingSeatLobby.load() == lobby && PublishGroupSeats(setLobby, matchmaking, lobby)) g_pendingSeatLobby = 0;
        std::lock_guard view(g_viewMutex);
        // The run's settings, once each change (the lobby's strip; the guest's lobby reads them live).
        if (const std::string run = RunSettingsText(); run != g_runPublished) {
            const std::string map = std::to_string(autopilot::OnlineHostStage()), arenas = std::to_string(g_hostRunArenas.load()),
                              ascension = std::to_string(g_hostAscension.load()), startAt = std::to_string(g_hostStartAt.load());
            const bool ok = setLobby(matchmaking, lobby, kLobbyMapKey, map.c_str()) && setLobby(matchmaking, lobby, kLobbyArenasKey, arenas.c_str()) &&
                            setLobby(matchmaking, lobby, kLobbyAscensionKey, ascension.c_str()) &&
                            setLobby(matchmaking, lobby, kLobbyUnrankedKey, g_hostUnranked.load() ? "1" : "0") &&
                            setLobby(matchmaking, lobby, kLobbyStartAtKey, startAt.c_str()) &&
                            setLobby(matchmaking, lobby, kLobbyStartAtNightmareKey, g_hostStartAtNightmare.load() ? "1" : "0");
            if (ok) {
                RM_LOGI("online view: the run's settings published again for the guest: arena %s, %s arenas, Ascension %s, %s, start at %s",
                        map.c_str(), arenas.c_str(), ascension.c_str(), g_hostUnranked.load() ? "UNRANKED" : "RANKED", startAt.c_str());
                g_runPublished = run;
            }
        }
        // Suspend discovery during a trial start without changing the host's public/friends preference.
        const bool closed = g_trialClosed.load();
        if (closed != g_trialClosedPublished && setLobby(matchmaking, lobby, kTrialClosedKey, closed ? "1" : "0"))
            g_trialClosedPublished = closed;
        if (const int listed = g_lobbyListed.load() && !closed ? 1 : 0; g_hostRejoin.load() == 0 && g_listedPublished >= 0 && listed != g_listedPublished) {
            if (setLobby(matchmaking, lobby, kLobbyListedKey, listed ? "1" : "0")) {
                g_listedPublished = listed;
                RM_LOGI("online view: the lobby is %s", closed ? "starting: extra seats closed" :
                        listed ? "PUBLIC again: listed for Quick Join and Browse Hosts" : "FRIENDS ONLY: out of every search, invites still come in");
            }
        }
        if (const int left = g_hostCountdown.load(); left != g_countdownPublished) {
            const std::string value = std::to_string(std::clamp(left, 0, 9));
            if (setLobby(matchmaking, lobby, kLobbyCountdownKey, value.c_str())) g_countdownPublished = left;
        }
        if (const std::uint64_t removed = g_removeWanted.load(); removed && removed != g_removedPublished) {
            const std::string value = std::to_string(removed);
            if (setLobby(matchmaking, lobby, kLobbyRemovedKey, value.c_str())) {
                g_removedPublished = removed;
                RM_LOGI("online view: the host removed its partner (the lobby names them; their game leaves)");
            }
        }
    }
    if (role == 1 && other) {
        const std::string removed = ReadLobbyDigits(lobby, kLobbyRemovedKey);
        if (!removed.empty() && removed == std::to_string(other) && !g_removedMe.exchange(true))
            RM_LOGI("online view: the host removed this player from its lobby");
    }
    // Each player's record, once each change; the other's as last read.
    std::string local;
    {
        std::lock_guard lock(g_wearMutex);
        local = g_localRecord;
    }
    if (!local.empty() && local != g_recordPublished) {
        setMember(matchmaking, lobby, kLobbyRecordKey, local.c_str());
        g_recordPublished = local;
        RM_LOGI("online view: this player's record published (%s)", local.c_str());
    }
    const std::uint64_t them = role == 1 ? owner : other;
    if (!them) {
        std::lock_guard lock(g_wearMutex);
        g_partnerRecord.clear();  // the partner left: a new one's card never shows the last one's record
    } else {
        const std::string theirs = ReadSteamText(reinterpret_cast<std::uintptr_t>(getMember(matchmaking, lobby, them, kLobbyRecordKey)), kRecordLimit);
        std::lock_guard lock(g_wearMutex);
        if (theirs != g_partnerRecord) {
            g_partnerRecord = theirs;
            RM_LOGI("online view: the partner's record %s", theirs.empty() ? "not published" : theirs.c_str());
        }
    }
    // Each player's Project Bingo word (desk project-bingo-online), once each change ("" too: it stopped running); the host's
    // also as its lobby's digits (BROWSE HOSTS' BINGO V3); the other's as last read.
    std::string bingo;
    {
        std::lock_guard lock(g_wearMutex);
        bingo = g_localBingo;
    }
    if (bingo != g_bingoPublished) {
        setMember(matchmaking, lobby, kLobbyBingoKey, bingo.c_str());
        g_bingoPublished = bingo;
        RM_LOGI("online bingo: this player's Project Bingo published (%s)", bingo.empty() ? "none" : bingo.c_str());
    }
    if (role == 0 && lobby == g_joinedLobby.load()) {
        const std::string digits = online_bingo::LobbyDigits(online_bingo::Decode(bingo).value_or(online_bingo::Status{}));
        if (digits != g_bingoHostPublished && setLobby(matchmaking, lobby, kLobbyBingoHostKey, digits.c_str())) g_bingoHostPublished = digits;
    }
    if (!them) {
        std::lock_guard lock(g_wearMutex);
        g_partnerBingo.clear();
        g_partnerBingoRead = false;
    } else {
        const std::string theirs = ReadSteamText(reinterpret_cast<std::uintptr_t>(getMember(matchmaking, lobby, them, kLobbyBingoKey)), kBingoLimit);
        std::lock_guard lock(g_wearMutex);
        if (theirs != g_partnerBingo || !g_partnerBingoRead) {
            RM_LOGI("online bingo: the partner's Project Bingo %s", theirs.empty() ? "none (not running, or an older build)" : theirs.c_str());
            g_partnerBingo = theirs;
            g_partnerBingoRead = true;
        }
    }
    // The pack guns each PC can show (desk next-things-for-online, G, 2026-12-28), once each change; the other's as last read.
    std::string packs;
    {
        std::lock_guard lock(g_wearMutex);
        packs = g_localPacks;
    }
    if (!packs.empty() && packs != g_packsPublished) {
        setMember(matchmaking, lobby, kLobbyPacksKey, packs.c_str());
        g_packsPublished = packs;
        RM_LOGI("online packs: this PC's pack guns published (%s)", packs.c_str());
    }
    if (!them) {
        std::lock_guard lock(g_wearMutex);
        g_partnerPacks.clear();
        g_partnerPacksRead = false;
    } else {
        const std::string theirs = ReadSteamText(reinterpret_cast<std::uintptr_t>(getMember(matchmaking, lobby, them, kLobbyPacksKey)), kPacksLimit);
        std::lock_guard lock(g_wearMutex);
        if (theirs != g_partnerPacks || !g_partnerPacksRead) {
            RM_LOGI("online packs: the partner's pack guns %s", theirs.empty() ? "not published (an older build, or not yet)" : theirs.c_str());
            g_partnerPacks = theirs;
            g_partnerPacksRead = true;
        }
    }
    // Each player's fan maps and the digest of the ones both have (2026-12-28), once each change; the other's as last read.
    std::string fanMaps, fanBoth;
    {
        std::lock_guard lock(g_wearMutex);
        fanMaps = g_localFanMaps;
        fanBoth = g_localFanBoth;
    }
    if (fanMaps != g_fanMapsPublished) {
        setMember(matchmaking, lobby, kLobbyFanMapsKey, fanMaps.c_str());
        g_fanMapsPublished = fanMaps;
        const auto list = online_fans::Decode(fanMaps);
        RM_LOGI("online fan maps: this player's fan maps published (%zu)", list ? list->size() : 0);
    }
    if (fanBoth != g_fanBothPublished) {
        setMember(matchmaking, lobby, kLobbyFanBothKey, fanBoth.c_str());
        g_fanBothPublished = fanBoth;
        RM_LOGI("online fan maps: this player's digest of the fan maps both have published (%s)", fanBoth.empty() ? "none" : fanBoth.c_str());
    }
    if (!them) {
        std::lock_guard lock(g_wearMutex);
        g_partnerFanMaps.clear();
        g_partnerFanBoth.clear();
        g_partnerFanRead = false;
    } else {
        const std::string theirs =
            ReadSteamText(reinterpret_cast<std::uintptr_t>(getMember(matchmaking, lobby, them, kLobbyFanMapsKey)), online_fans::kWordLimit);
        const std::string both =
            ReadSteamText(reinterpret_cast<std::uintptr_t>(getMember(matchmaking, lobby, them, kLobbyFanBothKey)), online_fans::kDigestLength);
        std::lock_guard lock(g_wearMutex);
        if (theirs != g_partnerFanMaps || !g_partnerFanRead) {
            const auto list = online_fans::Decode(theirs);
            RM_LOGI("online fan maps: the partner's fan maps read (%s)",
                    !list ? "not readable" : list->empty() ? "none, or an older build" : (std::to_string(list->size()) + " map(s)").c_str());
        }
        if (both != g_partnerFanBoth || !g_partnerFanRead)
            RM_LOGI("online fan maps: the partner's digest of the fan maps both have: %s", both.empty() ? "none" : both.c_str());
        g_partnerFanMaps = theirs;
        g_partnerFanBoth = both;
        g_partnerFanRead = true;
    }
}

void DriveWear(const std::string& localWear, const std::string& localPerks, bool active) {
    const bool online = active && g_discoveryLayout.load();
    const auto lobby = online ? CurrentLobby() : 0;
    const bool inLobby = lobby && autopilot::RogueLobbyActive();
    const int mine = inLobby ? autopilot::LobbyLocalSlot() : -1;
    int capacity = 2;
    {
        std::lock_guard lock(g_wearMutex);
        g_localWear = localWear;
        g_localPerks = localPerks.size() <= kPerksLimit ? localPerks : std::string();
        if (lobby && g_display.lobby == lobby) capacity = g_display.capacity;
        if (!inLobby || g_display.lobby != lobby || g_display.mine != mine) {
            g_display = {lobby, mine, capacity, {}};
            g_readyPublished = -1;
        }
    }
    if (!active) {  // the online menus are left, and that flow's lobby with them
        g_joinedLobby = 0;
        g_wearEntered = 0;
    }
    if (!online) return;
    StartRelayNetwork();
    const std::string place = LocalPingText();
    const int role = autopilot::OnlineEntryRole();
    const auto matchmaking = lobby ? Matchmaking() : 0;
    const auto methods = matchmaking ? ReadOr<std::uintptr_t>(matchmaking, 0) : 0;
    if (!methods) return;
    const auto setLobby = ReadOr<SetLobbyDataFn>(methods + 0x50, nullptr);
    const auto setMember = ReadOr<SetMemberDataFn>(methods + 0x64, nullptr);
    const auto getMember = ReadOr<GetMemberDataFn>(methods + 0x60, nullptr);
    const auto memberCount = ReadOr<GetMemberCountFn>(methods + 0x44, nullptr);
    const auto memberAt = ReadOr<GetMemberByIndexFn>(methods + 0x48, nullptr);
    const auto ownerOf = ReadOr<GetLobbyOwnerFn>(methods + 0x8C, nullptr);
    if (!setLobby || !setMember || !getMember || !memberCount || !memberAt || !ownerOf) return;

    // This player's pick (and a host's place) in this lobby, once each change.
    if (lobby != g_wearLobby) {  // another session: its partner is another player too
        g_wearLobby = lobby;
        g_wearPublished.clear();
        g_partyPublished.clear();
        g_pingPublished = false;
        g_perksPublished = "-";
        g_lookPublished = "-";
        g_cratePublished = "-";
        g_memberPingPublished = false;
        std::lock_guard lock(g_wearMutex);
        g_partnerWear.clear();
        g_partyWear = {};
        g_partySeats = {};
        g_kitsPublished.clear();
        g_partnerLook.clear();
        g_partnerCrate.clear();
        g_partnerPerks.clear();
        g_partnerPing = -1;
        g_partnerRecord.clear();
        g_recordPublished = "-";
        g_partnerBingo.clear();
        g_partnerBingoRead = false;
        g_bingoPublished = "-";
        g_bingoHostPublished = "-";
        g_partnerPacks.clear();
        g_partnerPacksRead = false;
        g_packsPublished = "-";
        g_partnerFanMaps.clear();
        g_partnerFanBoth.clear();
        g_partnerFanRead = false;
        g_fanMapsPublished = "-";
        g_fanBothPublished = "-";
        g_removedMe = false;
        g_partnerMember = 0;
        g_partnerPerson = 0;
        g_lobbyOwner = 0;
    }
    // A guest's member data set before Steam answers its lobby entry is dropped (2026-12-11 10:07:15.534, the Deck: its perks,
    // look, place and pick went 34 ms before "this guest is in the host's Steam lobby"; the PC never read its ping, and its
    // pick only once the guest changed it): once the entry lands, all of it goes again.
    if (role == 1 && lobby == g_joinedLobby.load() && g_wearEntered != lobby) {
        g_wearEntered = lobby;
        g_wearPublished.clear();
        g_partyPublished.clear();
        g_readyPublished = -1;
        g_perksPublished = "-";
        g_lookPublished = "-";
        g_cratePublished = "-";
        g_recordPublished = "-";
        g_bingoPublished = "-";
        g_packsPublished = "-";
        g_fanMapsPublished = "-";
        g_fanBothPublished = "-";
        g_memberPingPublished = false;
        RM_LOGI("online lobby: this guest's pick, perks, look and place go again (Steam's lobby entry landed)");
    }
    std::uint64_t owner = 0;
    ownerOf(matchmaking, &owner, lobby);
    // Publish the slot with the pick. The order Steam enumerates members can differ
    // on every PC and must never select the wrong character's motion list.
    if (inLobby) {
        // Capacity is fixed for this Steam lobby. A guest may see the marker
        // late, including through the invite snapshot, so wait for a positive read.
        if (role == 0) capacity = TrialHost() ? (SavedPartySize() == 3 ? 3 : 4) : 2;
        if (role == 1 && capacity == 2)
            capacity = lobby_roster::Capacity(HostLobbyValue(kLobbyTrialKey), HostLobbyValue(kSavedSeatsKey));
        const bool group = autopilot::LobbyGroup();
        const bool display = group || capacity > 2;
        lobby_roster::Sample sample;
        if (mine >= 0 && mine < 4) {
            const auto value = std::to_string(mine) + localWear;
            if (value != g_partyPublished) {
                setMember(matchmaking, lobby, kPartyPickKey, value.c_str());
                setMember(matchmaking, lobby, kPartyBuildKey, DiscoveryTag().c_str());
                g_partyPublished = value;
            }
            if (display) {
                const bool ready = autopilot::RogueLobbyReady();
                const int code = mine * 2 + (ready ? 1 : 0);
                if (code != g_readyPublished) {
                    const char text[] = {static_cast<char>('0' + mine), ready ? '1' : '0', 0};
                    setMember(matchmaking, lobby, kPartyReadyKey, text);
                    g_readyPublished = code;
                }
                sample.seats[mine] = {{}, localWear, -1, ready, true};
                std::array<std::string, 4> picks{};
                unsigned seen = 1u << mine;
                const int count = std::clamp(memberCount(matchmaking, lobby), 0, 4);
                for (int i = 0; i < count; ++i) {
                    std::uint64_t member = 0;
                    memberAt(matchmaking, &member, lobby, i);
                    if (!member) continue;
                    const auto pick = ReadSteamText(reinterpret_cast<std::uintptr_t>(getMember(matchmaking, lobby, member, kPartyPickKey)), kWearLimit + 1);
                    if (pick.empty() || pick[0] < '0' || pick[0] > '3') continue;
                    const int slot = pick[0] - '0';
                    if (group) {
                        picks[slot] = (seen & (1u << slot)) ? std::string() : pick.substr(1);
                        seen |= 1u << slot;
                    }
                    // Read every field from this member. A pair's cached partner can
                    // be a different person and must never fill a missing seat.
                    if (!owner) continue;
                    auto* seat = sample.Claim(slot, member == owner, mine, capacity > 2 ? capacity : 4);
                    if (!seat) continue;
                    const auto field = [&](const char* key, std::size_t limit) {
                        return ReadSteamText(reinterpret_cast<std::uintptr_t>(getMember(matchmaking, lobby, member, key)), limit);
                    };
                    seat->wear = pick.substr(1);
                    seat->member = member;
                    seat->look = field(kLobbyLookKey, kLookLimit);
                    seat->crate = field(kLobbyCrateKey, kCrateLimit);
                    seat->perks = field(kLobbyPerksKey, kPerksLimit);
                    seat->bingo = field(kLobbyBingoKey, kBingoLimit);
                    seat->build = field(kPartyBuildKey, 256);
                    seat->name = field(kLobbyNameKey, kNameLimit);
                    seat->ready = lobby_roster::Ready(field(kPartyReadyKey, 2), slot);
                    seat->ping = EstimatePing(member == owner ? ReadLobbyText(lobby, kLobbyPingKey, kPingLimit) : field(kLobbyPingKey, kPingLimit));
                }
                picks[mine] = localWear;
                sample.seats[mine].perks = localPerks;
                sample.seats[mine].crate = LocalCrate();
                sample.seats[mine].look = LocalLook();
                if (role == 0 && setLobby) {
                    const auto kits = lobby_roster::Kits(sample.seats);
                    if (kits != g_kitsPublished && setLobby(matchmaking, lobby, kPartyKitsKey, kits.c_str()))
                        g_kitsPublished = kits;
                }
                if (group) {
                    std::lock_guard lock(g_wearMutex);
                    g_partyWear = std::move(picks);
                    g_partySeats = sample.seats;
                }
            }
        }
        std::lock_guard lock(g_wearMutex);
        g_display = {lobby, mine, capacity, std::move(sample.seats)};
    }
    // This player's perks (q-perks; a host's in its listing too, f-perks), once each change.
    if (const std::string perks = localPerks.size() <= kPerksLimit ? localPerks : std::string(); perks != g_perksPublished) {
        setMember(matchmaking, lobby, kLobbyPerksKey, perks.c_str());
        if (role == 0) setLobby(matchmaking, lobby, kLobbyPerksKey, perks.c_str());
        g_perksPublished = perks;
        RM_LOGI("online lobby: this player's perks published (%s)", perks.empty() ? "none" : perks.c_str());
    }
    // This player's Season Shop look (a host's in its listing too, for Browse Hosts), once each change.
    if (std::string look = LocalLook(); look != g_lookPublished) {
        setMember(matchmaking, lobby, kLobbyLookKey, look.c_str());
        if (role == 0) setLobby(matchmaking, lobby, kLobbyLookKey, look.c_str());
        g_lookPublished = look;
        RM_LOGI("online lobby: this player's season look published (%s)", look.empty() ? "none" : look.c_str());
    }
    // This player's crate finishes and pose (member data only), once each change.
    if (std::string crate = LocalCrate(); crate != g_cratePublished) {
        setMember(matchmaking, lobby, kLobbyCrateKey, crate.c_str());
        g_cratePublished = crate;
        RM_LOGI("online lobby: this player's crate finishes and pose published (%s)", crate.empty() ? "none" : crate.c_str());
    }
    // A guest's place on the relay network in its member data, so the host's card shows the ping between the two (q-ping).
    if (role == 1 && !place.empty() && !g_memberPingPublished) {
        setMember(matchmaking, lobby, kLobbyPingKey, place.c_str());
        g_memberPingPublished = true;
        RM_LOGI("online lobby: this guest's place on Steam's relay network published (the host's ping estimate)");
    }
    if (!localWear.empty() && localWear != g_wearPublished) {
        setMember(matchmaking, lobby, kLobbyWearKey, localWear.c_str());
        const bool listed = role == 0 && setLobby(matchmaking, lobby, kLobbyWearKey, localWear.c_str());
        g_wearPublished = localWear;
        RM_LOGI("online lobby: this player's pick %s published (member data%s)", localWear.c_str(), listed ? " and the host's listing" : "");
    }
    if (role == 0 && !place.empty() && !g_pingPublished) {
        g_pingPublished = setLobby(matchmaking, lobby, kLobbyPingKey, place.c_str());
        if (g_pingPublished) RM_LOGI("online lobby: this host's place on Steam's relay network published (ping estimates for guests)");
    }

    // The other player's: the host is the lobby's owner; a guest reads the host's listing (or the invite's copy of it), a host
    // the member that is not itself.
    std::string partner;
    const char* source = "";
    if (role == 1) {
        partner = ReadLobbyText(lobby, kLobbyWearKey, kWearLimit);
        source = "the host's listing";
        if (partner.empty() && owner) {
            partner = ReadSteamText(reinterpret_cast<std::uintptr_t>(getMember(matchmaking, lobby, owner, kLobbyWearKey)), kWearLimit);
            source = "the host's member data";
        }
        if (partner.empty()) {
            std::lock_guard lock(g_inviteMetadataMutex);
            if (g_metadataLobby == lobby) {
                const auto it = g_inviteValues.find(kLobbyWearKey);
                if (it != g_inviteValues.end()) partner = it->second;
                source = "the invitation's copy";
            }
        }
    } else if (role == 0 && owner) {
        const int members = std::clamp(memberCount(matchmaking, lobby), 0, 8);
        for (int i = 0; i < members && partner.empty(); ++i) {
            std::uint64_t member = 0;
            memberAt(matchmaking, &member, lobby, i);
            if (member && member != owner)
                partner = ReadSteamText(reinterpret_cast<std::uintptr_t>(getMember(matchmaking, lobby, member, kLobbyWearKey)), kWearLimit);
        }
        source = "the guest's member data";
        // Who is in the host's Steam lobby, once each change: a guest who joined RE5's ready lobby but is not in it (or never
        // published) leaves the host naming them by their costume slot alone.
        static std::uint64_t toldLobby = 0;
        static int toldMembers = -1;
        if (lobby != toldLobby || members != toldMembers) {
            toldLobby = lobby;
            toldMembers = members;
            RM_LOGI("online lobby: %d member(s) in this host's Steam lobby%s", members,
                    members < 2 ? " (no guest in it yet)" : partner.empty() ? " (no pick from the guest yet)" : "");
        }
    }
    // The other player's perks and the ping between the two: a guest reads the host's (its listing, else its member data), a host
    // the guest's member data.
    if (role == 0 || role == 1) {
        std::uint64_t other = role == 1 ? owner : 0;
        if (role == 0 && owner) {
            const int members = std::clamp(memberCount(matchmaking, lobby), 0, 8);
            for (int i = 0; i < members && !other; ++i) {
                std::uint64_t member = 0;
                memberAt(matchmaking, &member, lobby, i);
                if (member && member != owner) other = member;
            }
        }
        if (other) {
            std::string perks = ReadSteamText(reinterpret_cast<std::uintptr_t>(getMember(matchmaking, lobby, other, kLobbyPerksKey)), kPerksLimit);
            if (perks.empty() && role == 1) perks = ReadLobbyText(lobby, kLobbyPerksKey, kPerksLimit);
            std::string theirPlace = role == 1 ? ReadLobbyText(lobby, kLobbyPingKey, kPingLimit) : std::string();
            if (theirPlace.empty())
                theirPlace = ReadSteamText(reinterpret_cast<std::uintptr_t>(getMember(matchmaking, lobby, other, kLobbyPingKey)), kPingLimit);
            const int ms = EstimatePing(theirPlace);
            std::string look = ReadSteamText(reinterpret_cast<std::uintptr_t>(getMember(matchmaking, lobby, other, kLobbyLookKey)), kLookLimit);
            if (look.empty() && role == 1) look = ReadLobbyText(lobby, kLobbyLookKey, kLookLimit);
            const std::string crate = ReadSteamText(reinterpret_cast<std::uintptr_t>(getMember(matchmaking, lobby, other, kLobbyCrateKey)), kCrateLimit);
            std::lock_guard lock(g_wearMutex);
            if (look != g_partnerLook) {
                g_partnerLook = look;
                RM_LOGI("online lobby: the partner's season look %s", look.empty() ? "none" : look.c_str());
            }
            if (crate != g_partnerCrate) {
                g_partnerCrate = crate;
                RM_LOGI("online lobby: the partner's crate finishes and pose %s", crate.empty() ? "none" : crate.c_str());
            }
            if (perks != g_partnerPerks) {
                g_partnerPerks = perks;
                RM_LOGI("online lobby: the partner's perks %s", perks.empty() ? "none" : perks.c_str());
            }
            if (ms >= 0 && g_partnerPing < 0) RM_LOGI("online lobby: the ping to the partner is %d ms (Steam's estimate)", ms);
            if (ms >= 0) g_partnerPing = ms;
        }
    }
    DriveOnlineView(matchmaking, lobby, role, owner);
    if (role < 0 || partner.empty()) return;  // keep the last known through the arena's start and its replays
    std::lock_guard lock(g_wearMutex);
    if (partner != g_partnerWear) {
        g_partnerWear = partner;
        RM_LOGI("online lobby: the partner's pick %s (from %s)", partner.c_str(), source);
    }
}

LobbySeat PartySeat(int slot) {
    std::lock_guard lock(g_wearMutex);
    return slot >= 0 && slot < 4 ? g_partySeats[slot] : LobbySeat{};
}

std::string PartyWear(int slot) {
    std::lock_guard lock(g_wearMutex);
    return slot >= 0 && slot < 4 ? g_partyWear[slot] : std::string();
}
std::string PartnerWear() {
    std::lock_guard lock(g_wearMutex);
    return g_partnerWear;
}

// ---- The Online view (2026-12-24) ---------------------------------------------------------------------------------------------

void SetLobbyListed(bool listed) {
    if (g_lobbyListed.exchange(listed) != listed)
        RM_LOGI("online view: FRIENDS ONLY %s (the host's View button)", listed ? "off" : "on");
}
bool LobbyListed() { return g_lobbyListed.load(); }

std::uint64_t InviteLobbyId() {
    if (const std::uint64_t id = RoguePrivateLobbyId()) return id;
    // RB invites either way (the Online view's q-host): a public lobby, a FRIENDS ONLY one, a private one, an AGAIN TOGETHER
    // one (a new run: the partner may not have come); a saved run's rejoin lobby stays its partner's.
    const std::uint64_t rejoin = g_hostRejoin.load();
    return autopilot::OnlineEntryRole() == 0 && (rejoin == 0 || online_rejoin::IsAgainId(rejoin)) ? g_joinedLobby.load() : 0;
}

void SetHostCountdown(int seconds, bool starting) {
    g_hostCountdown = std::clamp(seconds, 0, 9);
    // Keep the trial closed through GO and the load. A cancelled countdown reopens it.
    if (autopilot::RogueLobbyActive() && TrialHost()) g_trialClosed = starting;
}

bool TrialClosed() { return TrialHost() && g_trialClosed.load(); }

int HostLobbyCountdown() {
    const auto left = Digits(HostLobbyValue(kLobbyCountdownKey), 1);
    return left ? static_cast<int>(*left) : 0;
}

bool RemovePartner(std::uint64_t partner) {
    if (autopilot::OnlineEntryRole() != 0 || !partner || partner != g_partnerMember.load()) return false;
    g_removeWanted = partner;
    return true;
}

bool RemovingPartner() {
    const std::uint64_t removed = g_removeWanted.load();
    return autopilot::OnlineEntryRole() == 0 && removed != 0 && removed == g_partnerMember.load();
}

std::uint64_t PartnerMemberId() { return g_partnerMember.load(); }

bool TakeRemovedFromLobby() { return g_removedMe.exchange(false); }

void SetLocalRecord(const std::string& value) {
    std::lock_guard lock(g_wearMutex);
    g_localRecord = value.size() <= kRecordLimit ? value : std::string();
}

std::string PartnerRecord() {
    std::lock_guard lock(g_wearMutex);
    return g_partnerRecord;
}

void SetLocalBingo(const std::string& value) {
    std::lock_guard lock(g_wearMutex);
    g_localBingo = value.size() <= kBingoLimit ? value : std::string();
}

std::optional<std::string> PartnerBingo() {
    std::lock_guard lock(g_wearMutex);
    return g_partnerBingoRead ? std::optional<std::string>(g_partnerBingo) : std::nullopt;
}

void SetLocalPacks(const std::string& value) {
    std::lock_guard lock(g_wearMutex);
    g_localPacks = value.size() <= kPacksLimit ? value : std::string();
}

std::optional<std::string> PartnerPacks() {
    std::lock_guard lock(g_wearMutex);
    return g_partnerPacksRead ? std::optional<std::string>(g_partnerPacks) : std::nullopt;
}

void SetLocalFanMaps(const std::string& list, const std::string& both) {
    std::lock_guard lock(g_wearMutex);
    g_localFanMaps = list.size() <= online_fans::kWordLimit ? list : std::string();
    g_localFanBoth = online_fans::ValidDigest(both) ? both : std::string();
}

std::optional<std::string> PartnerFanMaps() {
    std::lock_guard lock(g_wearMutex);
    return g_partnerFanRead ? std::optional<std::string>(g_partnerFanMaps) : std::nullopt;
}

std::optional<std::string> PartnerFanMapsBoth() {
    std::lock_guard lock(g_wearMutex);
    return g_partnerFanRead ? std::optional<std::string>(g_partnerFanBoth) : std::nullopt;
}

std::array<std::string,4> SquadRows(const std::array<int,4>& slots, int players, int local, const std::string& outgoing) {
    std::array<std::string,4> rows{};
    const auto lobby = CurrentLobby();
    const auto mm = lobby ? Matchmaking() : 0;
    const auto table = mm ? ReadOr<std::uintptr_t>(mm, 0) : 0;
    if (!table || players < 3 || players > 4 || local < 0 || local >= players) return rows;
    const auto read = ReadOr<GetMemberDataFn>(table + 0x60, nullptr);
    const auto write = ReadOr<SetMemberDataFn>(table + 0x64, nullptr);
    if (!read || !write) return rows;
    constexpr char key[] = "RogueMercenariesTeam";
    if (!outgoing.empty() && outgoing.size() <= 900) write(mm, lobby, key, outgoing.c_str());
    for (int i = 0; i < players; ++i) {
        if (i == local) continue;
        const auto member = PartySeat(slots[i]).member;
        if (member) rows[i] = ReadSteamText(reinterpret_cast<std::uintptr_t>(read(mm,lobby,member,key)), 901);
    }
    return rows;
}

online_rejoin::GroupReplies GroupResponses(bool pose, std::uint64_t arena, int players, int localSeat, bool yes, bool publish) {
    online_rejoin::GroupReplies result;
    if (!arena || players < 3 || players > 4 || localSeat < 0 || localSeat >= players) return result;
    const auto lobby = CurrentLobby();
    const auto mm = lobby ? Matchmaking() : 0;
    const auto table = mm ? ReadOr<std::uintptr_t>(mm, 0) : 0;
    if (!table) return result;
    const auto count = ReadOr<GetMemberCountFn>(table + 0x44, nullptr);
    const auto at = ReadOr<GetMemberByIndexFn>(table + 0x48, nullptr);
    const auto read = ReadOr<GetMemberDataFn>(table + 0x60, nullptr);
    const auto write = ReadOr<SetMemberDataFn>(table + 0x64, nullptr);
    if (!count || !at || !read || !write) return result;
    const char* key = pose ? "RogueMercenariesPoseDone" : "RogueMercenariesRematch";
    if (publish) {
        const auto value = std::to_string(localSeat) + (yes ? "+" : "-") + std::to_string(arena);
        write(mm, lobby, key, value.c_str());
    }
    const int members = count(mm, lobby);
    if (members != players) return result;
    for (int i = 0; i < members; ++i) {
        std::uint64_t member = 0;
        at(mm, &member, lobby, i);
        if (member) result.Read(ReadSteamText(reinterpret_cast<std::uintptr_t>(read(mm, lobby, member, key)), 24), arena, players);
    }
    return result;
}

bool SetAgainTogether(std::uint64_t id) {
    const auto lobby = CurrentLobby();
    const auto matchmaking = lobby ? Matchmaking() : 0;
    const auto methods = matchmaking ? ReadOr<std::uintptr_t>(matchmaking, 0) : 0;
    const auto setLobby = methods ? ReadOr<SetLobbyDataFn>(methods + 0x50, nullptr) : nullptr;
    const auto setMember = methods ? ReadOr<SetMemberDataFn>(methods + 0x64, nullptr) : nullptr;
    if (!setLobby || !setMember || !id) return false;
    // In the lobby's data (Steam takes it from its owner alone) and in this player's member data: whichever this PC is, the
    // other reads one of them.
    const std::string value = std::to_string(id);
    const bool owner = setLobby(matchmaking, lobby, kLobbyAgainKey, value.c_str());
    setMember(matchmaking, lobby, kLobbyAgainKey, value.c_str());
    RM_LOGI("online again: AGAIN TOGETHER said in the Steam lobby (%s)", owner ? "its data, as its owner" : "this player's member data");
    return true;
}

std::uint64_t LobbyAgainTogether() {
    const auto lobby = CurrentLobby();
    const auto matchmaking = lobby ? Matchmaking() : 0;
    const auto methods = matchmaking ? ReadOr<std::uintptr_t>(matchmaking, 0) : 0;
    const auto getMember = methods ? ReadOr<GetMemberDataFn>(methods + 0x60, nullptr) : nullptr;
    const auto ownerOf = methods ? ReadOr<GetLobbyOwnerFn>(methods + 0x8C, nullptr) : nullptr;
    if (!getMember || !ownerOf) return 0;
    std::uint64_t owner = 0;
    ownerOf(matchmaking, &owner, lobby);
    // Either may have said it: the lobby's value (its owner's) and every member's own.
    std::uint64_t best = Digits(ReadLobbyDigits(lobby, kLobbyAgainKey), 20).value_or(0);
    for (const std::uint64_t member : {owner, OtherMember(matchmaking, lobby, owner)}) {
        if (!member || best) continue;
        best = Digits(ReadSteamText(reinterpret_cast<std::uintptr_t>(getMember(matchmaking, lobby, member, kLobbyAgainKey)), 24), 20).value_or(0);
    }
    return best;
}

void SetLocalLook(const std::string& wire) {
    std::lock_guard lock(g_wearMutex);
    g_localLook = wire.size() <= kLookLimit ? wire : std::string();
}

std::string LocalLook() {
    std::lock_guard lock(g_wearMutex);
    return g_localLook;
}

std::string PartnerLook() {
    std::lock_guard lock(g_wearMutex);
    return g_partnerLook;
}

void SetLocalCrate(const std::string& wire) {
    std::lock_guard lock(g_wearMutex);
    g_localCrate = wire.size() <= kCrateLimit ? wire : std::string();
}

std::string LocalCrate() {
    std::lock_guard lock(g_wearMutex);
    return g_localCrate;
}

std::string PartnerCrate() {
    std::lock_guard lock(g_wearMutex);
    return g_partnerCrate;
}

std::string PartnerPerks() {
    std::lock_guard lock(g_wearMutex);
    return g_partnerPerks;
}

int PartnerPing() {
    std::lock_guard lock(g_wearMutex);
    return g_partnerPing;
}

namespace {
// A host's lobby as Browse Hosts lists it (and the invite box shows it): what its host published, against `ours` (this
// machine's build value, a rejoin search's its run's own).
online_lobby::Listing ListingOf(std::uint64_t lobby, const std::string& ours) {
    online_lobby::Listing listing;
    listing.name = ReadLobbyText(lobby, "Name", 64);  // RE5's own value, its row's text
    if (const auto stage = Digits(ReadLobbyDigits(lobby, kLobbyMapKey), 3); stage && online_maps::Supported(static_cast<int>(*stage)))
        listing.stage = static_cast<int>(*stage);
    listing.wear = ReadLobbyText(lobby, kLobbyWearKey, kWearLimit);
    listing.ping = EstimatePing(ReadLobbyText(lobby, kLobbyPingKey, kPingLimit));
    const std::string build = ReadLobbyText(lobby, kLobbyKey, kBuildLimit);
    listing.fit = online_lobby::FitOf(build, ours);
    if (listing.fit == online_lobby::Fit::OtherVersion) listing.version = online_lobby::TagVersion(build);
    if (listing.fit != online_lobby::Fit::Joinable) listing.files = online_lobby::TagFiles(build);
    if (const auto arenas = Digits(ReadLobbyDigits(lobby, kLobbyArenasKey), 2)) listing.arenas = static_cast<int>(*arenas);
    if (const auto level = Digits(ReadLobbyDigits(lobby, kLobbyAscensionKey), 2)) listing.ascension = static_cast<int>(*level);
    if (const auto unranked = Digits(ReadLobbyDigits(lobby, kLobbyUnrankedKey), 1)) listing.unranked = *unranked == 1;
    listing.bingo = online_bingo::BrowseTag(online_bingo::FromLobbyDigits(ReadLobbyDigits(lobby, kLobbyBingoHostKey)));
    if (const auto run = Digits(ReadLobbyDigits(lobby, kLobbyContinueKey), 20); run && *run) {
        const auto arena = Digits(ReadLobbyDigits(lobby, kLobbyContinueArenaKey), 3);
        listing.savedArena = arena && *arena ? std::max(1, savemark::Arena(static_cast<int>(*arena))) : 1;
    }
    listing.party = ReadLobbyText(lobby, kPartyKitsKey, 1210);
    listing.perks = ReadLobbyText(lobby, kLobbyPerksKey, kPerksLimit);
    listing.look = ReadLobbyText(lobby, kLobbyLookKey, kLookLimit);
    return listing;
}
}  // namespace

std::vector<online_lobby::Listing> ListedHosts() {
    std::vector<online_lobby::Listing> out;
    const auto matchmaking = g_discoveryLayout.load() ? Matchmaking() : 0;
    const auto methods = matchmaking ? ReadOr<std::uintptr_t>(matchmaking, 0) : 0;
    const auto lobbyAt = methods ? ReadOr<GetLobbyByIndexFn>(methods + 0x30, nullptr) : nullptr;
    if (!lobbyAt) return out;
    // The build value this search asked for (a rejoin's is its run's own): a host's that differs is another version or files.
    const std::string ours = online_rejoin::RejoinTag(DiscoveryTag(), g_rejoinSearch.load());
    for (int i = 0; i < 32; ++i) {
        std::uint64_t lobby = 0;
        lobbyAt(matchmaking, &lobby, i);
        if (!lobby) break;  // past the last result: k_steamIDNil
        auto listing = ListingOf(lobby, ours);
        const auto count = ReadOr<GetMemberCountFn>(methods + 0x44, nullptr);
        if (count) listing.members = std::clamp(count(matchmaking, lobby), 0, 4);
        listing.capacity = lobby_roster::Capacity(ReadLobbyDigits(lobby, kLobbyTrialKey), ReadLobbyDigits(lobby, kSavedSeatsKey));
        out.push_back(std::move(listing));
    }
    return out;
}

bool PingStillMeasuring() {
    if (g_netState.load() != 1) return false;
    std::lock_guard lock(g_wearMutex);
    return g_localPing.empty() && GetTickCount() - g_netStartedAt < 15000;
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

void SetHostTestBuild(bool on) { g_hostTestBuild = on; }
bool TrialHost() { return autopilot::OnlineEntryRole() == 0 && g_trialHost.load(); }

int LobbyCapacity() {
    if (TrialHost()) return SavedPartySize() == 3 ? 3 : 4;
    std::lock_guard lock(g_wearMutex);
    if (g_display.capacity > 2) return g_display.capacity;
    return autopilot::LobbyGroup() ? 4 : 2;
}

std::array<LobbySeat, 4> LobbyRoster() {
    std::lock_guard lock(g_wearMutex);
    if (g_display.mine != autopilot::LobbyLocalSlot() || !autopilot::RogueLobbyActive()) return {};
    return g_display.seats;
}

bool HostLobbyTestBuild() {
    const auto on = Digits(HostLobbyValue(kLobbyTestBuildKey), 1);
    return on && *on == 1;
}

void SetHostStartAt(int arena, bool nightmare) {
    g_hostStartAt = online_start_at::Valid(arena) ? arena : 1;
    g_hostStartAtNightmare = nightmare && g_hostStartAt.load() > 1;
}

int HostLobbyStartAt() {
    const auto arena = Digits(HostLobbyValue(kLobbyStartAtKey), 2);
    return arena && online_start_at::Valid(static_cast<int>(*arena)) ? static_cast<int>(*arena) : 1;
}

bool HostLobbyStartAtNightmare() {
    const auto on = Digits(HostLobbyValue(kLobbyStartAtNightmareKey), 1);
    return on && *on == 1 && HostLobbyStartAt() > 1;
}

void SetHostDaily(const std::string& date) { g_hostDaily = online_daily::LobbyValue(date); }

std::string HostDaily() { return online_daily::DateOf(g_hostDaily.load()); }

std::string HostLobbyDaily() {
    const auto day = Digits(HostLobbyValue(kLobbyDailyKey), 8);
    return day ? online_daily::DateOf(*day) : std::string();
}

std::uint64_t CurrentLobbyId() { return g_discoveryLayout.load() ? CurrentLobby() : 0; }

int LobbyMembers() {
    const auto lobby = CurrentLobbyId();
    const auto matchmaking = lobby ? Matchmaking() : 0;
    const auto methods = matchmaking ? ReadOr<std::uintptr_t>(matchmaking, 0) : 0;
    const auto memberCount = methods ? ReadOr<GetMemberCountFn>(methods + 0x44, nullptr) : nullptr;
    return memberCount ? std::clamp(memberCount(matchmaking, lobby), 0, 8) : -1;
}

std::string DiscoveryBuild() { return DiscoveryTag(); }

int LastEnterResponse() {
    const ULONGLONG at = g_lastEnterAt.load();
    return at && GetTickCount64() - at <= 60000 ? g_lastEnterResponse.load() : -1;
}

std::string HostLobbyBuild() { return ReadLobbyText(CurrentLobby(), kLobbyKey, kBuildLimit); }

void KeepRogueLobbiesHidden() {
    if (!g_installed.load() || !g_discoveryLayout.load()) return;
    if (g_seatHooks.load() == 0) HookSeats();
    if (g_mirroredLobby.load()) MirrorSeats(CurrentLobby());
}

// ---- Each player's Steam name in the lobby's member data (test builds' logs, 2026-12-09) -----------------------------------
namespace {
std::mutex g_nameMutex;
std::string g_partnerName;      // the other player's, encoded as published (g_nameMutex)
std::uint64_t g_nameLobby = 0;  // the lobby this player's name was last published in
std::uint64_t g_nameEntered = 0;  // the lobby a guest published its name in again once Steam's entry landed
bool g_namePublished = false;
}  // namespace

void DriveNames(const std::string& localName, bool active) {
    if (!active) g_nameEntered = 0;  // a rejoin of the same lobby enters it again
    if (!active || !g_discoveryLayout.load() || localName.empty()) return;
    const int role = autopilot::OnlineEntryRole();
    const auto lobby = CurrentLobby();
    {
        std::lock_guard lock(g_wearMutex);
        if (g_display.lobby == lobby && g_display.mine >= 0 && g_display.mine < 4 && g_display.seats[g_display.mine].present)
            g_display.seats[g_display.mine].name = localName;
    }
    const auto matchmaking = lobby ? Matchmaking() : 0;
    const auto methods = matchmaking ? ReadOr<std::uintptr_t>(matchmaking, 0) : 0;
    if (!methods) return;
    const auto setMember = ReadOr<SetMemberDataFn>(methods + 0x64, nullptr);
    const auto getMember = ReadOr<GetMemberDataFn>(methods + 0x60, nullptr);
    const auto memberCount = ReadOr<GetMemberCountFn>(methods + 0x44, nullptr);
    const auto memberAt = ReadOr<GetMemberByIndexFn>(methods + 0x48, nullptr);
    const auto ownerOf = ReadOr<GetLobbyOwnerFn>(methods + 0x8C, nullptr);
    if (!setMember || !getMember || !memberCount || !memberAt || !ownerOf) return;
    if (lobby != g_nameLobby) {  // another session: another partner too
        g_nameLobby = lobby;
        g_namePublished = false;
        std::lock_guard lock(g_nameMutex);
        g_partnerName.clear();
    }
    // A guest's name set before Steam answers its lobby entry is dropped (2026-12-11 10:07:15.534, the Deck 34 ms early: the
    // PC's upload said "partner not known"): once the entry lands, it goes again.
    if (role == 1 && lobby == g_joinedLobby.load() && g_nameEntered != lobby) {
        g_nameEntered = lobby;
        g_namePublished = false;
    }
    if (!g_namePublished) {
        setMember(matchmaking, lobby, kLobbyNameKey, localName.c_str());
        g_namePublished = true;
        RM_LOGI("send logs: this player's Steam name is in the lobby's member data (for the partner's logs)");
    }
    // The other player's: a guest reads the host's (the lobby's owner), a host the member that is not itself.
    std::uint64_t owner = 0;
    ownerOf(matchmaking, &owner, lobby);
    if (!owner) return;
    std::string partner;
    if (role == 1) {
        partner = ReadSteamText(reinterpret_cast<std::uintptr_t>(getMember(matchmaking, lobby, owner, kLobbyNameKey)), kNameLimit);
    } else if (role == 0) {
        const int members = std::clamp(memberCount(matchmaking, lobby), 0, 8);
        for (int i = 0; i < members && partner.empty(); ++i) {
            std::uint64_t member = 0;
            memberAt(matchmaking, &member, lobby, i);
            if (member && member != owner)
                partner = ReadSteamText(reinterpret_cast<std::uintptr_t>(getMember(matchmaking, lobby, member, kLobbyNameKey)), kNameLimit);
        }
    }
    if (partner.empty()) return;  // the last one read stays through the arena's start and its replays
    std::lock_guard lock(g_nameMutex);
    if (partner != g_partnerName) {
        g_partnerName = partner;
        RM_LOGI("send logs: the partner's Steam name read from the lobby (%zu characters)", partner.size());
    }
}

std::string PartnerName() {
    std::lock_guard lock(g_nameMutex);
    return g_partnerName;
}


// ---- Better join (online_invite.h; the user's answers on the Better join workshop, 2026-12-24) ---------------------------
namespace {
// Steam's callbacks this mod registers itself, laid out as RE5's own (its listener's at +0x30, vtable 0x010A5DD4, registered by
// 0x00414DC0): +0 the table, +4 the flags Steam keeps, +8 the callback's number. The table as MSVC lays out CCallbackBase:
// Run(param, io failure, call) first, then Run(param), then GetCallbackSizeBytes (RE5's 0x0041F470, 0x00414DB0, 0x00414DA0).
struct OwnSteamCallback {
    const void* const* table;
    std::uint8_t flags;
    int number;
};
constexpr int kLobbyInviteCallback = 503;        // LobbyInvite_t: the inviter, the lobby, the game (24 bytes)
constexpr int kLobbyJoinRequested = 333;         // GameLobbyJoinRequested_t: the lobby, the friend (16 bytes)
constexpr std::uintptr_t kRegisterCallbackImport = 0x00F4A44C;  // SteamAPI_RegisterCallback, as 0x00414DED calls it
constexpr std::uintptr_t kSteamFriendsImport = 0x00F4A440;      // SteamFriends(), as 0x0040D432 calls it
constexpr std::uint32_t kRe5AppId = 21690;
std::atomic<int> g_hearing{0};  // 0 not yet (Steam not up), 1 registered, -1 could not

void OwnCallbackHeard(const OwnSteamCallback* self, const void* data) {
    const auto at = reinterpret_cast<std::uintptr_t>(data);
    if (!self || !at) return;
    if (self->number == kLobbyInviteCallback) {
        const auto from = ReadOr<std::uint64_t>(at, 0), lobby = ReadOr<std::uint64_t>(at + 8, 0), game = ReadOr<std::uint64_t>(at + 16, 0);
        if (game != 0 && (game & 0xFFFFFF) != kRe5AppId) return;  // another game's lobby
        // The player waits on A FRIEND'S INVITE: the friend's invite is the one, no accept in Steam's overlay needed.
        if (g_waitForInvite.load() && g_invitedLobby.load() == 0 && onlineinvite::LobbyId(lobby)) {
            QueueInviteReplay(lobby, from);
            RM_LOGI("online invite: a friend's invite reached A FRIEND'S INVITE's wait: it is taken (lobby %llu)",
                    static_cast<unsigned long long>(lobby));
            return;
        }
        NoteHeard(lobby, from, false, "Steam (LobbyInvite)");
        return;
    }
    if (self->number != kLobbyJoinRequested) return;
    // On the invite screen RE5's own listener takes the accept (InviteAcceptedDetour, managed).
    if (g_waitForInvite.load()) return;
    NoteHeard(ReadOr<std::uint64_t>(at, 0), ReadOr<std::uint64_t>(at + 8, 0), true, "Steam (GameLobbyJoinRequested)");
}
void __fastcall OwnCallbackRun(const OwnSteamCallback* self, void*, const void* data) { OwnCallbackHeard(self, data); }
void __fastcall OwnCallbackRunResult(const OwnSteamCallback* self, void*, const void* data, bool, std::uint64_t) { OwnCallbackHeard(self, data); }
int __fastcall OwnCallbackSize(const OwnSteamCallback* self, void*) { return self && self->number == kLobbyInviteCallback ? 24 : 16; }
const void* const kOwnCallbackTable[] = {reinterpret_cast<const void*>(&OwnCallbackRunResult), reinterpret_cast<const void*>(&OwnCallbackRun),
                                         reinterpret_cast<const void*>(&OwnCallbackSize)};
OwnSteamCallback g_inviteCallback{kOwnCallbackTable, 0, kLobbyInviteCallback};
OwnSteamCallback g_acceptCallback{kOwnCallbackTable, 0, kLobbyJoinRequested};

std::uintptr_t SteamFriendsNow() {
    using Accessor = std::uintptr_t(__cdecl*)();
    const auto get = ReadOr<Accessor>(kSteamFriendsImport, nullptr);
    return get ? get() : 0;
}

// ISteamFriends' first slots, the same in every version (RE5's own calls: 0x0040D43C GetFriendCount(4), 0x0040D468
// GetFriendByIndex with its hidden pointer, 0x0040F338 GetFriendPersonaName); slot 8 GetFriendGamePlayed after them.
using FriendCountFn = int(__thiscall*)(std::uintptr_t, int flags);
using FriendByIndexFn = std::uint64_t*(__thiscall*)(std::uintptr_t, std::uint64_t* out, int index, int flags);
using FriendNameFn = const char*(__thiscall*)(std::uintptr_t, std::uint64_t person);
using FriendGameFn = bool(__thiscall*)(std::uintptr_t, std::uint64_t person, void* info);
using LobbyDataCountFn = int(__thiscall*)(std::uintptr_t, std::uint64_t lobby);
struct FriendGameInfo {  // FriendGameInfo_t
    std::uint64_t game;
    std::uint32_t ip;
    std::uint16_t port, queryPort;
    std::uint64_t lobby;
};
static_assert(sizeof(FriendGameInfo) == 24, "FriendGameInfo_t is 24 bytes");
}  // namespace

void HearInvites() {
    if (g_hearing.load() != 0 || !g_installed.load() || !g_inviteHooks.load()) return;
    const auto matchmaking = ReadOr<MatchmakingAccessor>(kSteamMatchmakingImport, nullptr);
    const auto steam = matchmaking ? matchmaking() : 0;
    if (!steam || !ReadOr<std::uintptr_t>(steam, 0)) return;  // Steam not up yet
    using RegisterFn = void(__cdecl*)(void*, int);
    const auto reg = ReadOr<RegisterFn>(kRegisterCallbackImport, nullptr);
    const HMODULE api = ModuleOf(reinterpret_cast<const void*>(ReadOr<std::uintptr_t>(kSteamMatchmakingImport, 0)));
    if (!reg || !api || ModuleOf(reinterpret_cast<const void*>(reg)) != api ||
        !BytesMatch(0x00414DED, "FF 15 4C A4 F4 00") || !BytesMatch(0x00414DD4, "FF 15 48 A4 F4 00")) {
        g_hearing = -1;
        RM_LOGW("online invite: Steam's callback registration is not where it should be; invites are heard by RE5's listener only");
        return;
    }
    reg(&g_inviteCallback, kLobbyInviteCallback);
    reg(&g_acceptCallback, kLobbyJoinRequested);
    g_hearing = 1;
    RM_LOGI("online invite: listening for Steam invites and JOIN GAME on every screen (this mod's own callbacks, flags %u and %u)",
            g_inviteCallback.flags, g_acceptCallback.flags);
}

std::vector<HeardInvite> TakeHeardInvites() {
    std::lock_guard lock(g_heardMutex);
    return std::exchange(g_heard, {});
}

void RequestLobbyInfo(std::uint64_t lobby) {
    const auto matchmaking = lobby ? Matchmaking() : 0;
    const auto methods = matchmaking ? ReadOr<std::uintptr_t>(matchmaking, 0) : 0;
    const auto request = methods ? ReadOr<RequestLobbyDataFn>(methods + 0x70, nullptr) : nullptr;
    if (!request) return;
    const bool sent = request(matchmaking, lobby);
    RM_LOGI("online invite: asked Steam for lobby %llu's data (%s)", static_cast<unsigned long long>(lobby), sent ? "sent" : "Steam refused");
}

InvitedLobby ReadInvitedLobby(std::uint64_t lobby) {
    InvitedLobby out;
    const auto matchmaking = lobby ? Matchmaking() : 0;
    const auto methods = matchmaking ? ReadOr<std::uintptr_t>(matchmaking, 0) : 0;
    if (!methods) return out;
    const auto dataCount = ReadOr<LobbyDataCountFn>(methods + 0x54, nullptr);
    const auto memberCount = ReadOr<GetMemberCountFn>(methods + 0x44, nullptr);
    const auto ownerOf = ReadOr<GetLobbyOwnerFn>(methods + 0x8C, nullptr);
    out.known = dataCount && dataCount(matchmaking, lobby) > 0;
    if (!out.known) return out;
    out.rogue = !ReadLobbyText(lobby, kLobbyKey, kBuildLimit).empty();
    out.listing = ListingOf(lobby, DiscoveryTag());
    if (memberCount) out.members = memberCount(matchmaking, lobby);
    out.trial = ReadLobbyDigits(lobby, kLobbyTrialKey) == "4";
    out.starting = out.trial && ReadLobbyDigits(lobby, kTrialClosedKey) == "1";
    if (ownerOf) ownerOf(matchmaking, &out.owner, lobby);
    out.daily = !ReadLobbyDigits(lobby, kLobbyDailyKey).empty();
    return out;
}

std::string FriendName(std::uint64_t person) {
    const auto friends = person ? SteamFriendsNow() : 0;
    const auto methods = friends ? ReadOr<std::uintptr_t>(friends, 0) : 0;
    const auto name = methods ? ReadOr<FriendNameFn>(methods + 0x1C, nullptr) : nullptr;
    const auto text = name ? reinterpret_cast<std::uintptr_t>(name(friends, person)) : 0;
    std::string out;
    for (std::size_t i = 0; text && i < 128; ++i) {
        char c = 0;
        if (!SafeRead(text + i, c) || !c) break;
        if (c >= 0x20 && c <= 0x7E) out.push_back(c);  // the menus' font: ASCII
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    while (!out.empty() && out.front() == ' ') out.erase(out.begin());
    if (out == "[unknown]") out.clear();  // Steam's word for a player it has no name for yet (a JOIN link's host, not a friend)
    return out;
}

std::vector<FriendLobby> FriendsInLobbies() {
    std::vector<FriendLobby> out;
    const auto friends = SteamFriendsNow();
    const auto methods = friends ? ReadOr<std::uintptr_t>(friends, 0) : 0;
    const auto count = methods ? ReadOr<FriendCountFn>(methods + 0x0C, nullptr) : nullptr;
    const auto at = methods ? ReadOr<FriendByIndexFn>(methods + 0x10, nullptr) : nullptr;
    const auto playing = methods ? ReadOr<FriendGameFn>(methods + 0x20, nullptr) : nullptr;
    if (!count || !at || !playing) return out;
    constexpr int kImmediate = 4;  // k_EFriendFlagImmediate: the player's own friends
    const int n = std::clamp(count(friends, kImmediate), 0, 2000);
    for (int i = 0; i < n; ++i) {
        std::uint64_t person = 0;
        at(friends, &person, i, kImmediate);
        FriendGameInfo info{};
        if (!person || !playing(friends, person, &info)) continue;
        if ((info.game & 0xFFFFFF) == kRe5AppId && onlineinvite::LobbyId(info.lobby)) out.push_back(FriendLobby{person, info.lobby});
    }
    return out;
}

std::uint64_t CurrentLobbyOwner() { return CurrentLobby() != 0 ? g_lobbyOwner.load() : 0; }

std::uint64_t PartnerPerson() { return g_partnerPerson.load(); }

bool FriendInRe5(std::uint64_t person) {
    const auto friends = person ? SteamFriendsNow() : 0;
    const auto methods = friends ? ReadOr<std::uintptr_t>(friends, 0) : 0;
    const auto playing = methods ? ReadOr<FriendGameFn>(methods + 0x20, nullptr) : nullptr;
    FriendGameInfo info{};
    return playing && playing(friends, person, &info) && (info.game & 0xFFFFFF) == kRe5AppId;
}

// ISteamMatchmaking009's InviteUserToLobby (slot 16, +0x40, between LeaveLobby +0x3C and GetNumLobbyMembers +0x44, which RE5
// calls): Steam sends the invite itself (the friend's LobbyInvite_t), no overlay.
using InviteUserFn = bool(__thiscall*)(std::uintptr_t, std::uint64_t lobby, std::uint64_t invitee);
bool InviteToLobby(std::uint64_t person) {
    const std::uint64_t lobby = InviteLobbyId();
    const auto matchmaking = lobby && person ? Matchmaking() : 0;
    const auto methods = matchmaking ? ReadOr<std::uintptr_t>(matchmaking, 0) : 0;
    const auto invite = methods ? ReadOr<InviteUserFn>(methods + 0x40, nullptr) : nullptr;
    if (!invite) {
        RM_LOGW("online invite: no lobby to invite into (or Steam's matchmaking not up): the invite to %llu not sent",
                static_cast<unsigned long long>(person));
        return false;
    }
    const bool sent = invite(matchmaking, lobby, person);
    RM_LOGI("online invite: a Steam invite to lobby %llu sent straight to %llu (%s)", static_cast<unsigned long long>(lobby),
            static_cast<unsigned long long>(person), sent ? "Steam took it" : "Steam refused it");
    return sent;
}

void QueueInviteReplay(std::uint64_t lobby, std::uint64_t from) {
    g_replayFrom = from;
    g_replayLobby = lobby;
}

bool InviteReplayQueued() { return g_replayLobby.load() != 0; }

bool ReplayQueuedInvite() {
    const auto lobby = g_replayLobby.load();
    if (!lobby || !g_waitForInvite.load() || g_invitedLobby.load() != 0) return false;
    g_replayLobby = 0;
    const auto listener = ReadOr<std::uintptr_t>(kInviteListener, 0);
    if (!listener || ReadOr<std::uintptr_t>(listener, 0) != kInviteListenerVtable || !g_originalInvite) {
        RM_LOGW("online invite: RE5's invite listener is not there: the kept invite can't be joined");
        return false;
    }
    const std::uint64_t event[2] = {lobby, g_replayFrom.load()};  // GameLobbyJoinRequested_t
    RM_LOGI("online invite: the kept invite (lobby %llu) goes to RE5's invite listener as Steam's accept",
            static_cast<unsigned long long>(lobby));
    InviteAcceptedDetour(listener, nullptr, event);
    return true;
}

bool HandInviteToRe5(std::uint64_t lobby, std::uint64_t from) {
    const auto listener = ReadOr<std::uintptr_t>(kInviteListener, 0);
    if (!lobby || !listener || ReadOr<std::uintptr_t>(listener, 0) != kInviteListenerVtable || !g_originalInvite) return false;
    g_stockLobby = lobby;
    const std::uint64_t event[2] = {lobby, from};
    RM_LOGI("online invite: lobby %llu is not a Rogue lobby: handed to RE5's own invite prompt", static_cast<unsigned long long>(lobby));
    g_originalInvite(listener, event);
    return true;
}

}  // namespace rmre5::online_sessions
