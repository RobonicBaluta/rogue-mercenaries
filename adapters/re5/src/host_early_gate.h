#pragma once

#include <cstdint>
#include "online_maps.h"

namespace rmre5::host::earlygate {

// Setup runs before the match tick observes the authoritative timer. A Rogue
// online host entry arms one selected stage. Unsigned elapsed time works
// across tick wrap.
class State {
public:
    static constexpr std::uint32_t kIntentLifetimeMs = 600000;  // time to invite a friend and ready up
    static constexpr std::uint32_t kGateLifetimeMs = 45000;

    void Arm(std::uint32_t now, int stageKey) {
        ResetMatch();
        requestedKey_ = online_maps::Supported(stageKey) ? stageKey : -1;
        armedAt_ = now;
    }

    /// `nativeStage`: the stage the setup loads. `setupKey`: the campaign key this setup loaded it for (-1: a Duo row). The
    /// yards of one stage share its number, so the key is the request's or the setup's, checked against the stage.
    bool Setup(std::uint32_t now, int nativeStage, bool hostGateAvailable, bool managedGuest = false, int setupKey = -1) {
        const int key = Loads(setupKey, nativeStage) ? setupKey : online_maps::FromNativeStage(nativeStage);
        active_ = key >= 0 && requestedKey_ == key && now - armedAt_ < kIntentLifetimeMs && hostGateAvailable;
        requestedKey_ = -1;
        matchIntent_ = active_;
        matchKey_ = active_ || managedGuest ? key : -1;
        activeAt_ = now;
        return active_;
    }

    bool Active(std::uint32_t now) {
        if (active_ && now - activeAt_ >= kGateLifetimeMs) active_ = false;
        return active_;
    }
    bool MatchIntent() const { return matchIntent_; }
    int StageKey(int nativeStage) const {
        return Loads(matchKey_, nativeStage) ? matchKey_ : -1;
    }
    void Cancel() { requestedKey_ = -1; active_ = false; }
    // End of the native match/session. Also discard any pending short gate.
    void ResetMatch() { Cancel(); matchIntent_ = false; matchKey_ = -1; }

private:
    static bool Loads(int key, int nativeStage) { return key >= 0 && nativeStage >= 0 && online_maps::NativeStage(key) == nativeStage; }

    int requestedKey_ = -1;
    int matchKey_ = -1;
    bool active_ = false;
    bool matchIntent_ = false;
    std::uint32_t armedAt_ = 0;
    std::uint32_t activeAt_ = 0;
};

}  // namespace rmre5::host::earlygate
