#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include "online_identity.h"
#include "online_rejoin.h"
#include "online_lobby_browser.h"
#include "online_lobby_roster.h"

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
/// The run length this machine's lobby publishes as the host (SetHostRunArenas; 0 endless): its online run's record (L).
int HostRunArenas();
/// Ascension (the user's pick for co-op, 2026-12-07: "The host's"): the level of the runs this player hosts, published with
/// its lobby; and the joined lobby's as its host published it (0: none, or a host before 0.3.7).
void SetHostRunAscension(int level);
int HostLobbyAscension();
/// UNRANKED (the Unranked runs for mods workshop, 2026-12-24, "the lobby shows it before anyone joins"): whether the runs this
/// player hosts are UNRANKED (RANKING's pick, or a saved run's own), published with its lobby; and the joined lobby's as its
/// host published it (false: RANKED, or a lobby that says nothing). Each PC then frees its own player's mods, and neither
/// PC's record of the run goes to the boards.
void SetHostRunUnranked(bool unranked);
bool HostRunUnranked();
bool HostLobbyUnranked();
// M11b B9: the saved run a host's lobby goes on with (its first epoch; 0 for a new run) and the arena it goes on at, published
// with the lobby, and the ones the joined lobby's host goes on with (empty when it starts a new run or cannot be read). An
// invite's guest reads them as captured from the invited lobby when the joined one answers nothing.
void SetHostContinue(std::uint64_t run, int arena = 0, bool fight = false, int players = 2);
int SavedPartySize();
std::optional<std::uint64_t> HostLobbyContinue();
std::optional<int> HostLobbyContinueArena();
// ... and whether it goes on from its fight kept in that arena (card E, 2026-12-22, online_fight_keep.h): its partner goes on
// from its own fight then, else from its part before the arena.
bool HostLobbyContinueFight();
// One-press rejoin (the Online: The Next Level workshop, N5 "press"; online_rejoin.h): a host going on with run `run` (its
// first epoch) publishes the run's own build value (online_rejoin::RejoinTag) in place of the plain one, so only its partner's
// search lists the lobby; and a partner's next searches ask for that value alone. 0: the plain tag, as every other lobby.
void SetHostRejoin(std::uint64_t run, int againPlayers = 2);
std::uint64_t HostRejoin();
void SetRejoinSearch(std::uint64_t run);
std::uint64_t RejoinSearch();
// M11b B8's probe (2026-11-30): the boss arena (its stage key; -1 none) this player's hosted lobbies publish, and the joined
// lobby's as its host published it, so the guest loads the probe's boss with its stage too and only the host turns it on.
void SetHostBossProbe(int stage);
std::optional<int> HostLobbyBossProbe();
// Test builds (the user's T1 "beta" in the Online: What's Next workshop, 2026-12-09): whether this player's hosted lobbies
// have bosses and champion fights (a test build with ONLINE CO-OP's TEST BUILD row ON), and the joined
// lobby's as its host published it, so the guest's lobby card says so ("Your partner gets your choice").
void SetHostTestBuild(bool on);
bool TrialHost();
/// Cached UI state, including guests who joined before the third player arrived.
int LobbyCapacity();
std::array<LobbySeat, 4> LobbyRoster();
bool HostLobbyTestBuild();
// START AT (test builds, the Online: Next Moves workshop's B1, 2026-12-11): the arena this player's hosted runs open at (1: a
// normal run; 4, 8 or 12: that boss, its stage the lobby's arena), and the joined lobby's as its host published it (1 when it
// published none), for the guest's lobby card and its start (online_start_at.h). `nightmare` (NIGHTMARE online, 2026-12-23):
// the boss as its Nightmare (online_start_at::Choice::nightmare), the joined lobby's as its host published it.
void SetHostStartAt(int arena, bool nightmare = false);
int HostLobbyStartAt();
bool HostLobbyStartAtNightmare();
// DAILY FOR TWO (2026-12-20, online_daily_two.h): the day this player's hosted runs play as the co-op daily ("2026-12-20";
// "" off), and the joined lobby's as its host published it ("" when it published none).
void SetHostDaily(const std::string& date);
std::string HostDaily();
std::string HostLobbyDaily();
// The Steam lobby RE5's session is in (0: none): both machines of one session see the same id (test builds' logs pair the
// two PCs' uploads by it, send_logs.h).
std::uint64_t CurrentLobbyId();
/// The players in this PC's Steam lobby now (-1: no lobby, or it cannot be read).
int LobbyMembers();
// This build's lobby value (online_handshake_codec.h LobbyCompatibilityTag; "" before the identity is known): two lobbies with
// the same one play together. The public lobbies' server counts by it (lobby_post.h).
std::string DiscoveryBuild();

// Rogue lobbies out of RE5's own search (V1 "hide", lobby_seats.h): Steam's matchmaking calls taken over once Steam is up.
// Each tick (cheap once done); a create and a search also do it first.
void KeepRogueLobbiesHidden();
// A failed join that says why (o-why, online_join_reason.h): Steam's answer to this game's last lobby entry in the last
// minute (LobbyEnter_t's EChatRoomEnterResponse: 1 entered, 4 full...; -1 none or no hook), and the joined lobby's build
// value as its host published it ("" none; a rejoin's has its run after it).
int LastEnterResponse();
std::string HostLobbyBuild();
// Test builds' logs (T2): each player's Steam name in its lobby member data (send_logs.h EncodeName), so each upload names the
// partner. Game thread, about twice a second while the online menus run (`active`); PartnerName is the other's as last read.
void DriveNames(const std::string& localName, bool active);
std::string PartnerName();
Status GetStatus();

// Each player's pick in the lobby (2026-12-06, online_character_pick.h): "character/skin" in the player's Steam lobby member
// data, the host's in the lobby's own data too (Browse Hosts lists it). Call on the game thread about twice a second while
// the online menus run (`active`); it also starts Steam's relay network for the ping estimates and publishes this host's
// place on it. PartnerWear is the other player's as last read ("" not known).
// Browse Hosts and the Lobby, Refined (2026-12-10): each player's perks ("id,id,...") go with the pick (member data, a host's in
// its listing too), and a guest's place on the relay network in its member data; PartnerPerks is the other's as last read,
// PartnerPing Steam's estimate between the two in ms (-1 not known).
void DriveWear(const std::string& localWear, const std::string& localPerks, bool active);
std::string PartnerWear();
std::string PartyWear(int slot);
LobbySeat PartySeat(int slot);  // same native slot, preserved after countdown
/// The Season Shop's look on this player's name (rm::season::LookWire; "" none): published by DriveWear in the lobby's member
/// data (a host's in its listing too); the partner's as last read ("" none, or a partner on an older version).
void SetLocalLook(const std::string& wire);
std::string LocalLook();
std::string PartnerLook();
/// The Credits crate's finishes worn and the stage clear pose (rm::crates::WornWire; "" none): published by DriveWear in the
/// lobby's member data; the partner's as last read ("" none, or a partner on an older version).
void SetLocalCrate(const std::string& wire);
std::string LocalCrate();
std::string PartnerCrate();
std::string PartnerPerks();
int PartnerPing();

// The Online view workshop (2026-12-24, https://claude.ai/artifact/Qvk9ryiebWrmuRoYzDcVds), each published by DriveWear:
// - the run's settings (arena, length, Ascension, RANKING, START AT) again as the host changes them in its lobby's strip;
// - FRIENDS ONLY: the host's lobby out of every search while nobody has joined (the View button); invites still come in
//   (InviteLobbyId: the lobby Steam's invite dialog opens for, public or not: RB invites either way; 0 none);
// - STARTING IN 5: the host's seconds left, and the guest's reading of them (0 not counting);
// - the partner removed (the host's REMOVE): TakeRemovedFromLobby is true once on the guest whose host removed it;
// - each player's record ("highest,runs,best", online_lobby_run::RecordValue) in their member data, and the partner's;
// - AGAIN TOGETHER at a run's end: SetAgainTogether says the new lobby's id in the Steam lobby both are still in (its data as
//   its owner, the player's member data either way), LobbyAgainTogether reads what either player said (0 nothing).
void SetLobbyListed(bool listed);
bool LobbyListed();
std::uint64_t InviteLobbyId();
void SetHostCountdown(int seconds, bool starting = false);
bool TrialClosed();
int HostLobbyCountdown();
bool RemovePartner(std::uint64_t partner);  // the partner REMOVE? asked about (PartnerMemberId then); false if another
bool RemovingPartner();                     // the host's removal sent and that partner still in its lobby
std::uint64_t PartnerMemberId();            // the host's lobby's other member (0 none)
bool TakeRemovedFromLobby();
void SetLocalRecord(const std::string& value);
std::string PartnerRecord();
// Project Bingo online (desk project-bingo-online): this player's word (online_bingo::Encode) published as member data, and the
// partner's as last read (nullopt: not read from this lobby's partner yet; "" it runs none, or an older build).
void SetLocalBingo(const std::string& value);
std::optional<std::string> PartnerBingo();
// The pack guns each PC can show (desk next-things-for-online, G, 2026-12-28; online_gunwire::EncodePacks): this player's word
// as member data "RogueMercenariesPacks", and the partner's as last read (nullopt: not read from this lobby's partner yet; ""
// an older build).
void SetLocalPacks(const std::string& value);
std::optional<std::string> PartnerPacks();
// Fan maps online (2026-12-28, the "Online: the next batch" workshop's M): this player's fan maps (online_fan_maps.h Encode) and
// the digest of the ones both have as this PC reads them, published as member data; the partner's as last read (nullopt: not
// read from this lobby's partner yet; "" none, or an older build).
void SetLocalFanMaps(const std::string& list, const std::string& both);
std::optional<std::string> PartnerFanMaps();
std::optional<std::string> PartnerFanMapsBoth();
bool SetAgainTogether(std::uint64_t id);
std::array<std::string,4> SquadRows(const std::array<int,4>& slots, int players, int local, const std::string& outgoing);
online_rejoin::GroupReplies GroupResponses(bool pose, std::uint64_t arena, int players, int localSeat, bool yes, bool publish);
int HostRunAscension();  // the level this host's lobby publishes (SetHostRunAscension)
std::uint64_t LobbyAgainTogether();

// M11b C3: the lobbies the last host search found, with what each host published (online_lobby::Listing). Game thread.
std::vector<online_lobby::Listing> ListedHosts();
// True while this machine's own place on Steam's relay network is still being measured (ping estimates may come).
bool PingStillMeasuring();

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

// ---- Better join (online_invite.h; the user's answers on the Better join workshop, 2026-12-24) ---------------------------
// A friend's Steam invite heard on any screen: this mod's own Steam callbacks for LobbyInvite_t (a friend's invite reached this
// game) and GameLobbyJoinRequested_t (accepted in Steam's own UI, or JOIN GAME on a friend's name), registered once Steam is up
// (HearInvites, each tick until then). RE5's own listener's accept outside the invite screen is taken too, and RE5's own invite
// prompt only runs for a lobby handed back to it (HandInviteToRe5: not a Rogue lobby).
struct HeardInvite {
    std::uint64_t lobby = 0;
    std::uint64_t from = 0;  // the friend (0: not named)
    bool accepted = false;   // GameLobbyJoinRequested_t (else LobbyInvite_t)
};
void HearInvites();
std::vector<HeardInvite> TakeHeardInvites();
// The invited lobby: Steam is asked for its data (RequestLobbyInfo), then it is read as Browse Hosts reads a listed host.
void RequestLobbyInfo(std::uint64_t lobby);
struct InvitedLobby {
    bool known = false;  // Steam has its data
    bool rogue = false;  // a Rogue lobby (its build value)
    online_lobby::Listing listing;
    int members = -1;
    bool trial = false;
    bool starting = false;
    std::uint64_t owner = 0;
    bool daily = false;  // DAILY FOR TWO
};
InvitedLobby ReadInvitedLobby(std::uint64_t lobby);
/// A Steam friend's name as this PC's Steam has it (printable ASCII kept; "" not known).
std::string FriendName(std::uint64_t person);
/// Friends playing RE5 in a lobby now (Steam's friends list), for a start by Steam whose lobby id did not reach the game.
struct FriendLobby {
    std::uint64_t person = 0;
    std::uint64_t lobby = 0;
};
std::vector<FriendLobby> FriendsInLobbies();
/// Better join's Discord half (2026-12-24): the current lobby's owner (the host's Steam id, the JOIN link's; 0 none); the other
/// player's Steam id (the host's guest, the guest's host; kept after they leave, until another lobby: the last partner); whether
/// a friend is playing RE5 now (Steam's friends list); and a Steam invite to the lobby RB invites into (InviteLobbyId) sent
/// straight to one person (ISteamMatchmaking::InviteUserToLobby: no overlay; false when Steam did not take it).
std::uint64_t CurrentLobbyOwner();
std::uint64_t PartnerPerson();
bool FriendInRe5(std::uint64_t person);
bool InviteToLobby(std::uint64_t person);
/// The JOIN of a kept invite: queued now, it goes to RE5's own listener as if Steam had just sent it once WaitForInvite(true)
/// waits (ReplayQueuedInvite, autopilot's invite wait); its data is asked for, PollInvite turns Ready and the invite's native
/// join follows. 0 clears it. WaitForInvite clears it too.
void QueueInviteReplay(std::uint64_t lobby, std::uint64_t from);
bool InviteReplayQueued();
bool ReplayQueuedInvite();
/// Not a Rogue lobby: the accept goes to RE5's own listener and its own invite prompt, as before this mod took invites.
bool HandInviteToRe5(std::uint64_t lobby, std::uint64_t from);

}  // namespace rmre5::online_sessions
