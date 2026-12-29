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
#include <vector>

#include "MinHook.h"
#include "engine.h"
#include "log.h"
#include "memory.h"
#include "online_handshake_codec.h"
#include "online_intermission_codec.h"
#include "online_lobby_gate.h"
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
HandshakeStatus g_handshake;
std::uintptr_t g_handshakeManager = 0;
std::uintptr_t g_handshakeSession = 0;
std::uint64_t g_localChallenge = 0;
std::uint64_t g_peerChallenge = 0;
DWORD g_handshakeStarted = 0;
DWORD g_handshakeLastReceived = 0;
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
ArenaExchange g_arena;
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
InventoryExchange g_inventory;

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
RewardExchange g_reward;

struct SelectionExchange {
    bool armed = false;
    bool host = false;
    std::uint64_t epoch = 0;
    std::optional<online_selection::Sender> sender;
    std::optional<online_selection::Receiver> receiver;
    std::optional<online_selection::Message> pending;
    std::optional<online_selection::Message> ack;
};
SelectionExchange g_selection;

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
IntermissionExchange g_intermission;
online_chest::Exchange g_chests;
online_specials::Inbox g_specialsIn;  // the host's: the guest's special uses
online_runcard::Inbox g_runCardIn;    // each machine's: the partner's RUN card side (2026-12-09)
online_bonus::Inbox g_bonusIn;        // the guest's: the host's hourglasses and card; the host's: the guest's report (2026-12-17)
online_supply::Inbox g_supplyIn;      // each machine's: the partner's supply crate (2026-12-19)
tauntset::Inbox g_tauntIn;            // each machine's: the partner's newest taunt (2026-12-29)
DWORD g_tauntInAt = 0;                 // ... when it came (GetTickCount)
droneview::Inbox g_droneIn;           // each machine's: the downed partner's newest ping (2026-12-23)
dronefly::Inbox g_dronePoseIn;        // each machine's: the downed partner's drone, newest (2026-12-25) ...
DWORD g_dronePoseAt = 0;              // ... and when it came (GetTickCount)
online_nemesis::Inbox g_nemesisIn;    // the guest's: the host's Nemesis fight, newest (2026-12-25)
online_gunwire::Inbox g_gunWireIn;    // the guest's: the host's seats' element guns, blasts and clouds, newest (2026-12-28)
// Each machine's: the partner's word on an arena that does not start (2026-12-20). The handshake's, not an arena's: it goes
// with the handshake (ResetHandshake, BeginHandshake) and stays through an arena's end.
online_stuck::Inbox g_stuckIn;
// The partner's last hello in the Rogue lobby (online_lobby_gate.h, 2026-12-10, the 9 Dec tester logs): when it came
// (GetTickCount, 0 none) and what it said. g_statusMutex.
LobbyHelloHeard g_lobbyHello;

void ResetArenaStreamsLocked() {
    g_inventory = {}; g_reward = {}; g_selection = {}; g_intermission.Reset(); g_chests = {}; g_specialsIn = {}; g_runCardIn = {};
    g_bonusIn = {};
    g_supplyIn = {};
    g_droneIn = {};
    g_dronePoseIn = {};
    g_dronePoseAt = 0;
    g_nemesisIn = {};
    g_gunWireIn = {};
}
void ResetArenaLocked() { g_arena = {}; ResetArenaStreamsLocked(); }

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
    if (!SafeRead(manager + kManagerSession, session) || session < 0x10000 ||
        !SafeRead(session, table) || table < 0x10000 ||
        !SafeRead(table + kSessionSendCustomMessage, send) || !IsGameCode(send) ||
        !SafeRead(manager + kManagerLocalMember, local) || local >= 16) return false;
    live = {manager, session, send, local};
    return true;
}

// RE5's queue of messages for the partner (online_wire_limit.h): the fullest of its members' (0x2170 apart in NetworkSession:
// the connection +0x508C4, the queue's size +0x50924, its bytes in use +0x50928).
struct SendQueue {
    std::uint32_t used = 0, capacity = 0;
};
SendQueue ReadSendQueue(std::uintptr_t session) {
    SendQueue fullest;
    for (std::uintptr_t member = 0; session && member < 16; ++member) {
        const std::uintptr_t at = session + member * 0x2170;
        std::uint32_t connection = 0, capacity = 0, used = 0;
        if (!SafeRead(at + 0x508C4, connection) || !connection || !SafeRead(at + 0x50924, capacity) ||
            !SafeRead(at + 0x50928, used) || capacity != 0x2000 || used > capacity) continue;
        if (!fullest.capacity || used > fullest.used) fullest = {used, capacity};
    }
    return fullest;
}

// Every message of ours goes here (vtable +0x4C, broadcast -2: every member but this one), from the game's thread. Its size is
// checked when the mod is built: a bigger one would stop RE5's queue for good. A queue near its end takes no more of ours
// (false): RE5 drops the partner when it is full. Its sender says it again; one said once is Say::Last and has room of its own.
online_wire::Gate g_sendGate;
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
    const SendQueue queue = ReadSendQueue(live.session);
    const DWORD now = std::max<DWORD>(GetTickCount(), 1);
    if (queue.capacity) {
        g_sendQueueSeen = queue.used;
        g_sendQueueSeenAt = now;
    }
    const bool room = !queue.capacity || g_sendGate.Takes(queue.used, queue.capacity, size, count, now, say);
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
    for (std::size_t i = 0; i < count; ++i) send(live.session, bytes + i * size, static_cast<unsigned>(size), -2);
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
    const auto host = ReadOr<std::int32_t>(gw + 0x574, -1);
    const auto local = ReadOr<std::int32_t>(gw + 0x578, -1);
    if (host < 0 || host >= 4 || local < 0 || local >= 4) return false;
    localIsHost = host == local;
    return true;
}

bool ArenaBoundLocked(const LiveSession& live, bool localIsHost, DWORD now) {
    return g_arena.armed && g_handshakeArmed && g_handshake.compatibility == Compatibility::Compatible &&
           g_handshakeLastReceived && now - g_handshakeLastReceived <= kHeartbeatTimeoutMs &&
           g_arena.host == localIsHost && g_arena.manager == live.manager && g_arena.session == live.session &&
           g_arena.localSlot == live.localMember && g_arena.peerSlot == g_handshake.peerSlot &&
           g_arena.peerSlot < 16 && g_arena.peerSlot != live.localMember &&
           g_arena.localChallenge == g_localChallenge && g_arena.peerChallenge == g_peerChallenge &&
           g_localChallenge && g_peerChallenge &&
           g_handshakeManager == live.manager && g_handshakeSession == live.session;
}

bool Recent(bool value, DWORD at, DWORD now) { return arena_wire::Fresh(value, at, now, kArenaHeartbeatMs); }

bool InventoryBoundLocked(const LiveSession& live, bool localHost, DWORD now) {
    if (!g_inventory.armed || g_inventory.host != localHost || !ArenaBoundLocked(live, localHost, now)) return false;
    const auto& window = localHost ? g_arena.sent : g_arena.received;
    return window.hasSnapshot && window.lastSnapshot.epoch == g_inventory.epoch &&
           InventoryAllowedInPhase(window.lastSnapshot.phase) &&
           (localHost || now - g_arena.snapshotAt <= kArenaHeartbeatMs);
}

bool RewardBoundLocked(const LiveSession& live, bool localHost, DWORD now) {
    if (!g_reward.armed || g_reward.host != localHost || !ArenaBoundLocked(live, localHost, now)) return false;
    const auto& window = localHost ? g_arena.sent : g_arena.received;
    return window.hasSnapshot && window.lastSnapshot.epoch == g_reward.epoch &&
           RewardAllowedInPhase(window.lastSnapshot.phase) &&
           (localHost || now - g_arena.snapshotAt <= kArenaHeartbeatMs);
}

bool SelectionBoundLocked(const LiveSession& live, bool localHost, DWORD now) {
    if (!g_selection.armed || g_selection.host != localHost || !ArenaBoundLocked(live, localHost, now)) return false;
    const auto& window = localHost ? g_arena.sent : g_arena.received;
    return window.hasSnapshot && window.lastSnapshot.epoch == g_selection.epoch &&
           SelectionAllowedInPhase(window.lastSnapshot.phase) &&
           (localHost || now - g_arena.snapshotAt <= kArenaHeartbeatMs);
}

bool IntermissionBoundLocked(const LiveSession& live, bool localHost, DWORD now) {
    if (!g_intermission.armed || g_intermission.host != localHost || !ArenaBoundLocked(live, localHost, now)) return false;
    const auto& window = localHost ? g_arena.sent : g_arena.received;
    return window.hasSnapshot && window.lastSnapshot.epoch == g_intermission.epoch &&
           window.lastSnapshot.phase == ArenaPhase::Cleared &&
           (localHost || now - g_arena.snapshotAt <= kArenaHeartbeatMs);
}

std::optional<online_inventory::Binding> ChestBindingLocked(const LiveSession& live, bool host, DWORD now) {
    if (!ArenaBoundLocked(live, host, now) || !Recent(g_arena.peerReady, g_arena.peerReadyAt, now) ||
        !Recent(g_arena.localReady, g_arena.localReadyAt, now)) return std::nullopt;
    const auto& window = host ? g_arena.sent : g_arena.received;
    if (!window.hasSnapshot || (!host && now - g_arena.snapshotAt > kArenaHeartbeatMs) ||
        (window.lastSnapshot.phase != ArenaPhase::Active && window.lastSnapshot.phase != ArenaPhase::Cleared)) return std::nullopt;
    return online_inventory::Binding{g_arena.localSlot, g_arena.peerSlot, g_arena.localChallenge,
                                     g_arena.peerChallenge, window.lastSnapshot.epoch};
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
            (request.kind != online_chest::Kind::Finished || g_arena.sent.lastSnapshot.phase == ArenaPhase::Cleared))
            g_chests.Accept(request);
    } else {
        online_chest::State state;
        if (online_chest::Decode(*binding, packet, state)) g_chests.Accept(state);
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
    if (binding && online_specials::Decode(*binding, packet, message)) g_specialsIn.Accept(message);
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
    if (binding && online_runcard::Decode(*binding, packet, message) && message.fromHost != host) (void)g_runCardIn.Accept(message);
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
    if (binding && online_supply::Decode(*binding, packet, message) && message.fromHost != host) (void)g_supplyIn.Accept(message);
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
    if (binding && online_nemesis::Decode(*binding, packet, message)) (void)g_nemesisIn.Accept(message);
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
    if (binding && online_gunwire::Decode(*binding, packet, message)) (void)g_gunWireIn.Accept(message);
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
    if (binding && droneview::Decode(*binding, packet, ping) && ping.fromHost != host) (void)g_droneIn.Accept(ping);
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
    if (binding && tauntset::Decode(*binding, packet, taunt) && taunt.fromHost != host && g_tauntIn.Accept(taunt)) g_tauntInAt = GetTickCount();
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
    if (binding && dronefly::Decode(*binding, packet, pose) && pose.fromHost != host && g_dronePoseIn.Accept(pose))
        g_dronePoseAt = std::max<DWORD>(GetTickCount(), 1);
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
        if (online_bonus::Decode(*binding, packet, report)) (void)g_bonusIn.Accept(report);
    } else {
        online_bonus::State state;
        if (online_bonus::Decode(*binding, packet, state)) (void)g_bonusIn.Accept(state);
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
    const online_inventory::Binding b{g_arena.localSlot, g_arena.peerSlot, g_arena.localChallenge,
                                       g_arena.peerChallenge, g_intermission.epoch};
    if (host) {
        online_intermission::Action incoming;
        if (!online_intermission::wire::DecodeAction(b, packet, incoming)) return;
        const auto& previous = g_intermission.actions.Latest();
        if (previous && incoming.request > previous->request &&
            (!g_intermission.sentView || g_intermission.sentView->acknowledged < previous->request)) return;
        (void)g_intermission.actions.Accept(b, packet);
    } else (void)g_intermission.views.Accept(b, packet);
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
        if (g_selection.sender && g_selection.sender->OnAck(message))
            RM_LOGI("online selection: peer %s local selection", message.type == online_selection::Type::Accepted ? "accepted" : "rejected");
        return;
    }
    if (!g_selection.receiver) return;
    const auto decision = g_selection.receiver->Inspect(message);
    if (decision == online_inventory::Decision::New) {
        if (!g_selection.pending) {
            g_selection.pending = std::move(message);
            RM_LOGI("online selection: peer selection queued for validation");
        }
    } else if (decision == online_inventory::Decision::Duplicate || decision == online_inventory::Decision::Refused) {
        online_selection::Message ack;
        if (g_selection.receiver->Acknowledge(message, ack)) g_selection.ack = std::move(ack);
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
    if (!g_reward.heard.Add(part.data(), part.size(), packet) || !online_reward::Decode(packet.data(), packet.size(), message)) return;
    if (localHost) {
        if (message.type == online_reward::Type::ResultsReady) {
            if (!g_reward.resultsHost) return;
            const auto decision = g_reward.resultsHost->Inspect(message);
            if (decision == online_inventory::Decision::New) {
                if (!g_reward.pendingResultsReady) g_reward.pendingResultsReady = message;
            } else if (decision == online_inventory::Decision::Duplicate) {
                online_reward::Message ack;
                if (g_reward.resultsHost->Acknowledge(message, ack)) g_reward.resultsAck = std::move(ack);
            }
            return;
        }
        if (!g_reward.hostState) return;
        const auto decision = g_reward.hostState->Inspect(message);
        if (decision == online_inventory::Decision::New) {
            if (!g_reward.pendingChoice) {
                g_reward.pendingChoice = message;
                RM_LOGI("online reward: guest choice queued for host validation (offer=%llu)",
                        static_cast<unsigned long long>(message.offerId));
            }
        } else if (decision == online_inventory::Decision::Duplicate || decision == online_inventory::Decision::Refused) {
            online_reward::Message response;
            if (g_reward.hostState->Acknowledge(message, response)) g_reward.response = std::move(response);
        }
        return;
    }
    if (message.type == online_reward::Type::ResultsReadyAck) {
        if (g_reward.resultsGuest && g_reward.resultsGuest->OnAck(message))
            RM_LOGI("online reward: results-ready acknowledged by host");
        return;
    }
    if (!g_reward.guestState) return;
    if (message.type == online_reward::Type::Offers) {
        if (g_reward.guestState->Observe(message) == online_inventory::Decision::New) {
            g_reward.offer = message;
            RM_LOGI("online reward: host offer received (offer=%llu)", static_cast<unsigned long long>(message.offerId));
        }
    } else if (g_reward.guestState->OnResponse(message)) {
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
            if (!g_inventory.snapshotReceiver) return;
            const auto decision = g_inventory.snapshotReceiver->Inspect(message);
            if (decision == online_inventory::Decision::New) {
                if (!g_inventory.pendingSnapshot) {
                    g_inventory.pendingSnapshot = message;
                    RM_LOGI("online inventory: guest snapshot revision %u queued for validation", message.revision);
                }
            } else if (decision == online_inventory::Decision::Duplicate || decision == online_inventory::Decision::Refused) {
                online_inventory::Message ack;
                if (g_inventory.snapshotReceiver->Acknowledge(message, ack)) g_inventory.snapshotAck = ack;
            }
            return;
        }
        if (!g_inventory.sender || !g_inventory.sender->OnAck(message)) return;
        RM_LOGI("online inventory: guest %s command revision %u",
                message.type == online_inventory::Type::Accepted ? "accepted" : "rejected", message.revision);
        return;
    }
    if ((message.type == online_inventory::Type::Accepted || message.type == online_inventory::Type::Rejected) && !message.commandAck) {
        if (g_inventory.snapshotSender && g_inventory.snapshotSender->OnAck(message))
            RM_LOGI("online inventory: host %s snapshot revision %u",
                    message.type == online_inventory::Type::Accepted ? "accepted" : "rejected", message.revision);
        return;
    }
    if (!g_inventory.receiver) return;
    const auto decision = g_inventory.receiver->Inspect(message);
    if (decision == online_inventory::Decision::New) {
        // A duplicate received while the game thread has not applied the first
        // copy must not enqueue another application or replace its payload.
        if (!g_inventory.pendingCommand) {
            g_inventory.pendingCommand = message;
            RM_LOGI("online inventory: command revision %u queued for local validation", message.revision);
        }
    } else if (decision == online_inventory::Decision::Duplicate || decision == online_inventory::Decision::Refused) {
        online_inventory::Message ack;
        if (g_inventory.receiver->Acknowledge(message, ack)) g_inventory.lastAck = ack;
    }
}

void ReceiveArena(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    arena_wire::Packet packet{};
    if (!bytes || size != packet.size() || !SafeCopy(packet.data(), reinterpret_cast<std::uintptr_t>(bytes), packet.size())) return;
    arena_wire::Message message;
    if (!arena_wire::Decode(packet.data(), packet.size(), message)) return;
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || live.manager != manager || !ReadArenaRole(localHost)) return;
    std::lock_guard lock(g_statusMutex);
    const DWORD now = GetTickCount();
    if (!ArenaBoundLocked(live, localHost, now)) {
        if (g_arena.armed) ResetArenaLocked();
        return;
    }
    if (!arena_wire::MatchesPeer(message, localHost, live.localMember, g_arena.peerSlot,
                                 g_arena.localChallenge, g_arena.peerChallenge)) return;
    const auto phase = message.snapshot.phase;
    if (phase != ArenaPhase::Ready && (localHost || !message.senderIsHost)) return;
    if ((phase == ArenaPhase::Preparing || phase == ArenaPhase::Active) &&
        (!Recent(g_arena.localReady, g_arena.localReadyAt, now) ||
         !Recent(g_arena.peerReady, g_arena.peerReadyAt, now))) return;
    if (!localHost && phase == ArenaPhase::Preparing && g_intermission.sentAction &&
        g_intermission.sentAction->kind == online_intermission::Kind::VoteRoute &&
        g_intermission.sentAction->epoch == g_arena.received.lastSnapshot.epoch) {
        auto next = g_arena.received;
        if (next.BeginContinuation(message)) {
            if (!g_arena.nextArena || (g_arena.nextArena->snapshot.target == message.snapshot.target &&
                                       g_arena.nextArena->snapshot.sequence < message.snapshot.sequence)) {
                g_arena.nextArena = message;
                g_arena.nextArenaAt = now;
            }
            return; // keep the old exchange live until its game-thread users have finished their tick
        }
    }
    const auto& snapshot = localHost ? g_arena.sent : g_arena.received;
    if (message.returning && !snapshot.CanReturn(message.snapshot.epoch)) return;
    if (!g_arena.received.Accept(message)) return;
    if (phase == ArenaPhase::Ready) {
        if (message.returning) g_arena.peerReturnEpoch = message.snapshot.epoch;
        const bool changed = g_arena.peerReady != message.resourcesReady;
        g_arena.peerReady = message.resourcesReady;
        g_arena.peerReadyAt = now;
        if (changed) RM_LOGI("online arena: peer resource readiness %s", message.resourcesReady ? "ready" : "not ready");
        if (message.loads && message.loads != g_arena.peerLoads)
            RM_LOGI("online new enemies: the partner's PC holds classes=%08x variants=%02x mod=%u", message.loads->classes,
                    message.loads->variants, message.loads->mod);
        if (message.loads) {
            g_arena.peerLoads = message.loads;
            ++g_arena.peerLoadsSerial;
        }
    } else {
        g_arena.snapshotAt = now;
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
    const bool fresh = !g_lobbyHello.at || g_lobbyHello.slot != hello.slot || g_lobbyHello.modVersion != hello.modVersion;
    g_lobbyHello.at = GetTickCount();
    if (!g_lobbyHello.at) g_lobbyHello.at = 1;
    g_lobbyHello.slot = hello.slot;
    g_lobbyHello.modVersion = hello.modVersion;
    if (fresh) RM_LOGI("online lobby: Rogue hello from member slot %u (Rogue Mercenaries %s)", hello.slot, hello.modVersion.c_str());
}

void ReceiveHandshake(std::uintptr_t manager, const std::uint8_t* bytes, std::uint32_t size) {
    wire::Packet packet{};
    if (!bytes || size != packet.size() || !SafeCopy(packet.data(), reinterpret_cast<std::uintptr_t>(bytes), packet.size())) return;
    wire::Hello hello;
    if (!wire::Decode(packet.data(), packet.size(), hello)) {
        RM_LOGW("online handshake: malformed identity discarded");
        return;
    }
    LiveSession live;
    if (!ReadLiveSession(live) || live.manager != manager || hello.slot == live.localMember) return;
    std::lock_guard lock(g_statusMutex);
    if (!g_handshakeArmed || !g_identity.valid() || !g_handshakeManager ||
        g_handshakeManager != live.manager || g_handshakeSession != live.session ||
        g_handshake.compatibility == Compatibility::SessionChanged ||
        g_handshake.compatibility == Compatibility::TimedOut) return;
    const DWORD now = GetTickCount();
    if (now - g_handshakeStarted > kHandshakeTimeoutMs && !g_handshakeLastReceived) {
        g_handshake.compatibility = Compatibility::TimedOut;
        return;
    }
    const auto previousCompatibility = g_handshake.compatibility;
    const auto previousSlot = g_handshake.peerSlot;
    const auto previousPeerChallenge = g_peerChallenge;
    if (wire::ChangedPeer(previousSlot, previousPeerChallenge, hello)) {
        g_handshake.compatibility = Compatibility::SessionChanged;
        ResetArenaLocked();
        RM_LOGW("online handshake: peer slot or session challenge changed; exchange stopped");
        return;
    }
    g_handshake.peerSlot = hello.slot;
    g_peerChallenge = hello.nonce;
    g_handshakeLastReceived = now;
    if (hello.identity.modVersion != g_identity.modVersion || hello.identity.adapterVersion != g_identity.adapterVersion)
        g_handshake.compatibility = Compatibility::VersionMismatch;
    else if (hello.identity.configSha256 != g_identity.configSha256)
        g_handshake.compatibility = Compatibility::ContentMismatch;
    else if (wire::Acknowledged(previousCompatibility == Compatibility::Compatible, g_localChallenge, hello.echo))
        g_handshake.compatibility = Compatibility::Compatible;
    else
        g_handshake.compatibility = Compatibility::Waiting;
    if (g_handshake.compatibility == Compatibility::Compatible) {
        g_pairedManager = g_handshakeManager;  // the session two compatible games share, until RE5's is another (LastPartnerWord)
        g_pairedSession = g_handshakeSession;
    }
    if (g_handshake.compatibility != Compatibility::Compatible && g_arena.armed) ResetArenaLocked();
    if (previousCompatibility != g_handshake.compatibility || previousSlot != hello.slot ||
        previousPeerChallenge != hello.nonce) {
        RM_LOGI("online handshake: peer slot %u identity received, result %d, challenge acknowledged=%d",
                hello.slot, static_cast<int>(g_handshake.compatibility), hello.echo == g_localChallenge ? 1 : 0);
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
    if (!g_handshakeArmed || g_handshake.compatibility != Compatibility::Compatible || !g_handshakeLastReceived ||
        now - g_handshakeLastReceived > kHeartbeatTimeoutMs || g_handshakeManager != live.manager || g_handshakeSession != live.session ||
        g_handshake.peerSlot >= 16 || g_handshake.peerSlot == live.localMember || !g_localChallenge || !g_peerChallenge) return std::nullopt;
    return online_inventory::Binding{live.localMember, g_handshake.peerSlot, g_localChallenge, g_peerChallenge, online_stuck::kBindingEpoch};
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
    if (binding && online_stuck::Decode(*binding, packet, message) && message.fromHost != host) (void)g_stuckIn.Accept(message);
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
    return SendToPartner(live, packet, online_wire::Say::Pulse);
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
        cmp dword ptr [esp + 4], 152
        jne forward_to_game
        cmp dword ptr [edi + 4], 32484D52h  // "RMH2" identifies our handshake
        jne forward_to_game
        jmp consume_probe
    check_arena_size:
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
    ResetArenaLocked();
    g_stuckIn = {};
    g_identity = {};
    g_handshake = {};
    g_handshakeArmed = false;
    g_handshakeManager = g_handshakeSession = 0;
    g_localChallenge = g_peerChallenge = 0;
    g_handshakeStarted = g_handshakeLastReceived = 0;
    g_status.hookInstalled = hookInstalled;
    g_status.message = hookInstalled ? "Test armed. Start a Duo NETWORK match." : "The online test hook is unavailable.";
    RM_LOGI("online probe: a new menu-driven test was armed");
}

Status GetStatus() {
    std::lock_guard lock(g_statusMutex);
    return g_status;
}

bool BeginHandshake(const online::Identity& identity) {
    std::uint64_t challenge = 0;
    const bool valid = wire::ValidIdentity(identity);
    const bool randomOk = valid && BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&challenge),
                                                   sizeof(challenge), BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0 && challenge != 0;
    std::lock_guard lock(g_statusMutex);
    ResetArenaLocked();
    g_stuckIn = {};
    g_handshake = {};
    g_identity = {};
    g_handshakeManager = g_handshakeSession = 0;
    g_localChallenge = g_peerChallenge = 0;
    g_handshakeStarted = g_handshakeLastReceived = 0;
    g_handshakeArmed = false;
    if (!valid || !randomOk || !g_RmNetProbeOriginal) {
        g_handshake.compatibility = Compatibility::InvalidIdentity;
        RM_LOGW("online handshake: identity, random generator or receiver unavailable");
        return false;
    }
    g_identity = identity;
    g_localChallenge = challenge;
    g_handshakeStarted = GetTickCount();
    g_handshakeArmed = true;
    RM_LOGI("online handshake: fresh session exchange armed");
    return true;
}

void ResetHandshake() {
    std::lock_guard lock(g_statusMutex);
    ResetArenaLocked();
    g_stuckIn = {};
    g_handshake = {};
    g_identity = {};
    g_handshakeManager = g_handshakeSession = 0;
    g_localChallenge = g_peerChallenge = 0;
    g_handshakeStarted = g_handshakeLastReceived = 0;
    g_handshakeArmed = false;
}

bool SendHandshake() {
    if (!g_RmNetProbeOriginal) return false;
    LiveSession live;
    if (!ReadLiveSession(live)) return false;
    wire::Hello hello;
    {
        std::lock_guard lock(g_statusMutex);
        if (!g_handshakeArmed || !g_localChallenge || g_handshake.compatibility == Compatibility::TimedOut ||
            g_handshake.compatibility == Compatibility::SessionChanged) return false;
        const DWORD now = GetTickCount();
        if ((!g_handshakeLastReceived && now - g_handshakeStarted > kHandshakeTimeoutMs) ||
            (g_handshakeLastReceived && now - g_handshakeLastReceived > kHeartbeatTimeoutMs)) {
            g_handshake.compatibility = Compatibility::TimedOut;
            ResetArenaLocked();
            return false;
        }
        if (!g_handshakeManager) {
            g_handshakeManager = live.manager;
            g_handshakeSession = live.session;
        } else if (g_handshakeManager != live.manager || g_handshakeSession != live.session) {
            g_handshake.compatibility = Compatibility::SessionChanged;
            SayConnectionLostLocked("RE5's session is another one", true, live.manager, live.session);
            ResetArenaLocked();
            RM_LOGW("online handshake: live session changed; exchange stopped");
            return false;
        }
        hello.slot = live.localMember;
        hello.nonce = g_localChallenge;
        hello.echo = g_peerChallenge;
        hello.identity = g_identity;
    }
    wire::Packet packet{};
    if (!wire::Encode(hello, packet)) return false;
    SendToPartner(live, packet, online_wire::Say::Pulse);
    {
        std::lock_guard lock(g_statusMutex);
        if (g_handshakeArmed && g_localChallenge == hello.nonce && g_handshakeSession == live.session)
            g_handshake.sent = true;
    }
    return true;
}

HandshakeStatus GetHandshakeStatus() {
    LiveSession live;
    const bool liveNow = ReadLiveSession(live);
    std::lock_guard lock(g_statusMutex);
    if (g_handshakeArmed && g_handshake.compatibility != Compatibility::SessionChanged &&
        g_handshake.compatibility != Compatibility::TimedOut) {
        if (g_handshakeManager && (!liveNow || live.manager != g_handshakeManager || live.session != g_handshakeSession)) {
            g_handshake.compatibility = Compatibility::SessionChanged;
            SayConnectionLostLocked(liveNow ? "RE5's session is another one" : "RE5 closed its session", liveNow, live.manager, live.session);
            ResetArenaLocked();
            return g_handshake;
        }
        const DWORD now = GetTickCount();
        if ((!g_handshakeLastReceived && now - g_handshakeStarted > kHandshakeTimeoutMs) ||
            (g_handshakeLastReceived && now - g_handshakeLastReceived > kHeartbeatTimeoutMs)) {
            g_handshake.compatibility = Compatibility::TimedOut;
            SayConnectionLostLocked(g_handshakeLastReceived ? "the partner's game stopped answering" : "the partner's game never answered",
                                    liveNow, live.manager, live.session);
            ResetArenaLocked();
        }
    }
    return g_handshake;
}

namespace {
void SayConnectionLostLocked(const char* what, bool liveNow, std::uintptr_t manager, std::uintptr_t session) {
    if (!g_arena.armed && !g_handshakeLastReceived) return;  // no pair yet: the lobby's own messages say it
    const DWORD now = GetTickCount();
    const auto ago = [now](DWORD at) { return at ? std::to_string(now - at) + " ms ago" : std::string("never"); };
    const auto root = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
    const auto gw = root ? ReadOr<std::uintptr_t>(root + re5::off::kGameWork, 0) : 0;
    RM_LOGW("online connection: lost: %s; the partner's last word %s (any message of its game %s; Steam's last word on a player: %s), "
            "RE5's last own message kind %d %s, its \"end the session\" %s; "
            "session %08X:%08X, now %s%08X:%08X; online flag %d, this PC's slot %d, the host's %d; game work +0x18 %d, seat statuses "
            "%d %d (+0x620, its seat +0x5DC %d); RE5's queue to the partner held %u of 8192 bytes %s",
            what, ago(g_handshakeLastReceived).c_str(), ago(g_partnerWordAt.load()).c_str(), steamword::LastWordText().c_str(),
            g_nativeMessageKind.load(), ago(g_nativeMessageAt.load()).c_str(),
            ago(g_nativeTerminateAt.load()).c_str(), static_cast<unsigned>(g_handshakeManager), static_cast<unsigned>(g_handshakeSession),
            liveNow ? "" : "none ", static_cast<unsigned>(manager), static_cast<unsigned>(session),
            gw ? ReadOr<std::uint8_t>(gw + 0x56C, 0) : -1, gw ? ReadOr<std::int32_t>(gw + re5::off::kGameOwnSlot, -1) : -1,
            gw ? ReadOr<std::int32_t>(gw + re5::off::kGameHostSlot, -1) : -1, gw ? ReadOr<std::int32_t>(gw + 0x18, -1) : -1,
            gw ? ReadOr<std::int32_t>(gw + 0x620, -1) : -1, gw ? ReadOr<std::int32_t>(gw + 0x624, -1) : -1,
            gw ? ReadOr<std::int32_t>(gw + 0x5DC, -1) : -1, g_sendQueueSeen.load(), ago(g_sendQueueSeenAt.load()).c_str());
}
}  // namespace

bool ArmArenaExchange(bool localIsHost) {
    if (GetHandshakeStatus().compatibility != Compatibility::Compatible) return false;
    LiveSession live;
    bool actualHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(actualHost) || actualHost != localIsHost) return false;
    std::lock_guard lock(g_statusMutex);
    const DWORD now = GetTickCount();
    if (g_arena.armed) {
        if (ArenaBoundLocked(live, actualHost, now)) return true;
        ResetArenaLocked();
    }
    if (!g_handshakeArmed || g_handshake.compatibility != Compatibility::Compatible ||
        !g_handshakeLastReceived || now - g_handshakeLastReceived > kHeartbeatTimeoutMs ||
        g_handshakeManager != live.manager || g_handshakeSession != live.session ||
        !g_localChallenge || !g_peerChallenge || g_handshake.peerSlot >= 16 ||
        g_handshake.peerSlot == live.localMember) return false;
    g_arena.armed = true;
    g_arena.host = actualHost;
    g_arena.manager = live.manager;
    g_arena.session = live.session;
    g_arena.localSlot = live.localMember;
    g_arena.peerSlot = g_handshake.peerSlot;
    g_arena.localChallenge = g_localChallenge;
    g_arena.peerChallenge = g_peerChallenge;
    RM_LOGI("online arena: exchange armed as %s, peer slot %u", actualHost ? "host" : "guest", g_arena.peerSlot);
    return true;
}

void ResetArenaExchange() {
    std::lock_guard lock(g_statusMutex);
    ResetArenaLocked();
}

bool ArmIntermissionExchange(std::uint64_t epoch) {
    if (!epoch || GetHandshakeStatus().compatibility != Compatibility::Compatible) return false;
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host)) return false;
    std::lock_guard lock(g_statusMutex);
    const DWORD now = GetTickCount();
    if (!ArenaBoundLocked(live, host, now)) return false;
    const auto& window = host ? g_arena.sent : g_arena.received;
    if (!window.hasSnapshot || window.lastSnapshot.epoch != epoch || window.lastSnapshot.phase != ArenaPhase::Cleared ||
        (!host && now - g_arena.snapshotAt > kArenaHeartbeatMs)) return false;
    if (g_intermission.armed) return g_intermission.epoch == epoch && IntermissionBoundLocked(live, host, now);
    g_intermission.Reset();
    g_intermission.armed = true;
    g_intermission.host = host;
    g_intermission.epoch = epoch;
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
        const auto& old = g_intermission.sentView;
        if (old && (view.revision < old->revision || view.acknowledged < old->acknowledged ||
                    (view.revision == old->revision && !(view == *old)))) return false;
        const online_inventory::Binding b{g_arena.localSlot, g_arena.peerSlot, g_arena.localChallenge,
                                           g_arena.peerChallenge, g_intermission.epoch};
        if (!online_intermission::wire::EncodeView(b, view, packets)) return false;
        g_intermission.sentView = view;
    }
    return SendToPartner(live, packets.data(), packets.size());
}

std::optional<online_intermission::View> LatestIntermissionView() {
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host) || host) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    return IntermissionBoundLocked(live, host, GetTickCount()) ? g_intermission.views.Latest() : std::nullopt;
}

bool SendIntermissionAction(const online_intermission::Action& action) {
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host) || host) return false;
    online_intermission::wire::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        if (!IntermissionBoundLocked(live, host, GetTickCount())) return false;
        const auto& old = g_intermission.sentAction;
        if (old && (action.request < old->request || (action.request == old->request && !(action == *old)))) return false;
        if (old && action.request > old->request &&
            (!g_intermission.views.Latest() || g_intermission.views.Latest()->acknowledged < old->request)) return false;
        const online_inventory::Binding b{g_arena.localSlot, g_arena.peerSlot, g_arena.localChallenge,
                                           g_arena.peerChallenge, g_intermission.epoch};
        if (!online_intermission::wire::EncodeAction(b, action, packet)) return false;
        g_intermission.sentAction = action;
    }
    SendToPartner(live, packet);
    return true;
}

std::optional<online_intermission::Action> LatestIntermissionAction() {
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host) || !host) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    return IntermissionBoundLocked(live, host, GetTickCount()) ? g_intermission.actions.Latest() : std::nullopt;
}

template<class Message> static bool SendChest(const Message& message, bool senderIsHost) {
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host) || host != senderIsHost) return false;
    online_chest::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        const auto binding = ChestBindingLocked(live, host, GetTickCount());
        if (!binding || !online_chest::Encode(*binding, message, packet) || !g_chests.Accept(message)) return false;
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
    return g_chests.*member;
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
    if (!binding || binding->epoch != epoch || g_specialsIn.epoch != epoch) return std::nullopt;
    GuestSpecials out;
    out.carried = g_specialsIn.carried;
    out.applied = g_specialsIn.applied;
    out.look = g_specialsIn.latest.look;
    out.cue = g_specialsIn.latest.cue;
    out.bossSeen = g_specialsIn.latest.bossSeen;
    out.bossId = g_specialsIn.latest.bossId;
    if (const auto* next = g_specialsIn.Next()) out.next = *next;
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

bool SendDronePing(const droneview::Ping& ping) {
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

bool SendTaunt(const tauntset::Taunt& taunt) {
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

std::optional<tauntset::Taunt> LatestTaunt(std::uint64_t epoch, double* secondsAgo) {
    LiveSession live;
    bool host = false;
    if (!epoch || !ReadLiveSession(live) || !ReadArenaRole(host)) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    if (g_tauntIn.epoch != epoch || !g_tauntIn.sequence || g_tauntIn.latest.fromHost == host) return std::nullopt;
    if (secondsAgo != nullptr) *secondsAgo = static_cast<double>(GetTickCount() - g_tauntInAt) / 1000.0;
    return g_tauntIn.latest;
}

std::optional<droneview::Ping> LatestDronePing(std::uint64_t epoch) {
    LiveSession live;
    bool host = false;
    if (!epoch || !ReadLiveSession(live) || !ReadArenaRole(host)) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    if (g_droneIn.epoch != epoch || !g_droneIn.sequence || g_droneIn.latest.fromHost == host) return std::nullopt;
    return g_droneIn.latest;
}

bool SendDronePose(const dronefly::Pose& pose) {
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host) || host != pose.fromHost) return false;
    // Fewer as RE5's queue to the partner fills, none past 1 KB (dronefly::PoseGoes: they are a look, many a second).
    static DWORD sentAt = 0;
    const DWORD tick = GetTickCount();
    if (const SendQueue queue = ReadSendQueue(live.session);
        queue.capacity && !dronefly::PoseGoes(queue.used, sentAt ? (tick - sentAt) / 1000.0 : 100.0)) return false;
    dronefly::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        const auto binding = ChestBindingLocked(live, host, GetTickCount());
        if (!binding || binding->epoch != pose.epoch || !dronefly::Encode(*binding, pose, packet)) return false;
    }
    if (!SendToPartner(live, packet)) return false;
    sentAt = std::max<DWORD>(tick, 1);
    return true;
}

std::optional<dronefly::Pose> LatestDronePose(std::uint64_t epoch, double* age) {
    LiveSession live;
    bool host = false;
    if (!epoch || !ReadLiveSession(live) || !ReadArenaRole(host)) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    if (g_dronePoseIn.epoch != epoch || !g_dronePoseIn.sequence || g_dronePoseIn.latest.fromHost == host) return std::nullopt;
    if (age != nullptr) *age = g_dronePoseAt ? static_cast<double>(GetTickCount() - g_dronePoseAt) / 1000.0 : 100.0;
    return g_dronePoseIn.latest;
}

bool SendNemesis(const online_nemesis::Message& message) {
    LiveSession live;
    bool host = false;
    if (!message.fromHost || !ReadLiveSession(live) || !ReadArenaRole(host) || !host) return false;
    online_nemesis::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        const auto binding = ChestBindingLocked(live, host, GetTickCount());
        if (!binding || binding->epoch != message.epoch || !online_nemesis::Encode(*binding, message, packet)) return false;
    }
    return SendToPartner(live, packet);
}

std::optional<online_nemesis::Message> LatestNemesis(std::uint64_t epoch) {
    LiveSession live;
    bool host = false;
    if (!epoch || !ReadLiveSession(live) || !ReadArenaRole(host) || host) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    if (g_nemesisIn.epoch != epoch || !g_nemesisIn.sequence) return std::nullopt;
    return g_nemesisIn.latest;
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
    if (g_gunWireIn.epoch != epoch || !g_gunWireIn.sequence) return std::nullopt;
    return g_gunWireIn.latest;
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
    if (!g_stuckIn.latest.sequence || g_stuckIn.latest.fromHost == host) return std::nullopt;
    return g_stuckIn.latest;
}

std::optional<online_supply::Message> LatestSupply(std::uint64_t epoch) {
    LiveSession live;
    bool host = false;
    if (!epoch || !ReadLiveSession(live) || !ReadArenaRole(host)) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    if (g_supplyIn.epoch != epoch || !g_supplyIn.sequence || g_supplyIn.latest.fromHost == host) return std::nullopt;
    return g_supplyIn.latest;
}

std::optional<online_runcard::Message> LatestRunCard(std::uint64_t epoch) {
    LiveSession live;
    bool host = false;
    if (!epoch || !ReadLiveSession(live) || !ReadArenaRole(host)) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    if (g_runCardIn.epoch != epoch || !g_runCardIn.sequence || g_runCardIn.latest.fromHost == host) return std::nullopt;
    return g_runCardIn.latest;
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
    if (!epoch || !g_bonusIn.state || g_bonusIn.state->epoch != epoch) return std::nullopt;
    return g_bonusIn.state;
}
std::optional<online_bonus::Report> LatestBonusReport(std::uint64_t epoch) {
    std::lock_guard lock(g_statusMutex);
    if (!epoch || !g_bonusIn.report || g_bonusIn.report->epoch != epoch) return std::nullopt;
    return g_bonusIn.report;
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

void ForgetLobbyHello() {
    std::lock_guard lock(g_statusMutex);
    g_lobbyHello = {};
}

bool GuestSpecialApplied(std::uint64_t epoch, std::uint32_t use) {
    std::lock_guard lock(g_statusMutex);
    if (g_specialsIn.epoch != epoch) return false;
    g_specialsIn.Applied(use);
    return g_specialsIn.applied == use;
}

bool ArmInventoryExchange(std::uint64_t epoch) {
    if (!epoch || GetHandshakeStatus().compatibility != Compatibility::Compatible) return false;
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost)) return false;
    std::lock_guard lock(g_statusMutex);
    const DWORD now = GetTickCount();
    if (!ArenaBoundLocked(live, localHost, now)) return false;
    const auto& window = localHost ? g_arena.sent : g_arena.received;
    if (!window.hasSnapshot || !InventoryAllowedInPhase(window.lastSnapshot.phase) || window.lastSnapshot.epoch != epoch ||
        (!localHost && now - g_arena.snapshotAt > kArenaHeartbeatMs)) return false;
    if (g_inventory.armed) return g_inventory.epoch == epoch && InventoryBoundLocked(live, localHost, now);
    online_inventory::Binding binding{g_arena.localSlot, g_arena.peerSlot, g_arena.localChallenge, g_arena.peerChallenge, epoch};
    if (!online_inventory::Valid(binding)) return false;
    g_inventory = {};
    g_inventory.armed = true;
    g_inventory.host = localHost;
    g_inventory.epoch = epoch;
    if (localHost) {
        g_inventory.sender.emplace(binding, online_inventory::Type::Command, binding.localSlot);
        g_inventory.snapshotReceiver.emplace(binding, online_inventory::Type::Snapshot);
    } else {
        g_inventory.receiver.emplace(binding, online_inventory::Type::Command, binding.peerSlot);
        g_inventory.snapshotSender.emplace(binding, online_inventory::Type::Snapshot);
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
    const auto& window = localHost ? g_arena.sent : g_arena.received;
    if (!window.hasSnapshot || !SelectionAllowedInPhase(window.lastSnapshot.phase) || window.lastSnapshot.epoch != epoch ||
        (!localHost && now - g_arena.snapshotAt > kArenaHeartbeatMs)) return false;
    if (g_selection.armed) return g_selection.epoch == epoch && SelectionBoundLocked(live, localHost, now);
    online_inventory::Binding binding{g_arena.localSlot, g_arena.peerSlot, g_arena.localChallenge, g_arena.peerChallenge, epoch};
    if (!online_inventory::Valid(binding)) return false;
    g_selection = {};
    g_selection.armed = true;
    g_selection.host = localHost;
    g_selection.epoch = epoch;
    g_selection.sender.emplace(binding);
    g_selection.receiver.emplace(binding);
    RM_LOGI("online selection: exchange armed as %s epoch=%llu", localHost ? "host" : "guest",
            static_cast<unsigned long long>(epoch));
    return true;
}

bool BeginSelection(const online_selection::Selection& selection) {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost)) return false;
    std::lock_guard lock(g_statusMutex);
    return SelectionBoundLocked(live, localHost, GetTickCount()) && g_selection.sender && g_selection.sender->Begin(selection);
}

bool SendSelection() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost)) return false;
    online_selection::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        if (!SelectionBoundLocked(live, localHost, GetTickCount()) || !g_selection.sender) return false;
        const auto* pending = g_selection.sender->Pending();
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
    return g_selection.pending;
}

bool ResolvePeerSelection(bool accepted) {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost)) return false;
    std::lock_guard lock(g_statusMutex);
    if (!SelectionBoundLocked(live, localHost, GetTickCount()) || !g_selection.receiver || !g_selection.pending) return false;
    const auto selection = *g_selection.pending;
    online_selection::Message ack;
    if (!g_selection.receiver->Commit(selection, accepted) || !g_selection.receiver->Acknowledge(selection, ack)) return false;
    g_selection.pending.reset();
    g_selection.ack = std::move(ack);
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
        if (!SelectionBoundLocked(live, localHost, GetTickCount()) || !g_selection.ack ||
            !online_selection::Encode(*g_selection.ack, packet)) return false;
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
    result.epoch = g_selection.epoch;
    result.localSlot = g_arena.localSlot;
    result.peerSlot = g_arena.peerSlot;
    if (g_selection.sender) {
        result.ownPending = g_selection.sender->Pending() != nullptr;
        result.ownAccepted = g_selection.sender->Accepted();
        result.ownRejected = g_selection.sender->Rejected();
    }
    result.peerPending = g_selection.pending.has_value();
    if (g_selection.ack) {
        result.peerAccepted = g_selection.ack->type == online_selection::Type::Accepted;
        result.peerRejected = g_selection.ack->type == online_selection::Type::Rejected;
    }
    return result;
}

bool BeginInventorySnapshot(const online_inventory::Inventory& inventory, const online_inventory::CellNotes& notes) {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || localHost) return false;
    std::lock_guard lock(g_statusMutex);
    return InventoryBoundLocked(live, localHost, GetTickCount()) && g_inventory.snapshotSender &&
           g_inventory.snapshotSender->Begin(inventory, notes);
}

bool SendInventorySnapshot() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || localHost) return false;
    online_inventory::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        if (!InventoryBoundLocked(live, localHost, GetTickCount()) || !g_inventory.snapshotSender) return false;
        const auto* pending = g_inventory.snapshotSender->Pending();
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
    return g_inventory.pendingSnapshot;
}

bool ResolveInventorySnapshot(std::uint32_t revision, bool accepted) {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || !localHost) return false;
    std::lock_guard lock(g_statusMutex);
    if (!InventoryBoundLocked(live, localHost, GetTickCount()) || !g_inventory.snapshotReceiver ||
        !g_inventory.pendingSnapshot || g_inventory.pendingSnapshot->revision != revision) return false;
    const auto snapshot = *g_inventory.pendingSnapshot;
    online_inventory::Message ack;
    if (accepted) {
        if (!g_inventory.snapshotReceiver->Commit(snapshot) || !g_inventory.snapshotReceiver->Acknowledge(snapshot, ack)) return false;
    } else if (!g_inventory.snapshotReceiver->Reject(snapshot, ack)) {
        return false;
    }
    g_inventory.pendingSnapshot.reset();
    g_inventory.snapshotAck = ack;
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
        if (!InventoryBoundLocked(live, localHost, GetTickCount()) || !g_inventory.snapshotAck ||
            !online_inventory::Encode(*g_inventory.snapshotAck, packet)) return false;
    }
    SendToPartner(live, packet);
    return true;
}

bool BeginInventoryCommand(const online_inventory::Inventory& inventory) {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || !localHost) return false;
    std::lock_guard lock(g_statusMutex);
    return InventoryBoundLocked(live, localHost, GetTickCount()) && g_inventory.sender &&
           g_inventory.sender->Begin(inventory);
}

bool SendInventoryCommand() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || !localHost) return false;
    online_inventory::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        if (!InventoryBoundLocked(live, localHost, GetTickCount()) || !g_inventory.sender) return false;
        const auto* pending = g_inventory.sender->Pending();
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
    return g_inventory.pendingCommand;
}

bool ResolveInventoryCommand(std::uint32_t revision, bool accepted) {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || localHost) return false;
    std::lock_guard lock(g_statusMutex);
    if (!InventoryBoundLocked(live, localHost, GetTickCount()) || !g_inventory.receiver ||
        !g_inventory.pendingCommand || g_inventory.pendingCommand->revision != revision) return false;
    const auto command = *g_inventory.pendingCommand;
    online_inventory::Message ack;
    if (accepted) {
        if (!g_inventory.receiver->Commit(command) || !g_inventory.receiver->Acknowledge(command, ack)) return false;
    } else if (!g_inventory.receiver->Reject(command, ack)) {
        return false;
    }
    g_inventory.pendingCommand.reset();
    g_inventory.lastAck = ack;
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
        if (!InventoryBoundLocked(live, localHost, GetTickCount()) || !g_inventory.lastAck ||
            !online_inventory::Encode(*g_inventory.lastAck, packet)) return false;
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
    result.epoch = g_inventory.epoch;
    if (g_inventory.sender) {
        result.commandPending = g_inventory.sender->Pending() != nullptr;
        result.acknowledged = g_inventory.sender->Acknowledged();
        result.rejected = g_inventory.sender->Rejected();
        result.settled = g_inventory.sender->Settled();
    } else {
        result.commandPending = g_inventory.pendingCommand.has_value();
        if (g_inventory.lastAck) {
            result.acknowledged = g_inventory.lastAck->type == online_inventory::Type::Accepted ? g_inventory.lastAck->revision : 0;
            result.rejected = g_inventory.lastAck->type == online_inventory::Type::Rejected;
            result.settled = g_inventory.lastAck->revision;
        }
    }
    if (g_inventory.snapshotSender) {
        result.snapshotPending = g_inventory.snapshotSender->Pending() != nullptr;
        result.snapshotAcknowledged = g_inventory.snapshotSender->Acknowledged();
        result.snapshotRejected = g_inventory.snapshotSender->Rejected();
    } else {
        result.snapshotPending = g_inventory.pendingSnapshot.has_value();
        if (g_inventory.snapshotAck) {
            result.snapshotAcknowledged = g_inventory.snapshotAck->type == online_inventory::Type::Accepted ? g_inventory.snapshotAck->revision : 0;
            result.snapshotRejected = g_inventory.snapshotAck->type == online_inventory::Type::Rejected;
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
    const auto& window = localHost ? g_arena.sent : g_arena.received;
    if (!window.hasSnapshot || !RewardAllowedInPhase(window.lastSnapshot.phase) || window.lastSnapshot.epoch != epoch ||
        (!localHost && now - g_arena.snapshotAt > kArenaHeartbeatMs)) return false;
    if (g_reward.armed) return g_reward.epoch == epoch && RewardBoundLocked(live, localHost, now);
    online_inventory::Binding binding{g_arena.localSlot, g_arena.peerSlot, g_arena.localChallenge, g_arena.peerChallenge, epoch};
    if (!online_inventory::Valid(binding)) return false;
    g_reward = {};
    g_reward.armed = true;
    g_reward.host = localHost;
    g_reward.epoch = epoch;
    if (localHost) {
        g_reward.hostState.emplace(binding, binding.localSlot);
        g_reward.resultsHost.emplace(binding, binding.localSlot, epoch);
    } else {
        g_reward.guestState.emplace(binding, binding.peerSlot);
        g_reward.resultsGuest.emplace(binding, binding.peerSlot);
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
    return RewardBoundLocked(live, localHost, GetTickCount()) && g_reward.resultsGuest &&
           g_reward.resultsGuest->Begin(g_reward.epoch, intentId);
}

bool SendResultsReady() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || localHost) return false;
    online_reward::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        if (!RewardBoundLocked(live, localHost, GetTickCount()) || !g_reward.resultsGuest) return false;
        const auto* pending = g_reward.resultsGuest->Pending();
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
    return g_reward.pendingResultsReady;
}

bool ResolveResultsReady(std::uint64_t intentId) {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || !localHost) return false;
    std::lock_guard lock(g_statusMutex);
    if (!RewardBoundLocked(live, localHost, GetTickCount()) || !g_reward.resultsHost || !g_reward.pendingResultsReady ||
        g_reward.pendingResultsReady->intentId != intentId) return false;
    const auto ready = *g_reward.pendingResultsReady;
    online_reward::Message ack;
    if (!g_reward.resultsHost->Commit(ready) || !g_reward.resultsHost->Acknowledge(ready, ack)) return false;
    g_reward.pendingResultsReady.reset();
    g_reward.resultsAck = std::move(ack);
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
        if (!RewardBoundLocked(live, localHost, GetTickCount()) || !g_reward.resultsAck ||
            !online_reward::Encode(*g_reward.resultsAck, packet)) return false;
    }
    return SendRewardPacket(live, packet);
}

bool BeginRewardOffer(std::uint64_t offerId, const std::array<online_reward::Offer, online_reward::kMaxChoices>& offers,
                      std::uint8_t count, std::uint32_t tokens) {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || !localHost) return false;
    std::lock_guard lock(g_statusMutex);
    if (!RewardBoundLocked(live, localHost, GetTickCount()) || !g_reward.hostState) return false;
    const auto* previous = g_reward.pendingChoice ? &*g_reward.pendingChoice : nullptr;
    if (!g_reward.hostState->Begin(offerId, offers, count, tokens, previous)) return false;
    g_reward.pendingChoice.reset();
    return true;
}

bool SendRewardOffer() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || !localHost) return false;
    online_reward::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        if (!RewardBoundLocked(live, localHost, GetTickCount()) || !g_reward.hostState) return false;
        const auto* pending = g_reward.hostState->PendingOffer();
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
    return g_reward.offer;
}

bool ChooseReward(std::uint8_t index, std::uint64_t intentId) {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || localHost) return false;
    std::lock_guard lock(g_statusMutex);
    return RewardBoundLocked(live, localHost, GetTickCount()) && g_reward.guestState &&
           g_reward.guestState->Choose(index, intentId);
}

bool SendRewardChoice() {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || localHost) return false;
    online_reward::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        if (!RewardBoundLocked(live, localHost, GetTickCount()) || !g_reward.guestState) return false;
        const auto* pending = g_reward.guestState->PendingChoice();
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
    return g_reward.pendingChoice;
}

bool ResolveRewardChoice(std::uint64_t offerId, std::uint64_t intentId, bool accepted) {
    LiveSession live;
    bool localHost = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(localHost) || !localHost) return false;
    std::lock_guard lock(g_statusMutex);
    if (!RewardBoundLocked(live, localHost, GetTickCount()) || !g_reward.hostState || !g_reward.pendingChoice ||
        g_reward.pendingChoice->offerId != offerId || g_reward.pendingChoice->intentId != intentId) return false;
    const auto choice = *g_reward.pendingChoice;
    online_reward::Message response;
    if (!g_reward.hostState->Commit(choice, accepted) || !g_reward.hostState->Acknowledge(choice, response)) return false;
    g_reward.pendingChoice.reset();
    g_reward.response = std::move(response);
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
        if (!RewardBoundLocked(live, localHost, GetTickCount()) || !g_reward.response ||
            !online_reward::Encode(*g_reward.response, packet)) return false;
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
    result.epoch = g_reward.epoch;
    if (localHost) {
        result.hasOffer = g_reward.hostState && g_reward.hostState->PendingOffer();
        result.choicePending = g_reward.pendingChoice.has_value();
        if (g_reward.response) {
            result.accepted = g_reward.response->type == online_reward::Type::Accepted;
            result.rejected = g_reward.response->type == online_reward::Type::Rejected;
        }
        result.resultsPending = g_reward.pendingResultsReady.has_value();
        result.resultsConfirmed = g_reward.resultsAck.has_value();
    } else {
        result.hasOffer = g_reward.offer.has_value();
        if (g_reward.guestState) {
            result.choicePending = g_reward.guestState->PendingChoice() != nullptr;
            result.accepted = g_reward.guestState->Accepted();
            result.rejected = g_reward.guestState->Rejected();
        }
        if (g_reward.resultsGuest) {
            result.resultsPending = g_reward.resultsGuest->Pending() != nullptr;
            result.resultsConfirmed = g_reward.resultsGuest->Confirmed();
        }
    }
    return result;
}

bool PublishArenaReadiness(bool resourcesReady, std::uint64_t returnEpoch) {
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
            if (g_arena.armed) ResetArenaLocked();
            return false;
        }
        if (g_arena.localReadySequence == 0xFFFFFFFFu) {
            ResetArenaLocked();
            return false;
        }
        arena_wire::Message message;
        message.slot = live.localMember;
        message.senderIsHost = localHost;
        message.resourcesReady = resourcesReady;
        message.senderChallenge = g_arena.localChallenge;
        message.recipientChallenge = g_arena.peerChallenge;
        message.snapshot.phase = ArenaPhase::Ready;
        if (returnEpoch) {
            const auto& snapshot = localHost ? g_arena.sent : g_arena.received;
            if (!snapshot.CanReturn(returnEpoch)) return false;
            message.returning = true;
            message.snapshot.epoch = returnEpoch;
        }
        message.snapshot.sequence = ++g_arena.localReadySequence;
        message.loads = g_localEnemyLoads;
        if (!arena_wire::Encode(message, packet)) return false;
        turned = g_arena.localReady && !resourcesReady;
    }
    SendToPartner(live, packet, turned ? online_wire::Say::Last : online_wire::Say::Pulse);
    {
        std::lock_guard lock(g_statusMutex);
        const DWORD now = GetTickCount();
        if (!ArenaBoundLocked(live, localHost, now)) return false;
        g_arena.localReady = resourcesReady;
        g_arena.localReadyAt = now;
    }
    return true;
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
    arena_wire::Packet packet{};
    {
        std::lock_guard lock(g_statusMutex);
        const DWORD now = GetTickCount();
        if (!ArenaBoundLocked(live, localHost, now)) {
            if (g_arena.armed) ResetArenaLocked();
            return false;
        }
        const bool localReady = Recent(g_arena.localReady, g_arena.localReadyAt, now);
        if (snapshot.phase == ArenaPhase::Ready ||
            ((snapshot.phase == ArenaPhase::Preparing || snapshot.phase == ArenaPhase::Active) &&
             (!localReady || !Recent(g_arena.peerReady, g_arena.peerReadyAt, now)))) return false;
        arena_wire::Message message;
        message.slot = live.localMember;
        message.senderIsHost = true;
        message.resourcesReady = localReady;
        message.senderChallenge = g_arena.localChallenge;
        message.recipientChallenge = g_arena.peerChallenge;
        message.snapshot = snapshot;
        if (!arena_wire::Encode(message, packet)) return false;
        if (nextArena) {
            if (!g_intermission.armed || !g_intermission.host || g_intermission.epoch != g_arena.sent.lastSnapshot.epoch ||
                !g_intermission.actions.Latest() || g_intermission.actions.Latest()->kind != online_intermission::Kind::VoteRoute ||
                !g_arena.sent.BeginContinuation(message)) return false;
            ResetArenaStreamsLocked();
        } else if (!g_arena.sent.Accept(message)) return false;
    }
    // The match's end is said once, and again only if it did not go; every other one goes again with the next second's.
    const bool last = snapshot.phase == ArenaPhase::Aborted;
    return SendToPartner(live, packet, last ? online_wire::Say::Last : online_wire::Say::Pulse) || !last;
}

bool PublishArenaSnapshot(const ArenaSnapshot& snapshot) { return SendArenaSnapshot(snapshot, false); }
bool PublishNextArena(const ArenaSnapshot& preparing) { return SendArenaSnapshot(preparing, true); }

std::optional<ArenaExchangeStatus> GuestWipeAtTeardown() {
    std::lock_guard lock(g_statusMutex);
    const auto& window = g_arena.received;
    if (!g_arena.armed || g_arena.host || !window.HasFreshWipe(g_arena.snapshotAt, GetTickCount(), kArenaHeartbeatMs))
        return std::nullopt;
    ArenaExchangeStatus receipt;
    receipt.armed = receipt.hasSnapshot = true;
    receipt.localSlot = g_arena.localSlot;
    receipt.peerSlot = g_arena.peerSlot;
    receipt.snapshot = window.lastSnapshot;
    return receipt;
}

std::optional<ArenaSnapshot> AdoptNextArena(std::uint64_t clearedEpoch) {
    LiveSession live;
    bool host = false;
    if (!ReadLiveSession(live) || !ReadArenaRole(host) || host) return std::nullopt;
    std::lock_guard lock(g_statusMutex);
    const DWORD now = GetTickCount();
    if (!ArenaBoundLocked(live, false, now) || !g_arena.nextArena ||
        !Recent(true, g_arena.nextArenaAt, now) || !Recent(g_arena.localReady, g_arena.localReadyAt, now) ||
        !Recent(g_arena.peerReady, g_arena.peerReadyAt, now) || !g_intermission.armed ||
        g_intermission.epoch != clearedEpoch || g_arena.received.lastSnapshot.epoch != clearedEpoch ||
        !g_arena.received.BeginContinuation(*g_arena.nextArena)) return std::nullopt;
    g_arena.snapshotAt = g_arena.nextArenaAt;
    g_arena.nextArena.reset();
    ResetArenaStreamsLocked();
    return g_arena.received.lastSnapshot;
}

ArenaExchangeStatus GetArenaExchangeStatus() {
    const auto handshake = GetHandshakeStatus();
    LiveSession live;
    bool localHost = false;
    const bool available = handshake.compatibility == Compatibility::Compatible &&
                           ReadLiveSession(live) && ReadArenaRole(localHost);
    std::lock_guard lock(g_statusMutex);
    const DWORD now = GetTickCount();
    if (!available || !ArenaBoundLocked(live, localHost, now)) {
        if (g_arena.armed) {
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
    result.localIsHost = g_arena.host;
    result.localSlot = g_arena.localSlot;
    result.peerSlot = g_arena.peerSlot;
    result.localReady = Recent(g_arena.localReady, g_arena.localReadyAt, now);
    result.peerReady = Recent(g_arena.peerReady, g_arena.peerReadyAt, now);
    result.peerWithdrew = !g_arena.peerReady && g_arena.peerReadyAt != 0 && Recent(true, g_arena.peerReadyAt, now);
    const auto& window = localHost ? g_arena.sent : g_arena.received;
    result.hasSnapshot = window.hasSnapshot;
    result.snapshot = window.lastSnapshot;
    if (window.CanReturn(g_arena.peerReturnEpoch)) result.peerReturnEpoch = g_arena.peerReturnEpoch;
    result.snapshotStale = !localHost && result.hasSnapshot && now - g_arena.snapshotAt > kArenaHeartbeatMs;
    result.peerLoads = g_arena.peerLoads;
    result.peerLoadsSerial = g_arena.peerLoadsSerial;
    return result;
}

void SetLocalEnemyLoads(std::optional<online_new_enemies::Extras> loads) {
    std::lock_guard lock(g_statusMutex);
    g_localEnemyLoads = loads;
}

}  // namespace rmre5::netprobe
