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
    const int own = startup.ownRunSeat;
    if (own < 0 || own >= startup.groupPlayers || startup.groupPlayers > 4) return {{"Player seat unavailable", ""}};
    online_check::Have mine = health(engine::LocalPlayer(), g_onlineMaxHealth[own]);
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
    const auto group = netprobe::CurrentGroup();
    auto units = OnlineGroupUnits(group, engine::LocalPlayer());
    if (startup.groupPlayers == 2) units[1 - own] = OnlineOtherPlayer();
    online_check::StartupSeats(*startup.bridge, startup.groupPlayers, own, [&](int seat, const auto* selection) {
        const bool local = seat == own;
        const std::string who = local ? "" : online_roster::PlayerLabel(seat) + ": ";
        const auto startGun = local && !g->settings.devOnlineTestHydra ? g_onlineSoloStartGun : 0u;
        auto want = selection ? wanted(*selection, seat % 2 == 0, startGun) : std::nullopt;
        if (!want) {
            rows.push_back({who + "Startup selection unavailable", ""});
            return;
        }
        auto have = local ? mine : health(units[seat], g_onlineMaxHealth[seat]);
        if (startGun) {
            OnlineInventoryLocalView view;
            if (ReadOnlineInventoryLocal(startup.owner, view)) {
                have.guns.emplace();
                for (const auto& cell : view.cells)
                    if (cell.item) have.guns->push_back(cell.item);
            }
        }
        if (startup.host) {
            if (auto* session = startup.bridge->Session())
                (void)session->WithSeatRun(seat, [&](rm::RunController& run) { have.perks = online_check::PlayedPerks(run, *want); });
        } else if (const auto* shadow = OnlineGuestShadow(false)) {
            have.perks = online_check::PlayedPerks(*shadow, *want);
        }
        if (!have.perks) rows.push_back({who + "Perks unavailable", "check startup"});
        add(online_check::Differences(*g->content, *want, have, who));
    });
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
