// DAILY FOR TWO in the menus and the lobby (online_daily_two.h; the Online: Next Moves workshop's D1 "pair", 2026-12-20).
// The host's ONLINE CO-OP row turns it on for today: its lobby publishes the day, the HOST ARENA becomes the day's first map
// and RUN LENGTH the day's length (both locked), START AT goes back to arena 1 and the lobby says no Ascension. In the
// Rogue lobby each PC wears its seat of the day (the host the day's own character and outfit, the guest the partner's) with
// the day's perks for it, and a PC that has played today's co-op daily cannot READY. Include after DailyPortrait and the
// daily's labels (mod.cpp), before the menus.

struct OnlineDailyMenu {
    bool on = false;
    std::string day;    // the day it was turned on for (UTC, "2026-12-20")
    int stageWas = -1;  // the HOST ARENA before, put back when it is turned off
};
OnlineDailyMenu g_onlineDaily;

// The day this PC's lobby plays as the co-op daily ("" none): a host's its ONLINE CO-OP row's, a guest's its host's lobby's.
// None while the lobby goes on with a saved run (this host's own, or one its host's lobby names): that run's own day rides in
// its checkpoint (OnlineRunCheckpoint::daily_date), its seats are the saved ones.
std::string OnlineDailyHere(bool host) {
    if (host) return g_onlineDaily.on && !(g->onlineContinue && g->onlineContinue->host) ? g_onlineDaily.day : std::string();
    return online_sessions::HostLobbyContinue() ? std::string() : online_sessions::HostLobbyDaily();
}

// The day's plan, as both PCs draw it from the same content (invalid for "").
rm::DailyPlan OnlineDailyPlan(const std::string& day) {
    return day.empty() || !g->run ? rm::DailyPlan{} : g->run->Daily(day);
}

bool FirstOnlineDailySeat(bool host) {
    return online_daily::FirstPick(host, host ? 0 : netprobe::LocalLobbySeat());
}

// This PC's seat in its lobby's co-op daily (none outside one).
std::optional<OnlinePick> OnlineDailySeat(bool host) {
    const std::string day = OnlineDailyHere(host);
    return day.empty() ? std::nullopt : online_daily::SeatOf(OnlineDailyPlan(day), FirstOnlineDailySeat(host));
}

// A saved co-op daily going on (CONTINUE ONLINE RUN, a rejoin): this PC's saved seat, its character and outfit as the saved
// part has them, which the day lent (this profile may not have them open); none for a saved run that is no daily.
std::optional<OnlinePick> OnlineSavedDailySeat() {
    if (!g->onlineContinue || !g->run) return std::nullopt;
    const auto& cp = g->run->profile().online_run;
    if (!cp || cp->first_epoch != g->onlineContinue->id || cp->daily_date.empty()) return std::nullopt;
    const auto part = ReadSavedOnlineRun(g->onlineContinue->own);
    if (!part || part->character.empty() || part->skin.empty()) return std::nullopt;
    return OnlinePick{part->character, part->skin};
}

// The day's first map (-1 none): any map an online run may start on since 2026-12-28 (online_maps::DailyPool; the five Duo
// stages of the Town Majini before).
int OnlineDailyStage(const rm::DailyPlan& plan) { return rm::DailyFirstStage(plan, online_maps::DailyPool(*g->content)); }

// The day's run length as the lobby publishes it (its arenas; 0 endless) and as RUN LENGTH writes it ("4 ARENAS").
int OnlineDailyArenas(const rm::DailyPlan& plan) {
    const auto* l = g->content->economy().ladder.Find(plan.length_id);
    return l != nullptr ? l->arenas : 4;
}
std::string OnlineDailyLengthLabel(const rm::DailyPlan& plan) { return std::to_string(OnlineDailyArenas(plan)) + " ARENAS"; }

// Why the row cannot turn on now ("" when it can): no partner seat in this version's daily, the day's map not online, or
// today's try already played.
std::string OnlineDailyBlocked(const rm::RunController& run, const std::string& today) {
    const rm::DailyPlan plan = run.Daily(today);
    if (!plan.has_partner()) return "NO DAILY FOR TWO";
    const int stage = OnlineDailyStage(plan);
    if (stage < 0) return "NO DAILY FOR TWO";
    // This host's HOST ARENA list leaves the day's map out (campaign_arenas or online_more_enemies off in adapter.json).
    if (const auto arenas = OnlineHostArenas(); std::find(arenas.begin(), arenas.end(), stage) == arenas.end()) return "MAP OFF HERE";
    if (!run.CoopDailyOpen(today)) return "PLAYED TODAY";
    return {};
}

// The row turned on (today, when it can be) or off (`why` for the log). On: the HOST ARENA becomes the day's first map and
// START AT goes back to arena 1; off: the HOST ARENA from before comes back.
bool SetOnlineDaily(rm::RunController& run, bool on, const char* why) {
    if (on) {
        const std::string today = DailyToday();
        if (const std::string blocked = OnlineDailyBlocked(run, today); !blocked.empty()) {
            RM_LOGI("online daily: DAILY FOR TWO stays off (%s): %s", why, blocked.c_str());
            return false;
        }
        const rm::DailyPlan plan = run.Daily(today);
        const int stage = OnlineDailyStage(plan);
        const int was = autopilot::OnlineHostStage();
        autopilot::SetOnlineHostStage(stage);
        if (autopilot::OnlineHostStage() != stage) {
            RM_LOGW("online daily: DAILY FOR TWO refused (%s): the HOST ARENA cannot change now", why);
            return false;
        }
        if (g->onlineStartAt > 1) {
            RM_LOGI("start at: START AT back to ARENA 1 (DAILY FOR TWO)");
            g->onlineStartAt = 1;
            g->onlineStartAtBoss = g->onlineStartAtWas = -1;
            g->onlineStartAtNightmare = false;
            online_sessions::SetHostStartAt(1);
        }
        if (!g_onlineDaily.on) g_onlineDaily.stageWas = was;
        g_onlineDaily.on = true;
        g_onlineDaily.day = today;
        online_sessions::SetHostDaily(today);
        RM_LOGI("online daily: DAILY FOR TWO of %s on (%s): host %s/%s, partner %s/%s, %s, first map %s (stage %d), perks %zu+%zu", today.c_str(),
                why, plan.character_id.c_str(), plan.skin_id.c_str(), plan.partner_character_id.c_str(), plan.partner_skin_id.c_str(),
                plan.length_id.c_str(), online_maps::Name(stage), stage, plan.perks.size(), plan.partner_perks.size());
        return true;
    }
    if (!g_onlineDaily.on) return true;
    g_onlineDaily.on = false;
    g_onlineDaily.day.clear();
    online_sessions::SetHostDaily({});
    if (g_onlineDaily.stageWas >= 0) autopilot::SetOnlineHostStage(g_onlineDaily.stageWas);
    g_onlineDaily.stageWas = -1;
    RM_LOGI("online daily: DAILY FOR TWO off (%s); the HOST ARENA is %s", why, online_maps::Name(autopilot::OnlineHostStage()));
    return true;
}

// Each ONLINE CO-OP build: a row on for a day gone by (midnight UTC passed) or a try since played turns off, else the lobby
// values follow it (the day, its length, no Ascension).
void KeepOnlineDaily(rm::RunController& run) {
    if (!g_onlineDaily.on) return;
    if (g_onlineDaily.day != DailyToday() || !OnlineDailyBlocked(run, g_onlineDaily.day).empty()) {
        SetOnlineDaily(run, false, g_onlineDaily.day != DailyToday() ? "a new day" : "today's try is played");
        return;
    }
    const rm::DailyPlan plan = run.Daily(g_onlineDaily.day);
    online_sessions::SetHostDaily(g_onlineDaily.day);
    online_sessions::SetHostRunArenas(OnlineDailyArenas(plan));
    online_sessions::SetHostRunAscension(0);  // a daily plays at none
}

// A lobby card's character, outfit and bust for a seat of the day (or a saved co-op daily's), and its perks: the day's for
// the seat (`perks`), none shown for a saved run (it keeps the perks it began with).
void FillSeatCard(nativemenu::LobbyCard& card, const OnlinePick& seat, const std::vector<std::string>* perks) {
    card.character.clear();
    card.skin.clear();
    if (const rm::CharacterDef* c = g->content->FindCharacter(seat.character)) {
        card.character = Plain(c->name);
        const rm::SkinDef* skin = rm::FindSkin(*c, seat.skin);
        if (skin != nullptr && c->skins.size() > 1) card.skin = Plain(skin->name);
    }
    card.portrait = OutfitPortrait(seat.character, seat.skin);
    card.perks.clear();
    if (perks == nullptr) return;
    for (const std::string& id : *perks) {
        const rm::PerkDef* perk = g->content->FindPerk(id);
        if (!perk) continue;
        const std::string rarity(rm::RarityName(perk->rarity));
        card.perks.push_back({Plain(perk->name), perk->icon, Upper(rarity), RarityColour(rarity)});
    }
}

// The lobby card for this PC's seat of the day; MODEL MISSING when its outfit is a mod's whose files are not here (the Daily
// Run with Modded Characters workshop's "online=same": that player plays it anyway, in the costume slot's own model).
void FillDailyCard(nativemenu::LobbyCard& card, const rm::DailyPlan& plan, bool host) {
    const bool first = FirstOnlineDailySeat(host);
    const auto seat = online_daily::SeatOf(plan, first);
    if (!seat) return;
    FillSeatCard(card, *seat, &online_daily::SeatPerks(plan, first));
    const rm::CharacterDef* c = g->content->FindCharacter(seat->character);
    const rm::SkinDef* skin = c != nullptr ? rm::FindSkin(*c, seat->skin) : nullptr;
    if (const auto gap = skin != nullptr ? MissingModelOf(*c, *skin) : std::nullopt) {
        if (gap->seenPortrait >= 0) card.portrait = gap->seenPortrait;
        card.missing = gap->line;
        if (!gap->seenName.empty()) card.seenAs = "Shown as " + gap->seenName;
        static std::string logged;
        if (logged != plan.date + seat->skin) {
            logged = plan.date + seat->skin;
            RM_LOGI("online daily: MODEL MISSING on this PC's own card: %s (%s)", gap->line.c_str(), card.seenAs.c_str());
        }
    }
}
