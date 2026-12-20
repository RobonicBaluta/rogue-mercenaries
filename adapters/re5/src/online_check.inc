// The ONLINE CHECK card (online_check.h; the Online: what broke workshop's S1 "off", 2026-12-20): in test builds, a few seconds
// into an online arena, this player's health, guns and perks against what solo gives them. Nothing shows when they agree; what
// differs goes on a card, in the log and into the session's upload (onlinetry::Note).
struct OnlineCheckLook {
    std::uint64_t epoch = 0;  // the arena looked at
    double at = 0.0;          // it began here
    int looks = 0;
    std::vector<online_check::Row> rows;
    double shownAt = -1.0;
};
OnlineCheckLook g_onlineCheck;
constexpr double kOnlineCheckAfter = 4.0;   // the host's word on health is here by then
constexpr double kOnlineCheckAgain = 3.0;   // what differs is looked at twice
constexpr double kOnlineCheckShown = 14.0;

std::vector<online_check::Row> LookAtOnlineCheck(const OnlineExperimentalStartup& startup) {
    std::vector<online_check::Row> rows;
    const auto add = [&rows](std::vector<online_check::Row> more) {
        rows.insert(rows.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()));
    };
    const auto health = [](std::uintptr_t unit, const onlinemax::State& kept) {
        online_check::Have have;
        const auto hp = unit ? engine::ReadHp(unit) : std::nullopt;
        if (hp && hp->hp > 0 && hp->max > 0) {
            have.max = hp->max;
            have.baseMax = kept.generation == g->matchGeneration && kept.baseMax > 0 ? kept.baseMax : hp->max;
        }
        return have;
    };
    online_check::Have mine = health(engine::LocalPlayer(), g_onlineMaxHealth[0]);
    const bool newRun = startup.startAt == 0 && startup.continuedArena == 0 && g->onlineWave.arenaNumber == 1;
    if (!newRun) {
        // Later arenas: the health the host's run gives (its outfit, perks and gains); the bags came over checked already.
        const auto& hud = g->onlineWave.combatHud;
        online_check::Want want;
        want.health = (hud && hud->stop ? hud->stop->maxHealth : netprobe::ArenaStop{}.maxHealth)[startup.host ? 0 : 1] / 1000.0;
        return online_check::Differences(*g->content, want, mine);
    }
    const rm::DailyPlan day = OnlineDailyPlan(startup.daily);
    const auto wanted = [&](const online_selection::Selection& selection, bool hostSeat, std::uint32_t startGun) {
        const auto context = OnlineStartContext(selection, startup.catalog, startup.daily.empty() ? nullptr : &online_daily::SeatPerks(day, hostSeat));
        return context ? online_check::WantOf(g->content, *context, startup.bridge->SharedCapabilities(), selection.character, selection.skin, startGun)
                       : std::nullopt;
    };
    const auto perks = [&](int seat) {
        std::optional<std::set<std::string>> out;
        if (auto* session = startup.bridge->Session())
            (void)session->WithSeatRun(seat, [&](rm::RunController& run) {
                out.emplace();
                for (const auto& [id, stacks] : run.state().perks)
                    if (stacks > 0) out->insert(id);
            });
        return out;
    };
    const std::uint32_t startGun = g->settings.devOnlineTestHydra ? 0 : g_onlineSoloStartGun;
    if (const auto want = wanted(startup.bridge->LocalSelection(), startup.host, startGun)) {
        OnlineInventoryLocalView view;
        if (startGun && ReadOnlineInventoryLocal(startup.owner, view)) {
            mine.guns.emplace();
            for (const auto& cell : view.cells)
                if (cell.item) mine.guns->push_back(cell.item);
        }
        if (startup.host) mine.perks = perks(0);
        add(online_check::Differences(*g->content, *want, mine));
    }
    // The host's PC knows the partner's perks and has their copy: the guest's own card says the rest.
    if (const auto* peer = startup.host ? startup.bridge->PeerSelection() : nullptr) {
        if (const auto want = wanted(*peer, false, 0)) {
            online_check::Have theirs = health(OnlineOtherPlayer(), g_onlineMaxHealth[1]);
            theirs.perks = perks(1);
            add(online_check::Differences(*g->content, *want, theirs, OrcPartnerName() + ": "));
        }
    }
    return rows;
}

void TickOnlineCheck(double now) {
    if (!g->settings.TestBuild()) return;
    auto& s = g_onlineCheck;
    const auto& wave = g->onlineWave;
    if (!g_onlineStageStartup || !g_onlineStageStartup->bridge || !OnlineArenaOwnsMatch() || OnlineMapTravelOn() || wave.displayPhase != 1 ||
        g_onlineStageStartup->wonStart || g_onlineStageStartup->generation != g->matchGeneration) {
        s.shownAt = -1.0;
        return;
    }
    const auto& startup = *g_onlineStageStartup;
    if (s.epoch != startup.epoch) {
        s = {};
        s.epoch = startup.epoch;
        s.at = now;
    }
    if (s.looks >= 2 || now < s.at + kOnlineCheckAfter + s.looks * kOnlineCheckAgain) return;
    auto rows = LookAtOnlineCheck(startup);
    ++s.looks;
    if (rows.empty()) {
        s.looks = 2;
        RM_LOGI("online check: %s, arena %d: health%s as solo has them", startup.host ? "host" : "guest", wave.arenaNumber,
                wave.arenaNumber == 1 && startup.startAt == 0 && startup.continuedArena == 0 ? ", guns and perks" : "");
        return;
    }
    const std::string line = online_check::Line(rows);
    RM_LOGW("online check: %s, arena %d, look %d: %s", startup.host ? "host" : "guest", wave.arenaNumber, s.looks, line.c_str());
    if (s.looks < 2) return;
    s.rows = std::move(rows);
    s.shownAt = now;
    onlinetry::Note("online check, arena " + std::to_string(wave.arenaNumber) + ": " + line);
}

// g->mutex held.
void DrawOnlineCheck(double now) {
    const auto& s = g_onlineCheck;
    if (s.shownAt < 0.0 || now - s.shownAt > kOnlineCheckShown || s.rows.empty()) return;
    matchui::CheckCard card;
    card.title = "ONLINE CHECK";
    constexpr std::size_t kMost = 5;
    for (std::size_t i = 0; i < std::min(s.rows.size(), kMost); ++i) card.rows.push_back({s.rows[i].bad, s.rows[i].should});
    if (s.rows.size() > kMost) card.rows.push_back({"", "and " + std::to_string(s.rows.size() - kMost) + " more"});
    card.foot = "Goes with this session's logs. Test builds only.";
    card.age = static_cast<float>(now - s.shownAt);
    card.left = static_cast<float>(1.0 - (now - s.shownAt) / kOnlineCheckShown);
    matchui::DrawCheckCard(card);
}
