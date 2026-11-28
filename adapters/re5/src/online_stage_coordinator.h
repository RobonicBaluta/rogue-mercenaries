#pragma once

// Pure protocol gate for one online stage. It performs no network, inventory,
// run-controller, profile or engine operations. The caller must verify the
// actual session slot, complete an operation before recording its success and
// durably deduplicate game-side effects. Epochs/challenges bind cooperative
// sessions but are not cryptographic authentication.
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace rmre5::online_stage {

enum class Phase { Peers, Loadouts, Arena, Results, Rewards, RewardDelivery, Complete, Aborted };
enum class Result { Applied, Duplicate, Rejected };
enum class ControlKind { RunCreated, LoadoutIssued, ArenaCleared, RewardGrantIssued };
enum class PeerKind { Ready, LoadoutResult, ResultsReady, RewardChosen, RewardGrantResult };

struct ControlEvent {
    std::uint64_t epoch = 0;
    std::uint64_t sequence = 0;
    ControlKind kind = ControlKind::RunCreated;
    int seat = -1;              // -1 for global events, otherwise 0 or 1
    std::uint64_t revision = 0; // nonzero inventory command revision when issued
    bool operator==(const ControlEvent&) const = default;
};
struct PeerEvent {
    std::uint64_t epoch = 0;
    std::uint64_t sequence = 0;
    PeerKind kind = PeerKind::Ready;
    int seat = -1;
    std::uint64_t value = 0;    // ACK revision or reward index; zero for other events
    bool accepted = true;       // false for explicit loadout/grant refusal
    bool operator==(const PeerEvent&) const = default;
};

class Coordinator {
public:
    Coordinator(std::uint64_t epoch, std::uint8_t hostSlot, std::uint8_t guestSlot)
        : epoch_(epoch), slots_{hostSlot, guestSlot} {
        if (!epoch || hostSlot >= 16 || guestSlot >= 16 || hostSlot == guestSlot) phase_ = Phase::Aborted;
    }
    Phase phase() const { return phase_; }
    bool CanCreateRun() const { return phase_ == Phase::Peers && peers_[0].ready && peers_[1].ready; }
    bool CanSpawn() const { return phase_ == Phase::Arena; }
    bool ResultsReady(int seat) const { return ValidSeat(seat) && peers_[static_cast<std::size_t>(seat)].resultsReady; }
    bool RewardChosen(int seat) const { return ValidSeat(seat) && peers_[static_cast<std::size_t>(seat)].rewardChosen; }
    bool GrantPending(int seat) const {
        return ValidSeat(seat) && peers_[static_cast<std::size_t>(seat)].grantRevision != 0 &&
               !peers_[static_cast<std::size_t>(seat)].grantAcknowledged;
    }

    Result Control(const ControlEvent& event, std::uint8_t observedSender) {
        if (event.epoch != epoch_ || observedSender != slots_[0] || !event.sequence)
            return Result::Rejected;
        if (event.sequence == lastControlSequence_)
            return haveControl_ && event == lastControl_ ? Result::Duplicate : Result::Rejected;
        if (phase_ == Phase::Aborted) return Result::Rejected;
        if (lastControlSequence_ == std::numeric_limits<std::uint64_t>::max() ||
            event.sequence != lastControlSequence_ + 1) return Result::Rejected;
        switch (event.kind) {
            case ControlKind::RunCreated:
                if (!CanCreateRun() || event.seat != -1 || event.revision != 0) return Result::Rejected;
                phase_ = Phase::Loadouts;
                break;
            case ControlKind::LoadoutIssued:
                if (phase_ != Phase::Loadouts || !ValidSeat(event.seat) || !event.revision ||
                    event.revision > std::numeric_limits<std::uint32_t>::max() ||
                    peers_[static_cast<std::size_t>(event.seat)].loadoutRevision) return Result::Rejected;
                peers_[static_cast<std::size_t>(event.seat)].loadoutRevision = event.revision;
                break;
            case ControlKind::ArenaCleared:
                if (phase_ != Phase::Arena || event.seat != -1 || event.revision != 0) return Result::Rejected;
                phase_ = Phase::Results;
                break;
            case ControlKind::RewardGrantIssued:
                if (!InResults() || !ValidSeat(event.seat) || !RewardChosen(event.seat) || !event.revision ||
                    event.revision > std::numeric_limits<std::uint32_t>::max() ||
                    peers_[static_cast<std::size_t>(event.seat)].grantRevision) return Result::Rejected;
                peers_[static_cast<std::size_t>(event.seat)].grantRevision = event.revision;
                break;
            default: return Result::Rejected;
        }
        lastControl_ = event;
        lastControlSequence_ = event.sequence;
        haveControl_ = true;
        return Result::Applied;
    }

    Result Peer(const PeerEvent& event, std::uint8_t observedSender) {
        if (event.epoch != epoch_ || !ValidSeat(event.seat) || !event.sequence ||
            observedSender != slots_[static_cast<std::size_t>(event.seat)]) return Result::Rejected;
        auto& state = peers_[static_cast<std::size_t>(event.seat)];
        if (event.sequence == state.lastSequence)
            return state.haveEvent && event == state.lastEvent ? Result::Duplicate : Result::Rejected;
        if (phase_ == Phase::Aborted) return Result::Rejected;
        if (state.lastSequence == std::numeric_limits<std::uint64_t>::max() ||
            event.sequence != state.lastSequence + 1) return Result::Rejected;
        switch (event.kind) {
            case PeerKind::Ready:
                if (phase_ != Phase::Peers || state.ready || !event.accepted || event.value != 0) return Result::Rejected;
                state.ready = true;
                break;
            case PeerKind::LoadoutResult:
                if (phase_ != Phase::Loadouts || !state.loadoutRevision || state.loadoutAcknowledged ||
                    event.value != state.loadoutRevision) return Result::Rejected;
                if (!event.accepted) phase_ = Phase::Aborted;
                else {
                    state.loadoutAcknowledged = true;
                    if (peers_[0].loadoutAcknowledged && peers_[1].loadoutAcknowledged) phase_ = Phase::Arena;
                }
                break;
            case PeerKind::ResultsReady:
                if (phase_ != Phase::Results || state.resultsReady || !event.accepted || event.value != 0) return Result::Rejected;
                state.resultsReady = true;
                if (peers_[0].resultsReady && peers_[1].resultsReady) phase_ = Phase::Rewards;
                break;
            case PeerKind::RewardChosen:
                if (!InResults() || !state.resultsReady || state.rewardChosen || !event.accepted ||
                    event.value > std::numeric_limits<std::uint32_t>::max()) return Result::Rejected;
                // Caller verifies the choice and commits it in HostSession before
                // reporting it here. This object cannot roll back a core reward.
                state.rewardChosen = true;
                if (peers_[0].rewardChosen && peers_[1].rewardChosen) phase_ = Phase::RewardDelivery;
                break;
            case PeerKind::RewardGrantResult:
                if (!InResults() || !state.grantRevision || state.grantAcknowledged ||
                    event.value != state.grantRevision) return Result::Rejected;
                if (!event.accepted) phase_ = Phase::Aborted;
                else {
                    state.grantAcknowledged = true;
                    if (peers_[0].grantAcknowledged && peers_[1].grantAcknowledged) phase_ = Phase::Complete;
                }
                break;
            default: return Result::Rejected;
        }
        state.lastSequence = event.sequence;
        state.lastEvent = event;
        state.haveEvent = true;
        return Result::Applied;
    }

    // A confirmed disconnect must terminate immediately even if a prior packet
    // is missing. The caller establishes that this belongs to the live epoch.
    bool Disconnect(std::uint64_t epoch, std::uint8_t observedSlot) {
        if (epoch != epoch_ || (observedSlot != slots_[0] && observedSlot != slots_[1]) ||
            phase_ == Phase::Complete || phase_ == Phase::Aborted) return false;
        phase_ = Phase::Aborted;
        return true;
    }

private:
    bool InResults() const { return phase_ == Phase::Results || phase_ == Phase::Rewards || phase_ == Phase::RewardDelivery; }
    static bool ValidSeat(int seat) { return seat == 0 || seat == 1; }
    struct PeerState {
        bool ready = false;
        bool resultsReady = false;
        bool rewardChosen = false;
        bool loadoutAcknowledged = false;
        bool grantAcknowledged = false;
        std::uint64_t loadoutRevision = 0;
        std::uint64_t grantRevision = 0;
        std::uint64_t lastSequence = 0;
        PeerEvent lastEvent{};
        bool haveEvent = false;
    };
    std::uint64_t epoch_ = 0;
    std::array<std::uint8_t, 2> slots_{};
    Phase phase_ = Phase::Peers;
    std::array<PeerState, 2> peers_{};
    std::uint64_t lastControlSequence_ = 0;
    ControlEvent lastControl_{};
    bool haveControl_ = false;
};

}  // namespace rmre5::online_stage
