#include "steam_word.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

#include "MinHook.h"
#include "autopilot.h"
#include "hook_create.h"
#include "log.h"
#include "match_check.h"
#include "memory.h"
#include "net_probe.h"
#include "online_steam_word.h"
#include "re5_layout.h"

namespace rmre5::steamword {
namespace {
namespace sw = online_steam_word;

// NetworkSessionManagerSteam's Steam callbacks (build 11465250; thiscall, the callback's data the one argument, `ret 4`). Their
// first bytes: the frame, then the data's fields pushed for RE5's own (silent) debug log. Their object is the Steam transport
// net_probe reads the session from (the lobby id at +0x131E8 in both).
constexpr std::uintptr_t kFnOnLobbyChatUpdate = 0x00414420;
constexpr const char* kLobbyChatUpdateBytes = "55 8B EC 83 E4 F8 56 57 8B 7D 08 8B 57 18 52 8B 57 14 A1 20 9C 24 01 52";
constexpr std::uintptr_t kFnOnP2PSessionConnectFail = 0x00414650;
constexpr const char* kP2PSessionConnectFailBytes = "55 8B EC 83 E4 F8 51 A1 20 9C 24 01 53 56 8B 75 08 0F B6 56 08 57 52";
// RE5's network events: the session manager calls this (cdecl: event, member, result, extra, info, the network object), which
// passes them on to 0x00798100 (thiscall, `ret 0x14`), where 3, 0x0C, 0x0D, 0x11 and 0x1F end a member (0x00797430) and its
// silent debug log names each one. Logged only (2026-12-23: the logs could not say which one removed the guest).
constexpr std::uintptr_t kFnNetworkEvent = 0x00798E70;
constexpr const char* kNetworkEventBytes = "8B 44 24 14 8B 4C 24 10 8B 54 24 0C 50 8B 44 24 0C 51 8B 4C 24 0C 52 50 51 8B 4C 24 2C E8 6E F2 FF FF C3";
// SteamUser() (the import RE5 calls at 0x0041438D); ISteamUser's slot 1 is BLoggedOn in every version (0 GetHSteamUser,
// 2 GetSteamID, which RE5 calls at +8).
constexpr std::uintptr_t kSteamUserImport = 0x00F4A470;

constexpr DWORD kTickAliveMs = 1000;  // a word is held only while this tick runs (it is what hands it to RE5 later)

using HandlerFn = void(__thiscall*)(void* self, const void* data);
using NetworkEventFn = std::uint32_t(__cdecl*)(std::uint32_t event, std::uint32_t member, std::int32_t result, std::int32_t extra,
                                               const void* info, void* network);
using SteamUserFn = void*(__cdecl*)();
using LoggedOnFn = bool(__thiscall*)(void* user);

HandlerFn g_originalLobbyUpdate = nullptr;
HandlerFn g_originalP2PFail = nullptr;
NetworkEventFn g_originalNetworkEvent = nullptr;
std::atomic<bool> g_installed{false};
std::atomic<DWORD> g_tickAt{0};
std::atomic<std::uint32_t> g_removals{0};  // RE5 removed the other member ("drop other", "leave other", "kick"), so many times
std::atomic<DWORD> g_matchRefusedAt{0};    // RE5 last refused the host's member list as a match started (0: not this run)

// The held words and Steam's last word (g_mutex). Never held while calling net_probe or RE5: SayConnectionLostLocked reads
// LastWordText under net_probe's own lock.
std::mutex g_mutex;
sw::Holder g_holder;
struct Last {
    bool any = false;
    sw::Kind kind = sw::Kind::LobbyUpdate;
    std::uint32_t value = 0;
    std::uint64_t user = 0;
    DWORD at = 0;
    const char* outcome = "";
} g_last;
int g_p2pLinesLeft = 40;     // P2P words RE5 keeps the member on (timeouts may repeat); the rest are always said
int g_eventLinesLeft = 200;  // RE5's network events that end nobody (joins, notifies, matches)
int g_matchLinesLeft = 60;   // RE5's verdicts on a match's member list (one or two each arena)

const char* P2PError(std::uint32_t error) {
    switch (error) {
        case 0: return "none";
        case 1: return "its game not running";
        case 2: return "no rights to the game";
        case 3: return "not logged on to Steam";
        case 4: return "timed out";
        default: return "unknown";
    }
}
const char* LobbyState(std::uint32_t state) {
    switch (state) {
        case 1: return "entered";
        case 2: return "left";
        case 4: return "disconnected";
        case 8: return "kicked";
        case 16: return "banned";
        default: return "changed";
    }
}
void Describe(sw::Kind kind, std::uint32_t value, char* text, std::size_t size) {
    if (kind == sw::Kind::LobbyUpdate)
        std::snprintf(text, size, "lobby update: a player %s (state %u)", LobbyState(value), value);
    else
        std::snprintf(text, size, "P2P connection failed: %s (error %u)", P2PError(value), value);
}

bool CallHandler(HandlerFn handler, void* self, const void* data) {
    __try {
        handler(self, data);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

enum class Verdict : std::uint8_t {
    Untouched,   // RE5 keeps the member on it anyway
    NoPair,      // no Rogue pair on RE5's session
    Silent,      // the partner's game already silent
    NoTick,      // the tick that would hand it on later is not running
    OtherObject, // the callback's object is not RE5's live session manager
    Full,        // no room to hold it
    Trip,        // a trip between arenas is under way: a partner who leaves then is gone (never held)
    Held,
    Repeat,      // the same word again while held
    Back,        // "entered" for a player whose "left" is held and RE5 still has: both forgotten
    BackInOrder, // "entered" for a player whose "left" is held but RE5 removed a member since: the "left", then the "entered"
};
struct Decision {
    Verdict verdict = Verdict::Untouched;
    std::uint32_t value = 0;
    std::uint32_t spoke = 0;  // ms since the partner's last word (0: never)
    std::uintptr_t session = 0;
    std::size_t held = 0;
    sw::Word back;  // BackInOrder: the held "left", for RE5 first
};

// The word as it comes, and whether RE5's handler runs now. Nothing after the holder takes it can throw (held or not, never both).
Decision Decide(sw::Kind kind, void* self, const void* data) {
    Decision decision;
    sw::Word word;
    word.kind = kind;
    word.self = reinterpret_cast<std::uintptr_t>(self);
    const std::size_t size = kind == sw::Kind::LobbyUpdate ? sw::kLobbyUpdateSize : sw::kP2PFailSize;
    if (!data || !SafeCopy(word.data.data(), reinterpret_cast<std::uintptr_t>(data), size)) return decision;
    if (kind == sw::Kind::LobbyUpdate) {
        std::memcpy(&word.user, word.data.data() + 8, sizeof word.user);
        std::memcpy(&word.value, word.data.data() + 24, sizeof word.value);
    } else {
        std::memcpy(&word.user, word.data.data(), sizeof word.user);
        word.value = word.data[8];
    }
    word.table = ReadOr<std::uintptr_t>(word.self, 0);
    word.mark = g_removals.load();
    const DWORD now = std::max<DWORD>(GetTickCount(), 1);
    const auto partner = netprobe::LastPartnerWord();  // before g_mutex (see above)
    word.at = now;
    word.session = partner.session;
    decision.value = word.value;
    decision.session = partner.session;
    decision.spoke = partner.at ? now - partner.at : 0;
    const bool removes = sw::Removes(kind, word.value);
    const bool entered = kind == sw::Kind::LobbyUpdate && word.value == sw::kLobbyEntered;
    const bool tick = g_tickAt.load() && now - g_tickAt.load() <= kTickAliveMs;
    const bool paired = partner.paired && partner.session;
    const bool trip = autopilot::ReplayLobbyUp();  // only while RE5's lobby for the next match runs (see Hold)
    std::lock_guard lock(g_mutex);
    if (entered && partner.session && g_holder.TakeBack(word.user, partner.session, decision.back)) {
        decision.verdict = decision.back.mark == word.mark ? Verdict::Back : Verdict::BackInOrder;
    } else if (!removes) {
        decision.verdict = Verdict::Untouched;
    } else if (!sw::Hold(paired, kind, word.value, now, partner.at, trip)) {
        decision.verdict = !paired ? Verdict::NoPair : sw::Hold(paired, kind, word.value, now, partner.at) ? Verdict::Trip : Verdict::Silent;
    } else if (!tick) {
        decision.verdict = Verdict::NoTick;
    } else if (!word.table || word.self != partner.manager) {
        decision.verdict = Verdict::OtherObject;
    } else {
        const sw::Taken taken = g_holder.Take(word);
        decision.verdict = taken == sw::Taken::New ? Verdict::Held : taken == sw::Taken::Repeat ? Verdict::Repeat : Verdict::Full;
    }
    decision.held = g_holder.Count();
    const bool holding = decision.verdict == Verdict::Held || decision.verdict == Verdict::Repeat;
    g_last = {true, kind, word.value, word.user, now,
              decision.verdict == Verdict::Back          ? "the player back: the held \"left\" forgotten"
              : decision.verdict == Verdict::BackInOrder ? "the player back: RE5 got the held \"left\" first"
              : holding                                  ? "held"
              : removes                         ? "RE5 had it at once"
                                                : "RE5 keeps the member on it"};
    return decision;
}

void Say(sw::Kind kind, const Decision& decision) {
    char what[96];
    Describe(kind, decision.value, what, sizeof what);
    const unsigned session = static_cast<unsigned>(decision.session), held = static_cast<unsigned>(decision.held);
    switch (decision.verdict) {
        case Verdict::Held:
            RM_LOGW("online steam: Steam says %s; the partner's game spoke %u ms ago on RE5's session %08X: held (%u held); RE5 keeps "
                    "the partner while its game talks and gets Steam's word once it has been silent %u s",
                    what, decision.spoke, session, held, sw::kSilentMs / 1000);
            break;
        case Verdict::Repeat:
            break;  // said with the outcome (its count)
        case Verdict::Back:
            RM_LOGI("online steam: Steam says %s; its \"left\" was held and RE5 still has the player: both forgotten", what);
            break;
        case Verdict::BackInOrder:
            RM_LOGW("online steam: Steam says %s; its \"left\" was held and RE5 removed a member since: RE5 gets the \"left\" now, then "
                    "this", what);
            break;
        case Verdict::Full:
            RM_LOGW("online steam: Steam says %s; no room to hold it (%u held): RE5 has it now", what, held);
            break;
        case Verdict::NoTick:
            RM_LOGW("online steam: Steam says %s; the partner's game spoke %u ms ago but the mod's tick is not running: RE5 has it now",
                    what, decision.spoke);
            break;
        case Verdict::OtherObject:
            RM_LOGW("online steam: Steam says %s; its callback's object is not RE5's live session manager: RE5 has it now", what);
            break;
        case Verdict::NoPair:
            RM_LOGI("online steam: Steam says %s; no Rogue pair on RE5's session %08X: RE5 has it now", what, session);
            break;
        case Verdict::Silent:
            RM_LOGW("online steam: Steam says %s; the partner's game silent %u ms: RE5 has it now (the partner leaves the session)",
                    what, decision.spoke);
            break;
        case Verdict::Trip:
            RM_LOGW("online steam: Steam says %s; the partner's game spoke %u ms ago, but a trip between arenas is under way: RE5 has "
                    "it now (a partner who leaves while the next arena loads is gone, not held)", what, decision.spoke);
            break;
        case Verdict::Untouched: {
            bool say = kind == sw::Kind::LobbyUpdate;  // rare: joins and leaves
            if (!say) {
                std::lock_guard lock(g_mutex);
                say = g_p2pLinesLeft > 0 && g_p2pLinesLeft--;
            }
            if (say) RM_LOGI("online steam: Steam says %s; RE5 keeps the member on it (session %08X)", what, session);
            break;
        }
    }
}

void Handle(sw::Kind kind, void* self, const void* data, HandlerFn original) {
    Decision decision;
    try {
        decision = Decide(kind, self, data);
    } catch (...) {
        decision = {};  // RE5 has the word as before
    }
    const bool held = decision.verdict == Verdict::Held || decision.verdict == Verdict::Repeat || decision.verdict == Verdict::Back;
    try {
        Say(kind, decision);
    } catch (...) {
        // never unwind through Steam's callback
    }
    // The "left" RE5 never had, before the "entered" (the same object: the take-back matched this session's manager).
    if (decision.verdict == Verdict::BackInOrder && g_originalLobbyUpdate && decision.back.self == reinterpret_cast<std::uintptr_t>(self))
        g_originalLobbyUpdate(self, decision.back.data.data());
    if (!held && original) original(self, data);
}

void __fastcall LobbyUpdateDetour(void* self, void*, const void* data) {
    Handle(sw::Kind::LobbyUpdate, self, data, g_originalLobbyUpdate);
}
void __fastcall P2PFailDetour(void* self, void*, const void* data) {
    Handle(sw::Kind::P2PFail, self, data, g_originalP2PFail);
}

const char* EventName(std::uint32_t event) {
    switch (event) {
        case 1: case 2: return "result";
        case 3: return "network drop";
        case 4: return "create";
        case 5: return "search";
        case 6: return "join";
        case 7: return "join other";
        case 8: return "delete";
        case 10: return "inquire";
        case 0x0C: return "session drop";
        case 0x0D: return "drop other";
        case 0x0E: return "host change";
        case 0x0F: return "lock";
        case 0x10: return "leave";
        case 0x11: return "leave other";
        case 0x14: return "notify";
        case 0x15: return "notify other";
        case 0x16: return "kick";
        case 0x17: return "invite";
        case 0x18: return "match";
        case 0x19: return "match other";
        case 0x1A: return "entry";
        case 0x1B: return "entry other";
        case 0x1C: return "start";
        case 0x1E: return "terminate";
        case 0x1F: return "terminate other";
        case 0x20: return "end";
        case 0x23: return "p2p drop";
        case 0x24: return "p2p drop other";
        default: return "other";
    }
}
bool EndsSomeone(std::uint32_t event) {
    return event == 3 || event == 0x0C || event == 0x0D || event == 0x11 || event == 0x16 || event == 0x1F || event == 0x23 ||
           event == 0x24;
}
bool Quiet(std::uint32_t event) {  // pings and the ones RE5 itself ignores
    return event == 9 || event == 0x0B || event == 0x12 || event == 0x13 || event == 0x21 || event == 0x22 || event == 0x25 ||
           event == 0x26 || event == 0x1D;
}

void SayNetworkEvent(std::uint32_t event, std::uint32_t member, std::int32_t result, std::int32_t extra, const void* info,
                     void* network) {
    const bool ends = EndsSomeone(event);
    // RE5 removed the other member ("drop other", "leave other", "kick"): no pair's session any more until a new handshake. Not
    // on this PC's own drops (its session changes anyway) nor "terminate other", which may come at an arena's end.
    if (event == 0x0D || event == 0x11 || event == 0x16) {
        ++g_removals;
        netprobe::ForgetPair();
    }
    if (!ends && Quiet(event)) return;
    {
        // The same event for the same member again within 2 s: counted, said with the next one that differs.
        static std::uint32_t lastEvent = 0, lastMember = 0, repeats = 0;
        static DWORD lastAt = 0;
        const DWORD at = GetTickCount();
        std::lock_guard lock(g_mutex);
        if (event == lastEvent && member == lastMember && at - lastAt < 2000) {
            ++repeats;
            lastAt = at;
            return;
        }
        if (repeats) RM_LOGI("online event: the one before came %u time(s) more", repeats);
        lastEvent = event;
        lastMember = member;
        lastAt = at;
        repeats = 0;
        if (!ends) {
            if (g_eventLinesLeft <= 0) return;
            --g_eventLinesLeft;
        }
    }
    std::uint32_t error[3] = {};
    if (info && (result < 0 || ends)) SafeCopy(error, reinterpret_cast<std::uintptr_t>(info), sizeof error);
    const auto object = reinterpret_cast<std::uintptr_t>(network);
    const int own = object ? ReadOr<std::uint8_t>(object + 0x58, 0xFF) : -1;
    const int host = object ? ReadOr<std::uint8_t>(object + 0x59, 0xFF) : -1;
    const DWORD now = GetTickCount();
    const DWORD spoke = netprobe::PartnerWordAt();  // no lock: RE5 may raise an event anywhere
    if (ends) {
        RM_LOGW("online event: RE5's network says \"%s\" (0x%02X) for member %u (this PC %d, the host %d), result 0x%08X, extra %d, "
                "error 0x%08X 0x%08X 0x%08X; the partner's game spoke %s; Steam's last word on a player: %s",
                EventName(event), event, member & 0xFF, own, host, static_cast<unsigned>(result), extra, error[0], error[1], error[2],
                spoke ? (std::to_string(now - spoke) + " ms ago").c_str() : "never", LastWordText().c_str());
    } else {
        char failed[48] = "";
        if (result < 0) std::snprintf(failed, sizeof failed, ", error 0x%08X 0x%08X 0x%08X", error[0], error[1], error[2]);
        RM_LOGI("online event: RE5's network says \"%s\" (0x%02X) for member %u (this PC %d, the host %d), result 0x%08X%s",
                EventName(event), event, member & 0xFF, own, host, static_cast<unsigned>(result), failed);
    }
}

// RE5's verdict on the host's member list as a match starts ("match" 0x18, "match other" 0x19), and why (match_check.h): read
// after RE5's handler has judged it. 2026-12-23 (lobby 109775244189015183): the guest's game got "match other" and left the
// session 34 ms later as the next arena loaded; nothing said whether its list or a seat was refused.
void SayMatch(std::uint32_t event, std::int32_t result, std::int32_t extra, const void* info, void* network, std::int32_t before) {
    const auto object = reinterpret_cast<std::uintptr_t>(network);
    if (!object) return;
    namespace mc = match_check;
    mc::View v;
    v.result = result;
    v.count = extra;
    const int count = mc::Count(v);
    // A failed event's info is its error, not a list (the handler stores the result and reads nothing).
    if (result >= 0 && info && count > 0) SafeCopy(v.list.data(), reinterpret_cast<std::uintptr_t>(info), static_cast<std::size_t>(count));
    v.own = ReadOr<std::uint8_t>(object + 0x58, 0xFF);
    v.before = before;
    const auto gw = ReadOr<std::uintptr_t>(ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0) + re5::off::kGameWork, 0);
    if (gw) {
        v.mode = ReadOr<std::int32_t>(gw + 0x58, -1);
        for (std::size_t i = 0; i < mc::kSeats; ++i) {
            v.seatState[i] = ReadOr<std::int32_t>(gw + 0x620 + i * 4, -1);
            v.seatKind[i] = ReadOr<std::int32_t>(gw + re5::off::kGameWorkSeatKind + i * 4, -1);
        }
    }
    for (std::size_t m = 0; m < mc::kMembers; ++m) v.seatByte[m] = ReadOr<std::uint8_t>(object + m * 0x70 + 0xA4, 0);
    const std::int32_t verdict = ReadOr<std::int32_t>(object + 0x12C4, 0);
    if (verdict < 0) g_matchRefusedAt = std::max<DWORD>(GetTickCount(), 1);
    {
        std::lock_guard lock(g_mutex);
        if (g_matchLinesLeft <= 0) return;
        --g_matchLinesLeft;
    }
    const mc::Judgement j = mc::Judge(v);
    const std::string why = j.verdict == verdict ? mc::Reason(j, v)
                                                 : "the check here says " + std::to_string(j.verdict) + ", " + mc::Reason(j, v);
    if (verdict == 1)
        RM_LOGI("online match: RE5's \"%s\" (0x%02X), result 0x%08X: %s; RE5's verdict 1 (%s)", EventName(event), event,
                static_cast<unsigned>(result), mc::Facts(v).c_str(), why.c_str());
    else
        RM_LOGW("online match: RE5's \"%s\" (0x%02X), result 0x%08X: %s; RE5's verdict %d (%s): RE5's lobby gives the match up (its error 0x12)",
                EventName(event), event, static_cast<unsigned>(result), mc::Facts(v).c_str(), static_cast<int>(verdict), why.c_str());
}

std::uint32_t __cdecl NetworkEventDetour(std::uint32_t event, std::uint32_t member, std::int32_t result, std::int32_t extra,
                                         const void* info, void* network) {
    try {
        SayNetworkEvent(event, member, result, extra, info, network);
    } catch (...) {
        // a log line only
    }
    const bool match = (event == 0x18 || event == 0x19) && network;
    const std::int32_t before = match ? ReadOr<std::int32_t>(reinterpret_cast<std::uintptr_t>(network) + 0x12C4, 0) : 0;
    const std::uint32_t answer = g_originalNetworkEvent(event, member, result, extra, info, network);
    if (match) {
        try {
            SayMatch(event, result, extra, info, network, before);
        } catch (...) {
            // a log line only
        }
    }
    return answer;
}

// This PC's Steam and Steam's servers: 1 logged on, 0 not, -1 not known (-2 faulted).
std::atomic<bool> g_logonFaulted{false};
int CallLoggedOn(SteamUserFn steamUser) {
    __try {
        void* user = steamUser();
        if (!user) return -1;
        const auto table = *reinterpret_cast<void***>(user);
        return reinterpret_cast<LoggedOnFn>(table[1])(user) ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -2;
    }
}
int SteamLoggedOn() {
    if (g_logonFaulted.load()) return -1;
    static SteamUserFn steamUser = nullptr;
    static bool looked = false;
    if (!looked) {
        looked = true;
        const auto address = ReadOr<std::uintptr_t>(kSteamUserImport, 0);
        HMODULE module = nullptr;
        if (address && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                          reinterpret_cast<LPCWSTR>(address), &module) && module)
            steamUser = reinterpret_cast<SteamUserFn>(address);
        else
            RM_LOGW("online steam: RE5's SteamUser import is not in a loaded module; this PC's Steam connection is not watched");
    }
    if (!steamUser) return -1;
    const int on = CallLoggedOn(steamUser);
    if (on == -2) {
        g_logonFaulted = true;
        RM_LOGE("online steam: Steam's BLoggedOn faulted; this PC's Steam connection is no longer watched");
        return -1;
    }
    return on;
}

DWORD g_nextLogonPoll = 0;  // 0: at once
int g_logon = -1;           // the last answer in this online session (-1: none yet)
DWORD g_logonLostAt = 0;

void WatchSteamLogon(DWORD now) {
    if (g_nextLogonPoll && static_cast<std::int32_t>(now - g_nextLogonPoll) < 0) return;
    g_nextLogonPoll = std::max<DWORD>(now + 1000, 1);
    if (!netprobe::LiveSessionHandle()) {
        g_logon = -1;  // the next online session says its first answer
        return;
    }
    const int on = SteamLoggedOn();
    if (on < 0 || on == g_logon) return;
    if (g_logon < 0) {
        if (on)
            RM_LOGI("online steam: this PC's Steam is logged on to Steam's servers (an online session began)");
        else
            RM_LOGW("online steam: this PC's Steam is NOT logged on to Steam's servers in an online session");
        if (!on) g_logonLostAt = now;
    } else if (!on) {
        g_logonLostAt = now;
        RM_LOGW("online steam: this PC's Steam lost its connection to Steam's servers (the partner's Steam may say this player is "
                "gone; the partner's game keeps this one while the two games still talk)");
    } else {
        RM_LOGI("online steam: this PC's Steam is back on Steam's servers after about %u s", (now - g_logonLostAt + 500) / 1000);
    }
    g_logon = on;
}

DWORD g_noSessionSince = 0;  // the tick's own (game thread)

void TickHeld(DWORD now, const netprobe::PartnerWord& partner) {
    {
        std::lock_guard lock(g_mutex);
        if (!g_holder.Count()) return;
    }
    // No session read now: judge nothing (RE5's handler must not run on an object not seen alive), forget after 2 s of it.
    if (!partner.session) {
        if (!g_noSessionSince) g_noSessionSince = now;
        if (now - g_noSessionSince < 2000) return;
        std::size_t forgotten = 0;
        {
            std::lock_guard lock(g_mutex);
            forgotten = g_holder.Count();
            g_holder.Clear();
            if (sw::Removes(g_last.kind, g_last.value)) g_last.outcome = "forgotten with RE5's session";
        }
        g_noSessionSince = 0;
        RM_LOGI("online steam: forgot %u held word(s) of Steam's: RE5 has had no session for 2 s", static_cast<unsigned>(forgotten));
        return;
    }
    g_noSessionSince = 0;
    std::array<sw::Word, sw::Holder::kMost> words{};
    std::array<sw::Step, sw::Holder::kMost> steps{};
    std::size_t count = 0;
    {
        std::lock_guard lock(g_mutex);
        g_holder.Tick(
            now, partner.at,
            [&](const sw::Word& word) {
                return partner.session && word.session == partner.session && word.self == partner.manager &&
                       ReadOr<std::uintptr_t>(word.self, 0) == word.table;
            },
            [&](const sw::Word& word, sw::Step step) {
                if (count < words.size()) {
                    words[count] = word;
                    steps[count++] = step;
                }
            });
        for (std::size_t i = 0; i < count; ++i) {
            if (words[i].kind != g_last.kind || words[i].user != g_last.user || !sw::Removes(g_last.kind, g_last.value)) continue;
            g_last.outcome = steps[i] == sw::Step::Keep     ? "held, the partner kept: its game spoke after it"
                             : steps[i] == sw::Step::PassOn ? "passed to RE5 once the partner's game fell silent"
                                                            : "forgotten with RE5's session";
        }
    }
    for (std::size_t i = 0; i < count; ++i) {
        const sw::Word& word = words[i];
        char what[96];
        Describe(word.kind, word.value, what, sizeof what);
        const unsigned held = static_cast<unsigned>(now - word.at);
        switch (steps[i]) {
            case sw::Step::Keep:
                RM_LOGI("online steam: kept the partner: its game spoke %u ms after Steam said %s (said %u time(s) more meanwhile); "
                        "the session goes on, the word stays held while the partner's game talks",
                        static_cast<unsigned>(partner.at - word.at), what, static_cast<unsigned>(word.repeats));
                break;
            case sw::Step::PassOn: {
                RM_LOGW("online steam: RE5 gets Steam's word now (%s, held %u ms, said %u time(s) more, %s): the partner's game %s",
                        what, held, static_cast<unsigned>(word.repeats), word.kept ? "kept a while" : "never kept",
                        partner.at ? ("silent " + std::to_string(now - partner.at) + " ms").c_str() : "never spoke");
                const HandlerFn handler = word.kind == sw::Kind::LobbyUpdate ? g_originalLobbyUpdate : g_originalP2PFail;
                if (handler && !CallHandler(handler, reinterpret_cast<void*>(word.self), word.data.data()))
                    RM_LOGE("online steam: RE5's handler faulted on the held word (%s)", what);
                break;
            }
            case sw::Step::Forget:
                RM_LOGI("online steam: forgot Steam's word (%s, held %u ms): RE5's session is gone or another one", what, held);
                break;
            case sw::Step::Wait:
                break;
        }
    }
}

}  // namespace

bool Install() {
    std::string lobbyBytes, p2pBytes, eventBytes;
    const bool lobby = BytesMatch(kFnOnLobbyChatUpdate, kLobbyChatUpdateBytes, &lobbyBytes);
    const bool p2p = BytesMatch(kFnOnP2PSessionConnectFail, kP2PSessionConnectFailBytes, &p2pBytes);
    if (!lobby || !p2p) {
        RM_LOGW("online steam: RE5's Steam callbacks are not the Steam build's (0x00414420: %s; 0x00414650: %s): another mod may have "
                "changed them; Steam's word on a player reaches RE5 as before", lobby ? "as expected" : lobbyBytes.c_str(),
                p2p ? "as expected" : p2pBytes.c_str());
        return false;
    }
    struct Hook {
        std::uintptr_t address;
        void* detour;
        void** original;
    } hooks[] = {
        {kFnOnLobbyChatUpdate, reinterpret_cast<void*>(&LobbyUpdateDetour), reinterpret_cast<void**>(&g_originalLobbyUpdate)},
        {kFnOnP2PSessionConnectFail, reinterpret_cast<void*>(&P2PFailDetour), reinterpret_cast<void**>(&g_originalP2PFail)},
    };
    std::size_t created = 0;
    for (const auto& hook : hooks) {
        auto* target = reinterpret_cast<void*>(hook.address);
        MH_STATUS status = CreateHookWaiting(target, hook.detour, hook.original);
        if (status == MH_OK) {
            status = MH_QueueEnableHook(target);
            if (status != MH_OK) MH_RemoveHook(target);
        }
        if (status != MH_OK) {
            RM_LOGW("online steam: the hook on %08X failed (%s); Steam's word on a player reaches RE5 as before",
                    static_cast<unsigned>(hook.address), MH_StatusToString(status));
            for (std::size_t i = 0; i < created; ++i) MH_RemoveHook(reinterpret_cast<void*>(hooks[i].address));
            g_originalLobbyUpdate = g_originalP2PFail = nullptr;
            return false;
        }
        ++created;
    }
    g_installed = true;
    // RE5's network events: a log line each, nothing changed; the Steam word works without it.
    bool events = BytesMatch(kFnNetworkEvent, kNetworkEventBytes, &eventBytes);
    if (events) {
        auto* target = reinterpret_cast<void*>(kFnNetworkEvent);
        events = CreateHookWaiting(target, reinterpret_cast<void*>(&NetworkEventDetour), reinterpret_cast<void**>(&g_originalNetworkEvent)) ==
                 MH_OK;
        if (events && MH_QueueEnableHook(target) != MH_OK) {
            MH_RemoveHook(target);
            events = false;
        }
        if (!events) g_originalNetworkEvent = nullptr;
    }
    RM_LOGI("online steam: Steam's lobby updates and P2P failures queued (a partner whose game still talks is kept); RE5's network "
            "events %s",
            events ? "logged" : eventBytes.empty() ? "not logged (the hook failed)" : ("not logged (0x00798E70: " + eventBytes + ")").c_str());
    return true;
}

namespace {

DWORD g_nextAlive = 0;            // 0: at once
std::uintptr_t g_aliveSession = 0;  // the session whose first "still here" was said

// Each second while a Rogue pair shares RE5's session: "still here" to the partner (net_probe's "RMV1"), so the screens between
// arenas are not silence to the partner's PC.
void SayAlive(DWORD now, const netprobe::PartnerWord& partner) {
    if (g_nextAlive && static_cast<std::int32_t>(now - g_nextAlive) < 0) return;
    g_nextAlive = std::max<DWORD>(now + 1000, 1);
    if (!partner.paired || !partner.session) return;
    if (netprobe::SendAlive() && g_aliveSession != partner.session) {
        g_aliveSession = partner.session;
        RM_LOGI("online steam: this PC says \"still here\" to the partner each second while the pair shares RE5's session %08X",
                static_cast<unsigned>(partner.session));
    }
}

}  // namespace

void Tick() {
    if (!g_installed.load(std::memory_order_relaxed)) return;
    try {
        const DWORD now = std::max<DWORD>(GetTickCount(), 1);
        g_tickAt = now;
        WatchSteamLogon(now);
        const auto partner = netprobe::LastPartnerWord();  // never under g_mutex
        SayAlive(now, partner);
        TickHeld(now, partner);
    } catch (...) {
        // a held word stays held until the next tick
    }
}

bool MatchRefusedWithin(std::uint32_t ms) {
    const DWORD at = g_matchRefusedAt.load();
    return at && GetTickCount() - at <= ms;
}

std::uint32_t Removals() { return g_removals.load(); }

std::string LastWordText() {
    std::lock_guard lock(g_mutex);
    if (!g_last.any) return "none";
    char what[96], text[256];
    Describe(g_last.kind, g_last.value, what, sizeof what);
    std::snprintf(text, sizeof text, "%s %lu ms ago, %s", what, static_cast<unsigned long>(GetTickCount() - g_last.at), g_last.outcome);
    return text;
}

}  // namespace rmre5::steamword
