#pragma once

// Game-thread orchestration for a single cleared online arena. Networking only
// queues validated messages; callbacks here perform owner-local game operations.
// The caller keeps the startup HostSession/Coordinator and this object alive,
// continues arena heartbeats, and services HostCoordinator outside its game lock.
#include <cmath>
#include <functional>
#include <memory>

#include "net_probe.h"
#include "online_stage_results_bridge.h"
#include "online_wire_limit.h"

namespace rmre5::online_stage {

struct DeliveryCallbacks {
    std::function<bool(const online_reward::Offer&)> supports;
    // Begin must issue one uniquely revisioned operation, including EVERY
    // reward effect. Guest delivery requires an owner-applied command and ACK.
    std::function<bool(int, const online_reward::Offer&, const rm::RunSnapshot&, const std::optional<online_run::GrantBatch>&,
                       std::uint32_t&)> begin;
    std::function<Delivery(int, std::uint32_t)> poll;
    std::function<std::vector<int>(int, std::uint32_t)> overflow;
    std::function<bool(int, std::uint32_t)> unapplied;  // a Failed delivery that wrote nothing (M11b A2)
};

class NetProbeResultsTransport final : public ResultsTransport {
public:
    explicit NetProbeResultsTransport(DeliveryCallbacks callbacks) : callbacks_(std::move(callbacks)) {}
    bool Live(std::uint64_t epoch, std::uint8_t host, std::uint8_t guest) override {
        const auto a = netprobe::GetArenaExchangeStatus();
        return a.armed && a.localIsHost && a.localSlot == host && a.peerSlot == guest &&
            a.localReady && a.peerReady && a.hasSnapshot && !a.snapshotStale &&
            a.snapshot.epoch == epoch && a.snapshot.phase == netprobe::ArenaPhase::Cleared &&
            netprobe::GetHandshakeStatus().compatibility == netprobe::Compatibility::Compatible;
    }
    bool Arm(std::uint64_t epoch) override { return netprobe::ArmRewardExchange(epoch); }
    bool Supports(const online_reward::Offer& offer) override { return callbacks_.supports && callbacks_.supports(offer); }
    bool AckResults(std::uint64_t intent) override {
        auto& ready = readyIntent_[netprobe::CurrentPeer()];
        if (ready && ready != intent) return false;
        if (!ready) {
            if (!netprobe::ResolveResultsReady(intent)) return false;
            ready = intent;
        }
        netprobe::SendResultsReadyAcknowledgement(); // retry is independent of the commit
        return true;
    }
    bool Offer(std::uint64_t id, const std::array<online_reward::Offer, online_reward::kMaxChoices>& offers,
               std::uint8_t count, std::uint32_t tokens) override { return netprobe::BeginRewardOffer(id, offers, count, tokens); }
    bool BeginDelivery(int seat, const online_reward::Offer& offer, const rm::RunSnapshot& selected,
                       const std::optional<online_run::GrantBatch>& items, std::uint32_t& revision) override {
        return callbacks_.begin && callbacks_.begin(seat, offer, selected, items, revision);
    }
    Delivery PollDelivery(int seat, std::uint32_t revision) override {
        return callbacks_.poll ? callbacks_.poll(seat, revision) : Delivery::Failed;
    }
    std::vector<int> Overflow(int seat, std::uint32_t revision) const override {
        return callbacks_.overflow ? callbacks_.overflow(seat, revision) : std::vector<int>{};
    }
    bool Unapplied(int seat, std::uint32_t revision) const override {
        return callbacks_.unapplied && callbacks_.unapplied(seat, revision);
    }
    bool AckChoice(std::uint64_t offer, std::uint64_t intent) override {
        if (!netprobe::ResolveRewardChoice(offer, intent, true)) return false;
        netprobe::SendRewardResponse();
        return true;
    }
private:
    DeliveryCallbacks callbacks_;
    std::array<std::uint64_t, online_roster::kMaxPeers> readyIntent_{};
};

class ResultsRuntime {
public:
    ResultsRuntime(online_stage_ui::HostCoordinator& ui, DeliveryCallbacks callbacks)
        : ui_(ui), net_(std::move(callbacks)) {}

    bool BeginHost(std::uint64_t epoch, std::uint8_t host, std::uint8_t guest,
                   online_run::HostSession& session, Coordinator& gate, double now) {
        if (begun_ || !std::isfinite(now)) return false;
        epoch_ = epoch; local_ = host; peer_ = guest; host_ = true; gate_ = &gate;
        bridge_ = std::make_unique<ResultsBridge>(epoch, host, guest, epoch, session, gate, ui_, net_);
        if (!bridge_->Begin(now, "Continue to choose your reward.") ||
            !ui_.ViewModel().EnableIntermission(epoch_, local_)) return false;
        begun_ = true;
        return true;
    }
    bool BeginGuest(std::uint64_t epoch, std::uint8_t local, std::uint8_t host) {
        if (begun_ || !epoch || local >= 16 || host >= 16 || local == host) return false;
        epoch_ = epoch; local_ = local; peer_ = host; host_ = false;
        if (!LiveGuest() || !netprobe::ArmRewardExchange(epoch) || !netprobe::ArmIntermissionExchange(epoch) ||
            !ui_.ViewModel().BeginResults(epoch, local, epoch, "Continue to choose your reward.") ||
            !ui_.ViewModel().EnableIntermission(epoch_, local_) || !ui_.RequestOpen()) return false;
        begun_ = true;
        return true;
    }
    bool failed() const { return failed_; }
    const std::string& failure() const { return failure_; }
    bool completed() const { return begun_ && !failed_ && (host_ ? gate_->phase() == Phase::Complete : choiceConfirmed_); }
    bool ShopReady(int seat) const { return begun_ && !failed_ && (host_ ? bridge_->Delivered(seat) : seat == 1 && choiceConfirmed_); }
    // This PC's player has taken a reward: its bag changes from here on (the save of a won arena is the bag before it).
    bool OwnRewardTaken() const { return begun_ && (host_ ? bridge_->Chosen(0) : choiceStarted_ || choiceConfirmed_); }
    // Log the card itself on both PCs. A full bag may send it to storage or pay its value instead.
    std::string PairSelection(int seat) const {
        if (!ShopReady(seat)) return {};
        if (host_) return bridge_->Selection(seat);
        const auto offered = netprobe::PendingRewardOffer();
        if (!offered || offered->offerId != offerId_ || choice_ >= offered->count || choice_ >= offered->offers.size()) return {};
        return offered->offers[choice_].title;
    }
    std::string RewardReceipt(int seat) const {
        if (!begun_ || !host_ || !bridge_ || !bridge_->Chosen(seat)) return {};
        return (bridge_->Delivered(seat) ? (PaidAsNaira(seat) ? "OVERFLOW TO NAIRA  " : "RECEIVED  ") : "PENDING  ") +
               bridge_->Selection(seat);
    }
    bool PaidAsNaira(int seat) const { return begun_ && host_ && bridge_ && bridge_->PaidAsNaira(seat); }
    bool leaveRequested() const { return leave_; }
    bool againRequested() const { return again_; }
    bool finished() const { return finished_; }
    void Stop(const char* reason) {
        if (!begun_ || failed_ || leave_) return;
        Fail(reason && *reason ? reason : "ONLINE STAGE FAILED");
    }

    // Call once per game update; never from a receive hook. Repeated sends are
    // deliberately independent of state commits, so packet loss cannot grant twice.
    void Tick(double now) {
        if (!begun_) return;
        if (leave_) {
            // Closing this overlay does not mean the peer received the final
            // response. Keep retransmitting until the caller tears down match.
            if (host_ && !failed_ && std::isfinite(now) && (finished_ ? finishedSaid_.Due(now) : now >= nextSend_) &&
                net_.Live(epoch_, local_, peer_)) {
                nextSend_ = now + 3.0;
                if (finished_) finishedSaid_.Said(now, SendFinished());
                else for (int seat = 1; seat < gate_->Seats(); ++seat) {
                    netprobe::PeerScope select(seat - 1);
                    netprobe::SendRewardResponse();
                }
            }
            return;
        }
        const auto action = ui_.ViewModel().PendingAction();
        if (action && action->kind == online_stage_ui::ActionKind::Leave) {
            again_ = ui_.ViewModel().AgainChosen();  // closing resets the view before the next vote poll
            leave_ = true;
            ui_.RequestClose();
            return;
        }
        if (failed_) return;
        if (!host_ && netprobe::GetRewardExchangeStatus().rejected) {
            Fail("THE HOST COULD NOT DELIVER THE REWARDS"); return;
        }
        if (!std::isfinite(now) || (host_ ? !net_.Live(epoch_, local_, peer_) : !LiveGuest())) { Fail(); return; }
        if (host_) TickHost(now, action); else TickGuest(now, action);
    }

private:
    bool LiveGuest() const {
        const auto a = netprobe::GetArenaExchangeStatus();
        return a.armed && !a.localIsHost && a.localSlot == local_ && a.peerSlot == peer_ &&
            a.localReady && a.peerReady && a.hasSnapshot && !a.snapshotStale && a.snapshot.epoch == epoch_ &&
            a.snapshot.phase == netprobe::ArenaPhase::Cleared &&
            netprobe::GetHandshakeStatus().compatibility == netprobe::Compatibility::Compatible;
    }
    void Fail(std::string reason = {}) {
        failed_ = true;
        if (reason.empty() && bridge_ && bridge_->failed()) reason = bridge_->failure();
        failure_ = reason.empty() ? "THE ONLINE RESULTS EXCHANGE STOPPED" : std::move(reason);
        if (host_ && gate_) for (int seat = 1; seat < gate_->Seats(); ++seat) {
            netprobe::PeerScope select(seat - 1);
            if (const auto choice = netprobe::PendingRewardChoice()) {
                if (netprobe::ResolveRewardChoice(choice->offerId, choice->intentId, false)) netprobe::SendRewardResponse();
            }
        }
        if (gate_) gate_->Disconnect(epoch_, local_);
        if (ui_.ViewModel().CurrentPhase() != online_stage_ui::Phase::Failed) ui_.ViewModel().Failure(failure_);
        ui_.RequestRefresh();
    }
    void TickHost(double now, const std::optional<online_stage_ui::Action>& action) {
        if (gate_->phase() == Phase::Results) {
            if (action && action->kind == online_stage_ui::ActionKind::ResultsReady && !bridge_->Ready(0)) { Fail(); return; }
            for (int seat = 1; seat < gate_->Seats(); ++seat) {
                netprobe::PeerScope select(seat - 1);
                if (const auto ready = netprobe::PendingResultsReady(); ready && !bridge_->Ready(seat, ready->intentId)) { Fail(); return; }
            }
        }
        if (gate_->phase() == Phase::Results || gate_->phase() == Phase::Rewards || gate_->phase() == Phase::RewardDelivery) {
            if (bridge_->runFinished()) {
                if (!finished_) {
                    finishedView_.epoch = epoch_;
                    finishedView_.revision = 1;
                    finishedView_.phase = online_intermission::Phase::Finished;
                    finishedView_.players = static_cast<std::uint8_t>(gate_->Seats());
                    finishedView_.status = "Everyone cleared the final Rogue arena.";
                    for (int seat = 1; seat < gate_->Seats(); ++seat) {
                        auto& view = finishedGuests_[seat - 1];
                        view = finishedView_;
                        if (gate_->Seats() > 2) view.recipient = static_cast<std::uint8_t>(seat);
                        view.runEnd = bridge_->RunEndOf(now, seat);
                        online_intermission::wire::FitScreens(view);
                        netprobe::PeerScope select(seat - 1);
                        if (!netprobe::ArmIntermissionExchange(epoch_)) { Fail(); return; }
                    }
                    finishedView_.runEnd = finishedGuests_[0].runEnd;
                    if (!ShowFinished(finishedView_)) { Fail(); return; }
                    finishedSaid_.Changed();
                }
                if (finishedSaid_.Due(now)) finishedSaid_.Said(now, SendFinished());
                return;
            }
            if (!bridge_->PublishOffers(now)) { Fail(); return; }
            if (action && action->kind == online_stage_ui::ActionKind::ChooseReward &&
                !bridge_->Choose(0, action->choice, 0, now)) { Fail(); return; }
            for (int seat = 1; seat < gate_->Seats(); ++seat) {
                netprobe::PeerScope select(seat - 1);
                if (const auto choice = netprobe::PendingRewardChoice(); choice &&
                    !bridge_->Choose(seat, choice->choice, choice->intentId, now)) { Fail(); return; }
            }
        }
        if (!finished_ && gate_->phase() != Phase::Complete && !bridge_->ServiceDelivery()) { Fail(); return; }
        if (now >= nextSend_) {
            bool settled = true;
            for (int seat = 1; seat < gate_->Seats(); ++seat) {
                netprobe::PeerScope select(seat - 1);
                const auto said = netprobe::GetRewardExchangeStatus();
                const bool acknowledged = netprobe::SendResultsReadyAcknowledgement();
                netprobe::SendRewardOffer();
                const bool answered = netprobe::SendRewardResponse();
                settled &= said.accepted && !said.hasOffer && acknowledged && answered;
            }
            nextSend_ = now + (settled ? 3.0 : 1.0);
        }
    }
    void TickGuest(double now, const std::optional<online_stage_ui::Action>& action) {
        const auto status = netprobe::GetRewardExchangeStatus();
        if (!status.armed || status.localIsHost || status.epoch != epoch_ || status.rejected) { Fail(); return; }
        if (action && action->kind == online_stage_ui::ActionKind::ResultsReady && !readyStarted_) {
            if (!netprobe::BeginResultsReady(epoch_)) { Fail(); return; }
            readyStarted_ = true;
        }
        if (status.resultsConfirmed && !readyConfirmed_) {
            if (!ui_.ViewModel().ConfirmResultsReady(epoch_, local_, epoch_)) { Fail(); return; }
            readyConfirmed_ = true;
            ui_.RequestRefresh();
        }
        if (readyConfirmed_ && !offerReceived_) {
            if (const auto view = netprobe::LatestIntermissionView();
                view && view->phase == online_intermission::Phase::Finished && view->epoch == epoch_) {
                if (!finished_ && !ShowFinished(*view)) Fail();
                return;
            }
        }
        if (readyStarted_ && !choiceConfirmed_) {
            if (const auto offer = netprobe::PendingRewardOffer(); offer && offer->offerId != offerId_) {
                if (!ui_.ViewModel().SetOffers(epoch_, local_, offer->offerId, offer->offers, offer->count, offer->rerollTokens)) { Fail(); return; }
                offerReceived_ = true; offerId_ = offer->offerId;
                choiceStarted_ = false;
                ui_.RequestRefresh();
            }
        }
        if (action && action->kind == online_stage_ui::ActionKind::ChooseReward && action->offerId == offerId_ && !choiceStarted_) {
            if (!netprobe::ChooseReward(action->choice, offerId_)) { Fail(); return; }
            choice_ = action->choice; choiceStarted_ = true;
        }
        if (status.accepted && !choiceConfirmed_) {
            if (!choiceStarted_ || !ui_.ViewModel().ResolveReward(epoch_, local_, offerId_, choice_, true) ||
                !ui_.ViewModel().AllowFinish(epoch_, local_)) { Fail(); return; }
            choiceConfirmed_ = true;
            ui_.RequestRefresh();
        }
        if (now >= nextSend_) {
            nextSend_ = now + 1.0;
            if (status.resultsPending) netprobe::SendResultsReady();
            if (status.choicePending) netprobe::SendRewardChoice();
        }
    }
    bool ShowFinished(const online_intermission::View& view) {
        if (!ui_.ViewModel().ShowIntermission(epoch_, local_, view)) return false;
        finished_ = true;
        ui_.RequestRefresh();
        return true;
    }
    bool SendFinished() {
        bool sent = true;
        for (int seat = 1; seat < gate_->Seats(); ++seat) {
            netprobe::PeerScope select(seat - 1);
            netprobe::SendResultsReadyAcknowledgement();
            sent &= netprobe::SendIntermissionView(finishedGuests_[seat - 1]);
        }
        return sent;
    }
    online_intermission::View finishedView_;
    std::array<online_intermission::View, online_roster::kMaxPeers> finishedGuests_{};
    bool finished_ = false;
    online_stage_ui::HostCoordinator& ui_;
    NetProbeResultsTransport net_;
    std::unique_ptr<ResultsBridge> bridge_;
    Coordinator* gate_ = nullptr;
    std::uint64_t epoch_ = 0, offerId_ = 0;
    std::uint8_t local_ = 0xff, peer_ = 0xff, choice_ = 0xff;
    double nextSend_ = 0.0;
    online_wire::Repeat finishedSaid_;
    bool begun_ = false, host_ = false, failed_ = false, leave_ = false, again_ = false;
    std::string failure_;
    bool readyStarted_ = false, readyConfirmed_ = false;
    bool offerReceived_ = false, choiceStarted_ = false, choiceConfirmed_ = false;
};
} // namespace rmre5::online_stage
