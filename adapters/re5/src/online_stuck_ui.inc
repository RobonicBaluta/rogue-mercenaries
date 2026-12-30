// The host's card while an online arena does not start (online_stuck.h; the Online: what broke workshop's A1, 2026-12-20): its
// own model over the live match, so the run's screens are no part of it. Build and Decide come on the game's menu thread and
// take this model's lock alone, never the mod's.
class OnlineStuckMenu final : public nativemenu::Model {
public:
    void Show(online_stuck::Card card, int stage, int another) {
        std::lock_guard lock(mutex_);
        card_ = std::move(card);
        stage_ = stage;
        another_ = another;
        if (!wanted_.exchange(true)) picked_ = online_stuck::Choice::None;
    }
    void Hide() {
        std::lock_guard lock(mutex_);
        wanted_ = false;
        picked_ = online_stuck::Choice::None;
    }
    bool Wanted() const { return wanted_; }
    online_stuck::Choice Highlight() const {
        std::lock_guard lock(mutex_);
        const int row = matchui::OwnedCursor(this);
        return row >= 0 && static_cast<std::size_t>(row) < card_.rows.size() ? card_.rows[row].choice : online_stuck::Choice::None;
    }
    online_stuck::Choice Picked() const {
        std::lock_guard lock(mutex_);
        return picked_;
    }

    nativemenu::Screen Build(nativemenu::ScreenId) override {
        std::lock_guard lock(mutex_);
        nativemenu::Screen screen;
        screen.header = card_.title;
        screen.motion = "online-stuck";  // the seconds on a row are no new screen
        for (const auto& row : card_.rows) {
            const bool other = row.choice == online_stuck::Choice::Another;
            nativemenu::Item item{row.label, row.help, false, 0,
                                  other ? "flag" : row.choice == online_stuck::Choice::Again ? "clock" : "badge"};
            item.key = other ? "another" : row.choice == online_stuck::Choice::Again ? "again" : "stop";
            item.detail = row.detail;
            if (row.choice != online_stuck::Choice::Stop) item.stage = other ? another_ : stage_;
            screen.items.push_back(std::move(item));
        }
        return screen;
    }
    nativemenu::Decision Decide(nativemenu::ScreenId, int index) override {
        std::lock_guard lock(mutex_);
        nativemenu::Decision d;
        if (index < 0 || static_cast<std::size_t>(index) >= card_.rows.size() || picked_ != online_stuck::Choice::None) {
            d.outcome = nativemenu::Outcome::Denied;  // B leaves nothing behind it: the arena is not running
            return d;
        }
        picked_ = card_.rows[static_cast<std::size_t>(index)].choice;
        return d;  // the next tick takes it, and the service below closes the card
    }

private:
    mutable std::mutex mutex_;
    std::atomic<bool> wanted_{false};
    online_stuck::Card card_;
    int stage_ = -1, another_ = -1;
    online_stuck::Choice picked_ = online_stuck::Choice::None;
};
OnlineStuckMenu g_onlineStuckMenu;

// The run's own screens stay off the match's menu while an online owner has it (HandleNativeMenu's SetModel, UpdateMatchStatus's
// close).
bool OnlineOwnsMatchMenu() { return g_onlineStageUiHost.SuppressNormalUi() || g_onlineStuckMenu.Wanted(); }

// Outside g->mutex, beside ServiceOnlineStageUi.
void ServiceOnlineStuckUi() {
    const bool owned = matchui::IsOwnedBy(&g_onlineStuckMenu);
    if (g_onlineStuckMenu.Wanted() && g_onlineStuckMenu.Picked() == online_stuck::Choice::None) {
        static double nextRefresh = 0.0;
        const double now = Now();
        if (!owned) {
            if (matchui::OpenOwned(&g_onlineStuckMenu, nativemenu::ScreenId::RunCard, matchui::Presentation::LiveWorld)) nextRefresh = now + 0.5;
        } else if (now >= nextRefresh) {
            nextRefresh = now + 0.5;
            matchui::RequestRefresh();
        }
    } else if (owned) {
        (void)matchui::CloseOwned(&g_onlineStuckMenu);
    }
}
