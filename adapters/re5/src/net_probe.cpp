#include "net_probe.h"

#include "hook_create.h"

#include <windows.h>
#include <bcrypt.h>

#include <array>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "MinHook.h"
#include "engine.h"
#include "log.h"
#include "memory.h"
#include "online_handshake_codec.h"
#include "online_intermission_codec.h"
#include "online_lobby_gate.h"
#include "online_transport.h"
#include "re5_layout.h"
#include "steam_word.h"

extern "C" void* g_RmNetProbeOriginal = nullptr;
extern "C" void __cdecl RmNetProbeCaptureManager(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size);
extern "C" void __cdecl RmNetProbeReceivePing(std::uintptr_t manager, const std::uint8_t* bytes,
                                                std::uint32_t size);

namespace rmre5::netprobe {
namespace {

constexpr std::uintptr_t kManagerSession = 0x0C;
constexpr std::uintptr_t kManagerLocalMember = 0x13190;
constexpr std::uintptr_t kSessionSendCustomMessage = 0x4C;
constexpr std::uint8_t kProbeMessageKind = 15;  // currently unknown to the native parser
constexpr std::uint16_t kProbeProtocol = 1;
constexpr std::size_t kPingSize = 8;
// Protocol 3 uses fresh challenges and echoes. Kind 15/protocol 1 remains the legacy ping.
constexpr std::uint16_t kHandshakeProtocol = 3;
static_assert(wire::kPacketSize == 152 && wire::GroupPacket{}.size() == 156);
constexpr std::uint16_t kArenaProtocol = 4;
constexpr std::uint16_t kInventoryProtocol = 5;
constexpr std::uint16_t kRewardProtocol = 6;
constexpr std::uint16_t kSelectionProtocol = 7;
constexpr std::uint16_t kIntermissionProtocol = 8;
constexpr std::uint16_t kChestProtocol = 9;
constexpr std::uint16_t kSpecialsProtocol = 10;  // M11b B6: the guest's special uses (online_specials_codec.h)
constexpr std::uint16_t kRunCardProtocol = online_runcard::kProtocol;  // the RUN card online (online_run_card.h, 2026-12-09)
constexpr std::uint16_t kLobbyHelloProtocol = online_lobby_gate::kProtocol;  // the Rogue lobby's hello (2026-12-10)
constexpr std::uint16_t kBonusProtocol = online_bonus::kProtocol;  // Bonus Time's hourglasses and card (online_bonus.h, 2026-12-17)
static_assert(online_bonus::kProtocol == 22 && online_bonus::kPacketSize == 192, "Update the native bonus packet check as well");
constexpr std::uint16_t kSupplyProtocol = online_supply::kProtocol;  // supply crates online (online_supply.h, 2026-12-19)
static_assert(online_supply::kProtocol == 23 && online_supply::kPacketSize == 64, "Update the native supply packet check as well");
constexpr std::uint16_t kStuckProtocol = online_stuck::kProtocol;  // an arena that does not start (online_stuck.h, 2026-12-20)
constexpr std::uint16_t kDroneProtocol = droneview::kProtocol;  // the downed player's pings (drone_view.h, 2026-12-23)
static_assert(droneview::kProtocol == 26 && droneview::kPacketSize == 52, "Update the native drone ping check as well");
constexpr std::uint16_t kDronePoseProtocol = dronefly::kProtocol;  // the downed player's drone (drone_flight.h, 2026-12-25)
static_assert(dronefly::kProtocol == 27 && dronefly::kPacketSize == 92, "Update the native drone pose check as well");
constexpr std::uint16_t kNemesisProtocol = online_nemesis::kProtocol;  // Nemesis' fight, the host's (online_nemesis.h, 2026-12-25)
static_assert(online_nemesis::kProtocol == 28 && online_nemesis::kPacketSize == 80, "Update the native Nemesis packet check as well");
constexpr std::uint16_t kGunWireProtocol = online_gunwire::kProtocol;  // guns as solo shows them, the host's (online_gun_wire.h, 2026-12-28)
static_assert(online_gunwire::kProtocol == 33 && online_gunwire::kPacketSize == 240, "Update the native gun wire packet check as well");
constexpr std::uint16_t kTauntProtocol = tauntset::kProtocol;  // the taunt a provoke plays (taunt_set.h, 2026-12-29)
static_assert(tauntset::kProtocol == 34 && tauntset::kPacketSize == 64, "Update the native taunt packet check as well");
// "Still here", each second while a Rogue pair shares RE5's session (steam_word.cpp, 2026-12-23): between arenas the two games
// say little else for a while, and Steam's word that the partner is gone is weighed against their silence.
constexpr std::uint16_t kAliveProtocol = 25;
constexpr std::size_t kAliveSize = 12;
constexpr std::uint32_t kAliveMagic = 0x31564D52;  // "RMV1"
static_assert(online_stuck::kProtocol == 24 && online_stuck::kPacketSize == 64, "Update the native stuck arena packet check as well");
static_assert(online_lobby_gate::kProtocol == 21 && online_lobby_gate::kPacketSize == 40, "Update the native lobby hello check as well");
static_assert(online_runcard::kProtocol == 20 && online_runcard::kPacketSize == 80, "Update the native run card packet check as well");
static_assert(online_chest::Packet{}.size() == 88, "Update the native chest packet check as well");
// The two messages that grow with the online fight: their sizes as the hook's assembly compares them (RmNetProbeCustomMessageDetour,
// below; it takes a macro's number, not a constant's name), held to the packets' own here. A message whose size the hook does not
// know goes to the game and never to the partner's mod (2026-12-21: the skills' cues made both longer, the hook still had 520 and 384).
#define RM_NATIVE_ARENA_SIZE 652
#define RM_NATIVE_GROUP_ARENA_SIZE 736
static_assert(arena_wire::kGroupPacketSize == RM_NATIVE_GROUP_ARENA_SIZE);
static_assert(online_wire::kPulseShare == arena_wire::kPacketSize + arena_wire::kGroupPacketSize + 2 * online_wire::kQueued);
#define RM_NATIVE_SPECIALS_SIZE 404
static_assert(arena_wire::kPacketSize == RM_NATIVE_ARENA_SIZE, "RM_NATIVE_ARENA_SIZE is what the hook compares: set it to the new size");
static_assert(online_specials::kPacketSize == RM_NATIVE_SPECIALS_SIZE, "RM_NATIVE_SPECIALS_SIZE is what the hook compares: set it to the new size");
static_assert(online_reward::parts::kSize == 524, "Update the native reward packet check as well");
static_assert(online_selection::kPacketSize == 464, "Update the native selection packet check as well");
static_assert(online_intermission::wire::kPacketSize == 576, "Update the native intermission packet check as well");
constexpr DWORD kHandshakeTimeoutMs = 30000;
constexpr DWORD kHeartbeatTimeoutMs = 12000;
constexpr DWORD kArenaHeartbeatMs = 5000;
constexpr std::uintptr_t kGameFacadeVtable = 0x00F5F8B8;
constexpr std::uintptr_t kSteamTransportVtable = 0x010A5B88;

std::atomic<std::uintptr_t> g_manager{0};
std::atomic<std::uint32_t> g_nonce{1};
std::mutex g_statusMutex;
Status g_status;
online::Identity g_identity;
std::uintptr_t g_handshakeManager = 0;
std::uintptr_t g_handshakeSession = 0;
std::atomic<std::uintptr_t> g_failedTransport{0};
DWORD g_handshakeStarted = 0;
bool g_handshakeArmed = false;

struct ArenaExchange {
    bool armed = false;
    bool host = false;
    std::uintptr_t manager = 0;
    std::uintptr_t session = 0;
    std::uint8_t localSlot = 0xFF;
    std::uint8_t peerSlot = 0xFF;
    std::uint64_t localChallenge = 0;
    std::uint64_t peerChallenge = 0;
    std::uint32_t localReadySequence = 0;
    std::uint64_t peerReturnEpoch = 0;
    bool peerRematch = false;
    bool localReady = false;
    bool peerReady = false;
    DWORD localReadyAt = 0;
    DWORD peerReadyAt = 0;
    DWORD snapshotAt = 0;
    arena_wire::ReplayWindow sent;
    arena_wire::ReplayWindow received;
    std::optional<arena_wire::Message> nextArena;
    DWORD nextArenaAt = 0;
    // What the partner's PC holds of the new enemies, from its readiness pulses (2026-12-23, desk new-enemies-online).
    std::optional<online_new_enemies::Extras> peerLoads;
    std::uint32_t peerLoadsSerial = 0;  // counted on with each pulse that carried them
};
// What this PC holds of them, set by the game thread (SetLocalEnemyLoads) and sent with each readiness pulse.
std::optional<online_new_enemies::Extras> g_localEnemyLoads;

struct InventoryExchange {
    bool armed = false;
    bool host = false;
    std::uint64_t epoch = 0;
    std::optional<online_inventory::Sender> sender;
    std::optional<online_inventory::Receiver> receiver;
    std::optional<online_inventory::Message> pendingCommand;
    std::optional<online_inventory::Message> lastAck;
    std::optional<online_inventory::Sender> snapshotSender;
    std::optional<online_inventory::Receiver> snapshotReceiver;
    std::optional<online_inventory::Message> pendingSnapshot;
    std::optional<online_inventory::Message> snapshotAck;
};

struct RewardExchange {
    bool armed = false;
    bool host = false;
    std::uint64_t epoch = 0;
    std::optional<online_reward::Host> hostState;
    std::optional<online_reward::Guest> guestState;
    std::optional<online_reward::Message> offer;
    std::optional<online_reward::Message> pendingChoice;
    std::optional<online_reward::Message> response;
    std::optional<online_reward::ResultsHost> resultsHost;
    std::optional<online_reward::ResultsGuest> resultsGuest;
    std::optional<online_reward::Message> pendingResultsReady;
    std::optional<online_reward::Message> resultsAck;
    online_reward::parts::Joiner heard;  // the partner's packet, put together from its parts
};

struct SelectionExchange {
    bool armed = false;
    bool host = false;
    std::uint64_t epoch = 0;
    std::optional<online_selection::Sender> sender;
    std::optional<online_selection::Receiver> receiver;
    std::optional<online_selection::Message> pending;
    std::optional<online_selection::Message> ack;
};

struct IntermissionExchange {
    bool armed = false;
    bool host = false;
    std::uint64_t epoch = 0;
    online_intermission::wire::ViewInbox views;
    online_intermission::wire::ActionInbox actions;
    std::optional<online_intermission::View> sentView;
    std::optional<online_intermission::Action> sentAction;
    // In place (2026-12-20): `= {}` built a whole exchange on the stack first, 17 KB with format 12's view.
    void Reset() {
        armed = false;
        host = false;
        epoch = 0;
        views.Clear();
        actions.Clear();
        sentView.reset();
        sentAction.reset();
    }
};
// The partner's last hello in the Rogue lobby (online_lobby_gate.h, 2026-12-10, the 9 Dec tester logs): when it came
// (GetTickCount, 0 none) and what it said. g_statusMutex.
LobbyHelloHeard g_lobbyHello;
std::array<LobbyHelloHeard, 16> g_lobbyHellos{};

// One complete exchange per guest, including fragment assembly, retry state and receipts. These are large
// (especially the shop inbox). Keep them in static storage and reset individual streams in place.
struct PeerLink {
    HandshakeStatus handshake{};
    std::uint64_t localChallenge{};
    std::uint64_t peerChallenge{};
    DWORD handshakeLastReceived{};
    ArenaExchange arena{};
    InventoryExchange inventory{};
    RewardExchange reward{};
    SelectionExchange selection{};
    IntermissionExchange intermission{};
    online_chest::Exchange chests{};
    online_specials::Inbox specialsIn{};
    online_runcard::Inbox runCardIn{};
    online_bonus::Inbox bonusIn{};
    online_supply::Inbox supplyIn{};
    std::array<tauntset::Inbox, 4> tauntIn{};
    std::array<DWORD, 4> tauntInAt{};
    std::array<droneview::Inbox, 4> droneIn{};
    std::array<dronefly::Inbox, 4> dronePoseIn{};
    std::array<DWORD, 4> dronePoseAt{};
    online_nemesis::Inbox nemesisIn{};
    online_gunwire::Inbox gunWireIn{};
    online_stuck::Inbox stuckIn{};
    online_wire::Gate sendGate{};
    dronefly::PoseTimers poseTimers;
};
std::array<PeerLink, online_roster::kMaxPeers> g_links;
PeerLink& Link() { return g_links[static_cast<std::size_t>(CurrentPeer())]; }
online_roster::Group g_group; // g_statusMutex, fixed until ResetHandshake
std::atomic<int> g_groupSize{2};

template<class F> bool EachPeer(F&& action) {
    const auto group = CurrentGroup();
    bool all = true;
    for (int p = 0; p < group.Peers(); ++p) {
        PeerScope select(p);
        if (!action()) all = false;
    }
    return all;
}

void ResetArenaStreamsLocked() {
    Link().inventory = {}; Link().reward = {}; Link().selection = {}; Link().intermission.Reset(); Link().chests = {}; Link().specialsIn = {}; Link().runCardIn = {};
    Link().bonusIn = {};
    Link().supplyIn = {};
    Link().tauntIn = {};
    Link().tauntInAt = {};
    Link().droneIn = {};
    Link().dronePoseIn = {};
    Link().dronePoseAt = {};
    Link().nemesisIn = {};
    Link().gunWireIn = {};
}
void ResetArenaLocked() { Link().arena = {}; ResetArenaStreamsLocked(); }

void ClearHandshakeLocked() {
    g_failedTransport = 0;
    g_group = {};
    g_groupSize = 2;
    g_identity = {};
    g_handshakeArmed = false;
    g_handshakeManager = g_handshakeSession = g_handshakeStarted = 0;
    for (int p = 0; p < online_roster::kMaxPeers; ++p) {
        PeerScope select(p);
        ResetArenaLocked();
        Link().stuckIn = {};
        Link().handshake = {};
        Link().localChallenge = Link().peerChallenge = 0;
        Link().handshakeLastReceived = 0;
        Link().poseTimers = {};
        Link().sendGate = {};
    }
}

// One line when the pair's connection is lost, with what RE5 itself said of it (g_statusMutex held).
void SayConnectionLostLocked(const char* what, bool liveNow, std::uintptr_t manager, std::uintptr_t session);

bool IsGameCode(std::uintptr_t address) {
    return address >= re5::kImageBase && address < re5::kImageBase + re5::kExpectedSizeOfImage;
}

struct LiveSession {
    std::uintptr_t manager = 0;
    std::uintptr_t session = 0;
    std::uintptr_t sendAddress = 0;
    std::uint8_t localMember = 0xFF;
};

// RE5's own custom messages as they come in (desk online-3: its session closed 4.4 s after arena 1's clear on 2026-12-20 and no
// log line said who ended it): the last one that ends a session (kind 8, TerminateSession) and the last of any kind.
constexpr std::uint8_t kNativeTerminateSession = 8;
std::atomic<DWORD> g_nativeTerminateAt{0}, g_nativeMessageAt{0};
std::atomic<int> g_nativeMessageKind{-1};

// Any message from the partner's game, RE5's own or ours (2026-12-23, MrPatriot's report: Steam said the guest was gone while
// its game still talked; steam_word.cpp weighs Steam's word against this).
std::atomic<DWORD> g_partnerWordAt{0};
std::atomic<std::uintptr_t> g_partnerWordManager{0};
// The last session on which the two games' handshake was compatible: it outlives each arena's handshake, which is cleared
// between arenas while RE5's session goes on. Forgotten when RE5's session is another one, none for 2 s, or RE5 ends a member
// (ForgetPair). Atomics: RE5 may raise its network events while this module holds g_statusMutex.
std::atomic<std::uintptr_t> g_pairedManager{0}, g_pairedSession{0};
std::atomic<DWORD> g_noLiveSince{0};

using SessionUpdateFn = void(__thiscall*)(std::uintptr_t);
SessionUpdateFn g_sessionUpdate = nullptr;

// Only touch a session already paired by Rogue. RE5 also dispatches through the connection
// during destruction, so never call its virtual destructor after the vtable has disappeared.
void __fastcall SessionUpdateDetour(std::uintptr_t session, void*) {
    const auto manager = g_pairedManager.load();
    if (session && manager && session == g_pairedSession.load() && ReadOr<std::uintptr_t>(manager + kManagerSession, 0) == session) {
        const unsigned lost = online_transport::DetachDeadConnections(session, SafeRead<std::uintptr_t>,
            [](std::uintptr_t entry, std::uintptr_t expected) {
                auto* slot = reinterpret_cast<void* volatile*>(entry);
                auto* connection = reinterpret_cast<void*>(expected);
                return InterlockedCompareExchangePointer(slot, nullptr, connection) == connection;
            });
        if (lost) {
            g_failedTransport = session;  // the existing session-loss path stops the arena and preserves the run
            RM_LOGE("online connection: session %08X lost connection table (slot mask %04X), stopping the exchange",
                    static_cast<unsigned>(session), lost);
        }
    }
    g_sessionUpdate(session);
}

void NoteNativeMessage(const std::uint8_t* bytes, std::uint32_t size) {
    std::uint8_t kind = 0;
    if (!bytes || size == 0 || !SafeRead(reinterpret_cast<std::uintptr_t>(bytes), kind) || kind == kProbeMessageKind) return;
    const DWORD now = std::max<DWORD>(GetTickCount(), 1);
    g_nativeMessageAt = now;
    g_nativeMessageKind = kind;
    if (kind == kNativeTerminateSession) g_nativeTerminateAt = now;
}

bool ReadLiveSession(LiveSession& live) {
    const auto facade = ReadOr<std::uintptr_t>(re5::addr::kNetworkManagerGlobal, 0);
    if (!facade || ReadOr<std::uintptr_t>(facade, 0) != kGameFacadeVtable) return false;
    const auto manager = ReadOr<std::uintptr_t>(facade + 0x38, 0);
    if (!manager || ReadOr<std::uintptr_t>(manager, 0) != kSteamTransportVtable) return false;
    std::uintptr_t session = 0, table = 0, send = 0;
    std::uint8_t local = 0xFF;
    if (!SafeRead(manager + kManagerSession, session) || session < 0x10000 || session == g_failedTransport.load() ||
        !SafeRead(session, table) || table < 0x10000 ||
        !SafeRead(table + kSessionSendCustomMessage, send) || !IsGameCode(send) ||
        !SafeRead(manager + kManagerLocalMember, local) || local >= 16) return false;
    live = {manager, session, send, local};
    return true;
}

// Read the same tables as steam_word's match check. Require the local member to agree with RE5's
// local player slot. Never reduce a partially populated group to a broadcast pair.
std::optional<online_roster::Group> ReadGroup(const LiveSession& live, bool lobbyHost = false) {
    const auto facade = ReadOr<std::uintptr_t>(re5::addr::kNetworkManagerGlobal, 0);
    const auto root = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
    const auto gw = root ? ReadOr<std::uintptr_t>(root + re5::off::kGameWork, 0) : 0;
    if (!gw || !facade || ReadOr<std::uintptr_t>(facade + 0x38, 0) != live.manager) return std::nullopt;
    match_check::View native;
    native.own = live.localMember;
    for (std::size_t m = 0; m < native.seatByte.size(); ++m)
        if (!SafeRead(facade + m * re5::off::kNetworkMemberStride + re5::off::kNetworkMemberSeat, native.seatByte[m])) return std::nullopt;
    for (std::size_t i = 0; i < native.seatState.size(); ++i)
        if (!SafeRead(gw + re5::off::kGameWorkSeatState + 4 * i, native.seatState[i])) return std::nullopt;
    // In the Mercenaries ready lobby the host is P1. Match setup writes +574/+578 later.
    if (lobbyHost) return online_roster::Match(native, 0, 0);
    return online_roster::Match(native, ReadOr<std::int32_t>(gw + re5::off::kGameHostSlot, -1),
                                ReadOr<std::int32_t>(gw + re5::off::kGameOwnSlot, -1));
}

// The game's directed sender (0x00417150) translates a manager member to a session slot via
// manager vtable +0x1A8 (0x00412B80). Resolve against the live table so a rejoin cannot leave
// a stale route. The session's own slot is the one RE5 excludes for -2 at 0x0041B093.
int TransportDestination(const LiveSession& live, const online_roster::Group& group, int peer) {
    online_transport::Table table;
    if (!group.Pair()) {
        if (!SafeRead(live.session + 0x50895, table.local)) return online_roster::kNowhere;
        for (std::size_t i = 0; i < table.slots.size(); ++i)
            if (!SafeRead(live.manager + 0xAD10 + i * 0x848, table.slots[i])) return online_roster::kNowhere;
    }
    return online_transport::Destination(group, peer, live.localMember, table);
}

// RE5's queue of messages for the partner (online_wire_limit.h): the fullest of its slots' (0x2170 apart in NetworkSession:
// the connection +0x508C4, the queue's size +0x50924, its bytes in use +0x50928).
struct SendQueue {
    std::uint32_t used = 0, capacity = 0;
};
SendQueue ReadSendQueue(std::uintptr_t session, int destination) {
    SendQueue fullest;
    for (std::uintptr_t slot = 0; session && slot < 16; ++slot) {
        if (destination >= 0 && slot != static_cast<std::uintptr_t>(destination)) continue;
        const std::uintptr_t at = session + slot * online_transport::kSlotStride;
        std::uint32_t connection = 0, capacity = 0, used = 0;
        if (!SafeRead(at + online_transport::kConnection, connection) || !connection || !SafeRead(at + 0x50924, capacity) ||
            !SafeRead(at + 0x50928, used) || capacity != 0x2000 || used > capacity) continue;
        if (!fullest.capacity || used > fullest.used) fullest = {used, capacity};
    }
    return fullest;
}

// Messages go to the peer's session slot for a group, or to -2 for a pair (vtable +0x4C), on the game thread. The size is
// checked when the mod is built: a bigger one would stop RE5's queue for good. A queue near its end takes no more of ours
// (false): RE5 drops the partner when it is full. Its sender says it again; one said once is Say::Last and has room of its own.

std::atomic<std::uint32_t> g_sendQueueSeen{0};  // the queue at our last message: RE5 empties it with the partner
std::atomic<DWORD> g_sendQueueSeenAt{0};

// What our messages to the partner were, kind by kind, over 10 s: said in one line when RE5's queue went past half its size
// in that time or one of ours waited (2026-12-25, the Deck on Wi-Fi as guest: the host's queue sat at 6-7 KB of 8 through
// arena 4's fight and RE5 dropped the partner at 14:25:35 with its game still talking; the log could not say which of our
// messages filled it). Each kind is named by its four letters (bytes 4-7) or its protocol (bytes 2-3). At most 90 lines.
struct SendTally {
    struct Kind {
        std::uint16_t protocol = 0;
        char name[5] = {};
        std::uint32_t sent = 0, held = 0, bytes = 0;
    };
    std::vector<Kind> kinds;
    DWORD since = 0;
    std::uint32_t queueMost = 0, capacity = 0;
    bool anyHeld = false;
    int lines = 0;
    std::mutex mutex;

    void Count(const std::uint8_t* bytes, std::size_t size, std::size_t count, bool room, const SendQueue& queue, DWORD now) {
        std::lock_guard lock(mutex);
        if (!since) since = now;
        if (queue.capacity) {
            capacity = queue.capacity;
            queueMost = std::max(queueMost, queue.used);
        }
        if (!room) anyHeld = true;
        for (std::size_t i = 0; i < count && bytes && size >= 8; ++i) {
            const std::uint8_t* at = bytes + i * size;
            const std::uint16_t protocol = static_cast<std::uint16_t>(at[2] | (at[3] << 8));
            auto it = std::find_if(kinds.begin(), kinds.end(), [&](const Kind& k) { return k.protocol == protocol; });
            if (it == kinds.end()) {
                Kind k;
                k.protocol = protocol;
                bool letters = true;
                for (int c = 0; c < 4; ++c) letters = letters && at[4 + c] >= 0x30 && at[4 + c] < 0x7F;
                if (letters) std::memcpy(k.name, at + 4, 4);
                else std::snprintf(k.name, sizeof(k.name), "p%u", static_cast<unsigned>(protocol % 1000));
                kinds.push_back(k);
                it = kinds.end() - 1;
            }
            ++(room ? it->sent : it->held);
            if (room) it->bytes += static_cast<std::uint32_t>(size);
        }
        if (now - since < 10000) return;
        if (lines < 90 && capacity && (anyHeld || queueMost > capacity / 2)) {
            ++lines;
            std::sort(kinds.begin(), kinds.end(), [](const Kind& a, const Kind& b) { return a.bytes > b.bytes; });
            std::string list;
            std::uint32_t total = 0;
            for (const Kind& k : kinds) {
                total += k.bytes;
                char one[64];
                std::snprintf(one, sizeof(one), "%s%s %ux%u B", list.empty() ? "" : ", ", k.name, k.sent,
                              k.sent ? k.bytes / k.sent : 0u);
                list += one;
                if (k.held) {
                    std::snprintf(one, sizeof(one), " (%u tries held)", k.held);
                    list += one;
                }
            }
            RM_LOGW("online send: our messages to the partner in the last %.0f s, RE5's queue at most %u of %u bytes: %u B/s, %s",
                    (now - since) / 1000.0, queueMost, capacity, static_cast<unsigned>(total * 1000ull / std::max<DWORD>(now - since, 1)),
                    list.c_str());
        }
        kinds.clear();
        since = now;
        queueMost = 0;
        anyHeld = false;
    }
};
SendTally g_sendTally;

bool SendToPartnerRaw(const LiveSession& live, const std::uint8_t* bytes, std::size_t size, std::size_t count, online_wire::Say say) {
    static DWORD saidAt = 0;
    static unsigned heldBack = 0;
    const int destination = TransportDestination(live, CurrentGroup(), CurrentPeer());
    if (destination == online_roster::kNowhere) return false;
    const SendQueue queue = ReadSendQueue(live.session, destination);
    // A directed route can disappear between reading the manager and reading the session.
    // An unreadable or corrupt queue must never be treated as unlimited space.
    if ((destination >= 0 && !queue.capacity) || live.session == g_failedTransport.load()) return false;
    const DWORD now = std::max<DWORD>(GetTickCount(), 1);
    if (queue.capacity) {
        g_sendQueueSeen = queue.used;
        g_sendQueueSeenAt = now;
    }
    const bool room = !queue.capacity || Link().sendGate.Takes(queue.used, queue.capacity, size, count, now, say);
    g_sendTally.Count(bytes, size, count, room, queue, now);
    if (!room) ++heldBack;
    if ((!room || queue.used > queue.capacity / 4 * 3) && (!saidAt || now - saidAt > 2000)) {
        saidAt = now;
        RM_LOGW("online send: RE5's queue to the partner holds %u of %u bytes (a slow or stuck link)%s; %u of our messages held back so far",
                queue.used, queue.capacity, room ? "" : ", this message waits", heldBack);
    }
    if (!room) return false;
    using SendCustomMessageFn = void(__thiscall*)(std::uintptr_t session, const void* data, unsigned size, int destination);
    const auto send = reinterpret_cast<SendCustomMessageFn>(live.sendAddress);
    for (std::size_t i = 0; i < count; ++i) send(live.session, bytes + i * size, static_cast<unsigned>(size), destination);
    return true;
}
template <std::size_t Size>
bool SendToPartner(const LiveSession& live, const std::array<std::uint8_t, Size>* packets, std::size_t count,
                   online_wire::Say say = online_wire::Say::Again) {
    static_assert(online_wire::Fits(Size), "longer than RE5's network ever sends (online_wire_limit.h): cut it into parts");
    static_assert(sizeof(std::array<std::uint8_t, Size>) == Size);
    return SendToPartnerRaw(live, packets->data(), Size, count, say);
}
template <std::size_t Size>
bool SendToPartner(const LiveSession& live, const std::array<std::uint8_t, Size>& packet, online_wire::Say say = online_wire::Say::Again) {
    return SendToPartner(live, &packet, 1, say);
}
bool SendRewardPacket(const LiveSession& live, const online_reward::Packet& packet) {
    const auto cuts = online_reward::parts::Cut(packet);
    return SendToPartner(live, cuts.parts.data(), cuts.count);
}

// These are the same native host/local fields used by RE5's enemy sender. The
// network member number in a custom message is self-reported, not authenticated.
bool ReadArenaRole(bool& localIsHost) {
    const auto root = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
    const auto gw = root ? ReadOr<std::uintptr_t>(root + re5::off::kGameWork, 0) : 0;
    if (!gw || ReadOr<std::uint8_t>(gw + 0x56C, 0) == 0 ||
        ReadOr<std::int32_t>(gw + re5::off::kGameWorkMercMode, -1) != 1) return false;
    const auto host = ReadOr<std::int32_t>(gw + re5::off::kGameHostSlot, -1);
    const auto local = ReadOr<std::int32_t>(gw + re5::off::kGameOwnSlot, -1);
    if (host < 0 || host >= 4 || local < 0 || local >= 4) return false;
    localIsHost = host == local;
    return true;
}

bool ArenaBoundLocked(const LiveSession& live, bool localIsHost, DWORD now) {
    return Link().arena.armed && g_handshakeArmed && Link().handshake.compatibility == Compatibility::Compatible &&
           Link().handshakeLastReceived && now - Link().handshakeLastReceived <= kHeartbeatTimeoutMs &&
           Link().arena.host == localIsHost && Link().arena.manager == live.manager && Link().arena.session == live.session &&
           Link().arena.localSlot == live.localMember && Link().arena.peerSlot == Link().handshake.peerSlot &&
           Link().arena.peerSlot < 16 && Link().arena.peerSlot != live.localMember &&
           Link().arena.localChallenge == Link().localChallenge && Link().arena.peerChallenge == Link().peerChallenge &&
           Link().localChallenge && Link().peerChallenge &&
           g_handshakeManager == live.manager && g_handshakeSession == live.session;
}

bool Recent(bool value, DWORD at, DWORD now) { return arena_wire::Fresh(value, at, now, kArenaHeartbeatMs); }

bool InventoryBoundLocked(const LiveSession& live, bool localHost, DWORD now) {
    if (!Link().inventory.armed || Link().inventory.host != localHost || !ArenaBoundLocked(live, localHost, now)) return false;
    const auto& window = localHost ? Link().arena.sent : Link().arena.received;
    return window.hasSnapshot && window.lastSnapshot.epoch == Link().inventory.epoch &&
           InventoryAllowedInPhase(window.lastSnapshot.phase) &&
           (localHost || now - Link().arena.snapshotAt <= kArenaHeartbeatMs);
}

bool RewardBoundLocked(const LiveSession& live, bool localHost, DWORD now) {
    if (!Link().reward.armed || Link().reward.host != localHost || !ArenaBoundLocked(live, localHost, now)) return false;
    const auto& window = localHost ? Link().arena.sent : Link().arena.received;
    return window.hasSnapshot && window.lastSnapshot.epoch == Link().reward.epoch &&
           RewardAllowedInPhase(window.lastSnapshot.phase) &&
           (localHost || now - Link().arena.snapshotAt <= kArenaHeartbeatMs);
}

bool SelectionBoundLocked(const LiveSession& live, bool localHost, DWORD now) {
    if (!Link().selection.armed || Link().selection.host != localHost || !ArenaBoundLocked(live, localHost, now)) return false;
    const auto& window = localHost ? Link().arena.sent : Link().arena.received;
    return window.hasSnapshot && window.lastSnapshot.epoch == Link().selection.epoch &&
           SelectionAllowedInPhase(window.lastSnapshot.phase) &&
           (localHost || now - Link().arena.snapshotAt <= kArenaHeartbeatMs);
}

bool IntermissionBoundLocked(const LiveSession& live, bool localHost, DWORD now) {
    if (!Link().intermission.armed || Link().intermission.host != localHost || !ArenaBoundLocked(live, localHost, now)) return false;
    const auto& window = localHost ? Link().arena.sent : Link().arena.received;
    return window.hasSnapshot && window.lastSnapshot.epoch == Link().intermission.epoch &&
           window.lastSnapshot.phase == ArenaPhase::Cleared &&
           (localHost || now - Link().arena.snapshotAt <= kArenaHeartbeatMs);
}

std::optional<online_inventory::Binding> ChestBindingLocked(const LiveSession& live, bool host, DWORD now) {
    if (!ArenaBoundLocked(live, host, now) || !Recent(Link().arena.peerReady, Link().arena.peerReadyAt, now) ||
        !Recent(Link().arena.localReady, Link().arena.localReadyAt, now)) return std::nullopt;
    const auto& window = host ? Link().arena.sent : Link().arena.received;
    if (!window.hasSnapshot || (!host && now - Link().arena.snapshotAt > kArenaHeartbeatMs) ||
        (window.lastSnapshot.phase != ArenaPhase::Active && window.lastSnapshot.phase != ArenaPhase::Cleared)) return std::nullopt;
    return online_inventory::Binding{Link().arena.localSlot, Link().arena.peerSlot, Link().arena.localChallenge,
                                     Link().arena.peerChallenge, window.lastSnapshot.epoch};
}

void ReceiveChest(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    online_chest::Packet packet{};
    LiveSession live;
    bool host = false;
    if (!bytes || size != packet.size() || !SafeCopy(packet.data(), reinterpret_cast<std::uintptr_t>(bytes), size) ||
        !ReadLiveSession(live) || live.manager != manager || !ReadArenaRole(host)) return;
    std::lock_guard lock(g_statusMutex);
    const auto binding = ChestBindingLocked(live, host, GetTickCount());
    if (!binding) return;
    if (host) {
        online_chest::Request request;
        if (online_chest::Decode(*binding, packet, request) &&
            (request.kind != online_chest::Kind::Finished || Link().arena.sent.lastSnapshot.phase == ArenaPhase::Cleared))
            Link().chests.Accept(request);
    } else {
        online_chest::State state;
        if (online_chest::Decode(*binding, packet, state)) Link().chests.Accept(state);
    }
}

// M11b B6: the guest's special uses, taken by the host while its arena runs (the chest messages' binding).
void ReceiveSpecials(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    online_specials::Packet packet{};
    LiveSession live;
    bool host = false;
    if (!bytes || size != packet.size() || !SafeCopy(packet.data(), reinterpret_cast<std::uintptr_t>(bytes), size) ||
        !ReadLiveSession(live) || live.manager != manager || !ReadArenaRole(host) || !host) return;
    std::lock_guard lock(g_statusMutex);
    const auto binding = ChestBindingLocked(live, host, GetTickCount());
    online_specials::Message message;
    if (binding && online_specials::Decode(*binding, packet, message)) Link().specialsIn.Accept(message);
}

// The RUN card online (2026-12-09): the partner's side, the host's view on the guest and the guest's asks on the host
// (the chest messages' binding; the direction must be the partner's).
void ReceiveRunCard(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    online_runcard::Packet packet{};
    LiveSession live;
    bool host = false;
    if (!bytes || size != packet.size() || !SafeCopy(packet.data(), reinterpret_cast<std::uintptr_t>(bytes), size) ||
        !ReadLiveSession(live) || live.manager != manager || !ReadArenaRole(host)) return;
    std::lock_guard lock(g_statusMutex);
    const auto binding = ChestBindingLocked(live, host, GetTickCount());
    online_runcard::Message message;
    if (binding && online_runcard::Decode(*binding, packet, message) && message.fromHost != host &&
        (!message.fromHost || message.host.players == g_group.players)) (void)Link().runCardIn.Accept(message);
}

// Supply crates online (2026-12-19): the partner's crate (the chest messages' binding; the direction must be the partner's).
void ReceiveSupply(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    online_supply::Packet packet{};
    LiveSession live;
    bool host = false;
    if (!bytes || size != packet.size() || !SafeCopy(packet.data(), reinterpret_cast<std::uintptr_t>(bytes), size) ||
        !ReadLiveSession(live) || live.manager != manager || !ReadArenaRole(host)) return;
    std::lock_guard lock(g_statusMutex);
    const auto binding = ChestBindingLocked(live, host, GetTickCount());
    online_supply::Message message;
    if (binding && online_supply::Decode(*binding, packet, message) && message.fromHost != host) (void)Link().supplyIn.Accept(message);
}

// Nemesis' fight (2026-12-25, online_nemesis.h): the host's, on the guest (the chest messages' binding; only the host sends it).
void ReceiveNemesis(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    online_nemesis::Packet packet{};
    LiveSession live;
    bool host = false;
    if (!bytes || size != packet.size() || !SafeCopy(packet.data(), reinterpret_cast<std::uintptr_t>(bytes), size) ||
        !ReadLiveSession(live) || live.manager != manager || !ReadArenaRole(host) || host) return;
    std::lock_guard lock(g_statusMutex);
    const auto binding = ChestBindingLocked(live, host, GetTickCount());
    online_nemesis::Message message;
    if (binding && online_nemesis::Decode(*binding, packet, message) && message.players == g_group.players)
        (void)Link().nemesisIn.Accept(message);
}

// Guns as solo shows them (2026-12-28, online_gun_wire.h): the host's, on the guest (the chest messages' binding; only the host
// sends it).
void ReceiveGunWire(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    online_gunwire::Packet packet{};
    LiveSession live;
    bool host = false;
    if (!bytes || size != packet.size() || !SafeCopy(packet.data(), reinterpret_cast<std::uintptr_t>(bytes), size) ||
        !ReadLiveSession(live) || live.manager != manager || !ReadArenaRole(host) || host) return;
    std::lock_guard lock(g_statusMutex);
    const auto binding = ChestBindingLocked(live, host, GetTickCount());
    online_gunwire::Message message;
    if (binding && online_gunwire::Decode(*binding, packet, message)) (void)Link().gunWireIn.Accept(message);
}

// The downed partner's ping (2026-12-23, drone_view.h): the chest messages' binding, the direction the partner's.
void ReceiveDrone(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    droneview::Packet packet{};
    LiveSession live;
    bool host = false;
    if (!bytes || size != packet.size() || !SafeCopy(packet.data(), reinterpret_cast<std::uintptr_t>(bytes), size) ||
        !ReadLiveSession(live) || live.manager != manager || !ReadArenaRole(host)) return;
    std::lock_guard lock(g_statusMutex);
    const auto binding = ChestBindingLocked(live, host, GetTickCount());
    droneview::Ping ping;
    if (!binding || !droneview::Decode(*binding, packet, ping) || ping.fromHost == host) return;
    const int seat = g_group.SignalSeat(host, CurrentPeer(), ping.relayedSeat);
    if (seat >= 0) (void)Link().droneIn[seat].Accept(ping);
}

// The downed partner's drone (2026-12-25, drone_flight.h): the chest messages' binding, the direction the partner's.
// The partner's taunt (2026-12-29, taunt_set.h): the chest messages' binding, the direction the partner's.
void ReceiveTaunt(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    tauntset::Packet packet{};
    LiveSession live;
    bool host = false;
    if (!bytes || size != packet.size() || !SafeCopy(packet.data(), reinterpret_cast<std::uintptr_t>(bytes), size) ||
        !ReadLiveSession(live) || live.manager != manager || !ReadArenaRole(host)) return;
    std::lock_guard lock(g_statusMutex);
    const auto binding = ChestBindingLocked(live, host, GetTickCount());
    tauntset::Taunt taunt;
    if (!binding || !tauntset::Decode(*binding, packet, taunt) || taunt.fromHost == host) return;
    const int seat = g_group.SignalSeat(host, CurrentPeer(), taunt.relayedSeat);
    if (seat >= 0 && Link().tauntIn[seat].Accept(taunt)) Link().tauntInAt[seat] = GetTickCount();
}

void ReceiveDronePose(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    dronefly::Packet packet{};
    LiveSession live;
    bool host = false;
    if (!bytes || size != packet.size() || !SafeCopy(packet.data(), reinterpret_cast<std::uintptr_t>(bytes), size) ||
        !ReadLiveSession(live) || live.manager != manager || !ReadArenaRole(host)) return;
    std::lock_guard lock(g_statusMutex);
    const auto binding = ChestBindingLocked(live, host, GetTickCount());
    dronefly::Pose pose;
    if (!binding || !dronefly::Decode(*binding, packet, pose) || pose.fromHost == host) return;
    const int seat = g_group.SignalSeat(host, CurrentPeer(), pose.relayedSeat);
    if (seat >= 0 && Link().dronePoseIn[seat].Accept(pose))
        Link().dronePoseAt[seat] = std::max<DWORD>(GetTickCount(), 1);
}

// Bonus Time online (2026-12-17): the host's state on the guest, the guest's report on the host (the chest messages' binding).
void ReceiveBonus(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    online_bonus::Packet packet{};
    LiveSession live;
    bool host = false;
    if (!bytes || size != packet.size() || !SafeCopy(packet.data(), reinterpret_cast<std::uintptr_t>(bytes), size) ||
        !ReadLiveSession(live) || live.manager != manager || !ReadArenaRole(host)) return;
    std::lock_guard lock(g_statusMutex);
    const auto binding = ChestBindingLocked(live, host, GetTickCount());
    if (!binding) return;
    if (host) {
        online_bonus::Report report;
        if (online_bonus::Decode(*binding, packet, report)) (void)Link().bonusIn.Accept(report);
    } else {
        online_bonus::State state;
        if (online_bonus::Decode(*binding, packet, state)) (void)Link().bonusIn.Accept(state);
    }
}

void ReceiveIntermission(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    online_intermission::wire::Packet packet{};
    if (!bytes || size != packet.size() || !SafeCopy(packet.data(), reinterpret_cast<std::uintptr_t>(bytes), packet.size())) return;
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || live.manager != manager || !ReadArenaRole(host)) return;
    std::lock_guard lock(g_statusMutex);
    if (!IntermissionBoundLocked(live, host, GetTickCount())) return;
    const online_inventory::Binding b{Link().arena.localSlot, Link().arena.peerSlot, Link().arena.localChallenge,
                                       Link().arena.peerChallenge, Link().intermission.epoch};
    if (host) {
        online_intermission::Action incoming;
        if (!online_intermission::wire::DecodeAction(b, packet, incoming)) return;
        const auto& previous = Link().intermission.actions.Latest();
        if (previous && incoming.request > previous->request &&
            (!Link().intermission.sentView || Link().intermission.sentView->acknowledged < previous->request)) return;
        (void)Link().intermission.actions.Accept(b, packet);
    } else (void)Link().intermission.views.Accept(b, packet);
}

void ReceiveSelection(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    online_selection::Packet packet{};
    if (!bytes || size != packet.size() || !SafeCopy(packet.data(), reinterpret_cast<std::uintptr_t>(bytes), packet.size())) return;
    online_selection::Message message;
    if (!online_selection::Decode(packet.data(), packet.size(), message)) return;
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || live.manager != manager || !ReadArenaRole(localHost)) return;
    std::lock_guard lock(g_statusMutex);
    if (!SelectionBoundLocked(live, localHost, GetTickCount())) return;
    if (message.type != online_selection::Type::Selection) {
        if (Link().selection.sender && Link().selection.sender->OnAck(message))
            RM_LOGI("online selection: peer %s local selection", message.type == online_selection::Type::Accepted ? "accepted" : "rejected");
        return;
    }
    if (!Link().selection.receiver) return;
    const auto decision = Link().selection.receiver->Inspect(message);
    if (decision == online_inventory::Decision::New) {
        if (!Link().selection.pending) {
            Link().selection.pending = std::move(message);
            RM_LOGI("online selection: peer selection queued for validation");
        }
    } else if (decision == online_inventory::Decision::Duplicate || decision == online_inventory::Decision::Refused) {
        online_selection::Message ack;
        if (Link().selection.receiver->Acknowledge(message, ack)) Link().selection.ack = std::move(ack);
    }
}

void ReceiveReward(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    online_reward::parts::Part part{};
    if (!bytes || size != part.size() || !SafeCopy(part.data(), reinterpret_cast<std::uintptr_t>(bytes), part.size())) return;
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || live.manager != manager || !ReadArenaRole(localHost)) return;
    std::lock_guard lock(g_statusMutex);
    if (!RewardBoundLocked(live, localHost, GetTickCount())) return;
    online_reward::Packet packet{};
    online_reward::Message message;
    if (!Link().reward.heard.Add(part.data(), part.size(), packet) || !online_reward::Decode(packet.data(), packet.size(), message)) return;
    if (localHost) {
        if (message.type == online_reward::Type::ResultsReady) {
            if (!Link().reward.resultsHost) return;
            const auto decision = Link().reward.resultsHost->Inspect(message);
            if (decision == online_inventory::Decision::New) {
                if (!Link().reward.pendingResultsReady) Link().reward.pendingResultsReady = message;
            } else if (decision == online_inventory::Decision::Duplicate) {
                online_reward::Message ack;
                if (Link().reward.resultsHost->Acknowledge(message, ack)) Link().reward.resultsAck = std::move(ack);
            }
            return;
        }
        if (!Link().reward.hostState) return;
        const auto decision = Link().reward.hostState->Inspect(message);
        if (decision == online_inventory::Decision::New) {
            if (!Link().reward.pendingChoice) {
                Link().reward.pendingChoice = message;
                RM_LOGI("online reward: guest choice queued for host validation (offer=%llu)",
                        static_cast<unsigned long long>(message.offerId));
            }
        } else if (decision == online_inventory::Decision::Duplicate || decision == online_inventory::Decision::Refused) {
            online_reward::Message response;
            if (Link().reward.hostState->Acknowledge(message, response)) Link().reward.response = std::move(response);
        }
        return;
    }
    if (message.type == online_reward::Type::ResultsReadyAck) {
        if (Link().reward.resultsGuest && Link().reward.resultsGuest->OnAck(message))
            RM_LOGI("online reward: results-ready acknowledged by host");
        return;
    }
    if (!Link().reward.guestState) return;
    if (message.type == online_reward::Type::Offers) {
        if (Link().reward.guestState->Observe(message) == online_inventory::Decision::New) {
            Link().reward.offer = message;
            RM_LOGI("online reward: host offer received (offer=%llu)", static_cast<unsigned long long>(message.offerId));
        }
    } else if (Link().reward.guestState->OnResponse(message)) {
        RM_LOGI("online reward: host %s choice (offer=%llu)",
                message.type == online_reward::Type::Accepted ? "accepted" : "rejected",
                static_cast<unsigned long long>(message.offerId));
    }
}

void ReceiveInventory(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    online_inventory::Packet packet{};
    if (!bytes || size != packet.size() || !SafeCopy(packet.data(), reinterpret_cast<std::uintptr_t>(bytes), packet.size())) return;
    online_inventory::Message message;
    if (!online_inventory::Decode(packet.data(), packet.size(), message)) return;
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || live.manager != manager || !ReadArenaRole(localHost)) return;
    std::lock_guard lock(g_statusMutex);
    if (!InventoryBoundLocked(live, localHost, GetTickCount())) return;
    if (localHost) {
        if (message.type == online_inventory::Type::Snapshot) {
            if (!Link().inventory.snapshotReceiver) return;
            const auto decision = Link().inventory.snapshotReceiver->Inspect(message);
            if (decision == online_inventory::Decision::New) {
                if (!Link().inventory.pendingSnapshot) {
                    Link().inventory.pendingSnapshot = message;
                    RM_LOGI("online inventory: guest snapshot revision %u queued for validation", message.revision);
                }
            } else if (decision == online_inventory::Decision::Duplicate || decision == online_inventory::Decision::Refused) {
                online_inventory::Message ack;
                if (Link().inventory.snapshotReceiver->Acknowledge(message, ack)) Link().inventory.snapshotAck = ack;
            }
            return;
        }
        if (!Link().inventory.sender || !Link().inventory.sender->OnAck(message)) return;
        RM_LOGI("online inventory: guest %s command revision %u",
                message.type == online_inventory::Type::Accepted ? "accepted" : "rejected", message.revision);
        return;
    }
    if ((message.type == online_inventory::Type::Accepted || message.type == online_inventory::Type::Rejected) && !message.commandAck) {
        if (Link().inventory.snapshotSender && Link().inventory.snapshotSender->OnAck(message))
            RM_LOGI("online inventory: host %s snapshot revision %u",
                    message.type == online_inventory::Type::Accepted ? "accepted" : "rejected", message.revision);
        return;
    }
    if (!Link().inventory.receiver) return;
    const auto decision = Link().inventory.receiver->Inspect(message);
    if (decision == online_inventory::Decision::New) {
        // A duplicate received while the game thread has not applied the first
        // copy must not enqueue another application or replace its payload.
        if (!Link().inventory.pendingCommand) {
            Link().inventory.pendingCommand = message;
            RM_LOGI("online inventory: command revision %u queued for local validation", message.revision);
        }
    } else if (decision == online_inventory::Decision::Duplicate || decision == online_inventory::Decision::Refused) {
        online_inventory::Message ack;
        if (Link().inventory.receiver->Acknowledge(message, ack)) Link().inventory.lastAck = ack;
    }
}

void ReceiveArena(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    arena_wire::GroupPacket packet{};
    if (!bytes || (size != arena_wire::kPacketSize && size != packet.size()) ||
        !SafeCopy(packet.data(), reinterpret_cast<std::uintptr_t>(bytes), size)) return;
    arena_wire::Message message;
    if (!arena_wire::Decode(packet.data(), size, message)) return;
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || live.manager != manager || !ReadArenaRole(localHost)) return;
    std::lock_guard lock(g_statusMutex);
    const DWORD now = GetTickCount();
    if (!ArenaBoundLocked(live, localHost, now)) {
        if (Link().arena.armed) ResetArenaLocked();
        return;
    }
    if (!arena_wire::MatchesPeer(message, localHost, live.localMember, Link().arena.peerSlot,
                                 Link().arena.localChallenge, Link().arena.peerChallenge)) return;
    const auto phase = message.snapshot.phase;
    if (phase != ArenaPhase::Ready && (localHost || !message.senderIsHost || message.snapshot.players != g_group.players)) return;
    if (const auto& hud = message.snapshot.hud; hud && hud->specials) {
        for (int which = 0; which < 2; ++which) {
            const auto token = which ? hud->specials->ally2 : hud->specials->ally;
            if (token && !backup_ai::Independent(g_group.players, which) &&
                !g_group.CanAddBackup(NativeBackupSlot(g_group.players, token))) return;
        }
    }
    if ((phase == ArenaPhase::Preparing || phase == ArenaPhase::Active) &&
        (!Recent(Link().arena.localReady, Link().arena.localReadyAt, now) ||
         !Recent(Link().arena.peerReady, Link().arena.peerReadyAt, now))) return;
    if (!localHost && phase == ArenaPhase::Preparing &&
        online_intermission::VotedForContinuation(Link().intermission.sentAction, Link().intermission.views.Latest(),
                                                Link().arena.received.lastSnapshot.epoch, message.snapshot.stage)) {
        auto next = Link().arena.received;
        if (next.BeginContinuation(message)) {
            if (!Link().arena.nextArena || (Link().arena.nextArena->snapshot.target == message.snapshot.target &&
                                       Link().arena.nextArena->snapshot.sequence < message.snapshot.sequence)) {
                Link().arena.nextArena = message;
                Link().arena.nextArenaAt = now;
            }
            return; // keep the old exchange live until its game-thread users have finished their tick
        }
    }
    const auto& snapshot = localHost ? Link().arena.sent : Link().arena.received;
    if (message.returning && !snapshot.CanReturn(message.snapshot.epoch)) return;
    if (!Link().arena.received.Accept(message)) return;
    if (phase == ArenaPhase::Ready) {
        if (message.returning) {
            Link().arena.peerReturnEpoch = message.snapshot.epoch;
            Link().arena.peerRematch = message.rematch;
        }
        const bool changed = Link().arena.peerReady != message.resourcesReady;
        Link().arena.peerReady = message.resourcesReady;
        Link().arena.peerReadyAt = now;
        if (changed) RM_LOGI("online arena: peer resource readiness %s", message.resourcesReady ? "ready" : "not ready");
        if (message.loads && message.loads != Link().arena.peerLoads)
            RM_LOGI("online new enemies: the partner's PC holds classes=%08x variants=%02x mod=%u", message.loads->classes,
                    message.loads->variants, message.loads->mod);
        if (message.loads) {
            Link().arena.peerLoads = message.loads;
            ++Link().arena.peerLoadsSerial;
        }
    } else {
        Link().arena.snapshotAt = now;
        // Log only the first received snapshot and terminal transitions, not refreshes.
        if (message.snapshot.sequence == 1 || phase != ArenaPhase::Active)
            RM_LOGI("online arena: guest received phase=%u epoch=%llu sequence=%u remaining=%u/%u",
                    static_cast<unsigned>(phase), static_cast<unsigned long long>(message.snapshot.epoch),
                    message.snapshot.sequence, message.snapshot.remaining, message.snapshot.target);
    }
}

// A partner's hello in the Rogue lobby (online_lobby_gate.h): kept with the time it came, for the host's check of its
// partner. One line in the log for each partner's first and for a version that changes.
void ReceiveLobbyHello(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    online_lobby_gate::Packet packet{};
    if (!bytes || size != packet.size() || !SafeCopy(packet.data(), reinterpret_cast<std::uintptr_t>(bytes), packet.size())) return;
    online_lobby_gate::Hello hello;
    if (!online_lobby_gate::Decode(packet.data(), packet.size(), hello)) {
        RM_LOGW("online lobby: a malformed Rogue hello discarded");
        return;
    }
    LiveSession live;
    if (!ReadLiveSession(live) || live.manager != manager || hello.slot == live.localMember) return;
    std::lock_guard lock(g_statusMutex);
    const auto& previous = g_lobbyHellos[hello.slot];
    const bool fresh = !previous.at || previous.modVersion != hello.modVersion;
    g_lobbyHello.at = GetTickCount();
    if (!g_lobbyHello.at) g_lobbyHello.at = 1;
    g_lobbyHello.slot = hello.slot;
    g_lobbyHello.modVersion = hello.modVersion;
    g_lobbyHellos[hello.slot] = g_lobbyHello;
    if (fresh) RM_LOGI("online lobby: Rogue hello from member slot %u (Rogue Mercenaries %s)", hello.slot, hello.modVersion.c_str());
}

void ReceiveHandshake(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    wire::GroupPacket packet{};
    if (!bytes || size > packet.size() || !SafeCopy(packet.data(), reinterpret_cast<std::uintptr_t>(bytes), size)) return;
    LiveSession live;
    if (!ReadLiveSession(live) || live.manager != manager) return;
    std::lock_guard lock(g_statusMutex);
    wire::Hello hello;
    if (!wire::DecodePeer(g_group, CurrentPeer(), packet.data(), size, hello) || hello.slot == live.localMember) return;
    if (!g_handshakeArmed || !g_identity.valid() || !g_handshakeManager ||
        g_handshakeManager != live.manager || g_handshakeSession != live.session ||
        Link().handshake.compatibility == Compatibility::SessionChanged ||
        Link().handshake.compatibility == Compatibility::TimedOut) return;
    const DWORD now = GetTickCount();
    if (now - g_handshakeStarted > kHandshakeTimeoutMs && !Link().handshakeLastReceived) {
        Link().handshake.compatibility = Compatibility::TimedOut;
        return;
    }
    const auto previousCompatibility = Link().handshake.compatibility;
    const auto previousSlot = Link().handshake.peerSlot;
    const auto previousPeerChallenge = Link().peerChallenge;
    if (wire::ChangedPeer(previousSlot, previousPeerChallenge, hello)) {
        Link().handshake.compatibility = Compatibility::SessionChanged;
        ResetArenaLocked();
        RM_LOGW("online handshake: peer slot or session challenge changed; exchange stopped");
        return;
    }
    Link().handshake.peerSlot = hello.slot;
    Link().peerChallenge = hello.nonce;
    Link().handshakeLastReceived = now;
    if (hello.identity.modVersion != g_identity.modVersion || hello.identity.adapterVersion != g_identity.adapterVersion)
        Link().handshake.compatibility = Compatibility::VersionMismatch;
    else if (hello.identity.configSha256 != g_identity.configSha256)
        Link().handshake.compatibility = Compatibility::ContentMismatch;
    else if (wire::Acknowledged(previousCompatibility == Compatibility::Compatible, Link().localChallenge, hello.echo))
        Link().handshake.compatibility = Compatibility::Compatible;
    else
        Link().handshake.compatibility = Compatibility::Waiting;
    if (Link().handshake.compatibility == Compatibility::Compatible) {
        g_pairedManager = g_handshakeManager;  // the session two compatible games share, until RE5's is another (LastPartnerWord)
        g_pairedSession = g_handshakeSession;
    }
    if (Link().handshake.compatibility != Compatibility::Compatible && Link().arena.armed) ResetArenaLocked();
    if (previousCompatibility != Link().handshake.compatibility || previousSlot != hello.slot ||
        previousPeerChallenge != hello.nonce) {
        RM_LOGI("online handshake: peer slot %u identity received, result %d, challenge acknowledged=%d",
                hello.slot, static_cast<int>(Link().handshake.compatibility), hello.echo == Link().localChallenge ? 1 : 0);
    }
}

void SetMessage(const char* message) {
    std::lock_guard lock(g_statusMutex);
    g_status.message = message;
}

bool Fail(const char* message) {
    SetMessage(message);
    return false;
}

void CaptureManager(std::uintptr_t manager) {
    if (manager >= 0x10000) g_manager.store(manager, std::memory_order_release);
}

// The two compatible games' own binding, with no arena in it: an arena that sticks may never have had one (g_statusMutex held).
std::optional<online_inventory::Binding> HandshakeBindingLocked(const LiveSession& live, DWORD now) {
    if (!g_handshakeArmed || Link().handshake.compatibility != Compatibility::Compatible || !Link().handshakeLastReceived ||
        now - Link().handshakeLastReceived > kHeartbeatTimeoutMs || g_handshakeManager != live.manager || g_handshakeSession != live.session ||
        Link().handshake.peerSlot >= 16 || Link().handshake.peerSlot == live.localMember || !Link().localChallenge || !Link().peerChallenge) return std::nullopt;
    return online_inventory::Binding{live.localMember, Link().handshake.peerSlot, Link().localChallenge, Link().peerChallenge, online_stuck::kBindingEpoch};
}

// An arena that does not start (2026-12-20): the host's word for the guest, the guest's answer for the host.
void ReceiveStuck(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    online_stuck::Packet packet{};
    LiveSession live;
    bool host = false;
    if (!bytes || size != packet.size() || !SafeCopy(packet.data(), reinterpret_cast<std::uintptr_t>(bytes), size) ||
        !ReadLiveSession(live) || live.manager != manager || !ReadArenaRole(host)) return;
    std::lock_guard lock(g_statusMutex);
    const auto binding = HandshakeBindingLocked(live, GetTickCount());
    online_stuck::Message message;
    if (binding && online_stuck::Decode(*binding, packet, message) && message.fromHost != host) (void)Link().stuckIn.Accept(message);
}

void ReceivePing(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    CaptureManager(manager);
    if (bytes == nullptr || size < kPingSize || bytes[0] != kProbeMessageKind) {
        RM_LOGW("online probe: malformed ping discarded (size=%u)", size);
        SetMessage("A test message was malformed and ignored.");
        return;
    }

    const std::uint16_t protocol = static_cast<std::uint16_t>(bytes[2]) |
                                   (static_cast<std::uint16_t>(bytes[3]) << 8);
    // Every bound codec puts the sender member in byte 1. Its own decode still checks both challenges.
    const int peer = protocol == kLobbyHelloProtocol ? 0 : online_roster::PeerFor(CurrentGroup(), bytes[1]);
    if (peer < 0) return;
    PeerScope select(peer);
    if (protocol == kHandshakeProtocol) {
        ReceiveHandshake(manager, bytes, size);
        return;
    }
    if (protocol == kArenaProtocol) {
        ReceiveArena(manager, bytes, size);
        return;
    }
    if (protocol == kInventoryProtocol) {
        ReceiveInventory(manager, bytes, size);
        return;
    }
    if (protocol == kRewardProtocol) {
        ReceiveReward(manager, bytes, size);
        return;
    }
    if (protocol == kSelectionProtocol) {
        ReceiveSelection(manager, bytes, size);
        return;
    }
    if (protocol == kIntermissionProtocol) {
        ReceiveIntermission(manager, bytes, size);
        return;
    }
    if (protocol == kChestProtocol) {
        ReceiveChest(manager, bytes, size);
        return;
    }
    if (protocol == kSpecialsProtocol) {
        ReceiveSpecials(manager, bytes, size);
        return;
    }
    if (protocol == kRunCardProtocol) {
        ReceiveRunCard(manager, bytes, size);
        return;
    }
    if (protocol == kLobbyHelloProtocol) {
        ReceiveLobbyHello(manager, bytes, size);
        return;
    }
    if (protocol == kBonusProtocol) {
        ReceiveBonus(manager, bytes, size);
        return;
    }
    if (protocol == kSupplyProtocol) {
        ReceiveSupply(manager, bytes, size);
        return;
    }
    if (protocol == kStuckProtocol) {
        ReceiveStuck(manager, bytes, size);
        return;
    }
    if (protocol == kDroneProtocol) {
        ReceiveDrone(manager, bytes, size);
        return;
    }
    if (protocol == kTauntProtocol) {
        ReceiveTaunt(manager, bytes, size);
        return;
    }
    if (protocol == kDronePoseProtocol) {
        ReceiveDronePose(manager, bytes, size);
        return;
    }
    if (protocol == kNemesisProtocol) {
        ReceiveNemesis(manager, bytes, size);
        return;
    }
    if (protocol == kGunWireProtocol) {
        ReceiveGunWire(manager, bytes, size);
        return;
    }
    if (protocol == kAliveProtocol) return;  // its arrival is the whole message (CaptureManagerFromDetour noted it)
    if (size != kPingSize) {
        RM_LOGW("online probe: malformed ping discarded (size=%u)", size);
        return;
    }
    const std::uint32_t nonce = static_cast<std::uint32_t>(bytes[4]) |
                                (static_cast<std::uint32_t>(bytes[5]) << 8) |
                                (static_cast<std::uint32_t>(bytes[6]) << 16) |
                                (static_cast<std::uint32_t>(bytes[7]) << 24);
    if (protocol != kProbeProtocol) {
        RM_LOGW("online probe: unsupported protocol %u from slot %u", protocol, bytes[1]);
        SetMessage("The other player has a different online test version.");
        return;
    }
    {
        std::lock_guard lock(g_statusMutex);
        g_status.received = true;
        g_status.receivedSlot = bytes[1];
        g_status.receivedNonce = nonce;
        g_status.message = "Received a ping from the other player.";
    }
    RM_LOGI("online probe: received ping from slot %u protocol=%u nonce=%08X", bytes[1], protocol, nonce);
}

}  // namespace

online_roster::Group CurrentGroup() {
    std::lock_guard lock(g_statusMutex);
    return g_group;
}
int GroupSize() { return g_groupSize.load(); }
int LocalLobbySeat() {
    const auto group = CurrentGroup();
    if (group.localRunSeat >= 0) return group.localRunSeat;
    LiveSession live;
    if (ReadLiveSession(live)) {
        if (const auto lobby = ReadGroup(live)) return lobby->localRunSeat;
    }
    const auto root = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
    const auto gw = root ? ReadOr<std::uintptr_t>(root + re5::off::kGameWork, 0) : 0;
    if (!gw) return -1;
    match_check::View native;
    for (std::size_t i = 0; i < native.seatState.size(); ++i)
        if (!SafeRead(gw + re5::off::kGameWorkSeatState + 4 * i, native.seatState[i])) return -1;
    return online_roster::LobbySeat(native, ReadOr<std::int32_t>(gw + re5::off::kGameHostSlot, -1),
                                    ReadOr<std::int32_t>(gw + re5::off::kGameOwnSlot, -1));
}
void CaptureManagerFromDetour(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    CaptureManager(manager);
    NoteNativeMessage(bytes, size);
    if (manager >= 0x10000 && bytes && size) {
        g_partnerWordManager.store(manager);
        g_partnerWordAt.store(std::max<DWORD>(GetTickCount(), 1));
    }
}

std::uint32_t PartnerWordAt() { return g_partnerWordAt.load(); }

PartnerWord LastPartnerWord() {
    PartnerWord word;
    LiveSession live;
    const DWORD now = std::max<DWORD>(GetTickCount(), 1);
    if (!ReadLiveSession(live)) {
        const DWORD since = g_noLiveSince.load();
        if (!since) g_noLiveSince = now;
        else if (now - since > 2000) g_pairedManager = g_pairedSession = 0;
        return word;
    }
    g_noLiveSince = 0;
    word.manager = live.manager;
    word.session = live.session;
    if (g_partnerWordManager.load() == live.manager) word.at = g_partnerWordAt.load();
    const auto pairedManager = g_pairedManager.load(), pairedSession = g_pairedSession.load();
    if (pairedSession && (pairedManager != live.manager || pairedSession != live.session)) g_pairedManager = g_pairedSession = 0;
    word.paired = pairedSession && pairedManager == live.manager && pairedSession == live.session;
    return word;
}

void ForgetPair() { g_pairedManager = g_pairedSession = 0; }

bool SendAlive() {
    LiveSession live;
    if (!ReadLiveSession(live) || !g_pairedSession.load() || g_pairedSession.load() != live.session ||
        g_pairedManager.load() != live.manager) return false;
    static std::uint32_t sequence = 0;
    std::array<std::uint8_t, kAliveSize> packet{};
    packet[0] = kProbeMessageKind;
    packet[1] = live.localMember;
    packet[2] = static_cast<std::uint8_t>(kAliveProtocol);
    packet[3] = 0;
    std::memcpy(packet.data() + 4, &kAliveMagic, 4);
    ++sequence;
    std::memcpy(packet.data() + 8, &sequence, 4);
    return EachPeer([&] { return SendToPartner(live, packet, online_wire::Say::Pulse); });
}

void ReceivePingFromDetour(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    ReceivePing(manager, bytes, size);
}

}  // namespace rmre5::netprobe

extern "C" void __cdecl RmNetProbeCaptureManager(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    rmre5::netprobe::CaptureManagerFromDetour(manager, bytes, size);
}

extern "C" void __cdecl RmNetProbeReceivePing(std::uintptr_t manager, const std::uint8_t* bytes,
                                                std::uint32_t size) {
    try {
        rmre5::netprobe::ReceivePingFromDetour(manager, bytes, size);
    } catch (...) {
        // Never unwind an allocation or other C++ failure through the game's native callback.
    }
}

extern "C" __declspec(naked) void RmNetProbeCustomMessageDetour() {
    __asm {
        // Native ABI: manager in EAX, packet in EDI, packet length at [ESP+4].
        // Preserve the full register set around the helper before either forwarding or consuming.
        pushad
        mov ecx, dword ptr [esp + 36]  // the length, under the eight registers and the return address
        push ecx
        push edi
        push eax
        call RmNetProbeCaptureManager
        add esp, 12
        popad

        test edi, edi
        jz forward_to_game
        cmp dword ptr [esp + 4], 8
        jl forward_to_game
        cmp byte ptr [edi], 0Fh
        jne forward_to_game
        cmp word ptr [edi + 2], 1
        je check_ping_size
        cmp word ptr [edi + 2], 4
        je check_arena_size
        cmp word ptr [edi + 2], 5
        je check_inventory_size
        cmp word ptr [edi + 2], 6
        je check_reward_size
        cmp word ptr [edi + 2], 7
        je check_selection_size
        cmp word ptr [edi + 2], 8
        je check_intermission_size
        cmp word ptr [edi + 2], 9
        je check_chest_size
        cmp word ptr [edi + 2], 10
        je check_specials_size
        cmp word ptr [edi + 2], 20
        je check_run_card_size
        cmp word ptr [edi + 2], 21
        je check_lobby_hello_size
        cmp word ptr [edi + 2], 22
        je check_bonus_size
        cmp word ptr [edi + 2], 23
        je check_supply_size
        cmp word ptr [edi + 2], 24
        je check_stuck_size
        cmp word ptr [edi + 2], 25
        je check_alive_size
        cmp word ptr [edi + 2], 26
        je check_drone_size
        cmp word ptr [edi + 2], 27
        je check_drone_pose_size
        cmp word ptr [edi + 2], 28
        je check_nemesis_size
        cmp word ptr [edi + 2], 33
        je check_gun_wire_size
        cmp word ptr [edi + 2], 34
        je check_taunt_size
        cmp word ptr [edi + 2], 3
        jne forward_to_game
        cmp dword ptr [esp + 4], 156
        jne check_pair_hello
        cmp dword ptr [edi + 4], 33484D52h  // RMH3, a group with its seat map
        jne forward_to_game
        jmp consume_probe
    check_pair_hello:
        cmp dword ptr [esp + 4], 152
        jne forward_to_game
        cmp dword ptr [edi + 4], 32484D52h  // "RMH2" identifies our handshake
        jne forward_to_game
        jmp consume_probe
    check_arena_size:
        cmp dword ptr [esp + 4], RM_NATIVE_GROUP_ARENA_SIZE
        jne check_short_arena
        cmp dword ptr [edi + 4], 33414D52h  // "RMA3": active group, with the other guests' skill cues
        jne forward_to_game
        jmp consume_probe
    check_short_arena:
        cmp dword ptr [esp + 4], RM_NATIVE_ARENA_SIZE  // 640 until the Nightmare's block (2026-12-23), 540 until the new enemies' units (2026-12-23), 520 until the skills' cues, 480 until what the guest's traits did (2026-12-21); 308 until the host player's look, 316 until the guest's arrows, 320 until its rounds back, 340 until the elites (2026-11-30), 380 until the skills (2026-12-10), 388 until sixteen elites and the stop block (2026-12-20), 464 until the seats' named guns and 472 until the guest's perks at work (2026-12-20)
        jne forward_to_game
        cmp dword ptr [edi + 4], 32414D52h  // "RMA2": arena readiness/snapshot
        jne forward_to_game
        jmp consume_probe
    check_inventory_size:
        cmp dword ptr [esp + 4], 192
        jne forward_to_game
        cmp dword ptr [edi + 4], 31494D52h  // "RMI1": owner-applied inventory command
        jne forward_to_game
        jmp consume_probe
    check_reward_size:
        cmp dword ptr [esp + 4], 524  // the whole packet, 1016 bytes, until it went in parts (2026-12-21)
        jne forward_to_game
        cmp dword ptr [edi + 4], 32524D52h  // "RMR2": a part of an online reward offer/choice
        jne forward_to_game
        jmp consume_probe
    check_selection_size:
        cmp dword ptr [esp + 4], 464
        jne forward_to_game
        cmp dword ptr [edi + 4], 31534D52h  // "RMS1": online selection
        jne forward_to_game
        jmp consume_probe
    check_chest_size:
        cmp dword ptr [esp + 4], 88
        jne forward_to_game
        cmp dword ptr [edi + 4], 31434D52h  // "RMC1": Rogue chest sites and receipts
        jne forward_to_game
        jmp consume_probe
    check_specials_size:
        cmp dword ptr [esp + 4], RM_NATIVE_SPECIALS_SIZE
        jne forward_to_game
        cmp dword ptr [edi + 4], 31504D52h  // "RMP1": the guest's special uses
        jne forward_to_game
        jmp consume_probe
    check_run_card_size:
        cmp dword ptr [esp + 4], 80
        jne forward_to_game
        cmp dword ptr [edi + 4], 314B4D52h  // "RMK1": the RUN card online (2026-12-09)
        jne forward_to_game
        jmp consume_probe
    check_lobby_hello_size:
        cmp dword ptr [esp + 4], 40
        jne forward_to_game
        cmp dword ptr [edi + 4], 314C4D52h  // "RML1": the Rogue lobby's hello (2026-12-10)
        jne forward_to_game
        jmp consume_probe
    check_bonus_size:
        cmp dword ptr [esp + 4], 192
        jne forward_to_game
        cmp dword ptr [edi + 4], 31474D52h  // "RMG1": Bonus Time's hourglasses and card (2026-12-17)
        jne forward_to_game
        jmp consume_probe
    check_supply_size:
        cmp dword ptr [esp + 4], 64
        jne forward_to_game
        cmp dword ptr [edi + 4], 31554D52h  // "RMU1": supply crates online (2026-12-19)
        jne forward_to_game
        jmp consume_probe
    check_stuck_size:
        cmp dword ptr [esp + 4], 64
        jne forward_to_game
        cmp dword ptr [edi + 4], 31514D52h  // "RMQ1": an online arena that does not start (2026-12-20)
        jne forward_to_game
        jmp consume_probe
    check_alive_size:
        cmp dword ptr [esp + 4], 12
        jne forward_to_game
        cmp dword ptr [edi + 4], 31564D52h  // "RMV1": still here, each second while the pair shares RE5's session (2026-12-23)
        jne forward_to_game
        jmp consume_probe
    check_drone_size:
        cmp dword ptr [esp + 4], 52
        jne forward_to_game
        cmp dword ptr [edi + 4], 31444D52h  // "RMD1": the downed player's pings (2026-12-23)
        jne forward_to_game
        jmp consume_probe
    check_drone_pose_size:
        cmp dword ptr [esp + 4], 92
        jne forward_to_game
        cmp dword ptr [edi + 4], 33444D52h  // "RMD3": the downed player's drone (2026-12-25; RMD2's 80 bytes before its blast)
        jne forward_to_game
        jmp consume_probe
    check_nemesis_size:
        cmp dword ptr [esp + 4], 80
        jne forward_to_game
        cmp dword ptr [edi + 4], 314E4D52h  // "RMN1": Nemesis' fight, the host's (2026-12-25)
        jne forward_to_game
        jmp consume_probe
    check_gun_wire_size:
        cmp dword ptr [esp + 4], 240
        jne forward_to_game
        cmp dword ptr [edi + 4], 31574D52h  // "RMW1": guns as solo shows them, the host's (2026-12-28)
        jne forward_to_game
        jmp consume_probe
    check_taunt_size:
        cmp dword ptr [esp + 4], 64
        jne forward_to_game
        cmp dword ptr [edi + 4], 31424D52h  // "RMB1": the taunt a provoke plays (2026-12-29)
        jne forward_to_game
        jmp consume_probe
    check_intermission_size:
        cmp dword ptr [esp + 4], 576
        jne forward_to_game
        cmp dword ptr [edi + 4], 31544D52h  // "RMT1": intermission
        jne forward_to_game
        jmp consume_probe
    check_ping_size:
        cmp dword ptr [esp + 4], 8
        jne forward_to_game

    consume_probe:
        pushad
        mov eax, dword ptr [esp + 28]  // saved manager (entry EAX)
        mov edi, dword ptr [esp]       // saved packet (entry EDI)
        mov ecx, dword ptr [esp + 36]  // entry stack length
        push ecx
        push edi
        push eax
        call RmNetProbeReceivePing
        add esp, 0Ch
        popad
        ret 4                          // consume reserved diagnostic kind 15

    forward_to_game:
        jmp dword ptr [g_RmNetProbeOriginal]
    }
}

namespace rmre5::netprobe {

bool Install() {
    if (!engine::Caps().onlineProbe) {
        RM_LOGW("online probe: native custom-message signature is unavailable");
        SetMessage("This game version does not support the online test hook.");
        return false;
    }

    void* const target = reinterpret_cast<void*>(re5::addr::kFnNetworkProcessCustomMessage);
    MH_STATUS status = CreateHookWaiting(target, reinterpret_cast<void*>(&RmNetProbeCustomMessageDetour),
                                     &g_RmNetProbeOriginal);
    if (status == MH_OK) status = MH_QueueEnableHook(target);
    if (status != MH_OK) {
        RM_LOGW("online probe: hook setup failed (%s)", MH_StatusToString(status));
        g_RmNetProbeOriginal = nullptr;
        SetMessage("The online test hook could not start.");
        return false;
    }
    {
        std::lock_guard lock(g_statusMutex);
        g_status.hookInstalled = true;
        g_status.message = "Ready. Join the same online lobby as your tester.";
    }
    RM_LOGI("online probe: passive native custom-message hook queued");
    if (engine::Caps().networkSessionUpdate) {
        void* const update = reinterpret_cast<void*>(re5::addr::kFnNetworkSessionUpdate);
        status = CreateHookWaiting(update, reinterpret_cast<void*>(&SessionUpdateDetour), reinterpret_cast<void**>(&g_sessionUpdate));
        if (status == MH_OK) status = MH_QueueEnableHook(update);
        if (status == MH_OK) RM_LOGI("online connection: session update guard queued");
        else RM_LOGW("online connection: session update guard unavailable (%s)", MH_StatusToString(status));
    }
    return true;
}

bool SendPing() {
    if (g_RmNetProbeOriginal == nullptr) {
        RM_LOGW("online probe: hook is not installed");
        return Fail("The online test hook is unavailable. Restart with the online-test package.");
    }

    const std::uintptr_t manager = g_manager.load(std::memory_order_acquire);
    if (manager < 0x10000) {
        RM_LOGW("online probe: no active network manager observed yet; wait for online session traffic");
        return Fail("No online session found yet. Join a NETWORK lobby, then try again.");
    }

    std::uintptr_t session = 0;
    std::uintptr_t vtable = 0;
    std::uintptr_t sendAddress = 0;
    std::uint8_t localMember = 0xFF;
    if (!SafeRead(manager + kManagerSession, session) || session < 0x10000 ||
        !SafeRead(session, vtable) || vtable < 0x10000 ||
        !SafeRead(vtable + kSessionSendCustomMessage, sendAddress) || !IsGameCode(sendAddress) ||
        !SafeRead(manager + kManagerLocalMember, localMember) || localMember >= 16) {
        RM_LOGW("online probe: active session state is unavailable; ping skipped");
        return Fail("The online session is not ready yet. Wait in the lobby, then try again.");
    }

    std::array<std::uint8_t, kPingSize> bytes{};
    bytes[0] = kProbeMessageKind;
    bytes[1] = localMember;
    bytes[2] = static_cast<std::uint8_t>(kProbeProtocol & 0xFF);
    bytes[3] = static_cast<std::uint8_t>(kProbeProtocol >> 8);
    const std::uint32_t nonce = g_nonce.fetch_add(1, std::memory_order_relaxed);
    bytes[4] = static_cast<std::uint8_t>(nonce & 0xFF);
    bytes[5] = static_cast<std::uint8_t>((nonce >> 8) & 0xFF);
    bytes[6] = static_cast<std::uint8_t>((nonce >> 16) & 0xFF);
    bytes[7] = static_cast<std::uint8_t>((nonce >> 24) & 0xFF);

    // Mirrors the game's MatchSession sender: session->vtable[0x4C](bytes, size, -2 broadcast).
    if (!SendToPartner(LiveSession{manager, session, sendAddress, localMember}, bytes))
        return Fail("The online session is busy. Try again in a moment.");
    {
        std::lock_guard lock(g_statusMutex);
        g_status.sent = true;
        g_status.sentSlot = localMember;
        g_status.sentNonce = nonce;
        g_status.message = "Ping sent. Waiting for a ping from the other player.";
    }
    RM_LOGI("online probe: sent ping from slot %u protocol=%u nonce=%08X", localMember, kProbeProtocol, nonce);
    return true;
}

void BeginTest() {
    g_manager.store(0, std::memory_order_release);
    std::lock_guard lock(g_statusMutex);
    const bool hookInstalled = g_status.hookInstalled;
    g_status = {};
    ClearHandshakeLocked();
    g_status.hookInstalled = hookInstalled;
    g_status.message = hookInstalled ? "Test armed. Start a Duo NETWORK match." : "The online test hook is unavailable.";
    RM_LOGI("online probe: a new menu-driven test was armed");
}

Status GetStatus() {
    std::lock_guard lock(g_statusMutex);
    return g_status;
}

bool BeginHandshake(const online::Identity& identity) {
    std::array<std::uint64_t, online_roster::kMaxPeers> challenges{};
    const bool valid = wire::ValidIdentity(identity);
    const bool randomOk = valid && BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(challenges.data()),
        sizeof(challenges), BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0 &&
        std::all_of(challenges.begin(), challenges.end(), [](auto c) { return c != 0; });
    std::lock_guard lock(g_statusMutex);
    ClearHandshakeLocked();
    if (!valid || !randomOk || !g_RmNetProbeOriginal) {
        Link().handshake.compatibility = Compatibility::InvalidIdentity;
        RM_LOGW("online handshake: identity, random generator or receiver unavailable");
        return false;
    }
    g_identity = identity;
    for (std::size_t i = 0; i < g_links.size(); ++i) g_links[i].localChallenge = challenges[i];
    g_handshakeStarted = GetTickCount();
    g_handshakeArmed = true;
    RM_LOGI("online handshake: fresh session exchange armed");
    return true;
}

void ResetHandshake() {
    std::lock_guard lock(g_statusMutex);
    ClearHandshakeLocked();
}

static bool SendPeerHandshake(const LiveSession& live, const online_roster::Group& group) {
    wire::Hello hello;
    {
        std::lock_guard lock(g_statusMutex);
        if (!g_handshakeArmed || !Link().localChallenge || Link().handshake.compatibility == Compatibility::TimedOut ||
            Link().handshake.compatibility == Compatibility::SessionChanged) return false;
        const DWORD now = GetTickCount();
        if ((!Link().handshakeLastReceived && now - g_handshakeStarted > kHandshakeTimeoutMs) ||
            (Link().handshakeLastReceived && now - Link().handshakeLastReceived > kHeartbeatTimeoutMs)) {
            Link().handshake.compatibility = Compatibility::TimedOut;
            ResetArenaLocked();
            return false;
        }
        if (!g_handshakeManager) {
            g_handshakeManager = live.manager;
            g_handshakeSession = live.session;
        } else if (g_handshakeManager != live.manager || g_handshakeSession != live.session) {
            Link().handshake.compatibility = Compatibility::SessionChanged;
            SayConnectionLostLocked("RE5's session is another one", true, live.manager, live.session);
            ResetArenaLocked();
            RM_LOGW("online handshake: live session changed; exchange stopped");
            return false;
        }
        hello.slot = live.localMember;
        hello.nonce = Link().localChallenge;
        hello.echo = Link().peerChallenge;
        hello.identity = g_identity;
    }
    if (group.Pair()) {
        wire::Packet packet{};
        if (!wire::Encode(hello, packet) || !SendToPartner(live, packet, online_wire::Say::Pulse)) return false;
    } else {
        wire::GroupPacket packet{};
        if (!wire::EncodeGroup(group, hello, packet) || !SendToPartner(live, packet, online_wire::Say::Pulse)) return false;
    }
    {
        std::lock_guard lock(g_statusMutex);
        if (g_handshakeArmed && Link().localChallenge == hello.nonce && g_handshakeSession == live.session)
            Link().handshake.sent = true;
    }
    return true;
}

bool SendHandshake() {
    LiveSession live;
    if (!g_RmNetProbeOriginal || !ReadLiveSession(live)) return false;
    {
        std::lock_guard lock(g_statusMutex);
        if (!g_handshakeArmed) return false;
        if (!g_handshakeManager) {
            const auto group = ReadGroup(live);
            if (!group) return false; // retry until the native member list is complete
            g_group = *group;
            g_groupSize = group->players;
            auto description = online_roster::Describe(*group);
            if (!group->Pair()) {
                for (int p = 0; p < group->Peers(); ++p) {
                    const int slot = TransportDestination(live, *group, p);
                    description += ", member " + std::to_string(online_roster::Destination(*group, p)) + " via " +
                        (slot == online_roster::kNowhere ? "unresolved route" : "transport slot " + std::to_string(slot));
                }
            }
            RM_LOGI("online group: %s", description.c_str());
        }
    }
    const auto group = CurrentGroup();
    return EachPeer([&] { return SendPeerHandshake(live, group); });
}

static HandshakeStatus PeerHandshakeStatus() {
    LiveSession live;
    const bool liveNow = ReadLiveSession(live);
    std::lock_guard lock(g_statusMutex);
    if (g_handshakeArmed && Link().handshake.compatibility != Compatibility::SessionChanged &&
        Link().handshake.compatibility != Compatibility::TimedOut) {
        if (g_handshakeManager && (!liveNow || live.manager != g_handshakeManager || live.session != g_handshakeSession)) {
            Link().handshake.compatibility = Compatibility::SessionChanged;
            SayConnectionLostLocked(liveNow ? "RE5's session is another one" : "RE5 closed its session", liveNow, live.manager, live.session);
            ResetArenaLocked();
            return Link().handshake;
        }
        const DWORD now = GetTickCount();
        if ((!Link().handshakeLastReceived && now - g_handshakeStarted > kHandshakeTimeoutMs) ||
            (Link().handshakeLastReceived && now - Link().handshakeLastReceived > kHeartbeatTimeoutMs)) {
            Link().handshake.compatibility = Compatibility::TimedOut;
            SayConnectionLostLocked(Link().handshakeLastReceived ? "the partner's game stopped answering" : "the partner's game never answered",
                                    liveNow, live.manager, live.session);
            ResetArenaLocked();
        }
    }
    return Link().handshake;
}

HandshakeStatus GetHandshakeStatus() {
    HandshakeStatus result = PeerHandshakeStatus();
    const auto group = CurrentGroup();
    for (int p = 0; p < group.Peers(); ++p) {
        if (p == CurrentPeer()) continue;
        PeerScope select(p);
        const auto other = PeerHandshakeStatus();
        if (other.compatibility != Compatibility::Compatible &&
            (result.compatibility == Compatibility::Compatible || result.compatibility == Compatibility::Waiting))
            result = other;
    }
    return result;
}

namespace {
void SayConnectionLostLocked(const char* what, bool liveNow, std::uintptr_t manager, std::uintptr_t session) {
    if (!Link().arena.armed && !Link().handshakeLastReceived) return;  // no pair yet: the lobby's own messages say it
    const DWORD now = GetTickCount();
    const auto ago = [now](DWORD at) { return at ? std::to_string(now - at) + " ms ago" : std::string("never"); };
    const auto root = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
    const auto gw = root ? ReadOr<std::uintptr_t>(root + re5::off::kGameWork, 0) : 0;
    RM_LOGW("online connection: lost: %s; the partner's last word %s (any message of its game %s; Steam's last word on a player: %s), "
            "RE5's last own message kind %d %s, its \"end the session\" %s; "
            "session %08X:%08X, now %s%08X:%08X; online flag %d, this PC's slot %d, the host's %d; game work +0x18 %d, seat statuses "
            "%d %d (+0x620, its seat +0x5DC %d); RE5's queue to the partner held %u of 8192 bytes %s",
            what, ago(Link().handshakeLastReceived).c_str(), ago(g_partnerWordAt.load()).c_str(), steamword::LastWordText().c_str(),
            g_nativeMessageKind.load(), ago(g_nativeMessageAt.load()).c_str(),
            ago(g_nativeTerminateAt.load()).c_str(), static_cast<unsigned>(g_handshakeManager), static_cast<unsigned>(g_handshakeSession),
            liveNow ? "" : "none ", static_cast<unsigned>(manager), static_cast<unsigned>(session),
            gw ? ReadOr<std::uint8_t>(gw + 0x56C, 0) : -1, gw ? ReadOr<std::int32_t>(gw + re5::off::kGameOwnSlot, -1) : -1,
            gw ? ReadOr<std::int32_t>(gw + re5::off::kGameHostSlot, -1) : -1, gw ? ReadOr<std::int32_t>(gw + 0x18, -1) : -1,
            gw ? ReadOr<std::int32_t>(gw + 0x620, -1) : -1, gw ? ReadOr<std::int32_t>(gw + 0x624, -1) : -1,
            gw ? ReadOr<std::int32_t>(gw + 0x5DC, -1) : -1, g_sendQueueSeen.load(), ago(g_sendQueueSeenAt.load()).c_str());
}
}  // namespace

static bool ArmPeerArena(bool localIsHost) {
    if (GetHandshakeStatus().compatibility != Compatibility::Compatible) return false;
    LiveSession live;
    bool actualHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(actualHost) || actualHost != localIsHost) return false;
    std::lock_guard lock(g_statusMutex);
    const DWORD now = GetTickCount();
    if (Link().arena.armed) {
        if (ArenaBoundLocked(live, actualHost, now)) return true;
        ResetArenaLocked();
    }
    if (!g_handshakeArmed || Link().handshake.compatibility != Compatibility::Compatible ||
        !Link().handshakeLastReceived || now - Link().handshakeLastReceived > kHeartbeatTimeoutMs ||
        g_handshakeManager != live.manager || g_handshakeSession != live.session ||
        !Link().localChallenge || !Link().peerChallenge || Link().handshake.peerSlot >= 16 ||
        Link().handshake.peerSlot == live.localMember) return false;
    Link().arena.armed = true;
    Link().arena.host = actualHost;
    Link().arena.manager = live.manager;
    Link().arena.session = live.session;
    Link().arena.localSlot = live.localMember;
    Link().arena.peerSlot = Link().handshake.peerSlot;
    Link().arena.localChallenge = Link().localChallenge;
    Link().arena.peerChallenge = Link().peerChallenge;
    RM_LOGI("online arena: exchange armed as %s, peer slot %u", actualHost ? "host" : "guest", Link().arena.peerSlot);
    return true;
}

bool ArmArenaExchange(bool localIsHost) {
    return EachPeer([&] { return ArmPeerArena(localIsHost); });
}

void ResetArenaExchange() {
    std::lock_guard lock(g_statusMutex);
    for (int p = 0; p < g_group.Peers(); ++p) {
        PeerScope select(p);
        ResetArenaLocked();
    }
}

bool ArmIntermissionExchange(std::uint64_t epoch) {
    if (!epoch || GetHandshakeStatus().compatibility != Compatibility::Compatible) return false;
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host)) return false;
    std::lock_guard lock(g_statusMutex);
    const DWORD now = GetTickCount();
    if (!ArenaBoundLocked(live, host, now)) return false;
    const auto& window = host ? Link().arena.sent : Link().arena.received;
    if (!window.hasSnapshot || window.lastSnapshot.epoch != epoch || window.lastSnapshot.phase != ArenaPhase::Cleared ||
        (!host && now - Link().arena.snapshotAt > kArenaHeartbeatMs)) return false;
    if (Link().intermission.armed) return Link().intermission.epoch == epoch && IntermissionBoundLocked(live, host, now);
    Link().intermission.Reset();
    Link().intermission.armed = true;
    Link().intermission.host = host;
    Link().intermission.epoch = epoch;
    return true;
}

bool SendIntermissionView(const online_intermission::View& view) {
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host) || !host) return false;
    online_intermission::wire::ViewPackets packets{};
    {
        std::lock_guard lock(g_statusMutex);
        if (!IntermissionBoundLocked(live, host, GetTickCount())) return false;
        const auto& old = Link().intermission.sentView;
        if (old && (view.revision < old->revision || view.acknowledged < old->acknowledged ||
                    (view.revision == old->revision && !(view == *old)))) return false;
        const online_inventory::Binding b{Link().arena.localSlot, Link().arena.peerSlot, Link().arena.localChallenge,
                                           Link().arena.peerChallenge, Link().intermission.epoch};
        if (!online_intermission::wire::EncodeView(b, view, packets)) return false;
    }
    // SendToPartner takes the status lock to resolve the peer. Keep the old receipt
    // while the whole view is held back and recheck the binding after the send.
    const bool sent = SendToPartner(live, packets.data(), packets.size());
    std::lock_guard lock(g_statusMutex);
    auto& exchange = Link().intermission;
    if (exchange.epoch != view.epoch || !IntermissionBoundLocked(live, host, GetTickCount())) return false;
    return online_intermission::RecordSentView(exchange.sentView, view, sent);
}

std::optional<online_intermission::View> LatestIntermissionView() {
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host) || host) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    return IntermissionBoundLocked(live, host, GetTickCount()) ? Link().intermission.views.Latest() : std::nullopt;
}

bool SendIntermissionAction(const online_intermission::Action& action) {
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host) || host) return false;
    online_intermission::wire::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        if (!IntermissionBoundLocked(live, host, GetTickCount())) return false;
        const auto& old = Link().intermission.sentAction;
        if (old && (action.request < old->request || (action.request == old->request && !(action == *old)))) return false;
        if (old && action.request > old->request &&
            (!Link().intermission.views.Latest() || Link().intermission.views.Latest()->acknowledged < old->request)) return false;
        const online_inventory::Binding b{Link().arena.localSlot, Link().arena.peerSlot, Link().arena.localChallenge,
                                           Link().arena.peerChallenge, Link().intermission.epoch};
        if (!online_intermission::wire::EncodeAction(b, action, packet)) return false;
        Link().intermission.sentAction = action;
    }
    SendToPartner(live, packet);
    return true;
}

std::optional<online_intermission::Action> LatestIntermissionAction() {
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host) || !host) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    return IntermissionBoundLocked(live, host, GetTickCount()) ? Link().intermission.actions.Latest() : std::nullopt;
}

template<class Message> static bool SendChest(const Message& message, bool senderIsHost) {
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host) || host != senderIsHost) return false;
    online_chest::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        const auto binding = ChestBindingLocked(live, host, GetTickCount());
        if (!binding || !online_chest::Encode(*binding, message, packet) || !Link().chests.Accept(message)) return false;
    }
    return SendToPartner(live, packet);
}

bool SendChestState(const online_chest::State& state) { return SendChest(state, true); }
bool SendChestRequest(const online_chest::Request& request) { return SendChest(request, false); }

template<class Message> static std::optional<Message> LatestChest(std::uint64_t epoch, bool hostExpected,
        std::optional<Message> online_chest::Exchange::*member) {
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host) || host != hostExpected) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    const auto binding = ChestBindingLocked(live, host, GetTickCount());
    if (!binding || binding->epoch != epoch) return std::nullopt;
    return Link().chests.*member;
}

std::optional<online_chest::State> LatestChestState(std::uint64_t epoch) {
    return LatestChest(epoch, false, &online_chest::Exchange::state);
}
std::optional<online_chest::Request> LatestChestRequest(std::uint64_t epoch) {
    return LatestChest(epoch, true, &online_chest::Exchange::request);
}

bool SendSpecials(const online_specials::Message& message) {
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host) || host) return false;
    online_specials::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        const auto binding = ChestBindingLocked(live, host, GetTickCount());
        if (!binding || binding->epoch != message.epoch || !online_specials::Encode(*binding, message, packet)) return false;
    }
    return SendToPartner(live, packet);
}

std::optional<GuestSpecials> TakeGuestSpecials(std::uint64_t epoch) {
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host) || !host) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    const auto binding = ChestBindingLocked(live, host, GetTickCount());
    if (!binding || binding->epoch != epoch || Link().specialsIn.epoch != epoch) return std::nullopt;
    GuestSpecials out;
    out.carried = Link().specialsIn.carried;
    out.applied = Link().specialsIn.applied;
    out.look = Link().specialsIn.latest.look;
    out.cue = Link().specialsIn.latest.cue;
    out.bossSeen = Link().specialsIn.latest.bossSeen;
    out.bossId = Link().specialsIn.latest.bossId;
    if (const auto* next = Link().specialsIn.Next()) out.next = *next;
    return out;
}

bool SendRunCard(const online_runcard::Message& message) {
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host) || host != message.fromHost) return false;
    online_runcard::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        const auto binding = ChestBindingLocked(live, host, GetTickCount());
        if (!binding || binding->epoch != message.epoch || !online_runcard::Encode(*binding, message, packet)) return false;
    }
    return SendToPartner(live, packet);
}

bool SendSupply(const online_supply::Message& message) {
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host) || host != message.fromHost) return false;
    online_supply::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        const auto binding = ChestBindingLocked(live, host, GetTickCount());
        if (!binding || binding->epoch != message.epoch || !online_supply::Encode(*binding, message, packet)) return false;
    }
    return SendToPartner(live, packet);
}

template<class Signal, class Send>
static bool SendTeamSignal(const Signal& signal, Send&& send) {
    if (!signal.fromHost) return !signal.relayedSeat && send(signal);
    const auto group = CurrentGroup();
    if (signal.relayedSeat && (group.Pair() || signal.relayedSeat >= group.players)) return false;
    return EachPeer([&] { return signal.relayedSeat == CurrentPeer() + 1 || send(signal); });
}

static bool SendPeerDronePing(const droneview::Ping& ping) {
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host) || host != ping.fromHost) return false;
    droneview::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        const auto binding = ChestBindingLocked(live, host, GetTickCount());
        if (!binding || binding->epoch != ping.epoch || !droneview::Encode(*binding, ping, packet)) return false;
    }
    return SendToPartner(live, packet);
}

bool SendDronePing(const droneview::Ping& ping) { return SendTeamSignal(ping, SendPeerDronePing); }

static bool SendPeerTaunt(const tauntset::Taunt& taunt) {
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host) || host != taunt.fromHost) return false;
    tauntset::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        const auto binding = ChestBindingLocked(live, host, GetTickCount());
        if (!binding || binding->epoch != taunt.epoch || !tauntset::Encode(*binding, taunt, packet)) return false;
    }
    return SendToPartner(live, packet);
}

bool SendTaunt(const tauntset::Taunt& taunt) { return SendTeamSignal(taunt, SendPeerTaunt); }

std::optional<tauntset::Taunt> LatestTaunt(std::uint64_t epoch, int seat, double* secondsAgo) {
    LiveSession live;
    bool host = false;
    if (!epoch || !ReadLiveSession(live) || !ReadArenaRole(host)) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    if (seat < 0 || seat >= g_group.players) return std::nullopt;
    PeerScope select(host && seat ? seat - 1 : 0);
    const auto& inbox = Link().tauntIn[seat];
    if (inbox.epoch != epoch || !inbox.sequence || inbox.latest.fromHost == host) return std::nullopt;
    if (secondsAgo != nullptr) *secondsAgo = static_cast<double>(GetTickCount() - Link().tauntInAt[seat]) / 1000.0;
    return inbox.latest;
}

std::optional<droneview::Ping> LatestDronePing(std::uint64_t epoch, int seat) {
    LiveSession live;
    bool host = false;
    if (!epoch || !ReadLiveSession(live) || !ReadArenaRole(host)) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    if (seat < 0 || seat >= g_group.players) return std::nullopt;
    PeerScope select(host && seat ? seat - 1 : 0);
    const auto& inbox = Link().droneIn[seat];
    if (inbox.epoch != epoch || !inbox.sequence || inbox.latest.fromHost == host) return std::nullopt;
    return inbox.latest;
}

static bool SendPeerDronePose(const dronefly::Pose& pose) {
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host) || host != pose.fromHost) return false;
    // Fewer as RE5's queue to the partner fills, none past 1 KB (dronefly::PoseGoes: they are a look, many a second).
    auto& timers = Link().poseTimers;
    const DWORD tick = GetTickCount();
    const int destination = TransportDestination(live, CurrentGroup(), CurrentPeer());
    if (destination == online_roster::kNowhere) return false;
    if (const SendQueue queue = ReadSendQueue(live.session, destination);
        queue.capacity && !timers.Due(pose.relayedSeat, queue.used, tick)) return false;
    dronefly::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        const auto binding = ChestBindingLocked(live, host, GetTickCount());
        if (!binding || binding->epoch != pose.epoch || !dronefly::Encode(*binding, pose, packet)) return false;
    }
    if (!SendToPartner(live, packet)) return false;
    timers.Sent(pose.relayedSeat, tick);
    return true;
}

// Game thread only. Batch a group's host and forwarded poses together before competing for each queue.
static std::array<dronefly::PoseRelay, online_roster::kMaxPeers> g_poseRelays;
bool SendDronePose(const dronefly::Pose& pose) {
    if (!pose.fromHost || GroupSize() <= 2) return SendTeamSignal(pose, SendPeerDronePose);
    return SendTeamSignal(pose, [](const dronefly::Pose& outgoing) {
        return g_poseRelays[CurrentPeer()].Queue(outgoing, GetTickCount());
    });
}

void FlushDroneRelays(std::uint64_t epoch) {
    EachPeer([&] {
        g_poseRelays[CurrentPeer()].Flush(epoch, GetTickCount(), SendPeerDronePose);
        return true;
    });
}

std::optional<dronefly::Pose> LatestDronePose(std::uint64_t epoch, int seat, double* age) {
    LiveSession live;
    bool host = false;
    if (!epoch || !ReadLiveSession(live) || !ReadArenaRole(host)) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    if (seat < 0 || seat >= g_group.players) return std::nullopt;
    const auto& inbox = Link().dronePoseIn[seat];
    if (inbox.epoch != epoch || !inbox.sequence || inbox.latest.fromHost == host) return std::nullopt;
    const auto at = Link().dronePoseAt[seat];
    if (age != nullptr) *age = at ? static_cast<double>(GetTickCount() - at) / 1000.0 : 100.0;
    return inbox.latest;
}

bool SendNemesis(const online_nemesis::Message& message) {
    LiveSession live;
    bool host = false;
    if (!message.fromHost || !ReadLiveSession(live) || !ReadArenaRole(host) || !host) return false;
    online_nemesis::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        const auto binding = ChestBindingLocked(live, host, GetTickCount());
        if (!binding || binding->epoch != message.epoch || message.players != g_group.players ||
            !online_nemesis::Encode(*binding, message, packet)) return false;
    }
    return SendToPartner(live, packet);
}

std::optional<online_nemesis::Message> LatestNemesis(std::uint64_t epoch) {
    LiveSession live;
    bool host = false;
    if (!epoch || !ReadLiveSession(live) || !ReadArenaRole(host) || host) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    if (Link().nemesisIn.epoch != epoch || !Link().nemesisIn.sequence) return std::nullopt;
    return Link().nemesisIn.latest;
}

bool SendGunWire(const online_gunwire::Message& message) {
    LiveSession live;
    bool host = false;
    if (!message.fromHost || !ReadLiveSession(live) || !ReadArenaRole(host) || !host) return false;
    online_gunwire::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        const auto binding = ChestBindingLocked(live, host, GetTickCount());
        if (!binding || binding->epoch != message.epoch || !online_gunwire::Encode(*binding, message, packet)) return false;
    }
    return SendToPartner(live, packet);
}

std::optional<online_gunwire::Message> LatestGunWire(std::uint64_t epoch) {
    LiveSession live;
    bool host = false;
    if (!epoch || !ReadLiveSession(live) || !ReadArenaRole(host) || host) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    if (Link().gunWireIn.epoch != epoch || !Link().gunWireIn.sequence) return std::nullopt;
    return Link().gunWireIn.latest;
}

bool SendStuck(const online_stuck::Message& message) {
    LiveSession live;
    bool host = false;
    if (!g_RmNetProbeOriginal || !ReadLiveSession(live) || !ReadArenaRole(host) || host != message.fromHost) return false;
    online_stuck::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        const auto binding = HandshakeBindingLocked(live, GetTickCount());
        if (!binding || !online_stuck::Encode(*binding, message, packet)) return false;
    }
    return SendToPartner(live, packet);
}

std::optional<online_stuck::Message> LatestStuck() {
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host)) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    if (!Link().stuckIn.latest.sequence || Link().stuckIn.latest.fromHost == host) return std::nullopt;
    return Link().stuckIn.latest;
}

std::optional<online_supply::Message> LatestSupply(std::uint64_t epoch) {
    LiveSession live;
    bool host = false;
    if (!epoch || !ReadLiveSession(live) || !ReadArenaRole(host)) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    if (Link().supplyIn.epoch != epoch || !Link().supplyIn.sequence || Link().supplyIn.latest.fromHost == host) return std::nullopt;
    return Link().supplyIn.latest;
}

std::optional<online_runcard::Message> LatestRunCard(std::uint64_t epoch) {
    LiveSession live;
    bool host = false;
    if (!epoch || !ReadLiveSession(live) || !ReadArenaRole(host)) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    if (Link().runCardIn.epoch != epoch || !Link().runCardIn.sequence || Link().runCardIn.latest.fromHost == host) return std::nullopt;
    return Link().runCardIn.latest;
}

// Both directions of Bonus Time (2026-12-17): the host its state, the guest its report.
template<class Message> static bool SendBonus(const Message& message, bool senderIsHost) {
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host) || host != senderIsHost) return false;
    online_bonus::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        const auto binding = ChestBindingLocked(live, host, GetTickCount());
        if (!binding || binding->epoch != message.epoch || !online_bonus::Encode(*binding, message, packet)) return false;
    }
    return SendToPartner(live, packet);
}

bool SendBonusState(const online_bonus::State& state) { return SendBonus(state, true); }
bool SendBonusReport(const online_bonus::Report& report) { return SendBonus(report, false); }

std::optional<online_bonus::State> LatestBonusState(std::uint64_t epoch) {
    std::lock_guard lock(g_statusMutex);
    if (!epoch || !Link().bonusIn.state || Link().bonusIn.state->epoch != epoch) return std::nullopt;
    return Link().bonusIn.state;
}
std::optional<online_bonus::Report> LatestBonusReport(std::uint64_t epoch) {
    std::lock_guard lock(g_statusMutex);
    if (!epoch || !Link().bonusIn.report || Link().bonusIn.report->epoch != epoch) return std::nullopt;
    return Link().bonusIn.report;
}

bool SendLobbyHello(const std::string& modVersion) {
    if (!g_RmNetProbeOriginal) return false;  // no receiver: the partner's would never be heard either
    LiveSession live;
    if (!ReadLiveSession(live)) return false;
    online_lobby_gate::Packet packet{};
    if (!online_lobby_gate::Encode({live.localMember, modVersion}, packet)) return false;
    SendToPartner(live, packet);
    return true;
}

LobbyHelloHeard LatestLobbyHello() {
    std::lock_guard lock(g_statusMutex);
    return g_lobbyHello;
}

bool AllLobbyGuestsHeard(int players, const std::string& version) {
    LiveSession live;
    if (!ReadLiveSession(live)) return false;
    const auto group = ReadGroup(live, true);
    if (!group || !group->Host() || group->players != players) return false;
    std::lock_guard lock(g_statusMutex);
    return online_lobby_gate::AllGuestsHeard(*group, g_lobbyHellos, GetTickCount(), version);
}

void ForgetLobbyHello() {
    std::lock_guard lock(g_statusMutex);
    g_lobbyHellos = {};
    g_lobbyHello = {};
}

bool GuestSpecialApplied(std::uint64_t epoch, std::uint32_t use) {
    std::lock_guard lock(g_statusMutex);
    if (Link().specialsIn.epoch != epoch) return false;
    Link().specialsIn.Applied(use);
    return Link().specialsIn.applied == use;
}

bool ArmInventoryExchange(std::uint64_t epoch) {
    if (!epoch || GetHandshakeStatus().compatibility != Compatibility::Compatible) return false;
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost)) return false;
    std::lock_guard lock(g_statusMutex);
    const DWORD now = GetTickCount();
    if (!ArenaBoundLocked(live, localHost, now)) return false;
    const auto& window = localHost ? Link().arena.sent : Link().arena.received;
    if (!window.hasSnapshot || !InventoryAllowedInPhase(window.lastSnapshot.phase) || window.lastSnapshot.epoch != epoch ||
        (!localHost && now - Link().arena.snapshotAt > kArenaHeartbeatMs)) return false;
    if (Link().inventory.armed) return Link().inventory.epoch == epoch && InventoryBoundLocked(live, localHost, now);
    online_inventory::Binding binding{Link().arena.localSlot, Link().arena.peerSlot, Link().arena.localChallenge, Link().arena.peerChallenge, epoch};
    if (!online_inventory::Valid(binding)) return false;
    Link().inventory = {};
    Link().inventory.armed = true;
    Link().inventory.host = localHost;
    Link().inventory.epoch = epoch;
    if (localHost) {
        Link().inventory.sender.emplace(binding, online_inventory::Type::Command, binding.localSlot);
        Link().inventory.snapshotReceiver.emplace(binding, online_inventory::Type::Snapshot);
    } else {
        Link().inventory.receiver.emplace(binding, online_inventory::Type::Command, binding.peerSlot);
        Link().inventory.snapshotSender.emplace(binding, online_inventory::Type::Snapshot);
    }
    RM_LOGI("online inventory: exchange armed as %s epoch=%llu", localHost ? "host" : "guest",
            static_cast<unsigned long long>(epoch));
    return true;
}

bool ArmSelectionExchange(std::uint64_t epoch) {
    if (!epoch || GetHandshakeStatus().compatibility != Compatibility::Compatible) return false;
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost)) return false;
    std::lock_guard lock(g_statusMutex);
    const DWORD now = GetTickCount();
    if (!ArenaBoundLocked(live, localHost, now)) return false;
    const auto& window = localHost ? Link().arena.sent : Link().arena.received;
    if (!window.hasSnapshot || !SelectionAllowedInPhase(window.lastSnapshot.phase) || window.lastSnapshot.epoch != epoch ||
        (!localHost && now - Link().arena.snapshotAt > kArenaHeartbeatMs)) return false;
    if (Link().selection.armed) return Link().selection.epoch == epoch && SelectionBoundLocked(live, localHost, now);
    online_inventory::Binding binding{Link().arena.localSlot, Link().arena.peerSlot, Link().arena.localChallenge, Link().arena.peerChallenge, epoch};
    if (!online_inventory::Valid(binding)) return false;
    Link().selection = {};
    Link().selection.armed = true;
    Link().selection.host = localHost;
    Link().selection.epoch = epoch;
    Link().selection.sender.emplace(binding);
    Link().selection.receiver.emplace(binding);
    RM_LOGI("online selection: exchange armed as %s epoch=%llu", localHost ? "host" : "guest",
            static_cast<unsigned long long>(epoch));
    return true;
}

bool BeginSelection(const online_selection::Selection& selection) {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost)) return false;
    std::lock_guard lock(g_statusMutex);
    return SelectionBoundLocked(live, localHost, GetTickCount()) && Link().selection.sender && Link().selection.sender->Begin(selection);
}

bool SendSelection() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost)) return false;
    online_selection::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        if (!SelectionBoundLocked(live, localHost, GetTickCount()) || !Link().selection.sender) return false;
        const auto* pending = Link().selection.sender->Pending();
        if (!pending || !online_selection::Encode(*pending, packet)) return false;
    }
    SendToPartner(live, packet);
    return true;
}

std::optional<online_selection::Message> PendingPeerSelection() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost)) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    if (!SelectionBoundLocked(live, localHost, GetTickCount())) return std::nullopt;
    return Link().selection.pending;
}

bool ResolvePeerSelection(bool accepted) {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost)) return false;
    std::lock_guard lock(g_statusMutex);
    if (!SelectionBoundLocked(live, localHost, GetTickCount()) || !Link().selection.receiver || !Link().selection.pending) return false;
    const auto selection = *Link().selection.pending;
    online_selection::Message ack;
    if (!Link().selection.receiver->Commit(selection, accepted) || !Link().selection.receiver->Acknowledge(selection, ack)) return false;
    Link().selection.pending.reset();
    Link().selection.ack = std::move(ack);
    RM_LOGI("online selection: peer selection %s", accepted ? "accepted" : "rejected");
    return true;
}

bool SendSelectionAcknowledgement() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost)) return false;
    online_selection::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        if (!SelectionBoundLocked(live, localHost, GetTickCount()) || !Link().selection.ack ||
            !online_selection::Encode(*Link().selection.ack, packet)) return false;
    }
    SendToPartner(live, packet);
    return true;
}

SelectionExchangeStatus GetSelectionExchangeStatus() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost)) return {};
    std::lock_guard lock(g_statusMutex);
    if (!SelectionBoundLocked(live, localHost, GetTickCount())) return {};
    SelectionExchangeStatus result;
    result.armed = true;
    result.epoch = Link().selection.epoch;
    result.localSlot = Link().arena.localSlot;
    result.peerSlot = Link().arena.peerSlot;
    if (Link().selection.sender) {
        result.ownPending = Link().selection.sender->Pending() != nullptr;
        result.ownAccepted = Link().selection.sender->Accepted();
        result.ownRejected = Link().selection.sender->Rejected();
    }
    result.peerPending = Link().selection.pending.has_value();
    if (Link().selection.ack) {
        result.peerAccepted = Link().selection.ack->type == online_selection::Type::Accepted;
        result.peerRejected = Link().selection.ack->type == online_selection::Type::Rejected;
    }
    return result;
}

bool BeginInventorySnapshot(const online_inventory::Inventory& inventory, const online_inventory::CellNotes& notes) {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || localHost) return false;
    std::lock_guard lock(g_statusMutex);
    return InventoryBoundLocked(live, localHost, GetTickCount()) && Link().inventory.snapshotSender &&
           Link().inventory.snapshotSender->Begin(inventory, notes);
}

bool SendInventorySnapshot() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || localHost) return false;
    online_inventory::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        if (!InventoryBoundLocked(live, localHost, GetTickCount()) || !Link().inventory.snapshotSender) return false;
        const auto* pending = Link().inventory.snapshotSender->Pending();
        if (!pending || !online_inventory::Encode(*pending, packet)) return false;
    }
    SendToPartner(live, packet);
    return true;
}

std::optional<online_inventory::Message> PendingInventorySnapshot() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || !localHost) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    if (!InventoryBoundLocked(live, localHost, GetTickCount())) return std::nullopt;
    return Link().inventory.pendingSnapshot;
}

bool ResolveInventorySnapshot(std::uint32_t revision, bool accepted) {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || !localHost) return false;
    std::lock_guard lock(g_statusMutex);
    if (!InventoryBoundLocked(live, localHost, GetTickCount()) || !Link().inventory.snapshotReceiver ||
        !Link().inventory.pendingSnapshot || Link().inventory.pendingSnapshot->revision != revision) return false;
    const auto snapshot = *Link().inventory.pendingSnapshot;
    online_inventory::Message ack;
    if (accepted) {
        if (!Link().inventory.snapshotReceiver->Commit(snapshot) || !Link().inventory.snapshotReceiver->Acknowledge(snapshot, ack)) return false;
    } else if (!Link().inventory.snapshotReceiver->Reject(snapshot, ack)) {
        return false;
    }
    Link().inventory.pendingSnapshot.reset();
    Link().inventory.snapshotAck = ack;
    RM_LOGI("online inventory: guest snapshot revision %u %s", revision, accepted ? "accepted" : "rejected");
    return true;
}

bool SendInventorySnapshotAcknowledgement() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || !localHost) return false;
    online_inventory::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        if (!InventoryBoundLocked(live, localHost, GetTickCount()) || !Link().inventory.snapshotAck ||
            !online_inventory::Encode(*Link().inventory.snapshotAck, packet)) return false;
    }
    SendToPartner(live, packet);
    return true;
}

bool BeginInventoryCommand(const online_inventory::Inventory& inventory) {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || !localHost) return false;
    std::lock_guard lock(g_statusMutex);
    return InventoryBoundLocked(live, localHost, GetTickCount()) && Link().inventory.sender &&
           Link().inventory.sender->Begin(inventory);
}

bool SendInventoryCommand() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || !localHost) return false;
    online_inventory::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        if (!InventoryBoundLocked(live, localHost, GetTickCount()) || !Link().inventory.sender) return false;
        const auto* pending = Link().inventory.sender->Pending();
        if (!pending || !online_inventory::Encode(*pending, packet)) return false;
    }
    SendToPartner(live, packet);
    return true;
}

std::optional<online_inventory::Message> PendingInventoryCommand() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || localHost) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    if (!InventoryBoundLocked(live, localHost, GetTickCount())) return std::nullopt;
    return Link().inventory.pendingCommand;
}

bool ResolveInventoryCommand(std::uint32_t revision, bool accepted) {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || localHost) return false;
    std::lock_guard lock(g_statusMutex);
    if (!InventoryBoundLocked(live, localHost, GetTickCount()) || !Link().inventory.receiver ||
        !Link().inventory.pendingCommand || Link().inventory.pendingCommand->revision != revision) return false;
    const auto command = *Link().inventory.pendingCommand;
    online_inventory::Message ack;
    if (accepted) {
        if (!Link().inventory.receiver->Commit(command) || !Link().inventory.receiver->Acknowledge(command, ack)) return false;
    } else if (!Link().inventory.receiver->Reject(command, ack)) {
        return false;
    }
    Link().inventory.pendingCommand.reset();
    Link().inventory.lastAck = ack;
    RM_LOGI("online inventory: local command revision %u %s", revision, accepted ? "applied" : "rejected");
    return true;
}

bool SendInventoryAcknowledgement() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || localHost) return false;
    online_inventory::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        if (!InventoryBoundLocked(live, localHost, GetTickCount()) || !Link().inventory.lastAck ||
            !online_inventory::Encode(*Link().inventory.lastAck, packet)) return false;
    }
    SendToPartner(live, packet);
    return true;
}

InventoryExchangeStatus GetInventoryExchangeStatus() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost)) return {};
    std::lock_guard lock(g_statusMutex);
    if (!InventoryBoundLocked(live, localHost, GetTickCount())) return {};
    InventoryExchangeStatus result;
    result.armed = true;
    result.localIsHost = localHost;
    result.epoch = Link().inventory.epoch;
    if (Link().inventory.sender) {
        result.commandPending = Link().inventory.sender->Pending() != nullptr;
        result.acknowledged = Link().inventory.sender->Acknowledged();
        result.rejected = Link().inventory.sender->Rejected();
        result.settled = Link().inventory.sender->Settled();
    } else {
        result.commandPending = Link().inventory.pendingCommand.has_value();
        if (Link().inventory.lastAck) {
            result.acknowledged = Link().inventory.lastAck->type == online_inventory::Type::Accepted ? Link().inventory.lastAck->revision : 0;
            result.rejected = Link().inventory.lastAck->type == online_inventory::Type::Rejected;
            result.settled = Link().inventory.lastAck->revision;
        }
    }
    if (Link().inventory.snapshotSender) {
        result.snapshotPending = Link().inventory.snapshotSender->Pending() != nullptr;
        result.snapshotAcknowledged = Link().inventory.snapshotSender->Acknowledged();
        result.snapshotRejected = Link().inventory.snapshotSender->Rejected();
    } else {
        result.snapshotPending = Link().inventory.pendingSnapshot.has_value();
        if (Link().inventory.snapshotAck) {
            result.snapshotAcknowledged = Link().inventory.snapshotAck->type == online_inventory::Type::Accepted ? Link().inventory.snapshotAck->revision : 0;
            result.snapshotRejected = Link().inventory.snapshotAck->type == online_inventory::Type::Rejected;
        }
    }
    return result;
}

bool ArmRewardExchange(std::uint64_t epoch) {
    if (!epoch || GetHandshakeStatus().compatibility != Compatibility::Compatible) return false;
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost)) return false;
    std::lock_guard lock(g_statusMutex);
    const DWORD now = GetTickCount();
    if (!ArenaBoundLocked(live, localHost, now)) return false;
    const auto& window = localHost ? Link().arena.sent : Link().arena.received;
    if (!window.hasSnapshot || !RewardAllowedInPhase(window.lastSnapshot.phase) || window.lastSnapshot.epoch != epoch ||
        (!localHost && now - Link().arena.snapshotAt > kArenaHeartbeatMs)) return false;
    if (Link().reward.armed) return Link().reward.epoch == epoch && RewardBoundLocked(live, localHost, now);
    online_inventory::Binding binding{Link().arena.localSlot, Link().arena.peerSlot, Link().arena.localChallenge, Link().arena.peerChallenge, epoch};
    if (!online_inventory::Valid(binding)) return false;
    Link().reward = {};
    Link().reward.armed = true;
    Link().reward.host = localHost;
    Link().reward.epoch = epoch;
    if (localHost) {
        Link().reward.hostState.emplace(binding, binding.localSlot);
        Link().reward.resultsHost.emplace(binding, binding.localSlot, epoch);
    } else {
        Link().reward.guestState.emplace(binding, binding.peerSlot);
        Link().reward.resultsGuest.emplace(binding, binding.peerSlot);
    }
    RM_LOGI("online reward: exchange armed as %s epoch=%llu", localHost ? "host" : "guest",
            static_cast<unsigned long long>(epoch));
    return true;
}

bool BeginResultsReady(std::uint64_t intentId) {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || localHost) return false;
    std::lock_guard lock(g_statusMutex);
    return RewardBoundLocked(live, localHost, GetTickCount()) && Link().reward.resultsGuest &&
           Link().reward.resultsGuest->Begin(Link().reward.epoch, intentId);
}

bool SendResultsReady() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || localHost) return false;
    online_reward::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        if (!RewardBoundLocked(live, localHost, GetTickCount()) || !Link().reward.resultsGuest) return false;
        const auto* pending = Link().reward.resultsGuest->Pending();
        if (!pending || !online_reward::Encode(*pending, packet)) return false;
    }
    SendRewardPacket(live, packet);
    return true;
}

std::optional<online_reward::Message> PendingResultsReady() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || !localHost) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    if (!RewardBoundLocked(live, localHost, GetTickCount())) return std::nullopt;
    return Link().reward.pendingResultsReady;
}

bool ResolveResultsReady(std::uint64_t intentId) {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || !localHost) return false;
    std::lock_guard lock(g_statusMutex);
    if (!RewardBoundLocked(live, localHost, GetTickCount()) || !Link().reward.resultsHost || !Link().reward.pendingResultsReady ||
        Link().reward.pendingResultsReady->intentId != intentId) return false;
    const auto ready = *Link().reward.pendingResultsReady;
    online_reward::Message ack;
    if (!Link().reward.resultsHost->Commit(ready) || !Link().reward.resultsHost->Acknowledge(ready, ack)) return false;
    Link().reward.pendingResultsReady.reset();
    Link().reward.resultsAck = std::move(ack);
    RM_LOGI("online reward: guest results-ready committed");
    return true;
}

bool SendResultsReadyAcknowledgement() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || !localHost) return false;
    online_reward::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        if (!RewardBoundLocked(live, localHost, GetTickCount()) || !Link().reward.resultsAck ||
            !online_reward::Encode(*Link().reward.resultsAck, packet)) return false;
    }
    return SendRewardPacket(live, packet);
}

bool BeginRewardOffer(std::uint64_t offerId, const std::array<online_reward::Offer, online_reward::kMaxChoices>& offers,
                      std::uint8_t count, std::uint32_t tokens) {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || !localHost) return false;
    std::lock_guard lock(g_statusMutex);
    if (!RewardBoundLocked(live, localHost, GetTickCount()) || !Link().reward.hostState) return false;
    const auto* previous = Link().reward.pendingChoice ? &*Link().reward.pendingChoice : nullptr;
    if (!Link().reward.hostState->Begin(offerId, offers, count, tokens, previous)) return false;
    Link().reward.pendingChoice.reset();
    return true;
}

bool SendRewardOffer() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || !localHost) return false;
    online_reward::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        if (!RewardBoundLocked(live, localHost, GetTickCount()) || !Link().reward.hostState) return false;
        const auto* pending = Link().reward.hostState->PendingOffer();
        if (!pending || !online_reward::Encode(*pending, packet)) return false;
    }
    SendRewardPacket(live, packet);
    return true;
}

std::optional<online_reward::Message> PendingRewardOffer() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || localHost) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    if (!RewardBoundLocked(live, localHost, GetTickCount())) return std::nullopt;
    return Link().reward.offer;
}

bool ChooseReward(std::uint8_t index, std::uint64_t intentId) {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || localHost) return false;
    std::lock_guard lock(g_statusMutex);
    return RewardBoundLocked(live, localHost, GetTickCount()) && Link().reward.guestState &&
           Link().reward.guestState->Choose(index, intentId);
}

bool SendRewardChoice() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || localHost) return false;
    online_reward::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        if (!RewardBoundLocked(live, localHost, GetTickCount()) || !Link().reward.guestState) return false;
        const auto* pending = Link().reward.guestState->PendingChoice();
        if (!pending || !online_reward::Encode(*pending, packet)) return false;
    }
    SendRewardPacket(live, packet);
    return true;
}

std::optional<online_reward::Message> PendingRewardChoice() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || !localHost) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    if (!RewardBoundLocked(live, localHost, GetTickCount())) return std::nullopt;
    return Link().reward.pendingChoice;
}

bool ResolveRewardChoice(std::uint64_t offerId, std::uint64_t intentId, bool accepted) {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || !localHost) return false;
    std::lock_guard lock(g_statusMutex);
    if (!RewardBoundLocked(live, localHost, GetTickCount()) || !Link().reward.hostState || !Link().reward.pendingChoice ||
        Link().reward.pendingChoice->offerId != offerId || Link().reward.pendingChoice->intentId != intentId) return false;
    const auto choice = *Link().reward.pendingChoice;
    online_reward::Message response;
    if (!Link().reward.hostState->Commit(choice, accepted) || !Link().reward.hostState->Acknowledge(choice, response)) return false;
    Link().reward.pendingChoice.reset();
    Link().reward.response = std::move(response);
    RM_LOGI("online reward: guest choice %s (offer=%llu)", accepted ? "committed" : "rejected",
            static_cast<unsigned long long>(offerId));
    return true;
}

bool SendRewardResponse() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || !localHost) return false;
    online_reward::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        if (!RewardBoundLocked(live, localHost, GetTickCount()) || !Link().reward.response ||
            !online_reward::Encode(*Link().reward.response, packet)) return false;
    }
    return SendRewardPacket(live, packet);
}

RewardExchangeStatus GetRewardExchangeStatus() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost)) return {};
    std::lock_guard lock(g_statusMutex);
    if (!RewardBoundLocked(live, localHost, GetTickCount())) return {};
    RewardExchangeStatus result;
    result.armed = true;
    result.localIsHost = localHost;
    result.epoch = Link().reward.epoch;
    if (localHost) {
        result.hasOffer = Link().reward.hostState && Link().reward.hostState->PendingOffer();
        result.choicePending = Link().reward.pendingChoice.has_value();
        if (Link().reward.response) {
            result.accepted = Link().reward.response->type == online_reward::Type::Accepted;
            result.rejected = Link().reward.response->type == online_reward::Type::Rejected;
        }
        result.resultsPending = Link().reward.pendingResultsReady.has_value();
        result.resultsConfirmed = Link().reward.resultsAck.has_value();
    } else {
        result.hasOffer = Link().reward.offer.has_value();
        if (Link().reward.guestState) {
            result.choicePending = Link().reward.guestState->PendingChoice() != nullptr;
            result.accepted = Link().reward.guestState->Accepted();
            result.rejected = Link().reward.guestState->Rejected();
        }
        if (Link().reward.resultsGuest) {
            result.resultsPending = Link().reward.resultsGuest->Pending() != nullptr;
            result.resultsConfirmed = Link().reward.resultsGuest->Confirmed();
        }
    }
    return result;
}

static bool PublishPeerReadiness(bool resourcesReady, std::uint64_t returnEpoch, bool rematch) {
    if (GetHandshakeStatus().compatibility != Compatibility::Compatible) return false;
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost)) return false;
    arena_wire::Packet packet{};
    bool turned = false;  // ready until now and no longer: some callers say that once
    {
        std::lock_guard lock(g_statusMutex);
        const DWORD now = GetTickCount();
        if (!ArenaBoundLocked(live, localHost, now)) {
            if (Link().arena.armed) ResetArenaLocked();
            return false;
        }
        if (Link().arena.localReadySequence == 0xFFFFFFFFu) {
            ResetArenaLocked();
            return false;
        }
        arena_wire::Message message;
        message.slot = live.localMember;
        message.senderIsHost = localHost;
        message.resourcesReady = resourcesReady;
        message.senderChallenge = Link().arena.localChallenge;
        message.recipientChallenge = Link().arena.peerChallenge;
        message.snapshot.phase = ArenaPhase::Ready;
        if (returnEpoch) {
            const auto& snapshot = localHost ? Link().arena.sent : Link().arena.received;
            if (!snapshot.CanReturn(returnEpoch)) return false;
            message.returning = true;
            message.rematch = localHost && rematch;
            message.snapshot.epoch = returnEpoch;
        }
        message.snapshot.sequence = ++Link().arena.localReadySequence;
        message.loads = g_localEnemyLoads;
        if (!arena_wire::Encode(message, packet)) return false;
        turned = Link().arena.localReady && !resourcesReady;
    }
    SendToPartner(live, packet, turned ? online_wire::Say::Last : online_wire::Say::Pulse);
    {
        std::lock_guard lock(g_statusMutex);
        const DWORD now = GetTickCount();
        if (!ArenaBoundLocked(live, localHost, now)) return false;
        Link().arena.localReady = resourcesReady;
        Link().arena.localReadyAt = now;
    }
    return true;
}

bool PublishArenaReadiness(bool ready, std::uint64_t epoch, bool rematch) {
    return EachPeer([&] { return PublishPeerReadiness(ready, epoch, rematch); });
}

std::uintptr_t LiveSessionHandle() {
    LiveSession live;
    return ReadLiveSession(live) ? live.session : 0;
}

static bool SendArenaSnapshot(const ArenaSnapshot& snapshot, bool nextArena) {
    if (GetHandshakeStatus().compatibility != Compatibility::Compatible) return false;
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || !localHost) return false;
    std::variant<arena_wire::Packet, arena_wire::GroupPacket> frame;
    const bool groupHud = snapshot.hud && (snapshot.players > 2 || (snapshot.hud->stop && snapshot.hud->stop->deposits));
    {
        std::lock_guard lock(g_statusMutex);
        const DWORD now = GetTickCount();
        if (!ArenaBoundLocked(live, localHost, now)) {
            if (Link().arena.armed) ResetArenaLocked();
            return false;
        }
        const bool localReady = Recent(Link().arena.localReady, Link().arena.localReadyAt, now);
        if (snapshot.phase == ArenaPhase::Ready ||
            ((snapshot.phase == ArenaPhase::Preparing || snapshot.phase == ArenaPhase::Active) &&
             (!localReady || !Recent(Link().arena.peerReady, Link().arena.peerReadyAt, now)))) return false;
        arena_wire::Message message;
        message.slot = live.localMember;
        message.senderIsHost = true;
        message.resourcesReady = localReady;
        message.senderChallenge = Link().arena.localChallenge;
        message.recipientChallenge = Link().arena.peerChallenge;
        message.snapshot = snapshot;
        message.snapshot.players = static_cast<std::uint8_t>(g_group.players);
        if (groupHud) {
            if (!arena_wire::Encode(message, frame.emplace<arena_wire::GroupPacket>())) return false;
        } else if (!arena_wire::Encode(message, std::get<arena_wire::Packet>(frame))) return false;
        if (nextArena) {
            if (!Link().intermission.armed || !Link().intermission.host || Link().intermission.epoch != Link().arena.sent.lastSnapshot.epoch ||
                !online_intermission::VotedForContinuation(Link().intermission.actions.Latest(), Link().intermission.sentView,
                                                          Link().intermission.epoch, message.snapshot.stage) ||
                !Link().arena.sent.BeginContinuation(message)) return false;
            ResetArenaStreamsLocked();
        } else if (!Link().arena.sent.Accept(message)) return false;
    }
    // The match's end is said once, and again only if it did not go; every other one goes again with the next second's.
    const bool last = snapshot.phase == ArenaPhase::Aborted;
    const auto say = last ? online_wire::Say::Last : online_wire::Say::Pulse;
    return std::visit([&](const auto& packet) { return SendToPartner(live, packet, say); }, frame) || !last;
}

bool PublishArenaSnapshot(const ArenaSnapshot& snapshot) {
    return EachPeer([&] { return SendArenaSnapshot(snapshot, false); });
}
bool PublishPeerSnapshot(const ArenaSnapshot& snapshot) { return SendArenaSnapshot(snapshot, false); }
bool CanPublishNextArena(std::uint64_t epoch, int stage, int players) {
    std::lock_guard lock(g_statusMutex);
    if (!g_group.Host() || players != g_group.players || players < 2 || players > online_roster::kMaxPlayers) return false;
    for (int seat = 1; seat < players; ++seat) {
        const auto& exchange = g_links[seat - 1].intermission;
        if (!exchange.armed || !exchange.host || exchange.epoch != epoch ||
            !online_intermission::QueuedForContinuation(exchange.actions.Latest(), exchange.sentView, epoch, stage, players, seat))
            return false;
    }
    return true;
}
bool PublishNextArena(const ArenaSnapshot& preparing) { return EachPeer([&] { return SendArenaSnapshot(preparing, true); }); }

std::optional<ArenaExchangeStatus> GuestWipeAtTeardown() {
    std::lock_guard lock(g_statusMutex);
    const auto& window = Link().arena.received;
    if (!Link().arena.armed || Link().arena.host || !window.HasFreshWipe(Link().arena.snapshotAt, GetTickCount(), kArenaHeartbeatMs))
        return std::nullopt;
    ArenaExchangeStatus receipt;
    receipt.armed = receipt.hasSnapshot = true;
    receipt.localSlot = Link().arena.localSlot;
    receipt.peerSlot = Link().arena.peerSlot;
    receipt.snapshot = window.lastSnapshot;
    return receipt;
}

std::optional<ArenaSnapshot> AdoptNextArena(std::uint64_t clearedEpoch) {
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host) || host) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    const DWORD now = GetTickCount();
    if (!ArenaBoundLocked(live, false, now) || !Link().arena.nextArena ||
        !Recent(true, Link().arena.nextArenaAt, now) || !Recent(Link().arena.localReady, Link().arena.localReadyAt, now) ||
        !Recent(Link().arena.peerReady, Link().arena.peerReadyAt, now) || !Link().intermission.armed ||
        Link().intermission.epoch != clearedEpoch || Link().arena.received.lastSnapshot.epoch != clearedEpoch ||
        !Link().arena.received.BeginContinuation(*Link().arena.nextArena)) return std::nullopt;
    Link().arena.snapshotAt = Link().arena.nextArenaAt;
    Link().arena.nextArena.reset();
    ResetArenaStreamsLocked();
    return Link().arena.received.lastSnapshot;
}

static ArenaExchangeStatus PeerArenaStatus() {
    const auto handshake = GetHandshakeStatus();
    LiveSession live;
    bool localHost = false;
    const bool available = handshake.compatibility == Compatibility::Compatible &&
                           ReadLiveSession(live) && ReadArenaRole(localHost);
    std::lock_guard lock(g_statusMutex);
    const DWORD now = GetTickCount();
    if (!available || !ArenaBoundLocked(live, localHost, now)) {
        if (Link().arena.armed) {
            // Not said yet: the handshake still stands, so RE5's role or the arena's binding went.
            if (handshake.compatibility == Compatibility::Compatible)
                SayConnectionLostLocked(available ? "the arena's pair no longer matches" : "RE5 no longer says who hosts", live.session != 0,
                                        live.manager, live.session);
            ResetArenaLocked();
        }
        return {};
    }
    ArenaExchangeStatus result;
    result.armed = true;
    result.localIsHost = Link().arena.host;
    result.localSlot = Link().arena.localSlot;
    result.peerSlot = Link().arena.peerSlot;
    result.localReady = Recent(Link().arena.localReady, Link().arena.localReadyAt, now);
    result.peerReady = Recent(Link().arena.peerReady, Link().arena.peerReadyAt, now);
    result.peerWithdrew = !Link().arena.peerReady && Link().arena.peerReadyAt != 0 && Recent(true, Link().arena.peerReadyAt, now);
    const auto& window = localHost ? Link().arena.sent : Link().arena.received;
    result.hasSnapshot = window.hasSnapshot;
    result.snapshot = window.lastSnapshot;
    result.guestAck = window.guestAck;
    result.guestDamage = window.guestDamage;
    if (window.CanReturn(Link().arena.peerReturnEpoch)) {
        result.peerReturnEpoch = Link().arena.peerReturnEpoch;
        result.peerRematch = Link().arena.peerRematch;
    }
    result.snapshotStale = !localHost && result.hasSnapshot && now - Link().arena.snapshotAt > kArenaHeartbeatMs;
    result.peerLoads = Link().arena.peerLoads;
    result.loadSerials[CurrentPeer()] = Link().arena.peerLoadsSerial;
    return result;
}

ArenaExchangeStatus GetArenaExchangeStatus() {
    auto result = PeerArenaStatus();
    const auto group = CurrentGroup();
    result.loadPeers = group.Peers();
    if (result.loadPeers > 1) result.CheckLoadingGuest(CurrentPeer(), result.peerReady);
    for (int p = 0; p < group.Peers(); ++p) {
        if (p == CurrentPeer()) continue;
        PeerScope select(p);
        const auto other = PeerArenaStatus();
        result.IncludeLoads(other, p);
        result.CheckLoadingGuest(p, other.peerReady);
        result.armed &= other.armed;
        result.localReady &= other.localReady;
        result.peerReady &= other.peerReady;
        result.peerWithdrew |= other.peerWithdrew;
        if (result.peerReturnEpoch != other.peerReturnEpoch) result.peerReturnEpoch = 0;
    }
    return result;
}

void SetLocalEnemyLoads(std::optional<online_new_enemies::Extras> loads) {
    std::lock_guard lock(g_statusMutex);
    g_localEnemyLoads = loads;
}

}  // namespace rmre5::netprobe
