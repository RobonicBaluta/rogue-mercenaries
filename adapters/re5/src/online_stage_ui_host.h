#pragma once

// Deferred host for the native online intermission. RequestOpen/RequestClose
// may be called from a locked run/session tick. Service MUST be called outside
// the run/coordinator mutex: the UI takes its own lock and then calls the model.
// Parent integration must guard BOTH the normal per-tick matchui::SetModel and
// UpdateMatchStatus's idle-run matchui::Close with SuppressNormalUi().
#include <atomic>

#include "online_stage_ui.h"

namespace rmre5::online_stage_ui {

struct HostGateway {
    virtual ~HostGateway() = default;
    // Must atomically refuse an existing screen, install this model and open a
    // live-world screen, restoring the prior model when it closes.
    virtual bool TryOpen(Model* model) = 0;
    virtual bool IsOwned(const Model* model) const = 0;
    virtual bool Close(Model* model) = 0;
    virtual void Refresh() = 0;
};
enum class HostStatus { Idle, WaitingForScreen, Open, Closed, LostOwnership };

class HostCoordinator {
public:
    Model& ViewModel() { return model_; }
    const Model& ViewModel() const { return model_; }

    bool RequestOpen() {
        if (model_.CurrentPhase() == Phase::Hidden || closeRequested_.load()) return false;
        wantOpen_ = true;
        return true;
    }
    void RequestClose() { closeRequested_ = true; }
    void RequestRefresh() { refreshRequested_ = true; }
    // Use as the guard before normal model assignment AND the idle close.
    bool SuppressNormalUi() const { return wantOpen_.load() || owned_.load() || closeRequested_.load(); }

    HostStatus Service(HostGateway& gateway) {
        if (closeRequested_.load()) {
            if (gateway.IsOwned(&model_) && !gateway.Close(&model_)) return HostStatus::WaitingForScreen;
            if (gateway.IsOwned(&model_)) return HostStatus::WaitingForScreen;
            owned_ = false;
            wantOpen_ = false;
            refreshRequested_ = false;
            model_.Reset();
            closeRequested_ = false;
            return HostStatus::Closed;
        }
        if (!wantOpen_.load()) return HostStatus::Idle;
        if (owned_.load() && !gateway.IsOwned(&model_)) {
            // Unexpected outside close is terminal; never reclaim another UI or
            // silently resubmit an unacknowledged action. Parent aborts session.
            owned_ = false;
            wantOpen_ = false;
            model_.ConnectionLost();
            return HostStatus::LostOwnership;
        }
        if (!gateway.IsOwned(&model_)) {
            if (!gateway.TryOpen(&model_)) return HostStatus::WaitingForScreen;
            if (!gateway.IsOwned(&model_)) return HostStatus::WaitingForScreen;
            owned_ = true;
        }
        if (refreshRequested_.exchange(false)) gateway.Refresh();
        return HostStatus::Open;
    }
private:
    Model model_;
    std::atomic<bool> wantOpen_{false};
    std::atomic<bool> owned_{false};
    std::atomic<bool> closeRequested_{false};
    std::atomic<bool> refreshRequested_{false};
};
}  // namespace rmre5::online_stage_ui
