#pragma once

#include "online_intermission_messages.h"
#include "online_max_health.h"
#include "online_survivors.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace rmre5::online_intermission {

struct ReviveHealth {
    int hp, maximum, shopGain;
};

// Owned by the local run across map changes. RE5 can refill the new actor on
// load, so a purchased heal waits for the first injured, living owner just
// like the couch adapter's queued shop heals.
class OwnerHeals {
public:
    bool Observe(const View& view, const std::optional<Action>& pending, double catalogFraction) {
        const bool requested = pending && pending->kind == Kind::BuyHeal && pending->epoch == view.epoch &&
                               pending->request == view.acknowledged;
        if (!view.healFraction) return !requested || view.receipt != Receipt::Accepted;
        if (view.receipt != Receipt::Accepted || !view.epoch || !view.acknowledged ||
            !std::isfinite(catalogFraction) || catalogFraction <= 0 || catalogFraction > 1 ||
            view.healFraction != catalogFraction) return false;
        if (view.epoch == epoch_ && view.acknowledged == request_) return true;
        if (view.epoch < epoch_ || (view.epoch == epoch_ && view.acknowledged < request_) ||
            !requested || count_ == UINT32_MAX) return false;
        epoch_ = view.epoch;
        request_ = view.acknowledged;
        ++count_;
        fraction_ = catalogFraction;
        return true;
    }
    // Reliable by accumulation. The final Cleared frame contains every earned
    // HP through the last kill and is observed before the owner's results ACK.
    bool ObserveCombat(std::uint64_t epoch, std::uint32_t earned) {
        if (!epoch || (combatEpoch_ && epoch != combatEpoch_ &&
                       (combatEpoch_ == UINT64_MAX || epoch != combatEpoch_ + 1))) return false;
        const auto previous = epoch == combatEpoch_ ? combatTotal_ : 0u;
        if (earned < previous) return false;
        combatPending_ = static_cast<int>(std::min<std::uint64_t>(INT16_MAX,
            static_cast<std::uint64_t>(combatPending_) + earned - previous));
        combatEpoch_ = epoch;
        combatTotal_ = earned;
        return true;
    }
    bool Pending() const { return count_ || combatPending_; }
    std::optional<int> Target(int hp, int maximum) const {
        if (!Pending() || hp <= 0 || hp >= maximum || maximum > INT16_MAX) return std::nullopt;
        const auto amount = static_cast<std::int64_t>(std::lround(fraction_ * maximum));
        return static_cast<int>(std::min<std::int64_t>(maximum, hp + combatPending_ + count_ * amount));
    }
    // At clear the old actor stays down throughout the shop. The new one revives against its
    // native maximum, takes the outfit's cap, then receives the queued heals. Preview only.
    std::optional<ReviveHealth> OnRevive(bool fallen, int hp, int maximum, double reviveFraction, int nativeMax = 0) const {
        if ((!fallen && hp > 0) || maximum <= 0 || maximum > INT16_MAX) return std::nullopt;
        if (nativeMax <= 0) nativeMax = maximum;
        const int restored = online_survivors::RestoredHp(true, hp, nativeMax, reviveFraction);
        if (!restored) return std::nullopt;
        const int revived = onlinemax::InitialHp(restored, nativeMax, maximum);
        const int after = Target(revived, maximum).value_or(revived);
        return ReviveHealth{after, maximum, std::max(0, after - revived - combatPending_)};
    }
    void Applied() { count_ = 0; combatPending_ = 0; }
    // For the log (Discord "+50%/+30% Health Pickup on Shop Doesn't Always Work", 2026-12-29: the logs could not show
    // whether a heal bought online was counted, held or lost): the bought heals waiting, the kills' HP beside them.
    std::uint32_t ShopHeals() const { return count_; }
    int KillHp() const { return combatPending_; }
    double ShopFraction() const { return fraction_; }
    // A kill's heal is now or never, as any heal at full health (Discord "jill battlesuit no animation online", 2026-12-21):
    // kept while the owner stood at full, Field Medic's +20 a kill grew into a store that put the next hits back at once, so
    // they seemed to do nothing. The owner alive at full lets go of the kills' HP seen so far; a bought heal (count_) still
    // waits for a hurt owner (RE5 refills the new actor on load). Returns the HP let go.
    int LetGoCombatAtFull(int hp, int maximum) {
        if (hp <= 0 || maximum <= 0 || hp < maximum || combatPending_ <= 0) return 0;
        return std::exchange(combatPending_, 0);
    }
private:
    std::uint64_t combatEpoch_ = 0;
    std::uint32_t combatTotal_ = 0;
    int combatPending_ = 0;
    std::uint64_t epoch_ = 0;
    std::uint32_t request_ = 0, count_ = 0;
    double fraction_ = 0;
};
}
