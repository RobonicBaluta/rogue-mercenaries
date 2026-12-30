// Included inside rmre5 after online_stage_ui_host.h was included at file scope.
// The host has static lifetime and remains valid until its owned UI is closed.

// Limit the extra pause even if a member leaves while posing.
std::atomic<ULONGLONG> g_groupPoseUntil{0};

class OnlineStageMatchUiGateway final : public online_stage_ui::HostGateway {
public:
    bool TryOpen(online_stage_ui::Model* model) override {
        // The pose at the stage clear (clear_pose.h) plays first: the results open as it ends (Service asks again each tick).
        if (ClearPoseHolding() || GetTickCount64() < g_groupPoseUntil.load()) return false;
        return matchui::OpenOwned(model, nativemenu::ScreenId::MatchResults, matchui::Presentation::LiveWorld);
    }
    bool IsOwned(const online_stage_ui::Model* model) const override {
        return matchui::IsOwnedBy(model);
    }
    bool Close(online_stage_ui::Model* model) override { return matchui::CloseOwned(model); }
    void Refresh() override { matchui::RequestRefresh(); }
};

online_stage_ui::HostCoordinator g_onlineStageUiHost;
OnlineStageMatchUiGateway g_onlineStageMatchUiGateway;

// Service only after leaving g->mutex. Parent must also use SuppressNormalUi()
// to guard HandleNativeMenu's normal SetModel and UpdateMatchStatus's idle close.
online_stage_ui::HostStatus ServiceOnlineStageUi() {
    return g_onlineStageUiHost.Service(g_onlineStageMatchUiGateway);
}
