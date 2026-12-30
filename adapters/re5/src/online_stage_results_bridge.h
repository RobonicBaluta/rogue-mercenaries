#pragma once

// All methods run on the game thread, under the
// same serialization as HostSession and Coordinator. Network callbacks only
// enqueue messages. The concrete transport must bind every call to the live
// peer/challenges/epoch and retry its own packets. It must deliver rewards on
// the owning machine; receiving an ACK is not itself proof of delivery.
#include "net_probe.h"
#include "online_run_session.h"
#include "online_stage_coordinator.h"
#include "online_stage_ui_host.h"

namespace rmre5::online_stage {

enum class Delivery { Pending, Confirmed, Failed };
struct ResultsTransport {
    virtual ~ResultsTransport() = default;
    virtual bool Live(std::uint64_t epoch, std::uint8_t host, std::uint8_t guest) = 0;
    virtual bool Arm(std::uint64_t epoch) = 0; // only after the Cleared snapshot is published
    virtual bool Supports(const online_reward::Offer& offer) = 0;
    virtual bool AckResults(std::uint64_t intent) = 0;
    virtual bool Offer(std::uint64_t offerId,
                       const std::array<online_reward::Offer, online_reward::kMaxChoices>& offers,
                       std::uint8_t count, std::uint32_t tokens) = 0;
    // Must include all selected reward effects, not just ItemGrant. For guests
    // this must use a validated owner-only command and its confirmed ACK.
    // Revision is the actual nonzero delivery command revision for this seat.
    virtual bool BeginDelivery(int seat, const online_reward::Offer& offer, const rm::RunSnapshot& selected,
                               const std::optional<online_run::GrantBatch>& items,
                               std::uint32_t& revision) = 0;
    virtual Delivery PollDelivery(int seat, std::uint32_t revision) = 0;
    virtual std::vector<int> Overflow(int, std::uint32_t) const { return {}; }
    // After PollDelivery's Failed: true when nothing reached the owner's inventory (M11b A2).
    virtual bool Unapplied(int, std::uint32_t) const { return false; }
    virtual bool AckChoice(std::uint64_t offer, std::uint64_t intent) = 0;
};

class ResultsBridge {
public:
    ResultsBridge(std::uint64_t epoch, std::uint8_t host, std::uint8_t guest,
                  std::uint64_t offerId, online_run::HostSession& run, Coordinator& gate,
                  online_stage_ui::HostCoordinator& ui, ResultsTransport& transport)
        : epoch_(epoch), slots_{host, guest, gate.Member(2), gate.Member(3)}, run_(run), gate_(gate), ui_(ui), net_(transport) {
        offerId_.fill(offerId);
    }

    // The native arena must already have cleared and published its Cleared
    // snapshot; failure after FinishArena is terminal, never a rollback.
    bool Begin(double now, const std::string& summary) {
        if (begun_ || !epoch_ || !offerId_[0] || gate_.phase() != Phase::Arena || gate_.Seats() != run_.Seats() ||
            slots_[0] != gate_.Member(0) || slots_[1] != gate_.Member(1) || !Live()) return false;
        if (!run_.FinishArena(now).ok()) return false;
        begun_ = true;
        if (gate_.Control({epoch_, gate_.NextControl(), ControlKind::ArenaCleared, -1, 0}, slots_[0]) != Result::Applied ||
            !Arm() || !ui_.ViewModel().BeginResults(epoch_, slots_[0], epoch_, summary) ||
            !ui_.RequestOpen()) return Fail();
        return true;
    }

    // Call only with the host UI's currently pending action, or with the
    // already session-validated guest results message and its nonzero intent.
    bool Ready(int seat, std::uint64_t intent = 0) {
        if (!Usable() || !Seat(seat) || (seat != 0 && !intent)) return false;
        netprobe::PeerScope select(seat ? seat - 1 : 0);
        if (ready_[seat]) return seat == 0 || (intent == readyIntent_[seat] && net_.AckResults(intent));
        if (seat == 0) {
            const auto a = ui_.ViewModel().PendingAction();
            if (!a || a->kind != online_stage_ui::ActionKind::ResultsReady || a->epoch != epoch_ ||
                a->ownerSlot != slots_[0] || a->resultsId != epoch_) return false;
        }
        const auto revision = run_.NextCommandRevision(seat);
        if (!revision || !run_.ApplyCommand({seat, *revision, online_run::CommandKind::ResultsReady, 0}).status.ok() ||
            gate_.Peer({epoch_, 3, PeerKind::ResultsReady, seat, 0, true}, slots_[seat]) != Result::Applied)
            return Fail();
        ready_[seat] = true;
        if (seat == 0) {
            if (!ui_.ViewModel().ConfirmResultsReady(epoch_, slots_[0], epoch_)) return Fail();
            ui_.RequestRefresh();
        } else {
            readyIntent_[seat] = intent;
            if (!net_.AckResults(intent)) return Fail();
        }
        return true;
    }

    // Snapshot-derived presentation preserves the core's exact offer order.
    // Reject unsupported or oversized text instead of displaying a different
    // option or truncating its identity.
    bool PublishOffers(double now) {
        if (!Usable()) return false;
        if (run_.phase() == rm::Phase::ArenaResults) return true; // last arena has no shop or rewards
        for (int seat = 0; seat < gate_.Seats(); ++seat) {
            netprobe::PeerScope select(seat ? seat - 1 : 0);
            if (!ready_[seat] || offered_[seat]) continue;
            auto s = run_.SnapshotForSeat(seat, now);
            if (!s || s->reward_offers.empty() || s->reward_offers.size() > online_reward::kMaxChoices || s->reroll_tokens < 0) return Fail();
            count_[seat] = 0;
            offers_[seat] = {};
            for (std::size_t i = 0; i < s->reward_offers.size(); ++i) {
                const auto& v = s->reward_offers[i];
                online_reward::Offer o = online_reward::OfferOf(v.kind, v.id, v.title, v.detail, v.rarity, v.named_id, v.base_id);
                // The Signal Flare's crate's pick (2026-12-22, card E) offers its perk too (the Field Medkit), as solo's: no other
                // offer on this screen has one.
                if (!net_.Supports(o) && !(s->crate_pick && o.kind == "perk")) continue;
                if (!online_reward::Text(o.kind, 16, true) || !online_reward::Text(o.id, 32, true) ||
                    !online_reward::Text(o.title, 64, true) || !online_reward::Text(o.detail, 128, false) ||
                    !online_reward::Text(o.rarity, 16, false)) return Fail();
                sourceIndex_[seat][count_[seat]] = i;
                offers_[seat][count_[seat]++] = std::move(o);
            }
            if (!count_[seat]) return Fail("NO ITEM OR NAIRA REWARDS AVAILABLE IN THIS TEST");
            AttachTraits(offers_[seat], count_[seat], *s, sourceIndex_[seat]);
            // Four choices (Shade in the Ruins' Pray, 2026-12-20) go to the guest in the wire's four-row layout: each title and
            // detail cut to it (the guest's screen fills a cut perk's detail back from its own perks.json).
            if (seat != 0)
                for (std::size_t i = 0; i < count_[seat]; ++i) offers_[seat][i] = online_reward::Fit(std::move(offers_[seat][i]), count_[seat]);
            // The Signal Flare's crate (2026-12-22, card E): its pick is never rerolled (RunController::RerollReward refuses it).
            const int tokens = s->crate_pick ? 0 : s->reroll_tokens;
            if (seat == 0) {
                if (!ui_.ViewModel().SetOffers(epoch_, slots_[0], offerId_[0], offers_[0], count_[0], tokens)) return Fail();
                ui_.RequestRefresh();
            } else if (!net_.Offer(offerId_[seat], offers_[seat], count_[seat], tokens)) return Fail();
            offered_[seat] = true;
        }
        return true;
    }

    // Solo's look (2026-12-20, the "Online: the same run as solo" workshop, R1 "solo"): one offer's gun traits go with the
    // offer, a refine's first (its panel, then the REFINED card once taken), else a gun's (every trait, past its cut detail).
    static void AttachTraits(std::array<online_reward::Offer, online_reward::kMaxChoices>& offers, std::size_t count,
                             const rm::RunSnapshot& s, const std::array<std::size_t, online_reward::kMaxChoices>& source) {
        for (const bool refine : {true, false}) {
            for (std::size_t i = 0; i < count && i < offers.size(); ++i) {
                if (source[i] >= s.reward_offers.size()) continue;
                const auto& v = s.reward_offers[source[i]];
                online_reward::Offer with = offers[i];
                if (refine && v.kind == "refine") {
                    with.refined = online_traits::FromWeapon(v.weapon);
                    if (with.refined.known && v.held) with.gun = online_traits::FromWeapon(*v.held);
                } else if (!refine && v.kind == "weapon") {
                    with.gun = online_traits::FromWeapon(v.weapon);
                } else {
                    continue;
                }
                // Both guns too big: the refined gun alone still draws its lines and its card (nothing grows on them).
                if (with.gun.known && with.refined.known && 1 + online_reward::TraitsBytes(with) > online_reward::kTraitsSize) with.gun = {};
                if (online_reward::HasTraits(with) && 1 + online_reward::TraitsBytes(with) <= online_reward::kTraitsSize) {
                    offers[i] = std::move(with);
                    return;
                }
            }
        }
    }

    // Guest input must come from PendingRewardChoice after transport binding.
    // Duplicate guest packets do not apply the core choice twice.
    bool Choose(int seat, std::uint8_t choice, std::uint64_t intent, double now) {
        if (!Usable() || !Seat(seat) || !offered_[seat] || (choice != online_reward::kReroll && choice >= count_[seat]) ||
            (seat != 0 && !intent)) return false;
        netprobe::PeerScope select(seat ? seat - 1 : 0);
        if (seat != 0 && choice == online_reward::kReroll && intent == lastGuestReroll_[seat]) return true;
        if (chosen_[seat]) return choice_[seat] == choice && (seat == 0 || choiceIntent_[seat] == intent);
        if (seat == 0) {
            const auto a = ui_.ViewModel().PendingAction();
            if (!a || a->kind != online_stage_ui::ActionKind::ChooseReward || a->epoch != epoch_ ||
                a->ownerSlot != slots_[0] || a->offerId != offerId_[0] || a->choice != choice) return false;
        }
        const auto revision = run_.NextCommandRevision(seat);
        if (!revision) return Fail("REWARD CHOICE REVISION IS UNAVAILABLE");
        if (choice == online_reward::kReroll) {
            const auto outcome = run_.ApplyCommand({seat, *revision, online_run::CommandKind::RerollReward, 0});
            if (!outcome.status.ok()) return Fail("THE RUN REFUSED THE REROLL: " + outcome.status.message);
            if (seat != 0) lastGuestReroll_[seat] = intent;
            offerId_[seat] = online_reward::NextOffer(offerId_[seat]);
            offered_[seat] = false;
            return PublishOffers(now);
        }
        const auto outcome = run_.ApplyCommand({seat, *revision, online_run::CommandKind::ChooseReward, sourceIndex_[seat][choice]});
        if (!outcome.status.ok()) return Fail("THE RUN REFUSED THE REWARD: " + outcome.status.message);
        if (gate_.Peer({epoch_, 4, PeerKind::RewardChosen, seat, choice, true}, slots_[seat]) != Result::Applied)
            return Fail("THE REWARD CHOICE DID NOT MATCH THE RESULTS PHASE");
        chosen_[seat] = true; choice_[seat] = choice;
        if (seat != 0) choiceIntent_[seat] = intent;
        selected_[seat] = run_.SnapshotForSeat(seat, now);
        if (!selected_[seat]) return Fail();
        return true;
    }

    // A partial core commit followed by delivery failure is terminal. No
    // accepted response is emitted and no rollback is implied. M11b A2
    // (2026-11-29): a reward of items whose delivery failed with nothing written
    // is paid as Naira instead (every item as overflow, as the items that did not
    // fit are), and the results go on.
    bool ServiceDelivery() {
        if (!Usable()) return false;
        for (int seat = 0; seat < gate_.Seats(); ++seat) {
            netprobe::PeerScope select(seat ? seat - 1 : 0);
            if (!chosen_[seat] || delivered_[seat]) continue;
            if (!issued_[seat]) {
                items_[seat] = run_.PendingGrantsForSeat(seat);
                if (!net_.BeginDelivery(seat, offers_[seat][choice_[seat]], *selected_[seat], items_[seat], revision_[seat]) || !revision_[seat] ||
                    gate_.Control({epoch_, gate_.NextControl(), ControlKind::RewardGrantIssued,
                                   seat, revision_[seat]}, slots_[0]) != Result::Applied)
                    return Fail(seat == 0 ? "THE HOST REWARD COULD NOT START" : "THE GUEST REWARD COULD NOT START");
                issued_[seat] = true;
            }
            const auto state = net_.PollDelivery(seat, revision_[seat]);
            std::vector<int> overflow;
            if (state == Delivery::Failed) {
                if (!net_.Unapplied(seat, revision_[seat]) || !items_[seat] || items_[seat]->items.empty())
                    return Fail(seat == 0 ? "THE HOST REWARD INVENTORY COULD NOT BE VERIFIED" : "THE GUEST REWARD INVENTORY COULD NOT BE VERIFIED");
                for (const auto& item : items_[seat]->items) overflow.push_back(item.count);  // all of it as Naira
                paidAsNaira_[seat] = true;
            } else if (state == Delivery::Pending) {
                continue;
            } else {
                overflow = net_.Overflow(seat, revision_[seat]);
            }
            const bool converted = std::any_of(overflow.begin(), overflow.end(), [](int count) { return count != 0; });
            if (converted && (!items_[seat] || !run_.SettleRewardGrants(seat, items_[seat]->revision, overflow)))
                return Fail("THE REWARD NAIRA COULD NOT BE CREDITED");
            if (!converted && items_[seat] && !run_.AcknowledgeGrants(seat, items_[seat]->revision))
                return Fail("THE RUN COULD NOT ACKNOWLEDGE THE REWARD ITEMS");
            if (gate_.Peer({epoch_, 5, PeerKind::RewardGrantResult, seat, revision_[seat], true}, slots_[seat]) != Result::Applied)
                return Fail();
            paidAsNaira_[seat] = converted;
            delivered_[seat] = true;
            if (seat == 0) {
                if (!ui_.ViewModel().ResolveReward(epoch_, slots_[0], offerId_[0], choice_[0], true) ||
                    !ui_.ViewModel().AllowFinish(epoch_, slots_[0])) return Fail();
                ui_.RequestRefresh();
            } else if (!net_.AckChoice(offerId_[seat], choiceIntent_[seat])) return Fail();
        }
        return true;
    }
    bool failed() const { return failed_; }
    std::string Selection(int seat) const {
        return Chosen(seat) && choice_[seat] < count_[seat] ? offers_[seat][choice_[seat]].title : std::string();
    }
    bool Delivered(int seat) const { return Seat(seat) && delivered_[seat]; }
    bool Chosen(int seat) const { return Seat(seat) && chosen_[seat]; }
    bool PaidAsNaira(int seat) const { return Seat(seat) && paidAsNaira_[seat]; }
    bool runFinished() const { return begun_ && !failed_ && run_.phase() == rm::Phase::RunComplete; }
    // The run's summary for solo's run end on both PCs (2026-12-21, the "Online: the same run as solo" workshop's V).
    online_screens::RunEnd RunEndOf(double now, int recipient = 1) {
        if (recipient <= 0 || !Seat(recipient)) return {};
        const auto* host = run_.controller();
        const auto snapshot = host ? run_.SnapshotForSeat(0, now) : std::nullopt;
        if (!snapshot) return {};
        auto end = online_screens::EndOf(host->content(), host->state(), snapshot->run_map, snapshot->endless, recipient);
        online_screens::AddSeats(end, run_, recipient);  // each player's shopping and curses (L)
        return end;
    }
    const std::string& failure() const { return failure_; }
private:
    bool Seat(int seat) const { return seat >= 0 && seat < gate_.Seats(); }
    bool Live() {
        for (int seat = 1; seat < gate_.Seats(); ++seat) {
            netprobe::PeerScope select(seat - 1);
            if (!net_.Live(epoch_, slots_[0], slots_[seat])) return false;
        }
        return true;
    }
    bool Arm() {
        for (int seat = 1; seat < gate_.Seats(); ++seat) {
            netprobe::PeerScope select(seat - 1);
            if (!net_.Arm(epoch_)) return false;
        }
        return true;
    }
    bool Usable() { if (!begun_ || failed_) return false; return Live() ? true : Fail(); }
    bool Fail(std::string reason = "REWARD DELIVERY FAILED") {
        failed_ = true;
        gate_.Disconnect(epoch_, slots_[0]);
        failure_ = std::move(reason);
        ui_.ViewModel().Failure(failure_);
        ui_.RequestRefresh();
        return false;
    }
    std::uint64_t epoch_;
    std::array<std::uint64_t, 4> offerId_;
    std::array<std::uint64_t, 4> readyIntent_{}, choiceIntent_{}, lastGuestReroll_{};
    std::array<std::uint8_t, 4> slots_{};
    online_run::HostSession& run_;
    Coordinator& gate_;
    online_stage_ui::HostCoordinator& ui_;
    ResultsTransport& net_;
    bool begun_ = false, failed_ = false;
    std::string failure_;
    std::array<bool, 4> ready_{}, offered_{}, chosen_{}, issued_{}, delivered_{}, paidAsNaira_{};
    std::array<std::uint8_t, 4> choice_{}, count_{};
    std::array<std::array<std::size_t, online_reward::kMaxChoices>, 4> sourceIndex_{};
    std::array<std::uint32_t, 4> revision_{};
    std::array<std::optional<rm::RunSnapshot>, 4> selected_{};
    std::array<std::optional<online_run::GrantBatch>, 4> items_{};
    std::array<std::array<online_reward::Offer, online_reward::kMaxChoices>, 4> offers_{};
};
}  // namespace rmre5::online_stage
