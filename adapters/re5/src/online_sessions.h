#pragma once

#include <cstdint>
#include <optional>
#include <vector>
#include "online_identity.h"

namespace rmre5::online_sessions {

enum class Operation : std::uint8_t { None, Create, Join, Search, Results, Ping };

struct Candidate {
    std::uint32_t index = 0;
    std::vector<std::uint8_t> payload;  // serialized RE5 lobby metadata, copied from its result callback
};

struct Status {
    bool hookInstalled = false;
    bool managerSeen = false;
    std::uintptr_t manager = 0;  // last manager observed at create/join/search; may be stale after leaving a lobby
    Operation operation = Operation::None;
    std::uint32_t requestState = 0;
    std::uint32_t argumentCount = 0;
    std::uint32_t argument0 = 0;
    std::uint32_t argument1 = 0;
    std::uint32_t observedCalls = 0;
    bool searchComplete = false;
    std::vector<Candidate> candidates;
};

// Observers on RE5's native Steam lobby coroutines plus the scoped private-slot override. They
// provide the manager and request lifecycle needed by Rogue's lobby front end without replacing
// the game's transport.
bool Install();
void SetDiscoveryIdentity(const online::Identity& identity);
bool RogueDiscoveryAvailable();
bool RogueWorldwideSearchAvailable();
bool RogueSearchFiltered();
std::uint64_t RoguePrivateLobbyId();
/// The joined lobby's starting arena as its host published it (a Mercenaries stage), if any.
std::optional<int> HostLobbyStage();
/// M11b B1 (2026-11-29, the user's pick: the host chooses, the guest sees it): the arenas of the runs this player hosts
/// (0: endless), published with its lobby; and the lobby's as its host published it, if any.
void SetHostRunArenas(int arenas);
std::optional<int> HostLobbyRunArenas();
// M11b B9: the saved run a host's lobby goes on with (its first epoch; 0 for a new run) and the arena it goes on at, published
// with the lobby, and the ones the joined lobby's host goes on with (empty when it starts a new run or cannot be read). An
// invite's guest reads them as captured from the invited lobby when the joined one answers nothing.
void SetHostContinue(std::uint64_t run, int arena = 0);
std::optional<std::uint64_t> HostLobbyContinue();
std::optional<int> HostLobbyContinueArena();
// M11b B8's probe (2026-11-30): the boss arena (its stage key; -1 none) this player's hosted lobbies publish, and the joined
// lobby's as its host published it, so the guest loads the probe's boss with its stage too and only the host turns it on.
void SetHostBossProbe(int stage);
std::optional<int> HostLobbyBossProbe();
Status GetStatus();
// Clear copied results before entering RE5's native join flow so an older search cannot be joined.
void ResetSearchStatus();

// Scope invite-only slots to the managed host flow until the player leaves.
bool ArmPrivateHost();
void ClearPrivateHostIntent();

enum class InviteStatus { Waiting, Loading, Ready, Unavailable, Incompatible };
bool RogueInvitesAvailable();
void WaitForInvite(bool waiting);
InviteStatus PollInvite();
InviteStatus InviteProgress();
bool QueueInviteJoin(std::uintptr_t manager);

}  // namespace rmre5::online_sessions
