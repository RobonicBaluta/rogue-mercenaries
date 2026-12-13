// Included inside rmre5 after online_stage_ui_host.h was included at file scope.
// The host has static lifetime and remains valid until its owned UI is closed.

// The online stage's screens go through the test guide's wrapper (the Online: The Next Level workshop, T5 "ingame"): in a
// tester build the shop lists the steps just played in a TESTS tab after its own rows (test_guide.h ShopTests, fed by
// test_guide.inc); otherwise, and for every other screen and row, it is the online stage's model unchanged.
testguide::ShopTests g_testGuideShop;

class OnlineStageMatchUiGateway final : public online_stage_ui::HostGateway {
public:
    bool TryOpen(online_stage_ui::Model* model) override {
        // The pose at the stage clear (clear_pose.h) plays first: the results open as it ends (Service asks again each tick).
        if (ClearPoseHolding()) return false;
        g_testGuideShop.Wrap(model);
        return matchui::OpenOwned(&g_testGuideShop, nativemenu::ScreenId::MatchResults, matchui::Presentation::LiveWorld);
    }
    bool IsOwned(const online_stage_ui::Model* model) const override {
        return g_testGuideShop.Wraps(model) && matchui::IsOwnedBy(&g_testGuideShop);
    }
    bool Close(online_stage_ui::Model* model) override { return g_testGuideShop.Wraps(model) && matchui::CloseOwned(&g_testGuideShop); }
    void Refresh() override { matchui::RequestRefresh(); }
};

online_stage_ui::HostCoordinator g_onlineStageUiHost;
OnlineStageMatchUiGateway g_onlineStageMatchUiGateway;

// Service only after leaving g->mutex. Parent must also use SuppressNormalUi()
// to guard HandleNativeMenu's normal SetModel and UpdateMatchStatus's idle close.
online_stage_ui::HostStatus ServiceOnlineStageUi() {
    return g_onlineStageUiHost.Service(g_onlineStageMatchUiGateway);
}
