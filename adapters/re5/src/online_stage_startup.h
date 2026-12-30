#pragma once

// Startup bridge for one host and one to three guests. The caller owns
// network/game-thread scheduling, fresh pre-combat epoch/snapshot, native spawn
// and clock gates, bounded retry/cleanup, and the callback implementations.
// It cannot authenticate a peer or make unsupported game writes safe.
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "net_probe.h"
#include "rm/ascension.h"
#include "online_arena_pool.h"
#include "online_inventory_plan.h"
#include "online_run_session.h"
#include "online_stage_coordinator.h"
#include "online_start_repair.h"

namespace rmre5::online_startup {
enum class Phase { Idle, Selection, PreparingInventory, Inventory, HostPrepared, HostReady, GuestWaiting, Aborted };
enum class Apply { Applied, AlreadyApplied, Refused, Partial };
enum class Prepare { Pending, Ready, Failed };

// The first arena's co-op budget at the host's Ascension level, rounded step by step as RunController::BeginArena does (the
// ladder's, then co-op's, then Crowded's budget_mult). Until 2026-12-19 it left Ascension out: a host at a level with Crowded
// could never start (11 Dec, CUMLORD [MLG] at level 8: "Advertised enemy budget differs: the run's 63, advertised 50").
// `players`: the group (2 to 4; economy.json coop "groups" for three and four, since 2026-12-29).
inline std::optional<std::uint32_t> FirstCoopBudget(const rm::Content& content, int ascension = 0, int players = 2) {
    const auto& economy = content.economy();
    const auto* route = content.FindRoute(economy.run.starting_route);
    const double mult = economy.coop.For(players).enemy_mult;
    if (!route || !route->enabled || route->enemy_budget <= 0 || economy.coop.max_players < 2 || players < 2 ||
        players > economy.coop.max_players || !std::isfinite(mult) || mult <= 0.0 || ascension < 0) return std::nullopt;
    const double base = static_cast<double>(route->enemy_budget) +
                        static_cast<double>(economy.ladder.budget_per_arena) * economy.ladder.Steps(1);
    const double scaled = base * mult;
    if (!std::isfinite(scaled) || scaled <= 0.0 || scaled > 1000.0) return std::nullopt;
    const long coop = std::max(1L, std::lround(scaled));
    const double crowd = rm::ResolveAscension(economy.ascension, ascension).budget_mult;
    const double crowded = static_cast<double>(coop) * crowd;
    if (!std::isfinite(crowded) || crowded <= 0.0 || crowded > 1000.0) return std::nullopt;
    return static_cast<std::uint32_t>(std::max(1L, std::lround(crowded)));
}

// The target an arena's award is recorded with (rm::OnlineArenaEarnings::target): its enemies, or the kills made there when a
// boss's or a champion's adds make them more (2026-12-21). The profile's own check, and every older version's, takes no record
// with more kills than its target: a save it would not load.
inline int AwardTarget(std::uint32_t budget, std::uint64_t kills) {
    return static_cast<int>(std::min<std::uint64_t>(std::max<std::uint64_t>(budget, kills), INT32_MAX));
}

// The Ascension level whose first co-op budget is `target`, `preferred` first (the guest's reading of the host's lobby), then
// the levels from 0 up: the guest takes the host's advertised budget when some level of this content makes it, so a lobby
// that says nothing (a host before 0.3.7) or says it late cannot leave the start waiting.
inline std::optional<int> FirstCoopAscension(const rm::Content& content, std::uint32_t target, int preferred, int players = 2) {
    if (!target) return std::nullopt;
    if (preferred >= 0 && FirstCoopBudget(content, preferred, players) == target) return preferred;
    const int levels = content.economy().ascension.Levels();
    for (int level = 0; level <= levels; ++level) {
        if (FirstCoopBudget(content, level, players) == target) return level;
    }
    return std::nullopt;
}

// Whether the start still compares this machine's own grid with the one both acknowledged (each Preparing tick; the guest
// once more as it sees Active), so nothing but the start may write it: from Begin or Continue until this machine's arena
// runs (`displayPhase` 1; 0 while an arena is prepared). The host's specials wait for HostReady already; the guest's ran
// from GuestWaiting on, and Krauser's bow taking its 35 arrows stopped the start (2026-12-09, lobby 243748783644814).
inline bool HoldsOwnGrid(Phase phase, int displayPhase) {
    return phase != Phase::Idle && phase != Phase::Aborted && phase != Phase::HostReady && displayPhase == 0;
}

struct PreparationBindResult {
    bool bound = false;
    bool preparingPublished = false;
    bool abortPublished = false;
    std::uint32_t lastSequence = 0;
};

// Run only after local actor/selection preflight. Once Preparing binds the
// wire epoch, a failed bridge bind must attempt to terminate that same epoch.
template<class Publish, class Bind>
PreparationBindResult PublishPreparingAndBind(std::uint64_t epoch, std::uint32_t budget, Publish publish, Bind bind, int stage = 0) {
    PreparationBindResult result;
    if (!epoch || !budget || budget > 1000 || !online_maps::Supported(stage)) return result;
    const int key = stage;
    const netprobe::ArenaSnapshot preparing{epoch, 1, budget, budget, netprobe::ArenaPhase::Preparing, key};
    result.lastSequence = 1;
    if (!publish(preparing)) return result;
    result.preparingPublished = true;
    if (bind()) { result.bound = true; return result; }
    const netprobe::ArenaSnapshot stopped{epoch, 2, budget, budget, netprobe::ArenaPhase::Aborted, key};
    result.lastSequence = 2;
    result.abortPublished = publish(stopped);
    return result;
}

struct Targets {
    online_inventory::Inventory host{};
    online_inventory::Inventory guest{};
};

struct SandboxSetup {
    rm::Profile profile; // private in-memory copy, never saved
    rm::OnlineSeatContext host;
    rm::OnlineSeatContext guest;
};

// Implementations must validate the actual local/remote actor and costume,
// catalogs, unlock ownership, and same-character profile representability.
// `makeTargets` validates the host grid and proposes a guest target from its
// reported snapshot and local definitions, including both starting batches;
// it has no engine side effects. Only the guest can definitively check its
// current inventory, capacities and loaded models. `applyOwn` must use a
// session-guarded owner-only journal and readback.
struct Callbacks {
    std::function<bool(const online_selection::Selection&, bool peer, const rm::Capabilities& shared)> validateSelection;
    std::function<std::optional<SandboxSetup>(const online_selection::Selection& host,
                                              const online_selection::Selection& guest,
                                              const rm::Capabilities& shared)> makeSandboxProfile;
    // Optional owner-only equip/settle operation. Called once per tick only
    // after inventory exchange is armed, until Ready, and never after the
    // first grid snapshot. The engine callback must itself recheck match,
    // ownership, epoch, phase, input hold and any in-flight native operation.
    std::function<Prepare()> prepareOwnInventory;
    std::function<std::optional<online_inventory::Inventory>()> readOwnGrid;
    std::function<std::optional<Targets>(online_run::HostSession&, const online_inventory::Inventory& host,
                                         const online_inventory::Inventory& guest,
                                         const std::optional<online_run::GrantBatch>& hostGrants,
                                         const std::optional<online_run::GrantBatch>& guestGrants)> makeTargets;
    std::function<Apply(const online_inventory::Inventory&, std::uint64_t epoch, std::uint32_t revision)> applyOwn;
    // The start's repair (the Online: The Next Level workshop, N4 "repair", 2026-12-10): the bag closest to `wanted` that this
    // machine's game can take from what it holds now (`held`), written once more after it refused the agreed copy. Empty, or
    // returning nothing: no second write, and what the bag holds becomes the agreed copy.
    std::function<std::optional<online_inventory::Inventory>(const online_inventory::Inventory& held,
                                                             const online_inventory::Inventory& wanted)> settleOwn;
    // The enemy classes the host's online director may spawn (M11b B7): the Town Majini, verified on two machines, unless
    // the adapter widens it.
    std::vector<std::string> enemyClasses{"uEm10"};
    // The maps the run's routes go to (online_maps::RoutePool: the Duo stages, then the campaign areas that work online;
    // 2026-12-06). Empty: the five Duo stages of the Town Majini (online_maps::ArenaPool).
    std::vector<int> arenaPool;
    // The run length the host chose in ONLINE CO-OP (M11b B1; economy.json ladder id, empty = the first).
    std::string runLength;
    // Champion fights where an offline run fights its bosses (the user's pick until bosses are seen online; they are the
    // heavyweights of the wider class list, so they come with it).
    bool champions = false;
    // The online boss probe (M11b B8, 2026-12-06): with champions, every champion fight's champion is this boss.
    std::optional<rm::EconomyConfig::Champions::Class> bossChampion;
    // Real bosses online (2026-12-09, the Online: What's Next workshop, q-bosses "first", N1 "own"): the boss arenas the
    // host's session plans (HostSession::SetBosses); empty: none, champion fights where they would be.
    std::vector<int> bossStages;
    // Elites (M11b B6, 2026-11-30): the host's session makes them as offline's run does (its profile opens them).
    bool elites = false;
    bool stopDropsWork = true;  // the game keeps a stop's drops out (HostSession::SetStopDropsWork)
    bool ownWallets = false;  // each player's own Naira (HostSession::SetOwnWallets)
    rm::StringSet installedEnemyMods;  // the host's mods folder enemies (HostSession::SetInstalledEnemyMods, 2026-12-23)
    rm::MapEdits mapEdits;             // the host's F8 map edits' points (HostSession::SetMapEdits, 2026-12-28)
    bool nemesisTest = false;          // adapter.json test_nemesis (HostSession::SetNemesisTest)
    rm::StringSet bingoParts;  // Project Bingo's parts both PCs run (HostSession::SetProjectBingo, 2026-12-25)
    bool bingoTest = false;    // the host's "test_project_bingo" (HostSession::SetProjectBingoTest)
    std::array<rm::StringSet, 2> pairPacks;   // the original two-PC lobby
    std::vector<std::string> packCatalog;      // group selection's weapon suffix, covered by the catalog digest
    // The Ascension level a new run's first arena plays at (FirstCoopBudget): the host's pick (its session's profile is the
    // host's, OnlineRunProfile), on the guest the level that makes the host's advertised budget (FirstCoopAscension).
    int ascension = 0;
    // M11b B9, CONTINUE ONLINE RUN: a saved run goes on. The host's session comes from `resume` (HostSession::SaveResume's
    // JSON; empty on the guest) instead of a new run, its first arena with the saved run's own budget (the host's from its
    // save, the guest's the host's Preparing target), its two seats the two players' characters and skins. Each owner puts
    // its own saved grid back first (prepareOwnInventory), and the targets are both grids as restored: no starting kit.
    bool continued = false;
    std::string resume;
    // START AT (test builds, the Online: Next Moves workshop's B1, 2026-12-11): the arena the new run opens at (4, 8 or 12 on
    // the boss's stage both machines loaded; 0 or 1: its first), the host's from its menu, the guest's from the host's lobby.
    // Both expect online_start_at::kBudget (its boss alone); the host's session opens there (HostSession::SetStartAt).
    int startAt = 0;
    // ... as its boss's Nightmare (NIGHTMARE online, 2026-12-23): both expect its second boss too (online_nightmare::StartBudget).
    bool startAtNightmare = false;
    // DAILY FOR TWO (online_daily_two.h): the day a new run plays as the co-op daily ("" a normal run); the host's session
    // starts it with the day's pair, seed, length and perks (HostSession::SetDaily).
    std::string daily;
    int players = 2;  // frozen on both sides by the match handshake
    // Additional guests need only their own target. The host bag is planned and applied once.
    std::function<std::optional<online_inventory::Inventory>(online_run::HostSession&, int,
        const online_inventory::Inventory&, const std::optional<online_run::GrantBatch>&)> makeGuestTarget;
};

// Transport supplies the identically named methods used below. Tests can use
// a fake; a separate adapter binds these calls to netprobe on the game thread.
template<class Transport>
class Bridge {
public:
    Bridge(Transport& transport, Callbacks callbacks) : wire_(transport), callbacks_(std::move(callbacks)) {}

    bool Begin(std::shared_ptr<const rm::Content> content, rm::Capabilities caps,
               online_selection::Selection local, std::uint64_t epoch, std::uint32_t expectedBudget,
               double now, int loadedStage = 0, bool nativeRematch = false) {
        if (callbacks_.players < 2 || callbacks_.players > 4 || phase_ != Phase::Idle || !content || !epoch || !expectedBudget || expectedBudget > 1000 ||
            !std::isfinite(now) || now < 0 || !online_selection::Valid(local) || !callbacks_.validateSelection ||
            !callbacks_.readOwnGrid || !callbacks_.applyOwn || local.capabilities != CapabilityMask(caps) ||
            !callbacks_.validateSelection(local, false, caps)) return false;
        const rm::MapDef* startMap = callbacks_.startAt > 1 ? content->FindMapByStage(loadedStage) : nullptr;
        const auto budget = callbacks_.startAt > 1
                                ? std::optional<std::uint32_t>(online_nightmare::StartBudget(
                                      content->economy().nightmare, startMap && startMap->boss ? startMap->boss->unit_class : std::string(),
                                      callbacks_.startAtNightmare))
                                : FirstCoopBudget(*content, callbacks_.ascension, callbacks_.players);
        if ((!callbacks_.continued && (!budget || *budget != expectedBudget)) || !online_maps::Supported(loadedStage)) return false;
        const auto arena = wire_.Arena();
        if (callbacks_.continued && arena.localIsHost && callbacks_.resume.empty()) return false;
        if (callbacks_.continued && callbacks_.players > 2) {
            if (arena.localIsHost ? local.savedOwner != 1 : (local.savedOwner < 2 || local.savedOwner > callbacks_.players)) return false;
        } else if (local.savedOwner) return false;
        if (!arena.armed || !arena.hasSnapshot || arena.snapshotStale || arena.snapshot.epoch != epoch ||
            arena.snapshot.stage != loadedStage || arena.snapshot.phase != netprobe::ArenaPhase::Preparing || arena.snapshot.target != expectedBudget ||
            arena.snapshot.remaining != expectedBudget || arena.localSlot >= 16 || arena.peerSlot >= 16 ||
            arena.localSlot == arena.peerSlot || !arena.localReady || !arena.peerReady ||
            (arena.localIsHost && (!callbacks_.makeSandboxProfile || !callbacks_.makeTargets))) return false;
        content_ = std::move(content);
        caps_ = std::move(caps);
        local_ = std::move(local);
        epoch_ = epoch;
        loadedStage_ = loadedStage;
        nativeRematch_ = nativeRematch;
        budget_ = expectedBudget;
        host_ = arena.localIsHost;
        localSlot_ = arena.localSlot;
        peerSlot_ = arena.peerSlot;
        slots_[0] = host_ ? localSlot_ : peerSlot_;
        slots_[1] = host_ ? peerSlot_ : localSlot_;
        for (int p = 1; p < PeerCount(); ++p) {
            netprobe::PeerScope select(p);
            const auto other = Port(p).Arena();
            if (!MatchGuest(other, epoch_, loadedStage_, budget_) || other.peerSlot >= 16 ||
                std::find(slots_.begin(), slots_.begin() + p + 1, other.peerSlot) != slots_.begin() + p + 1) return false;
            slots_[p + 1] = other.peerSlot;
        }
        startedAt_ = now;
        phase_ = Phase::Selection;
        return true;
    }

    Phase phase() const { return phase_; }
    const std::string& LocalCharacter() const { return local_.character; }
    const std::string& LocalSkin() const { return local_.skin; }
    // The partner's character and skin (M11b B9's CONTINUE names the partner by them); empty before the selections met.
    std::string PeerCharacter() const { return PeerSelection() ? PeerSelection()->character : std::string(); }
    std::string PeerSkin() const { return PeerSelection() ? PeerSelection()->skin : std::string(); }
    // M11b B6: this machine's own selection and the capabilities both share (a guest's shadow run of its seat).
    const online_selection::Selection& LocalSelection() const { return local_; }
    // The partner's, once the selections met (nullptr before).
    const online_selection::Selection* PeerSelection(int peer = 0) const {
        return peer >= 0 && peer < PeerCount() && peers_[peer].selection ? &*peers_[peer].selection : nullptr;
    }
    const rm::Capabilities& SharedCapabilities() const { return sharedCaps_; }
    bool MatchesArena(const netprobe::ArenaExchangeStatus& arena) const {
        const auto& snap = arena.snapshot;
        return epoch_ && arena.armed && arena.hasSnapshot && !arena.snapshotStale && arena.localIsHost == host_ &&
               arena.localSlot == localSlot_ && arena.peerSlot == peerSlot_ && snap.epoch == epoch_ &&
               snap.stage == loadedStage_ && snap.target == budget_;
    }
    std::optional<rm::OnlineArenaEarnings> GuestEarnings(const netprobe::ArenaExchangeStatus& arena) const {
        const auto& snap = arena.snapshot;
        if (host_ || phase_ != Phase::GuestWaiting || !MatchesArena(arena)) return std::nullopt;
        if (snap.phase == netprobe::ArenaPhase::Cleared && snap.remaining == 0 && snap.result) {
            const auto& result = *snap.result;
            return rm::OnlineArenaEarnings{AwardTarget(budget_, result.kills), static_cast<int>(result.kills), result.credits,
                                          result.rating, result.damage == 0, result.cut};
        }
        if (snap.phase == netprobe::ArenaPhase::Aborted && snap.playerDied && snap.AllDown() && snap.wipe)
            return rm::OnlineArenaEarnings{AwardTarget(budget_, snap.wipe->kills), static_cast<int>(snap.wipe->kills),
                                          snap.wipe->credits, {}, false};
        return std::nullopt;
    }
    const std::string& error() const { return error_; }
    void Stop(const char* reason) { if (phase_ != Phase::Aborted) Abort(reason ? reason : "Online startup stopped."); }
    bool CanSpawn() const { return phase_ == Phase::HostReady && coordinator_ && coordinator_->CanSpawn() && session_; }
    online_run::HostSession* Session() { return phase_ == Phase::HostReady ? session_.get() : nullptr; }
    // The arena's look (HostSession::ArenaLook) as soon as the run is made, for the Preparing heartbeats: both PCs dress the
    // stage behind their loading cards, not in plain sight once it starts. 0 until then, and on the guest.
    std::uint8_t PreparedLook() const { return session_ ? session_->ArenaLook() : std::uint8_t{0}; }
    online_stage::Coordinator* Coordinator() { return CanSpawn() ? coordinator_.get() : nullptr; }

    // A same-map route reuses live inventories. After native replay the new
    // actors restore their owners' captured kits before the same readback and
    // acknowledgement barrier. Both paths retain the original run controller.
    bool Continue(std::uint64_t nextEpoch, std::uint32_t budget, double now,
                  std::function<std::optional<online_inventory::Inventory>()> readOwner,
                  int destination = -1, std::function<Prepare()> restoreOwner = {}) {
        if (destination == -1) destination = loadedStage_;
        if (!online_maps::Supported(destination) || (destination != loadedStage_ && (!nativeRematch_ || !restoreOwner))) return false;
        if (!readOwner || !std::isfinite(now) || now < startedAt_ || !nextEpoch || nextEpoch != epoch_ + 1 ||
            !budget || budget > netprobe::arena_wire::kMaxEnemies ||
            (host_ ? phase_ != Phase::HostReady || !session_ || !session_->active() ||
                     session_->remaining() != static_cast<int>(budget) || !coordinator_ ||
                     coordinator_->phase() != online_stage::Phase::Complete
                   : phase_ != Phase::GuestWaiting)) return false;
        const auto a = wire_.Arena();
        if (!a.armed || !a.localReady || !a.peerReady || a.localIsHost != host_ || a.localSlot != localSlot_ ||
            a.peerSlot != peerSlot_ || !a.hasSnapshot || a.snapshotStale || a.snapshot.epoch != nextEpoch ||
            a.snapshot.stage != destination || a.snapshot.phase != netprobe::ArenaPhase::Preparing || a.snapshot.target != budget ||
            a.snapshot.remaining != budget) return false;
        for (int p = 0; p < PeerCount(); ++p) {
            netprobe::PeerScope select(p);
            auto& port = Port(p);
            if (p) {
                const auto other = port.Arena();
                if (other.peerSlot != slots_[p + 1] || !MatchGuest(other, nextEpoch, destination, budget)) return false;
            }
            if (!port.ArmInventory(nextEpoch)) return false;
            peers_[p].inventory = {};
        }
        callbacks_.readOwnGrid = std::move(readOwner);
        callbacks_.prepareOwnInventory = std::move(restoreOwner);
        loadedStage_ = destination;
        epoch_ = nextEpoch;
        budget_ = budget;
        startedAt_ = now;
        nextSend_ = 0;
        hostTarget_.reset();
        expectedOwn_.reset();
        grants0_.reset();
        postApplySnapshotStarted_ = false;
        setBackTried_ = false;
        setBackNotes_ = {};
        carrying_ = true;
        phase_ = Phase::PreparingInventory;
        return true;
    }

    // Check again immediately before the host publishes Active. A successful
    // remote acknowledgement is not a live remote-grid check; the guest also
    // checks its own acknowledged grid on each Preparing tick below. A
    // difference is repaired (KeepOwnBag); false only when the start stopped.
    bool VerifyPreparedInventory() {
        if ((phase_ != Phase::HostPrepared && phase_ != Phase::GuestWaiting) || !expectedOwn_) return false;
        return KeepOwnBag();
    }

    // Read-only final check for the guest after it observes Active, when the
    // Preparing-only mutation guard is no longer valid. The engine adapter must
    // independently guard the live actor, epoch and ownership around its read.
    bool MatchesGuestInventoryAtActivation(const online_inventory::Inventory& actual) const {
        return !host_ && phase_ == Phase::GuestWaiting && postApplySnapshotStarted_ &&
               expectedOwn_ && *expectedOwn_ == actual;
    }
    // The same last check, repairing (N4 "repair", 2026-12-10): no write can be made now, so a bag that differs from the
    // acknowledged copy becomes the agreed copy, and the difference is said. False only before the guest's readback began.
    bool KeepGuestBagAtActivation(const online_inventory::Inventory& actual) {
        if (host_ || phase_ != Phase::GuestWaiting || !postApplySnapshotStarted_ || !expectedOwn_) return false;
        Report(online_start_repair::Kind::Kept, *expectedOwn_, actual);
        expectedOwn_ = actual;
        return true;
    }
    // The start's repairs since the last call (N4 "repair"), for the adapter's log and the player's line.
    std::vector<online_start_repair::Repair> TakeRepairs() { return std::exchange(repairs_, {}); }

    void Tick(double now) {
        if (phase_ == Phase::Idle || phase_ == Phase::Aborted) return;
        const auto arena = wire_.Arena();
        const bool waiting = phase_ == Phase::Selection || phase_ == Phase::PreparingInventory ||
                             phase_ == Phase::Inventory || phase_ == Phase::HostPrepared;
        const bool wirePreparing = arena.snapshot.phase == netprobe::ArenaPhase::Preparing;
        const bool wireActive = arena.snapshot.phase == netprobe::ArenaPhase::Active;
        if (!std::isfinite(now) || now < startedAt_ || (waiting && now - startedAt_ > 90.0) || !arena.armed ||
            arena.localIsHost != host_ || arena.localSlot != localSlot_ || arena.peerSlot != peerSlot_ ||
            !arena.localReady || !arena.peerReady || !arena.hasSnapshot || arena.snapshotStale ||
            arena.snapshot.epoch != epoch_ ||
            ((phase_ == Phase::Selection || phase_ == Phase::PreparingInventory || phase_ == Phase::Inventory) && !wirePreparing) ||
            (phase_ == Phase::HostReady && !wireActive) ||
            ((phase_ == Phase::HostPrepared || phase_ == Phase::GuestWaiting) && !wirePreparing && !wireActive) ||
            arena.snapshot.stage != loadedStage_ || arena.snapshot.target != budget_ || (waiting && arena.snapshot.remaining != budget_)) {
            Abort(StopReason(arena));
            return;
        }
        if (waiting && wirePreparing) {
            for (int p = 1; p < PeerCount(); ++p) {
                netprobe::PeerScope select(p);
                const auto other = Port(p).Arena();
                if (other.peerSlot != slots_[p + 1] || !MatchGuest(other, epoch_, loadedStage_, budget_)) {
                    Abort("The guest roster changed during startup."); return;
                }
            }
        }
        // Host applies its grid before the guest acknowledges. Guard it during
        // that interval as well as after both peers reach their ready phases.
        if (wirePreparing && phase_ == Phase::Inventory && expectedOwn_ && !KeepOwnBag()) return;
        if (wirePreparing && (phase_ == Phase::HostPrepared || phase_ == Phase::GuestWaiting) &&
            !VerifyPreparedInventory()) return;
        if (phase_ == Phase::HostPrepared) {
            if (wireActive) {
                if (!session_ || !session_->CompensateStartup(now)) { Abort("Arena clock could not be started."); return; }
                phase_ = Phase::HostReady;
            }
            return;
        }
        if (phase_ == Phase::HostReady) return;
        if (phase_ == Phase::GuestWaiting) {
            const auto inventory = wire_.Inventory();
            if (!inventory.armed || inventory.epoch != epoch_ || inventory.rejected || inventory.snapshotRejected) {
                Abort("Inventory verification exchange was rejected or disconnected."); return;
            }
            // A second, fresh owner readback confirms that the guest's applied
            // grid still matched after its original command ACK. Wait for the
            // initial snapshot ACK before beginning the next revision.
            // It carries what this guest set back before it (setBackNotes_), so the host's log keeps the difference too.
            if (wirePreparing && !postApplySnapshotStarted_ && inventory.snapshotAcknowledged == 1) {
                if (!expectedOwn_ || !wire_.BeginSnapshot(*expectedOwn_, setBackNotes_)) {
                    Abort("Guest inventory verification could not be sent."); return;
                }
                postApplySnapshotStarted_ = true;
                nextSend_ = 0.0;
            }
            if (now >= nextSend_) {
                nextSend_ = now + 1.0;
                wire_.SendCommandAck();
                wire_.SendSelectionAck();
                if (inventory.snapshotPending || postApplySnapshotStarted_) wire_.SendSnapshot();
            }
            return;
        }
        if (phase_ == Phase::Selection) {
            bool complete = true;
            const bool send = now >= nextSend_;
            if (send) nextSend_ = now + 1.0;
            for (int p = 0; p < PeerCount(); ++p) {
                netprobe::PeerScope select(p);
                auto& port = Port(p);
                if (!selectionStarted_ && (!port.ArmSelection(epoch_) || !port.BeginSelection(local_))) {
                    Abort("Selection exchange unavailable."); return;
                }
                if (const auto pending = port.PendingSelection()) {
                    // The inbox may be cleared by ResolveSelection. Retain the value, never a reference into it.
                    const auto peer = pending->selection;
                    const auto caps = CapabilitiesFromMask(static_cast<std::uint16_t>(local_.capabilities & peer.capabilities));
                    const int expectedOwner = callbacks_.continued && callbacks_.players > 2 ? (host_ ? p + 2 : 1) : 0;
                    const bool valid = peer.savedOwner == expectedOwner && online_selection::Valid(peer) &&
                        peer.catalogDigest == local_.catalogDigest &&
                        peer.perkCount == local_.perkCount && peer.weaponCount == local_.weaponCount &&
                        caps.Has(rm::cap::kDirector) && caps.Has(rm::cap::kKillEvents) && caps.Has(rm::cap::kInventory) &&
                        callbacks_.validateSelection(local_, false, caps) && callbacks_.validateSelection(peer, true, caps);
                    if (!port.ResolveSelection(valid)) { Abort("Selection response could not be recorded."); return; }
                    if (!valid) { port.SendSelectionAck(); Abort("Peer selection or per-player profile is unsupported."); return; }
                    peers_[p].selection = peer;
                }
                const auto status = port.Selection();
                if (!status.armed || status.epoch != epoch_ || status.ownRejected || status.peerRejected) {
                    Abort("Selection was rejected or disconnected."); return;
                }
                if (send) {
                    if (status.ownPending) port.SendSelection();
                    if (status.peerAccepted) port.SendSelectionAck();
                }
                complete &= status.ownAccepted && status.peerAccepted && peers_[p].selection.has_value();
            }
            selectionStarted_ = true;
            if (!complete) return;
            auto common = local_.capabilities;
            for (int p = 0; p < PeerCount(); ++p) common &= peers_[p].selection->capabilities;
            sharedCaps_ = CapabilitiesFromMask(common);
            for (int p = 0; p < PeerCount(); ++p) {
                netprobe::PeerScope select(p);
                if (PeerCount() > 1 && (!callbacks_.validateSelection(local_, false, sharedCaps_) ||
                    !callbacks_.validateSelection(*peers_[p].selection, true, sharedCaps_))) {
                    Abort("The group cannot use this selection."); return;
                }
                if (!Port(p).ArmInventory(epoch_)) { Abort("Inventory exchange unavailable."); return; }
            }
            phase_ = Phase::PreparingInventory;
        }
        if (phase_ == Phase::PreparingInventory) {
            for (int p = 0; p < PeerCount(); ++p) {
                netprobe::PeerScope select(p);
                const auto inventory = Port(p).Inventory();
                if (!inventory.armed || inventory.epoch != epoch_ || inventory.rejected || inventory.snapshotRejected) {
                    Abort("Inventory preparation exchange was rejected or disconnected."); return;
                }
                if (now >= nextSend_) Port(p).SendSelectionAck();
            }
            if (now >= nextSend_) nextSend_ = now + 1.0;
            const auto prepared = callbacks_.prepareOwnInventory ? callbacks_.prepareOwnInventory() : Prepare::Ready;
            if (prepared == Prepare::Pending) return;
            if (prepared != Prepare::Ready) { Abort("Local starting weapon could not be prepared."); return; }
            if (host_) {
                if (!carrying_ && !CreateSession(now)) return;
                coordinator_ = std::make_unique<online_stage::Coordinator>(epoch_, slots_, callbacks_.players);
                using namespace online_stage;
                for (int seat = 0; seat < callbacks_.players; ++seat) {
                    if (coordinator_->Peer({epoch_, 1, PeerKind::Ready, seat}, slots_[seat]) != Result::Applied) {
                        Abort("Invalid member in the arena roster."); return;
                    }
                }
                if (coordinator_->Control({epoch_, 1, ControlKind::RunCreated, -1, 0}, localSlot_) != Result::Applied) {
                    Abort("Stage readiness could not be established."); return;
                }
            } else {
                const auto grid = callbacks_.readOwnGrid();
                if (!grid || !wire_.BeginSnapshot(*grid)) { Abort("Guest inventory is unavailable."); return; }
            }
            phase_ = Phase::Inventory;
            nextSend_ = 0.0;
        }
        if (phase_ != Phase::Inventory) return;
        if (host_) { HostInventories(now); return; }
        const auto inventory = wire_.Inventory();
        if (!inventory.armed || inventory.epoch != epoch_ || inventory.rejected || inventory.snapshotRejected) {
            const char* refused = RefusalReason();
            Abort(refused ? refused : "Inventory was rejected or the session changed."); return;
        }
        if (const auto command = wire_.PendingCommand()) {
            // N4 "repair": the host's copy, or the closest this game takes (its readback then tells the host).
            const bool ok = TakeStartingBag(command->inventory, command->revision);
            if (!wire_.ResolveCommand(command->revision, ok)) {
                if (ok) Abort("Inventory response could not be recorded.");
                return;
            }
            wire_.SendCommandAck();
            if (!ok) return;  // stopped, and said why
            phase_ = Phase::GuestWaiting;
            return;
        }
        if (now >= nextSend_) {
            nextSend_ = now + 1.0;
            // A peer may not have received the last selection ACK even after
            // we entered the inventory phase. Keep responding until startup ends.
            wire_.SendSelectionAck();
            if (inventory.snapshotPending) wire_.SendSnapshot();
            if (inventory.acknowledged) wire_.SendCommandAck();
        }
    }

private:
    struct PeerBag {
        std::optional<online_inventory::Inventory> target;
        std::optional<online_run::GrantBatch> grants;
        bool sent = false, verified = false, done = false;
    };
    struct PeerStartup {
        std::optional<online_selection::Selection> selection;
        PeerBag inventory;
    };
    int PeerCount() const { return host_ ? callbacks_.players - 1 : 1; }
    // The game port uses PeerScope. In-memory tests route to the corresponding connected transport.
    Transport& Port(int p) {
        if constexpr (requires { wire_.PeerPort(p); }) return wire_.PeerPort(p);
        else return wire_;
    }
    bool MatchGuest(const netprobe::ArenaExchangeStatus& a, std::uint64_t epoch, int stage, std::uint32_t budget) const {
        return a.armed && a.localIsHost && a.localReady && a.peerReady && a.hasSnapshot && !a.snapshotStale &&
               a.localSlot == localSlot_ && a.snapshot.epoch == epoch && a.snapshot.stage == stage &&
               a.snapshot.phase == netprobe::ArenaPhase::Preparing && a.snapshot.target == budget && a.snapshot.remaining == budget;
    }

    bool AcceptGrid(Transport& port, int seat, PeerBag& bag, const online_inventory::Message& snapshot) {
        if (!bag.target) {
            if (snapshot.revision == 1) {
                if (carrying_ || callbacks_.continued) {
                    if (seat == 1) hostTarget_ = callbacks_.readOwnGrid();
                    if (online_inventory::ValidateInventoryShape(snapshot.inventory) &&
                        (seat != 1 || (hostTarget_ && online_inventory::ValidateInventoryShape(*hostTarget_))))
                        bag.target = snapshot.inventory;
                } else if (seat == 1) {
                    if (const auto local = callbacks_.readOwnGrid()) {
                        if (const auto targets = callbacks_.makeTargets(*session_, *local, snapshot.inventory, grants0_, bag.grants)) {
                            hostTarget_ = targets->host;
                            bag.target = targets->guest;
                        }
                    }
                } else if (callbacks_.makeGuestTarget) {
                    bag.target = callbacks_.makeGuestTarget(*session_, seat, snapshot.inventory, bag.grants);
                }
            }
            if (!bag.target || !port.ResolveSnapshot(snapshot.revision, true)) {
                port.ResolveSnapshot(snapshot.revision, false);
                port.SendSnapshotAck();
                Abort("Starting inventories cannot be represented safely."); return false;
            }
            return true;
        }
        const bool readback = bag.sent && snapshot.revision == 2;
        if (!port.ResolveSnapshot(snapshot.revision, readback)) {
            Abort("Guest inventory verification response failed."); return false;
        }
        port.SendSnapshotAck();
        if (!readback) { Abort("Guest starting inventory changed after it was applied."); return false; }
        if (auto setBack = online_start_repair::FromNotes(snapshot.inventory, snapshot.notes); !setBack.empty())
            repairs_.push_back({online_start_repair::Kind::PartnerSetBack, std::move(setBack)});
        Report(online_start_repair::Kind::PartnerKept, *bag.target, snapshot.inventory);
        bag.target = snapshot.inventory;
        bag.verified = true;
        return true;
    }

    void HostInventories(double now) {
        using online_stage::ControlKind;
        using online_stage::PeerKind;
        using online_stage::Result;
        // Each stream has its own two snapshots and receipt. No bag is written until every first snapshot is valid.
        bool planned = true;
        for (int p = 0; p < PeerCount(); ++p) {
            netprobe::PeerScope select(p);
            auto& port = Port(p);
            const auto inventory = port.Inventory();
            if (!inventory.armed || inventory.epoch != epoch_ || inventory.rejected || inventory.snapshotRejected) {
                Abort(inventory.rejected ? "The guest refused its starting inventory (the guest's log says why)."
                                         : "Inventory was rejected or the session changed."); return;
            }
            auto& bag = peers_[p].inventory;
            if (const auto snapshot = port.PendingSnapshot())
                if (!AcceptGrid(port, p + 1, bag, *snapshot)) return;
            planned &= bag.target.has_value();
        }
        if (planned && !expectedOwn_) {
            for (int seat = 0; seat < callbacks_.players; ++seat)
                if (coordinator_->Control({epoch_, coordinator_->NextControl(), ControlKind::LoadoutIssued, seat, 1}, localSlot_) != Result::Applied) {
                    Abort("Loadout barrier could not be established."); return;
                }
            if (!hostTarget_) { Abort("Host starting inventory missing."); return; }
            if (!TakeStartingBag(*hostTarget_, 1)) return;
            if (coordinator_->Peer({epoch_, 2, PeerKind::LoadoutResult, 0, 1, true}, localSlot_) != Result::Applied ||
                (grants0_ && !session_->AcknowledgeGrants(0, grants0_->revision))) {
                Abort("Host starting grants could not be acknowledged."); return;
            }
        }
        for (int p = 0; p < PeerCount(); ++p) {
            netprobe::PeerScope select(p);
            auto& port = Port(p);
            auto& bag = peers_[p].inventory;
            if (planned && !bag.sent) {
                if (!port.BeginCommand(*bag.target)) { Abort("Guest inventory command could not be sent."); return; }
                bag.sent = true;
            }
            const auto inventory = port.Inventory();
            if (!bag.done && bag.verified && inventory.acknowledged == 1) {
                const int seat = p + 1;
                if (coordinator_->Peer({epoch_, 2, PeerKind::LoadoutResult, seat, 1, true}, slots_[seat]) != Result::Applied ||
                    (bag.grants && !session_->AcknowledgeGrants(seat, bag.grants->revision))) {
                    Abort("Guest starting grants could not be acknowledged."); return;
                }
                bag.done = true;
            }
            if (now >= nextSend_) {
                port.SendSelectionAck();
                if (inventory.snapshotAcknowledged) port.SendSnapshotAck();
                if (bag.sent && !bag.done) port.SendCommand();
            }
        }
        if (now >= nextSend_) nextSend_ = now + 1.0;
        if (coordinator_->CanSpawn()) phase_ = Phase::HostPrepared;
    }

    bool CreateSession(double now) {
        const auto profile = callbacks_.makeSandboxProfile(local_, *PeerSelection(), sharedCaps_);
        if (!profile) { Abort("The two player profiles cannot be represented safely."); return false; }
        session_ = std::make_unique<online_run::HostSession>(content_, profile->profile, sharedCaps_);
        if (nativeRematch_ && !session_->SetArenaPool(callbacks_.arenaPool.empty() ? online_maps::ArenaPool(*content_) : callbacks_.arenaPool).ok()) {
            Abort("The online arena map pool could not be prepared."); return false;
        }
        // Each refusal says which step and the run's own reason (2026-12-07: one message for all of them hid that Piers with
        // Barry was refused as one costume slot).
        const auto refused = [this](const char* step, const rm::Status& status) {
            if (!status.ok()) Abort("Rogue run setup refused", step, status);
            return !status.ok();
        };
        session_->SetStopDropsWork(callbacks_.stopDropsWork);
        session_->SetInstalledEnemyMods(callbacks_.installedEnemyMods);
        session_->SetMapEdits(callbacks_.mapEdits);
        session_->SetNemesisTest(callbacks_.nemesisTest);
        session_->SetProjectBingo(callbacks_.bingoParts);
        session_->SetProjectBingoTest(callbacks_.bingoTest);
        rm::OnlineSeatContext hostSeat = profile->host, guestSeat = profile->guest;
        const auto install = [&](int seat, const online_selection::Selection& pick, rm::OnlineSeatContext& context) {
            if (callbacks_.players == 2) context.installed_named = callbacks_.pairPacks[seat];
            else if (!online_selection::ReadPacks(pick, callbacks_.packCatalog, context.installed_named)) {
                Abort("A player's pack selection does not match the catalog.");
                return false;
            }
            return true;
        };
        if (!install(0, local_, hostSeat) || !install(1, *PeerSelection(0), guestSeat)) return false;
        if (refused("the host's seat", session_->SetSeatContext(0, std::move(hostSeat))) ||
            refused("the guest's seat", session_->SetSeatContext(1, std::move(guestSeat))) ||
            refused("the enemy classes", session_->AllowOnlyClasses(callbacks_.enemyClasses)) ||
            refused("champion fights", session_->SetChampions(callbacks_.champions)) ||
            refused("the boss champion", session_->SetBossChampion(callbacks_.bossChampion)) ||
            refused("the online bosses", session_->SetBosses(callbacks_.bossStages)) ||
            refused("elites", session_->SetElites(callbacks_.elites)) ||
            refused("the wallets", session_->SetOwnWallets(callbacks_.ownWallets)) ||
            refused("START AT", session_->SetStartAt(callbacks_.continued ? 0 : callbacks_.startAt, loadedStage_, callbacks_.startAtNightmare)) ||
            refused("DAILY FOR TWO", session_->SetDaily(callbacks_.continued ? std::string() : callbacks_.daily))) {
            return false;
        }
        std::vector<online_run::Player> guests;
        for (int p = 0; p < PeerCount(); ++p) {
            const auto& guest = *PeerSelection(p);
            guests.push_back({guest.character, guest.skin});
            if (!p) continue;
            netprobe::PeerScope select(p);
            auto extra = callbacks_.makeSandboxProfile(local_, guest, sharedCaps_);
            if (!extra) { Abort("Guest profile unavailable."); return false; }
            if (!install(p + 1, guest, extra->guest)) return false;
            if (refused("a guest seat", session_->SetSeatContext(p + 1, std::move(extra->guest)))) return false;
        }
        if (callbacks_.continued) {
            if (!session_->Resume(callbacks_.resume, now, loadedStage_).ok()) { Abort("The saved run could not go on on this arena."); return false; }
            if (session_->Seats() != callbacks_.players) { Abort("The saved run needs its original group."); return false; }
            for (int seat = 0; seat < callbacks_.players; ++seat) {
                const auto saved = session_->SeatPlayer(seat);
                const auto& pick = seat ? *PeerSelection(seat - 1) : local_;
                if (callbacks_.players > 2 && pick.savedOwner != seat + 1) {
                    Abort("Each player must rejoin their saved seat."); return false;
                }
                if (!saved || saved->character != pick.character || saved->skin != pick.skin) {
                    Abort("The saved run's characters do not match these players."); return false;
                }
            }
        } else if (const auto started = session_->StartGroup({local_.character, local_.skin}, guests, epoch_,
                                                             loadedStage_, now, callbacks_.runLength);
                   !started.ok()) {
            Abort("Rogue run refused", local_.character + "/" + local_.skin + " with " + PeerCharacter() + "/" + PeerSkin(), started);
            return false;
        }
        if (session_->OpeningBudget() != budget_) {
            Abort("Advertised enemy budget differs", "the run's " + std::to_string(session_->OpeningBudget()) + ", advertised " +
                  std::to_string(budget_));
            return false;
        }
        // A resumed arena hands out no starting kit: both grids are the players' own saved ones.
        if (!callbacks_.continued) {
            grants0_ = session_->PendingGrantsForSeat(0);
            for (int p = 0; p < PeerCount(); ++p) peers_[p].inventory.grants = session_->PendingGrantsForSeat(p + 1);
        }
        return true;
    }
    // Why the start stopped, as far as this side knows: the other side's refusal or stop where the wire says so (2026-12-09,
    // FDBW: both sides read "timed out or the session changed" though the host had logged `guest rejected command revision 1`
    // and the guest had received the host's Aborted). Its log says the reason.
    const char* RefusalReason() {
        const auto inventory = wire_.Inventory();
        const bool ours = inventory.armed && inventory.epoch == epoch_;
        if (host_ && ours && inventory.rejected) return "The guest refused its starting inventory (the guest's log says why).";
        if (!host_ && ours && inventory.snapshotRejected) return "The host refused this machine's inventory (the host's log says why).";
        return nullptr;
    }
    const char* StopReason(const netprobe::ArenaExchangeStatus& arena) {
        if (const char* refused = RefusalReason()) return refused;
        if (!host_ && arena.armed && arena.hasSnapshot && arena.snapshot.epoch == epoch_ &&
            arena.snapshot.phase == netprobe::ArenaPhase::Aborted)
            return "The host stopped the arena (the host's log says why).";
        // A stop after the kit was accepted reaches the other side only as its readiness withdrawn (2026-12-09, lobby
        // 243748783644814: the guest's own grid check stopped it and the host said "timed out").
        if (arena.armed && arena.peerWithdrew)
            return host_ ? "The guest stopped the start (the guest's log says why)." : "The host stopped the start (the host's log says why).";
        return "Online startup timed out or the session changed.";
    }
    // The start's repair (the Online: The Next Level workshop, N4 "repair", 2026-12-10: "The host's copy of each bag wins: a
    // difference sets the guest's bag to the agreed one (or the agreed copy to what's really there), arena 1 starts, and a
    // small line says what changed"). On 9 Dec any difference stopped arena 1 two seconds in: 5 of the testers' 8 runs.
    // A start stops now only when the session is gone or when this game took no write at all, and says which side.
    static constexpr std::uint32_t kRepairRevision = 0x10000;  // the repair writes' own journal revisions, never on the wire
    const char* Unreadable() const {
        return host_ ? "The host's inventory could not be read; the session changed."
                     : "The guest's inventory could not be read; the session changed.";
    }
    void Report(online_start_repair::Kind kind, const online_inventory::Inventory& agreed, const online_inventory::Inventory& found) {
        if (auto changes = online_start_repair::Differences(agreed, found); !changes.empty()) repairs_.push_back({kind, std::move(changes)});
    }
    // The agreed copy of this machine's bag put on it: the host's own, or the command the host sent. A refused write is
    // tried once more with the bag settled to what this game can hold (callbacks_.settleOwn), and what the bag then holds is
    // the agreed copy, said as a repair. A carried or restored bag is never written here: what it holds is the agreed copy.
    bool TakeStartingBag(const online_inventory::Inventory& target, std::uint32_t revision) {
        using online_start_repair::Kind;
        if (carrying_ || callbacks_.continued) {
            if (revision != 1) { Abort("Guest inventory refused or partially applied."); return false; }
            const auto actual = callbacks_.readOwnGrid();
            if (!actual) { Abort(Unreadable()); return false; }
            Report(Kind::Kept, target, *actual);
            expectedOwn_ = *actual;
            return true;
        }
        const auto before = callbacks_.readOwnGrid();
        const auto applied = callbacks_.applyOwn(target, epoch_, revision);
        if (applied == Apply::Applied || applied == Apply::AlreadyApplied) {
            expectedOwn_ = target;
            return true;
        }
        auto held = callbacks_.readOwnGrid();
        if (held && callbacks_.settleOwn) {
            if (const auto settled = callbacks_.settleOwn(*held, target); settled && *settled != *held) {
                callbacks_.applyOwn(*settled, epoch_, kRepairRevision + ++repairWrites_);
                held = callbacks_.readOwnGrid();
            }
        }
        if (!held) { Abort(Unreadable()); return false; }
        if (before && *held == *before && *held != target) {
            Abort(host_ ? "The host's game refused every write of its starting inventory (the host's log says why)."
                        : "The guest's game refused every write of its starting inventory (the guest's log says why).");
            return false;
        }
        Report(Kind::Kept, target, *held);
        expectedOwn_ = *held;
        return true;
    }
    // This machine's bag against the agreed copy, each Preparing tick once it holds one and before Active (2026-12-09,
    // lobby 243748783644814: Krauser's bow took its 35 arrows during this check and the start stopped). A difference is set
    // back to the agreed copy once a start, and what still differs becomes the agreed copy; both are said, and a guest's
    // set-back also goes to the host in its readback's notes while that is not sent yet. Only an unreadable bag stops.
    bool KeepOwnBag() {
        using online_start_repair::Kind;
        auto current = callbacks_.readOwnGrid();
        if (current && *current == *expectedOwn_) return true;
        const auto found = current;
        if (current && !carrying_ && !callbacks_.continued && !setBackTried_) {
            setBackTried_ = true;
            callbacks_.applyOwn(*expectedOwn_, epoch_, kRepairRevision + ++repairWrites_);
            current = callbacks_.readOwnGrid();
        }
        if (!current) { Abort(Unreadable()); return false; }
        std::vector<online_start_repair::Change> setBack;
        for (std::size_t i = 0; i < online_inventory::kCells; ++i) {
            if ((*found)[i] != (*expectedOwn_)[i] && (*current)[i] == (*expectedOwn_)[i])
                setBack.push_back({static_cast<std::uint8_t>(i), (*expectedOwn_)[i], (*found)[i], true});
        }
        if (!setBack.empty()) {
            if (!host_ && !postApplySnapshotStarted_) setBackNotes_ = online_start_repair::NotesFor(setBack, setBackNotes_);
            repairs_.push_back({Kind::SetBack, std::move(setBack)});
        }
        if (*current != *expectedOwn_) {
            Report(Kind::Kept, *expectedOwn_, *current);
            expectedOwn_ = *current;
            if (host_) hostTarget_ = *current;
        }
        return true;
    }
    static std::uint16_t CapabilityMask(const rm::Capabilities& caps) {
        std::uint16_t mask = 0;
        for (std::size_t i = 0; i < rm::cap::kAll.size(); ++i)
            if (caps.Has(rm::cap::kAll[i])) mask |= static_cast<std::uint16_t>(1u << i);
        return mask;
    }
    static rm::Capabilities CapabilitiesFromMask(std::uint16_t mask) {
        rm::Capabilities result;
        for (std::size_t i = 0; i < rm::cap::kAll.size(); ++i)
            if (mask & static_cast<std::uint16_t>(1u << i)) result.Add(rm::cap::kAll[i]);
        return result;
    }
    void Abort(const char* reason) { phase_ = Phase::Aborted; error_ = reason; }
    // A refusal with what it was about and the run's own reason: "<reason> (<what>): <status message>."
    void Abort(const char* reason, const std::string& what, const rm::Status& status = rm::Status::Success()) {
        phase_ = Phase::Aborted;
        error_ = std::string(reason) + " (" + what + ")" + (status.message.empty() ? std::string() : ": " + status.message) + ".";
    }
    Transport& wire_;
    Callbacks callbacks_;
    Phase phase_ = Phase::Idle;
    std::string error_;
    std::shared_ptr<const rm::Content> content_;
    rm::Capabilities caps_;
    rm::Capabilities sharedCaps_;
    online_selection::Selection local_;
    std::array<PeerStartup, 3> peers_{};
    std::array<std::uint8_t, 4> slots_{};
    std::optional<online_inventory::Inventory> hostTarget_;
    std::optional<online_inventory::Inventory> expectedOwn_;
    std::optional<online_run::GrantBatch> grants0_;
    std::unique_ptr<online_run::HostSession> session_;
    std::unique_ptr<online_stage::Coordinator> coordinator_;
    std::uint64_t epoch_ = 0;
    std::uint32_t budget_ = 0;
    std::uint8_t localSlot_ = 0xff, peerSlot_ = 0xff;
    double startedAt_ = 0.0, nextSend_ = 0.0;
    int loadedStage_ = -1;
    bool host_ = false, carrying_ = false, selectionStarted_ = false, nativeRematch_ = false;
    bool postApplySnapshotStarted_ = false;
    // N4 "repair": what was repaired and not yet taken, what this guest set back before its readback, whether this start's
    // set-back write was made, and the repair writes so far (each its own journal revision).
    std::vector<online_start_repair::Repair> repairs_;
    online_inventory::CellNotes setBackNotes_{};
    bool setBackTried_ = false;
    std::uint32_t repairWrites_ = 0;
};
} // namespace rmre5::online_startup
