#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "drone_flight.h"
#include "online_match_roster.h"
#include "drone_view.h"
#include "online_identity.h"
#include "online_arena_codec.h"
#include "online_inventory_codec.h"
#include "online_chest_codec.h"
#include "online_nemesis.h"
#include "online_gun_wire.h"
#include "online_bonus.h"
#include "online_stuck.h"
#include "online_supply.h"
#include "online_specials_codec.h"
#include "online_reward_codec.h"
#include "online_selection_codec.h"
#include "online_intermission_messages.h"
#include "online_run_card.h"
#include "taunt_set.h"

namespace rmre5::netprobe {

// A group is fixed for the handshake lifetime. The host addresses one independent stream per guest.
// The receive hook can interrupt a send, so selection is scoped on its thread and restored on exit.
online_roster::Group CurrentGroup();
int GroupSize();
int LocalLobbySeat();
inline unsigned LocalSeatBit(bool host) {
    const auto group = CurrentGroup();
    if (group.Pair()) return host ? 1u : 2u;
    return group.localRunSeat >= 0 && group.localRunSeat < 4 ? 1u << group.localRunSeat : 0;
}
inline int& PeerIndex() {
    static thread_local int peer = 0;
    return peer;
}
inline int CurrentPeer() { return PeerIndex(); }
class PeerScope {
public:
    explicit PeerScope(int peer) : previous_(CurrentPeer()) {
        if (peer >= 0 && peer < online_roster::kMaxPeers) PeerIndex() = peer;
    }
    ~PeerScope() { PeerIndex() = previous_; }
    PeerScope(const PeerScope&) = delete;
    PeerScope& operator=(const PeerScope&) = delete;
private:
    int previous_;
};

struct Status {
    bool hookInstalled = false;
    bool sent = false;
    bool received = false;
    std::uint8_t sentSlot = 0xFF;
    std::uint8_t receivedSlot = 0xFF;
    std::uint32_t sentNonce = 0;
    std::uint32_t receivedNonce = 0;
    std::string message;
};

enum class Compatibility { Waiting, Compatible, VersionMismatch, ContentMismatch, InvalidIdentity, TimedOut, SessionChanged };

struct HandshakeStatus {
    Compatibility compatibility = Compatibility::Waiting;
    bool sent = false;
    std::uint8_t peerSlot = 0xFF;
};

/// Begin once per online match and call SendHandshake on the game thread every two
/// seconds, including after Compatible, until ResetHandshake at match exit. The peer
/// must echo a fresh local challenge before Compatible is reported. This diagnostic
/// does not authenticate the peer or start a run.
bool BeginHandshake(const online::Identity& identity);
bool SendHandshake();
HandshakeStatus GetHandshakeStatus();
// Treat this native transport instance as an opaque identity across a Duo rematch.
std::uintptr_t LiveSessionHandle();
void ResetHandshake();

// The partner's game, as far as the link shows it (steam_word.cpp, 2026-12-23): RE5's live session, whether a compatible Rogue
// pair is bound on it, and when its last message of any kind (RE5's or ours) came (GetTickCount; 0: none on this session).
struct PartnerWord {
    bool paired = false;
    std::uintptr_t manager = 0;
    std::uintptr_t session = 0;
    std::uint32_t at = 0;
};
PartnerWord LastPartnerWord();
// The last message's time alone, without a lock (for code RE5 may run while this module holds its own).
std::uint32_t PartnerWordAt();
// RE5 ended a member: the pair's session is no longer a pair's (lock-free).
void ForgetPair();
// "Still here" to the partner (12 bytes, "RMV1"), each second while a Rogue pair shares RE5's live session (steam_word.cpp).
bool SendAlive();

// Scoped diagnostic single-arena exchange. The role is independently checked against
// the game's current host/local fields and both peers' fresh handshake challenges.
// Caller sends readiness every second and rechecks the actual local enemy resource each
// time. The peer slot in a native custom message is self-reported, not authenticated.
struct ArenaExchangeStatus {
    bool armed = false;
    bool localIsHost = false;
    std::uint8_t localSlot = 0xFF;
    std::uint8_t peerSlot = 0xFF;
    bool localReady = false; // local resource claim sent recently
    bool peerReady = false;  // peer resource claim received recently
    // The peer said "not ready" recently: it withdrew on purpose (its own stop), not a silence. 2026-12-09, the guest
    // stopped its start and the host, seeing only `peerReady` false, said "timed out".
    bool peerWithdrew = false;
    bool hasSnapshot = false;
    bool snapshotStale = false;
    ArenaSnapshot snapshot{};
    std::uint64_t peerReturnEpoch = 0;
    bool peerRematch = false;
    // What the partner's PC said it holds of the new enemies (its last readiness pulse's; 2026-12-23, desk new-enemies-online).
    std::optional<online_new_enemies::Extras> peerLoads;
    // The host needs one pulse from every guest after the arena opens. Their counters need not be in sync.
    using LoadSerials = std::array<std::uint32_t, online_roster::kMaxPeers>;
    LoadSerials loadSerials{};
    int loadPeers = 1;
    int loadingGuest = -1;  // first unready guest, in run seat order
    void CheckLoadingGuest(int peer, bool ready) {
        if (!ready && (loadingGuest < 0 || peer + 1 < loadingGuest)) loadingGuest = peer + 1;
    }
    bool FreshLoadsSince(const LoadSerials& before) const {
        if (!peerLoads) return false;
        for (int p = 0; p < loadPeers; ++p)
            if (!loadSerials[p] || loadSerials[p] == before[p]) return false;
        return true;
    }
    void IncludeLoads(const ArenaExchangeStatus& other, int peer) {
        loadSerials[peer] = other.loadSerials[peer];
        if (peerLoads && other.peerLoads) peerLoads = online_new_enemies::Both(*peerLoads, *other.peerLoads);
        else peerLoads.reset();
    }
    std::uint32_t guestAck = 0, guestDamage = 0;  // last active receipt, including on the clear tick
};
inline std::optional<ArenaHud> ActiveHud(const ArenaExchangeStatus& status, std::uint64_t epoch, int stage) {
    if (!status.armed || !status.localReady || !status.peerReady || !status.hasSnapshot || status.snapshotStale ||
        !epoch || status.snapshot.epoch != epoch || status.snapshot.stage != stage ||
        status.snapshot.phase != ArenaPhase::Active) return std::nullopt;
    return status.snapshot.hud;
}
// A verified terminal frame remains meaningful even if the host immediately
// withdraws readiness. Never use a stale or differently bound frame as a stop.
inline bool FreshGuestHostAbort(const ArenaExchangeStatus& status, std::uint64_t epoch) {
    return epoch && status.armed && !status.localIsHost && status.hasSnapshot && !status.snapshotStale &&
           status.snapshot.epoch == epoch && status.snapshot.phase == ArenaPhase::Aborted;
}
bool ArmArenaExchange(bool localIsHost);
bool PublishArenaReadiness(bool resourcesReady, std::uint64_t returnEpoch = 0, bool rematch = false);
// Host sends monotonically sequenced snapshots every second within an arena.
bool PublishArenaSnapshot(const ArenaSnapshot& snapshot);
bool PublishPeerSnapshot(const ArenaSnapshot& snapshot);
// Keep the old intermission alive until every link has queued its Chosen view.
bool CanPublishNextArena(std::uint64_t epoch, int stage, int players);
bool PublishNextArena(const ArenaSnapshot& preparing);
std::optional<ArenaSnapshot> AdoptNextArena(std::uint64_t clearedEpoch);
ArenaExchangeStatus GetArenaExchangeStatus();
// What this PC holds of the new enemies (online_new_enemies::Held), sent with each readiness pulse; the game thread sets it.
void SetLocalEnemyLoads(std::optional<online_new_enemies::Extras> loads);
// At native match teardown ReadLiveSession may already fail. Copy only a
// fresh team-wipe frame accepted for the existing handshake before resetting it.
std::optional<ArenaExchangeStatus> GuestWipeAtTeardown();
void ResetArenaExchange();

// M11b B6: the guest's special uses. The guest sends (its outbox, again until acknowledged); the host takes the next use
// not applied and marks it applied (the heartbeat then names it), on the game thread.
bool SendSpecials(const online_specials::Message& message);
struct GuestSpecials {
    std::uint8_t carried = 0;
    std::uint32_t applied = 0;
    wesker::Look look{};  // how the guest's player looks (2026-11-30)
    skillcue::Cue cue{};  // what its last skill shows on this screen (2026-12-21)
    std::uint8_t bossSeen = 0;  // what the guest's PC sees of the arena's boss and its network id (2026-12-09, online_bosses)
    std::uint16_t bossId = 0;
    std::optional<online_specials::Action> next;
};
std::optional<GuestSpecials> TakeGuestSpecials(std::uint64_t epoch);
bool GuestSpecialApplied(std::uint64_t epoch, std::uint32_t use);

// The RUN card and the STUCK? card online (the Online: What's Next workshop, 2026-12-09, N2 "agree"): each machine sends
// its side about three times a second while an arena runs or its results show (the host its view of the team's question,
// the guest its asks and answers; online_run_card.h, "RMK1"), bound as the chest messages are. The partner's newest, peeked
// on the game thread (an older or repeated one changes nothing).
bool SendRunCard(const online_runcard::Message& message);
std::optional<online_runcard::Message> LatestRunCard(std::uint64_t epoch);

// The Rogue lobby's hello (online_lobby_gate.h, 2026-12-10, the 9 Dec tester logs: a player without the mod took a
// host's seat and was started with): each machine sends its own about once a second while its Rogue lobby is up (false:
// no live session or no receiver to send with); the partner's last one, `at` its GetTickCount (0: none since forgotten).
bool SendLobbyHello(const std::string& modVersion);
struct LobbyHelloHeard {
    std::uint32_t at = 0;
    std::uint8_t slot = 0xFF;
    std::string modVersion;
};
LobbyHelloHeard LatestLobbyHello();
bool AllLobbyGuestsHeard(int players, const std::string& version);
void ForgetLobbyHello();

// Bonus Time online (the Hourglasses online workshop, 2026-12-17; online_bonus.h, "RMG1"), bound as the chest messages are: the
// host's hourglasses and card for the guest, the guest's pickups, taunts and hands for the host. The other side's newest of
// this arena, peeked on the game thread (an older or repeated one changes nothing).
bool SendBonusState(const online_bonus::State& state);
bool SendBonusReport(const online_bonus::Report& report);
std::optional<online_bonus::State> LatestBonusState(std::uint64_t epoch);
std::optional<online_bonus::Report> LatestBonusReport(std::uint64_t epoch);

// Supply crates online (desk online-2, S1 "both"; online_supply.h, "RMU1"), bound as the chest messages are: each machine sends
// its own player's crate about three times a second while an arena runs; the partner's newest of this arena, peeked on the
// game thread (an older or repeated one changes nothing).
bool SendSupply(const online_supply::Message& message);
std::optional<online_supply::Message> LatestSupply(std::uint64_t epoch);

// The downed player's pings (desk drone-view; drone_view.h, "RMD1"), bound as the supply crates' are: the downed PC sends its
// newest for a second; the partner's newest of this arena, peeked on the game thread (its sequence tells a new one).
bool SendDronePing(const droneview::Ping& ping);
std::optional<droneview::Ping> LatestDronePing(std::uint64_t epoch, int seat);

// The taunt a provoke plays (the Taunts workshop, 2026-12-29; taunt_set.h, "RMB1"), bound as the pings are: sent as this PC's
// player's provoke starts; the partner's newest of this arena with how many seconds ago it came (their copy's provoke here
// plays it).
bool SendTaunt(const tauntset::Taunt& taunt);
std::optional<tauntset::Taunt> LatestTaunt(std::uint64_t epoch, int seat, double* secondsAgo);

// The downed player's drone (desk drone-flight-modes-and-a-drone-you-can-s; drone_flight.h, "RMD3"), bound as the pings are:
// the flying PC sends where it is about 15 times a second, but only while RE5's queue to the partner is nearly empty (it is a
// look; the fight's messages come first); the partner's newest of this arena, peeked on the game thread with how many seconds
// ago it came.
bool SendDronePose(const dronefly::Pose& pose);
void FlushDroneRelays(std::uint64_t epoch);
std::optional<dronefly::Pose> LatestDronePose(std::uint64_t epoch, int seat, double* age = nullptr);

// Nemesis' fight (desk nemesis-as-a-boss; online_nemesis.h, "RMN1"), bound as the supply crates' are: the host sends his acts,
// his rocket's laser and blasts and his hunt about three times a second while his arena runs; the guest peeks the host's newest
// of this arena on the game thread (its counters tell a new rocket or return). The host's PC never reads one.
bool SendNemesis(const online_nemesis::Message& message);
std::optional<online_nemesis::Message> LatestNemesis(std::uint64_t epoch);

// Guns as solo shows them, online (desk next-things-for-online, G; online_gun_wire.h, "RMW1"), bound as the supply crates' are:
// the host sends each seat's element guns and its last blasts and clouds, at once on a change and else once a second, while an
// arena or its intermission runs; the guest peeks the host's newest of this arena on the game thread. The host's PC never reads one.
bool SendGunWire(const online_gunwire::Message& message);
std::optional<online_gunwire::Message> LatestGunWire(std::uint64_t epoch);

// An arena that does not start (desk online-3, 2026-12-20; online_stuck.h, "RMQ1"), bound to the two games' handshake and not
// to an arena: the host's word for the guest, the guest's answer for the host; the partner's newest of this match.
bool SendStuck(const online_stuck::Message& message);
std::optional<online_stuck::Message> LatestStuck();

bool SendChestState(const online_chest::State& state);
bool SendChestRequest(const online_chest::Request& request);
std::optional<online_chest::State> LatestChestState(std::uint64_t epoch);
std::optional<online_chest::Request> LatestChestRequest(std::uint64_t epoch);

// Host-authored intermission display and guest requests for the current
// Cleared arena. Reads peek only; callers validate and apply on the game thread.
bool ArmIntermissionExchange(std::uint64_t epoch);
bool SendIntermissionView(const online_intermission::View& view);
std::optional<online_intermission::View> LatestIntermissionView();
bool SendIntermissionAction(const online_intermission::Action& action);
std::optional<online_intermission::Action> LatestIntermissionAction();

// One owner-applied command stream bound to the current arena epoch and
// handshake. The host may issue a guest inventory only after announcing the
// arena snapshot; the guest must validate and apply it on its own game thread.
inline bool InventoryAllowedInPhase(ArenaPhase phase) {
    return phase == ArenaPhase::Preparing || phase == ArenaPhase::Active || phase == ArenaPhase::Cleared;
}
inline bool SelectionAllowedInPhase(ArenaPhase phase) {
    return phase == ArenaPhase::Preparing || phase == ArenaPhase::Active;
}
struct InventoryExchangeStatus {
    bool armed = false;
    bool localIsHost = false;
    bool commandPending = false;
    bool rejected = false;
    bool snapshotPending = false;
    bool snapshotRejected = false;
    std::uint64_t epoch = 0;
    std::uint32_t acknowledged = 0;
    std::uint32_t snapshotAcknowledged = 0;
    // The last command revision answered, accepted or refused (M11b A2, 2026-11-30): a refused command no longer ends the
    // exchange, so the next one is this plus one; `rejected` says the last answer was a refusal.
    std::uint32_t settled = 0;
};
bool ArmInventoryExchange(std::uint64_t epoch);
// First the guest sends its own observed inventory. The host validates it on
// its game thread before resolving; ACKs and payloads are retransmittable.
// `notes`: what the guest set back before its readback (the start's repair, online_start_repair.h).
bool BeginInventorySnapshot(const online_inventory::Inventory& inventory, const online_inventory::CellNotes& notes = {}); // guest
bool SendInventorySnapshot(); // guest retries until snapshot acknowledged
std::optional<online_inventory::Message> PendingInventorySnapshot(); // host peek
bool ResolveInventorySnapshot(std::uint32_t revision, bool accepted); // host
bool SendInventorySnapshotAcknowledgement(); // host retries the last ACK
bool BeginInventoryCommand(const online_inventory::Inventory& inventory);
bool SendInventoryCommand();  // host retries once per second until acknowledged
std::optional<online_inventory::Message> PendingInventoryCommand();  // guest, no memory writes
bool ResolveInventoryCommand(std::uint32_t revision, bool accepted); // guest, after local apply or rejection
bool SendInventoryAcknowledgement(); // guest retries the last ACK; duplicates never reapply
InventoryExchangeStatus GetInventoryExchangeStatus();

// One host-authored offer to the guest in this arena epoch. Network reception
// only queues a choice; the host commits its real reward on the game thread.
struct RewardExchangeStatus {
    bool armed = false;
    bool localIsHost = false;
    bool hasOffer = false;
    bool choicePending = false;
    bool accepted = false;
    bool rejected = false;
    bool resultsPending = false;
    bool resultsConfirmed = false;
    std::uint64_t epoch = 0;
};
inline bool RewardAllowedInPhase(ArenaPhase phase) { return phase == ArenaPhase::Cleared; }
bool ArmRewardExchange(std::uint64_t epoch);
// Guest confirms the results screen, host applies its real results barrier on
// the game thread, then acknowledges; duplicates receive the same ACK.
bool BeginResultsReady(std::uint64_t intentId); // guest
bool SendResultsReady(); // guest retries until confirmed
std::optional<online_reward::Message> PendingResultsReady(); // host
bool ResolveResultsReady(std::uint64_t intentId); // host, after core barrier commits
bool SendResultsReadyAcknowledgement(); // host retries the last ACK
bool BeginRewardOffer(std::uint64_t offerId, const std::array<online_reward::Offer, online_reward::kMaxChoices>& offers,
                      std::uint8_t count, std::uint32_t tokens); // host
bool SendRewardOffer(); // host retries until a choice is resolved
std::optional<online_reward::Message> PendingRewardOffer(); // guest presentation only
bool ChooseReward(std::uint8_t index, std::uint64_t intentId); // guest; immutable after choice
bool SendRewardChoice(); // guest retries until response
std::optional<online_reward::Message> PendingRewardChoice(); // host game-thread peek
// ACK accepted only after the core decision AND durable owner inventory delivery
// succeed. A partial application must abort the stage rather than claim rollback.
bool ResolveRewardChoice(std::uint64_t offerId, std::uint64_t intentId, bool accepted);
bool SendRewardResponse(); // host retries the last response
RewardExchangeStatus GetRewardExchangeStatus();

// Both peers send one immutable local selection during the announced Preparing
// or Active epoch. Native member slots are not necessarily player-seat numbers.
struct SelectionExchangeStatus {
    bool armed = false;
    bool ownPending = false;
    bool ownAccepted = false;
    bool ownRejected = false;
    bool peerPending = false;
    bool peerAccepted = false;
    bool peerRejected = false;
    std::uint64_t epoch = 0;
    std::uint8_t localSlot = 0xFF;
    std::uint8_t peerSlot = 0xFF;
};
bool ArmSelectionExchange(std::uint64_t epoch);
bool BeginSelection(const online_selection::Selection& selection);
bool SendSelection(); // retry until the peer accepts or rejects
std::optional<online_selection::Message> PendingPeerSelection(); // no game writes
// Caller validates content/catalog, unlocked bits, categories, and actual
// player/class/costume on its game thread before accepting.
bool ResolvePeerSelection(bool accepted);
bool SendSelectionAcknowledgement(); // retries the last acknowledgement
SelectionExchangeStatus GetSelectionExchangeStatus();

/// Installs a passive hook; only explicitly armed exchanges send data.
bool Install();

/// Broadcasts one versioned diagnostic ping through the game's custom-message path.
/// Call from the game's update thread (the developer command does this).
bool SendPing();

/// Clears the previous run's manager and ping status before starting a fresh menu-driven test.
void BeginTest();

/// A thread-safe snapshot for the in-game Online Test panel.
Status GetStatus();

}  // namespace rmre5::netprobe
