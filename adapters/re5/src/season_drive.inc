// ---- The Season Shop (desk card online-shop; the user's answers on the Season Shop and VIP workshop, 2026-12-10,
// https://claude.ai/artifact/RkMDGXrCAe7ELgMxb55ebY) ---------------------------------------------------------------------
// BOUNTY lives only on the leaderboards' server (server/supabase/SEASON.md): a run it accepts pays its board score, and
// this PC only shows what the server last said (kept in %LOCALAPPDATA%\RogueMercenaries\season.json for when it is
// offline). Its calls go on leaderboard_net's thread with the boards' (DriveBoards hands their answers here). The shop is
// the SHOP's SEASON and WARDROBE tabs; the looks show on the boards, the lobby, Browse Hosts, the partner's HUD and the
// run's end; MOD SETTINGS has the TAG and the STEAM LINK. Included by mod.cpp after the boards' state.

struct SeasonClient {
    std::optional<rm::season::Catalogue> catalogue;  // configs/season.json (none: no season in this install)
    std::filesystem::path cacheFile;
    std::optional<rm::season::State> state;  // the server's last answer (or the cache's)
    bool fresh = false;                      // this session's answer
    std::string status;                      // why there is none ("" none)
    int stateCall = 0;
    double askedAt = -1.0e9;
    // A buy, equip or gift under way, and the last one's outcome on its row.
    int actionCall = 0;
    std::string actionKind, actionItem, actionKey;
    std::string note, noteKey;
    // Y's try-on: what is tried on over the look worn (by slot), and the larger view.
    rm::season::Look tried;
    bool tryOn = false;
    // X's gift: the item a first press armed (pressed twice within five seconds).
    std::string giftArmed;
    double giftArmedAt = 0.0;
    // MOD SETTINGS' STEAM LINK
    int linkCall = 0;
    std::optional<rm::season::LinkStart> link;
    std::string linkStatus;
    double linkAskedAt = -1.0e9;
    // Other players' looks (the boards, the profile card), by player id, and the call under way. A look is asked again once
    // kLooksStale old while its row shows (the desk card background-in-leaderboards, 2026-12-18, the user: "all cosmetics
    // should show as they are for everyone else too"): a look someone puts on or takes off shows here within minutes, not
    // at the next start. The old one stays on the row until the new one comes.
    std::map<std::string, std::shared_ptr<const namelook::Look>> looks;
    std::set<std::string> wanted;            // to ask, not asked yet
    std::map<std::string, double> lookAskedAt;  // when each player's look was last asked
    static constexpr double kLooksStale = 120.0;
    int looksCall = 0;
    std::vector<std::string> looksAsked;
    double looksRetryAt = 0.0;  // after a failed call: its players are asked again from then
    // A profile card (the run card's LIFETIME and seasons): by player, the call under way.
    std::map<std::string, rm::season::ProfileCard> profiles;
    int profileCall = 0;
    std::string profilePlayer;
    std::set<std::string> profileAsked;
    double profileRetryAt = 0.0;
    // CREDITS' SUPPORTERS
    std::vector<rm::season::Supporter> supporters;
    int supportersCall = 0;
    double supportersAt = -1.0e9;
    // The season boards (qp-board: the season's top earners, and LIFETIME): their rows and the calls.
    std::array<std::vector<rm::season::BoardRow>, seasonmenus::kSeasonBoards> boards;
    std::array<int, seasonmenus::kSeasonBoards> boardCalls{};
    std::array<double, seasonmenus::kSeasonBoards> boardAt{-1.0e9, -1.0e9, -1.0e9};
    std::array<std::string, seasonmenus::kSeasonBoards> boardError;
    std::array<bool, seasonmenus::kSeasonBoards> boardLoaded{};
    // Achievements' part of the state (rm::achievements::ServerState): LADDER's and EVENTS', rarity, the server's points.
    rm::achievements::ServerState ach;
    bool achAbsent = false;  // the last state answer had no achievements part (a server from before them)
    // What each run paid (submit's answer), by run id: the run's end shows it.
    std::map<std::string, rm::season::RunPay> pays;
    // The partner's look (from the lobby's member data), resolved; the last partner's name and tag (X gives to them).
    std::string partnerWire = "-";
    std::shared_ptr<const namelook::Look> partner;
    std::string partnerPlayer, partnerName;  // their leaderboards id (the look's "i="), never their tag
    // The leaderboards id in the partner's look as last read ("" none): an online run's record names it (2026-12-21, L1 "pair";
    // partnerPlayer stays for X's gift after the run, so a former partner's id is never named in a record).
    std::string partnerLookId;
    // This player's look on the boards' rows, resolved: the state's look with its supporter tier and the achievements'
    // looks worn here over it (the desk card wardrobe, 2026-12-14, the user: "the wardrobe should be applied to the
    // leaderboards too"; the server shows them to everyone once wear_pc stored them).
    std::shared_ptr<const namelook::Look> own;
    // The look this player shows where they play (the lobby, Browse Hosts, the partner's HUD, the run's end, the loading
    // card): the season's worn with the achievements' looks over it (ShownLook), resolved once each change.
    rm::season::Look shownLook;
    std::shared_ptr<const namelook::Look> shown;
    rm::season::Look pcLook;  // the achievements' looks worn on this PC (AchievementLookWorn), as of shownAt
    rm::season::Look crateLook;  // the Credits crates' name looks worn (CrateLookWorn; never sent to the boards), as of shownAt
    double shownAt = -1.0e9;  // when ShownLook was last worked out (once a second unless forced: rm::looks::Worn is not cheap)
    // The WARDROBE's NEW marks this visit (the looks not looked at when its tab opened; qp-new).
    std::set<std::string> wardrobeFresh;
    // The WARDROBE on the boards (the desk card wardrobe): the achievements' looks worn here go to the server (wear_pc)
    // after each wear or climb (a CAREER badge's metal), and once a session when the boards show none yet and this PC
    // wears some; only to a server whose state answers `pc`. A wallet's other PC (a Deck on the same Steam account)
    // starting up never takes off what this one sent: the last wear wins.
    int pcCall = 0;
    bool pcDirty = false;
    bool pcChecked = false;      // this session's first state answer compared
    double pcRetryAt = 0.0;      // after a failed call
    rm::season::Look pcSending;
    rm::season::Look pcBoardsLast;  // what this PC wore for the boards when last looked (a change of it sends)
    // The Season Shop Rework (desk card seasonal-shop, 2026-12-11): X's pinned goal (an item; "" none; <data>\season_goal.txt),
    // developer mode's gun finishes (worn on this PC without buying them, the partner sees them too;
    // <data>\season_dev_finishes.txt) and the partner's look as their wire says it (this catalogue's, one finish a gun).
    std::string goal;
    std::vector<std::string> devFinishes;
    std::filesystem::path goalFile, devFile;
    rm::season::Look partnerLook;
    // The Cheaters workshop's notices (2026-12-17, "tell"): the player's runs held for a look or taken off the boards, asked in
    // the menus every ten minutes; each one's card shown once (<data>\notices_seen.json keeps which).
    int noticesCall = 0;
    double noticesAt = -1.0e9;
    std::set<std::string> noticesSeen;
    bool noticesLoaded = false;
};
SeasonClient g_season;

std::filesystem::path NoticesSeenFile() { return g->paths.dataDir / L"notices_seen.json"; }

void LoadNoticesSeen() {
    if (std::exchange(g_season.noticesLoaded, true)) return;
    std::ifstream in(NoticesSeenFile(), std::ios::binary);
    const nlohmann::json j = in ? nlohmann::json::parse(in, nullptr, false) : nlohmann::json();
    if (j.is_array()) {
        for (const auto& e : j) {
            if (e.is_string()) g_season.noticesSeen.insert(e.get<std::string>());
        }
    }
}

void SaveNoticesSeen() {
    nlohmann::json j = nlohmann::json::array();
    for (const std::string& k : g_season.noticesSeen) j.push_back(k);
    std::ofstream out(NoticesSeenFile(), std::ios::binary | std::ios::trunc);
    if (out) out << j.dump();
}

// The notices' cards, each notice once (the run's end's held answer marks its own as seen); many of one kind make one card.
void ShowNotices(const std::vector<rm::season::Notice>& notices) {
    LoadNoticesSeen();
    std::vector<rm::season::Notice> fresh;
    for (const rm::season::Notice& n : notices) {
        if (g_season.noticesSeen.insert(rm::season::NoticeKey(n)).second) fresh.push_back(n);
    }
    if (fresh.empty()) return;
    SaveNoticesSeen();
    for (const std::string& text : rm::season::NoticeTexts(fresh)) {
        RM_LOGI("season: notice: %s", text.c_str());
        g->toasts.Push(text);
    }
}

std::string SeasonNow();

// The link code's ten minutes are over (its expires_at, ISO 8601 UTC, against the PC's clock).
bool SteamLinkExpired() {
    if (!g_season.link || g_season.link->expires_at.size() < 19) return false;
    return SeasonNow().substr(0, 19) >= g_season.link->expires_at.substr(0, 19);
}

// UTC now as ISO 8601 (the days left).
std::string SeasonNow() {
    SYSTEMTIME st{};
    GetSystemTime(&st);
    char text[32];
    std::snprintf(text, sizeof text, "%04u-%02u-%02uT%02u:%02u:%02uZ", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    return text;
}

void SeasonResolveShown(bool force = false);
rm::season::Look PcLookForBoards();

// The state changed: the looks shown and the boards' own (SeasonResolveBoardOwn) again.
void SeasonResolveOwn() { SeasonResolveShown(true); }

bool SeasonDeveloper() { return g && g->settings.developerMode; }

// ---- The achievements' looks (rm/achievement_looks.h; the Achievement Looks workshop, 2026-12-12) ------------------------
// Developer mode wears any of them (the WARDROBE's DEV rows).
bool AchievementLooksEverything() { return SeasonDeveloper(); }

// A look's item in `slot` (plate, title, badge, colour; "" any other).
std::string LookSlot(const rm::season::Look& look, rm::season::Kind slot) {
    switch (slot) {
        case rm::season::Kind::Plate: return look.plate;
        case rm::season::Kind::Title: return look.title;
        case rm::season::Kind::Badge: return look.badge;
        case rm::season::Kind::Colour: return look.colour;
        default: return {};
    }
}

// The PC's achievement looks worn, slot by slot (none without achievements).
rm::season::Look AchievementLookWorn() {
    if (!g || !g->run || g->run->AchievementCatalogue() == nullptr) return {};
    return rm::looks::Worn(*g->run->AchievementCatalogue(), g->run->profile(), AchievementLooksEverything());
}

rm::season::Look SeasonWornLook();

// The look this player shows where they play: the season's worn (SeasonWornLook) with the PC's slots over it (one look a
// slot), the worn title's achievement counted when it repeats (DAILY CHAMPION x3, qp-count).
rm::season::Look ShownLook() {
    // The crates' name looks with the achievements' (one or the other a slot: wearing one takes the other off).
    rm::season::Look look = rm::looks::Combined(rm::looks::Combined(SeasonWornLook(), g_season.pcLook), g_season.crateLook);
    if (!look.title.empty() && g && g->run && g->run->AchievementCatalogue() != nullptr)
        look.count = rm::looks::Repeats(*g->run->AchievementCatalogue(), g->run->profile(), look.title);
    return look;
}

// This player's look on the boards' rows (the desk card wardrobe, 2026-12-14: "the wardrobe should be applied to the
// leaderboards too"): the server's (the state's, with its supporter tier) and the achievements' looks worn here over it,
// slot by slot, as the boards' server shows them to everyone once wear_pc stored them (developer mode's DEV ones only
// here). None with no state and nothing worn.
void SeasonResolveBoardOwn() {
    rm::season::Look look;
    if (g_season.state) {
        look = g_season.state->look;
        look.tier = g_season.state->tier;
    }
    look = rm::looks::Combined(look, g_season.pcLook);
    if (!g_season.state && look.Plain()) g_season.own.reset();
    else g_season.own = std::make_shared<const namelook::Look>(namelook::Resolve(*g_season.catalogue, look));
    if (!g_boards.who.id.empty()) g_season.looks[g_boards.who.id] = g_season.own;
}

// The shown look resolved again when it changed (DriveSeason once a second; at once after a wear or a state answer), and
// the boards' own with it.
void SeasonResolveShown(bool force) {
    if (!g_season.catalogue) return;
    const double now = Now();
    if (!force && g_season.shown && now - g_season.shownAt < 1.0) return;
    g_season.shownAt = now;
    g_season.pcLook = AchievementLookWorn();
    g_season.crateLook = CrateLookWorn();
    const rm::season::Look look = ShownLook();
    if (!force && g_season.shown && look == g_season.shownLook) return;
    g_season.shownLook = look;
    g_season.shown = std::make_shared<const namelook::Look>(namelook::Resolve(*g_season.catalogue, look));
    SeasonResolveBoardOwn();
    // What this PC wears for the boards changed (a wear, or a CAREER badge climbing a metal in a run): sent again.
    if (g_season.pcChecked) {
        rm::season::Look boards = PcLookForBoards();
        if (boards != g_season.pcBoardsLast) {
            g_season.pcBoardsLast = std::move(boards);
            g_season.pcDirty = true;
        }
    }
}

// The worn title's words where the player plays ("" none): ACHIEVEMENTS' line. Without the season's catalogue (no or a
// broken season.json) the achievements' own title.
std::string ShownTitleText(const rm::RunController& run) {
    if (!g_season.catalogue)
        return run.AchievementCatalogue() == nullptr ? std::string()
                                                     : achmenus::WornTitle(*run.AchievementCatalogue(), run.profile(), AchievementLooksEverything());
    SeasonResolveShown();
    return g_season.shown ? g_season.shown->title : std::string();
}

// The WARDROBE was looked at (its tab shown): its looks not seen yet are NEW for this visit and seen from now (qp-new); its
// visit over (another tab, another screen), the marks go.
void WardrobeLookedAt(bool showing) {
    if (!showing) {
        g_season.wardrobeFresh.clear();
        return;
    }
    // The crates' looks and finishes not looked at yet (rm::CratesRecord::unseen: a look's id, a drop's "d<serial>").
    if (g && g->run && !g->run->profile().crates.unseen.empty()) {
        const std::vector<std::string> crates(g->run->profile().crates.unseen.begin(), g->run->profile().crates.unseen.end());
        g_season.wardrobeFresh.insert(crates.begin(), crates.end());
        g->run->MarkCratesSeen(crates);
        RM_LOGI("crates: the WARDROBE shows %zu new crate look(s) and finish(es)", crates.size());
    }
    if (!g || !g->run || g->run->AchievementCatalogue() == nullptr) return;
    std::vector<std::string> server;
    if (g_season.state && g_season.state->in_season)
        for (const rm::season::Owned& o : g_season.state->owned) server.push_back(o.item);
    const std::vector<std::string> unseen = rm::looks::Unseen(*g->run->AchievementCatalogue(), g->run->profile(), server);
    if (unseen.empty()) return;
    g_season.wardrobeFresh.insert(unseen.begin(), unseen.end());
    g->run->MarkLooksSeen(unseen);
    RM_LOGI("season: the WARDROBE shows %zu new look(s)", unseen.size());
}

// The achievements' looks this PC sends for the boards (wear_pc): only the ones its achievements earned (developer mode's
// DEV ones stay on this PC; the server keeps only what the claims have).
rm::season::Look PcLookForBoards() {
    if (!g || !g->run || g->run->AchievementCatalogue() == nullptr) return {};
    return rm::season::PcSlots(rm::looks::Worn(*g->run->AchievementCatalogue(), g->run->profile(), false));
}

// An achievement look was put on or taken off: the shown look (and the wire, next tick) again, and the boards' copy
// (SeasonResolveShown sees what this PC wears for them change).
void AchievementLooksChanged() {
    const rm::season::Look pc = AchievementLookWorn();
    RM_LOGI("achievements: looks worn: plate %s, title %s, badge %s, colour %s", pc.plate.empty() ? "-" : pc.plate.c_str(),
            pc.title.empty() ? "-" : pc.title.c_str(), pc.badge.empty() ? "-" : pc.badge.c_str(), pc.colour.empty() ? "-" : pc.colour.c_str());
    if (const rm::season::Look crate = CrateLookWorn(); !crate.Plain())
        RM_LOGI("crates: looks worn: plate %s, title %s, badge %s, colour %s", crate.plate.empty() ? "-" : crate.plate.c_str(),
                crate.title.empty() ? "-" : crate.title.c_str(), crate.badge.empty() ? "-" : crate.badge.c_str(),
                crate.colour.empty() ? "-" : crate.colour.c_str());
    SeasonResolveShown(true);
}

// A list of ids, one a line (the goal, developer mode's finishes).
std::vector<std::string> ReadSeasonLines(const std::filesystem::path& file) {
    std::vector<std::string> out;
    std::string text;
    if (!ReadText(file, text)) return out;
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (!line.empty() && line.size() <= 40) out.push_back(line);
        at = end + 1;
    }
    return out;
}

void WriteSeasonLines(const std::filesystem::path& file, const std::vector<std::string>& lines) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    for (const std::string& line : lines) out << line << "\n";
}

void SaveSeasonGoal() { WriteSeasonLines(g_season.goalFile, g_season.goal.empty() ? std::vector<std::string>{} : std::vector<std::string>{g_season.goal}); }

// The look this player wears now: the state's (in a season) with its tier, developer mode's finishes over its own; only what
// the catalogue knows, one finish a gun.
rm::season::Look SeasonWornLook() {
    rm::season::Look look;
    if (g_season.state && g_season.state->in_season) {
        look = g_season.state->look;
        look.tier = g_season.state->tier;
    }
    if (!g_season.catalogue) return look;
    if (SeasonDeveloper()) {
        for (const std::string& f : g_season.devFinishes) look = namelook::Wearing(*g_season.catalogue, look, f);
    }
    look.finishes = rm::season::Known(*g_season.catalogue, look).finishes;
    return look;
}

// The gun finishes this player (or the online partner, as their wire says) wears now, for the guns' models (mod.cpp:
// UpdateModRedirects builds and loads them, DriveFinishModels puts them on).
std::vector<FinishWorn> SeasonFinishesWorn(bool partner) {
    // A Credits crate's finish first (crates_state.inc): a season finish on the same gun shows once it comes off.
    std::vector<FinishWorn> out = CrateFinishesWorn(partner);
    if (!g_season.catalogue) return out;
    const rm::season::Catalogue& cat = *g_season.catalogue;
    const std::vector<std::string> finishes = partner ? g_season.partnerLook.finishes : SeasonWornLook().finishes;
    for (const std::string& f : finishes) {
        const rm::season::Item* item = cat.Find(f);
        const rm::season::GunDef* gun = item != nullptr && item->kind == rm::season::Kind::Finish ? cat.FindGun(item->gun) : nullptr;
        const auto paint = rm::season::FinishPaint(cat, f);
        if (gun == nullptr || !paint) continue;
        if (std::any_of(out.begin(), out.end(), [gun](const FinishWorn& w) { return w.gunItem == gun->item; })) continue;
        out.push_back(FinishWorn{gun->id, gun->model, gun->item, f, item->finish, *paint});
    }
    return out;
}

// Once at the start: the catalogue and the last state seen.
void LoadSeason(const Paths& paths) {
    std::string text;
    if (ReadText(paths.configDir / L"season.json", text)) {
        std::string error;
        if (auto c = rm::season::LoadCatalogue(text, &error)) g_season.catalogue = std::move(c);
        else RM_LOGW("season: configs\\season.json does not read (%s); no season shop", error.c_str());
    } else {
        RM_LOGI("season: no configs\\season.json in this install; no season shop");
    }
    g_season.cacheFile = paths.dataDir / L"season.json";
    std::string cached;
    if (ReadText(g_season.cacheFile, cached)) {
        const nlohmann::json j = nlohmann::json::parse(cached, nullptr, false);
        rm::season::State s;
        std::string error;
        const auto player = j.is_object() ? j.find("player") : j.end();
        if (player != j.end() && player->is_string() && player->get<std::string>() == g_boards.who.id && j.contains("state") &&
            rm::season::ParseState(j["state"].dump(), &s, &error)) {
            g_season.state = std::move(s);
            g_season.ach = rm::achievements::ParseServerState(j["state"].dump());  // the last answer's (rarity offline)
        }
    }
    SeasonResolveOwn();
    // The goal and developer mode's finishes (kept between sessions).
    g_season.goalFile = paths.dataDir / L"season_goal.txt";
    g_season.devFile = paths.dataDir / L"season_dev_finishes.txt";
    if (const auto goal = ReadSeasonLines(g_season.goalFile); !goal.empty()) g_season.goal = goal.front();
    g_season.devFinishes = ReadSeasonLines(g_season.devFile);
    // The SHOP's finish tiles: the player's own picture of each gun, painted.
    if (g_season.catalogue) {
        std::map<std::string, gunlooks::FinishPicture> pictures;
        for (const rm::season::Item& it : g_season.catalogue->items) {
            if (it.kind != rm::season::Kind::Finish) continue;
            const rm::season::GunDef* gun = g_season.catalogue->FindGun(it.gun);
            const auto paint = rm::season::FinishPaint(*g_season.catalogue, it.id);
            if (gun != nullptr && paint) pictures[seasonmenus::FinishPictureKey(it.id)] = gunlooks::FinishPicture{gun->item, *paint};
        }
        gunlooks::SetFinishPictures(std::move(pictures));
    }
    if (!g_season.goal.empty() || !g_season.devFinishes.empty())
        RM_LOGI("season: goal %s; %zu developer finish(es)%s", g_season.goal.empty() ? "none" : g_season.goal.c_str(), g_season.devFinishes.size(),
                SeasonDeveloper() ? "" : " (not worn: developer mode is off)");
    RM_LOGI("season: catalogue %s, %zu item(s); last balance %s", g_season.catalogue ? "read" : "missing",
            g_season.catalogue ? g_season.catalogue->items.size() : 0u,
            g_season.state ? rm::season::Amount(g_season.state->balance).c_str() : "not known");
}

void SaveSeasonCache(const std::string& body) {
    nlohmann::json j;
    j["player"] = g_boards.who.id;
    j["state"] = nlohmann::json::parse(body, nullptr, false);
    if (!j["state"].is_object()) return;
    std::error_code ec;
    std::filesystem::create_directories(g_season.cacheFile.parent_path(), ec);
    const auto temp = g_season.cacheFile.parent_path() / L"season.json.tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) return;
        out << j.dump() << "\n";
    }
    std::filesystem::rename(temp, g_season.cacheFile, ec);
}

// Why the season can't be asked for now ("" it can).
std::string SeasonBlocked() {
    if (!g_season.catalogue) return "NO SEASON IN THIS INSTALL";
    if (!g_boards.loaded) return "THE LEADERBOARDS ARE OFFLINE";
    if (g_boards.unlocked) return "NOT IN THE UNLOCKED PACKAGE";
    if (!g_boards.who.enabled) return "LEADERBOARDS ARE OFF (MOD SETTINGS)";
    if (g_boards.who.registered_name.empty()) return "POST A RUN TO THE LEADERBOARDS FIRST";
    return {};
}

// The state answer's achievements part: kept for the screen, and what the server gave folded into the profile (a LADDER
// one earned shows its card like the PC's).
void SeasonAchievements(const std::string& body) {
    rm::achievements::ServerState st = rm::achievements::ParseServerState(body);
    g_season.achAbsent = !st.reached;
    if (!st.reached) return;
    if (!g_season.ach.reached) {  // the first answer with them: an older server's ACHIEVEMENTS rows (BOUNTY) go, asked anew
        const auto k = static_cast<std::size_t>(seasonmenus::kSeasonAchievementsBoard);
        g_season.boardLoaded[k] = false;
        g_season.boards[k].clear();
        g_season.boardAt[k] = -1.0e9;
    }
    if (g && g->run) g->run->MergeServerAchievements(st.earned);
    RM_LOGI("achievements: the server has %zu, %lld point(s), %zu mission(s), %d player(s)", st.earned.size(),
            static_cast<long long>(st.points), st.missions.size(), st.players);
    g_season.ach = std::move(st);
}

// The player's season from the server: at most once a minute unless `force` (a buy, a run posted, the link's wait).
void AskSeason(double now, bool force = false) {
    if (g_season.stateCall != 0) return;
    if (const std::string why = SeasonBlocked(); !why.empty()) {
        g_season.status = why;
        return;
    }
    if (!force && now - g_season.askedAt < 60.0) return;
    g_season.askedAt = now;
    // The achievements the PC counted go with it (the server's points, rarity and ACHIEVEMENTS board count them).
    std::string claims;
    if (g && g->run && g->run->AchievementsCount())
        claims = rm::achievements::ClaimsJson(*g->run->AchievementCatalogue(), g->run->profile());
    g_season.stateCall = boardnet::Post(rm::season::kSeasonPath, rm::season::StateBody(g_boards.who, claims));
}

// A buy, an equip or a gift (one at a time).
bool SeasonAction(const std::string& kind, const std::string& item, const std::string& key, std::string body) {
    if (g_season.actionCall != 0 || !SeasonBlocked().empty()) return false;
    g_season.actionKind = kind;
    g_season.actionItem = item;
    g_season.actionKey = key;
    g_season.note.clear();
    g_season.actionCall = boardnet::Post(rm::season::kSeasonPath, body);
    RM_LOGI("season: %s %s", kind.c_str(), item.empty() ? "(off)" : item.c_str());
    return true;
}

// A player's look for the boards' rows and the run card: the own one, a known one, else asked for (none until it comes).
// A known one is asked again once it is kLooksStale old (it shows meanwhile).
std::shared_ptr<const namelook::Look> SeasonLookOf(const std::string& player) {
    if (player.empty() || !g_season.catalogue) return nullptr;
    if (player == g_boards.who.id) return g_season.own;
    const auto at = g_season.lookAskedAt.find(player);
    if (at == g_season.lookAskedAt.end() || Now() - at->second >= SeasonClient::kLooksStale) g_season.wanted.insert(player);
    const auto it = g_season.looks.find(player);
    return it != g_season.looks.end() ? it->second : nullptr;
}

// A look as the lobby carries it (rm::season::LookWire), resolved; none for a plain one.
std::shared_ptr<const namelook::Look> SeasonLookOfWire(const std::string& wire, std::string* player = nullptr) {
    if (wire.empty() || !g_season.catalogue) return nullptr;
    rm::season::Look look;
    std::string id;
    if (!rm::season::ParseLookWire(wire, &look, &id)) return nullptr;
    if (player) *player = id;
    auto resolved = std::make_shared<const namelook::Look>(namelook::Resolve(*g_season.catalogue, look));
    return resolved->Plain() ? nullptr : resolved;
}

// A profile card's lines for `player` (the run card): asked once per session.
const rm::season::ProfileCard* SeasonProfileOf(const std::string& player) {
    if (player.empty() || !g_season.catalogue) return nullptr;
    const auto it = g_season.profiles.find(player);
    if (it != g_season.profiles.end()) return &it->second;
    if (g_season.profileCall == 0 && !g_season.profileAsked.count(player) && Now() >= g_season.profileRetryAt) {
        g_season.profileAsked.insert(player);
        g_season.profilePlayer = player;
        g_season.profileCall = boardnet::Post(rm::season::kProfilePath, rm::season::ProfileBody(player));
    }
    return nullptr;
}

// CREDITS' supporters: asked when CREDITS opens, at most every ten minutes.
void AskSupporters(double now) {
    if (!g_season.catalogue || g_season.supportersCall != 0 || now - g_season.supportersAt < 600.0) return;
    g_season.supportersAt = now;
    g_season.supportersCall = boardnet::Post(rm::season::kSupportersPath, "{}");
}

// ACHIEVEMENTS' board waits for a state answer with achievements: a server from before them answers its kind with the
// season's BOUNTY, which would show as points. A player the state is not asked for (not registered, leaderboards off) asks
// it anyway.
bool AchievementsBoardWaits() {
    return !g_season.ach.reached && (g_season.achAbsent || SeasonBlocked().empty());
}

// The season boards (0 this season, 1 LIFETIME, 2 ACHIEVEMENTS): asked when LEADERBOARDS opens, at most every two minutes.
void AskSeasonBoards(double now) {
    if (!g_season.catalogue || !g_boards.loaded) return;
    for (int i = 0; i < seasonmenus::kSeasonBoards; ++i) {
        const auto k = static_cast<std::size_t>(i);
        if (i == seasonmenus::kSeasonAchievementsBoard && AchievementsBoardWaits()) {
            AskSeason(now);  // at most once a minute: the answer says whether the server has achievements
            continue;
        }
        if (g_season.boardCalls[k] != 0 || now - g_season.boardAt[k] < 120.0) continue;
        g_season.boardAt[k] = now;
        g_season.boardCalls[k] = boardnet::Post(rm::season::kBoardPath,
                                                rm::season::SeasonBoardKindBody(seasonmenus::kSeasonBoardKinds[i], g_boards.who.id, 50));
    }
}

// Submit's 201 answer: what the run paid (the run's end), and the state asked again.
void SeasonRunPaid(const std::string& runId, const std::string& body, double now) {
    const auto pay = rm::season::ParseRunPay(body);
    if (!pay) return;
    g_season.pays[runId] = *pay;
    RM_LOGI("season: run %s paid %s BOUNTY (%s%s%s)%s", runId.c_str(), rm::season::Amount(pay->amount).c_str(), pay->status.c_str(),
            pay->why.empty() ? "" : ", ", pay->why.c_str(), pay->contracts.empty() ? "" : ", a contract met");
    // A run held for a look on arrival (the Cheaters workshop: the server says why): its card now, not again from the notices.
    if (pay->status == "held" && pay->amount == 0 && !pay->why.empty()) ShowNotices({rm::season::Notice{runId, "held", pay->why}});
    if (pay->status != "none") {
        g_season.stateCall = 0;  // an answer under way is older than this pay
        AskSeason(now, true);
    }
}

// The run's end's "+84,200 BOUNTY" ("" none).
std::string SeasonPayLine(const std::string& runId) {
    const auto it = g_season.pays.find(runId);
    if (it == g_season.pays.end()) return {};
    const rm::season::RunPay& p = it->second;
    if (p.status == "paid" && p.amount > 0)
        return "+" + rm::season::Amount(p.amount) + " BOUNTY" + (p.contracts.empty() ? std::string() : ", A CONTRACT MET");
    if (p.status == "held" && p.amount == 0) return "HELD FOR A LOOK: NO BOUNTY UNTIL IT IS APPROVED";  // the Cheaters workshop
    if (p.status == "held") return "+" + rm::season::Amount(p.amount) + " BOUNTY, WAITING FOR A REVIEW";
    return {};
}

// The pinned goal's line and the share saved ("" none: no goal, or it is owned now): the run's end shows it.
std::string SeasonGoalLine(float* share) {
    if (share) *share = 0.0f;
    if (g_season.goal.empty() || !g_season.catalogue || !g_season.state || !g_season.state->in_season || g_season.state->Owns(g_season.goal))
        return {};
    const rm::season::Item* item = g_season.catalogue->Find(g_season.goal);
    const rm::season::ShopRow* row = nullptr;
    for (const rm::season::ShopRow& r : g_season.state->shop)
        if (r.item == g_season.goal) row = &r;
    if (item == nullptr || row == nullptr || row->price <= 0) return {};
    const std::int64_t have = std::min(g_season.state->balance, row->price);
    if (share) *share = static_cast<float>(static_cast<double>(have) / static_cast<double>(row->price));
    // The workshop's words: "Gold L.Hawk: 4.8M of 32M".
    return "GOAL: " + namelook::Caps(Plain(item->name)) + "  " + rm::season::Amount(have, true) + " OF " + rm::season::Amount(row->price, true) +
           (have >= row->price ? ", READY TO BUY" : "");
}

// An answer of the season's calls (DriveBoards hands each one here first); false when it isn't one.
bool SeasonTakes(const boardnet::Answer& a, double now) {
    if (a.id == 0) return false;
    if (a.id == g_season.stateCall) {
        g_season.stateCall = 0;
        rm::season::State s;
        std::string error;
        if (a.status == 200 && rm::season::ParseState(a.body, &s, &error)) {
            const bool changed = !g_season.state || g_season.state->balance != s.balance || g_season.state->linked != s.linked ||
                                 g_season.state->owned.size() != s.owned.size() || g_season.fresh == false;
            g_season.state = std::move(s);
            g_season.fresh = true;
            g_season.status.clear();
            SaveSeasonCache(a.body);
            SeasonAchievements(a.body);
            SeasonResolveOwn();
            // The boards' copy of the achievements' looks: sent once a session when they show none yet and this PC wears
            // some (looks worn before this version, or never sent); another PC of the wallet's stay until a wear here.
            if (g_season.state->pc && !g_season.pcChecked) {
                g_season.pcChecked = true;
                g_season.pcBoardsLast = PcLookForBoards();
                if (g_season.state->pc->Plain() && !g_season.pcBoardsLast.Plain()) g_season.pcDirty = true;
            }
            if (changed)
                RM_LOGI("season: %s, balance %s, held %s, %zu owned, %s, tag %s (%.1f s)",
                        g_season.state->in_season ? g_season.state->season_name.c_str() : "between seasons",
                        rm::season::Amount(g_season.state->balance).c_str(), rm::season::Amount(g_season.state->held).c_str(),
                        g_season.state->owned.size(), g_season.state->linked ? "Steam linked" : "not linked", g_season.state->tag.c_str(), a.seconds);
        } else {
            g_season.status = a.status == 0 ? "NO ANSWER FROM THE SERVER" : a.status == 404 ? "POST A RUN TO THE LEADERBOARDS FIRST"
                                                                                           : "THE SERVER SAID " + std::to_string(a.status);
            RM_LOGW("season: the state did not load: %d %s %.200s", a.status, a.error.c_str(), a.body.c_str());
        }
        return true;
    }
    if (a.id == g_season.actionCall) {
        g_season.actionCall = 0;
        const rm::season::Outcome outcome = rm::season::ActionOutcome(a.status, a.body);
        g_season.noteKey = g_season.actionKey;
        g_season.note = outcome == rm::season::Outcome::Done
                            ? (g_season.actionKind == "buy" ? "BOUGHT: IT'S IN YOUR WARDROBE." : g_season.actionKind == "gift" ? "GIVEN. THANK YOU." : "")
                            : rm::season::OutcomeText(outcome) + ".";
        RM_LOGI("season: %s %s: %d %.200s", g_season.actionKind.c_str(), g_season.actionItem.c_str(), a.status, a.body.c_str());
        if (outcome == rm::season::Outcome::NoSeason) {
            g_season.stateCall = 0;
            AskSeason(now, true);  // the shop shows BETWEEN SEASONS
        }
        if (outcome == rm::season::Outcome::Done) {
            if (g_season.actionKind == "buy") {
                // Bought is tried on no more: it is the player's now; a goal bought is met.
                g_season.tried = {};
                if (g_season.goal == g_season.actionItem) {
                    g_season.goal.clear();
                    SaveSeasonGoal();
                }
            }
            AskSeason(now, true);
        }
        return true;
    }
    if (a.id == g_season.pcCall) {
        g_season.pcCall = 0;
        const auto worn = a.status == 200 ? rm::season::ParseWearPc(a.body) : std::nullopt;
        if (worn) {
            if (g_season.state) g_season.state->pc = worn->pc;
            std::string refused;
            for (const std::string& r : worn->refused) refused += (refused.empty() ? "" : ", ") + r;
            RM_LOGI("season: the boards show your achievement looks: plate %s, title %s, badge %s, colour %s%s%s (%.1f s)",
                    worn->pc.plate.empty() ? "-" : worn->pc.plate.c_str(), worn->pc.title.empty() ? "-" : worn->pc.title.c_str(),
                    worn->pc.badge.empty() ? "-" : worn->pc.badge.c_str(), worn->pc.colour.empty() ? "-" : worn->pc.colour.c_str(),
                    refused.empty() ? "" : "; refused (not in your claims): ", refused.c_str(), a.seconds);
        } else {
            RM_LOGW("season: the boards did not take your achievement looks: %d %s %.200s", a.status, a.error.c_str(), a.body.c_str());
            if (a.status == 0 || a.status >= 500) {  // asked again in half a minute
                g_season.pcDirty = true;
                g_season.pcRetryAt = now + 30.0;
            }
        }
        return true;
    }
    if (a.id == g_season.linkCall) {
        g_season.linkCall = 0;
        g_season.link = a.status == 200 ? rm::season::ParseLink(a.body) : std::nullopt;
        g_season.linkStatus = g_season.link ? std::string() : a.status == 403 ? "THE SERVER REFUSED IT" : a.status == 0 ? "NO ANSWER FROM THE SERVER"
                                                                                                                         : "THE SERVER SAID " + std::to_string(a.status);
        RM_LOGI("season: Steam link code %s (%d)", g_season.link ? "made" : "not made", a.status);
        return true;
    }
    if (a.id == g_season.looksCall) {
        g_season.looksCall = 0;
        if (a.status != 200) {
            // Asked again in half a minute (one hiccup must not leave the names plain for the session).
            RM_LOGW("season: looks did not load: %d %.200s", a.status, a.body.c_str());
            for (const std::string& p : g_season.looksAsked) {
                g_season.lookAskedAt.erase(p);
                g_season.wanted.insert(p);
            }
            g_season.looksAsked.clear();
            g_season.looksRetryAt = now + 30.0;
            return true;
        }
        const auto looks = rm::season::ParseLooks(a.body);
        for (const std::string& p : g_season.looksAsked) {
            const auto it = looks.find(p);
            std::shared_ptr<const namelook::Look> resolved;
            if (it != looks.end() && g_season.catalogue) {
                auto r = std::make_shared<const namelook::Look>(namelook::Resolve(*g_season.catalogue, it->second));
                if (!r->Plain()) resolved = std::move(r);
            }
            g_season.looks[p] = resolved;
        }
        g_season.looksAsked.clear();
        return true;
    }
    if (a.id == g_season.profileCall) {
        g_season.profileCall = 0;
        if (const auto p = a.status == 200 ? rm::season::ParseProfileCard(a.body) : std::nullopt) {
            g_season.profiles[g_season.profilePlayer] = *p;
        } else if (a.status != 200) {
            g_season.profileAsked.erase(g_season.profilePlayer);  // asked again in half a minute
            g_season.profileRetryAt = now + 30.0;
        }
        return true;
    }
    if (a.id == g_season.supportersCall) {
        g_season.supportersCall = 0;
        if (a.status == 200) g_season.supporters = rm::season::ParseSupporters(a.body);
        return true;
    }
    if (a.id == g_season.noticesCall) {
        g_season.noticesCall = 0;
        if (a.status == 200) {
            ShowNotices(rm::season::ParseNotices(a.body));
        } else if (a.status != 404) {
            RM_LOGI("season: notices: answer %d", a.status);  // a server without the function answers 404: nothing to say
        }
        return true;
    }
    for (std::size_t i = 0; i < g_season.boardCalls.size(); ++i) {
        if (a.id != g_season.boardCalls[i]) continue;
        g_season.boardCalls[i] = 0;
        if (a.status == 200) {
            g_season.boards[i] = rm::season::ParseSeasonBoard(a.body);
            g_season.boardError[i].clear();
            g_season.boardLoaded[i] = true;
            for (const auto& r : g_season.boards[i]) SeasonLookOf(r.player);  // their looks too
        } else {
            g_season.boardError[i] = a.status == 0 ? a.error : "answer " + std::to_string(a.status);
        }
        return true;
    }
    return false;
}

// Each tick from DriveBoards: the looks asked for, the Steam link's wait, this player's look in the lobby, the partner's.
void DriveSeason(double now) {
    if (!g_season.catalogue) return;
    // The Cheaters workshop's notices: in the menus, every ten minutes.
    if (g_season.noticesCall == 0 && !g->match.inMatch && now - g_season.noticesAt >= 600.0 && SeasonBlocked().empty()) {
        g_season.noticesAt = now;
        g_season.noticesCall = boardnet::Post(rm::season::kNoticesPath, rm::season::NoticesBody(g_boards.who));
    }
    // The looks of the rows shown (at most 100 a call).
    if (g_season.looksCall == 0 && !g_season.wanted.empty() && now >= g_season.looksRetryAt) {
        g_season.looksAsked.clear();
        for (const std::string& p : g_season.wanted) {
            if (g_season.looksAsked.size() >= 100) break;
            g_season.looksAsked.push_back(p);
        }
        for (const std::string& p : g_season.looksAsked) {
            g_season.wanted.erase(p);
            g_season.lookAskedAt[p] = now;
        }
        g_season.looksCall = boardnet::Post(rm::season::kLooksPath, rm::season::LooksBody(g_season.looksAsked));
    }
    // The achievements' looks for the boards (wear_pc): after a wear, or when this session's first state showed others; only
    // to a server whose state answers `pc` (this session's), with the claims that give them.
    if (g_season.pcDirty && g_season.pcCall == 0 && now >= g_season.pcRetryAt && g_season.fresh && g_season.state && g_season.state->pc &&
        SeasonBlocked().empty()) {
        g_season.pcDirty = false;
        g_season.pcSending = PcLookForBoards();
        if (g_season.pcSending != *g_season.state->pc) {
            std::string claims;
            if (g && g->run && g->run->AchievementsCount())
                claims = rm::achievements::ClaimsJson(*g->run->AchievementCatalogue(), g->run->profile());
            g_season.pcCall = boardnet::Post(rm::season::kSeasonPath, rm::season::WearPcBody(g_boards.who, g_season.pcSending, claims));
        }
    }
    // The Steam link's screen waits for Steam's answer: the state every four seconds until it says linked.
    if (nativemenu::IsShowing(nativemenu::ScreenId::SteamLink) && g_season.state && !g_season.state->linked && !SteamLinkExpired() &&
        now - g_season.askedAt >= 4.0)
        AskSeason(now, true);
    // This player's look in the lobby (online_sessions publishes it with the pick).
    // The gun finishes worn go with it (developer mode's too, with no season: the partner's PC paints them as here).
    // The achievements' looks go with it (the PC counts them: the lobby, Browse Hosts and the partner's HUD show them; the
    // boards have them from wear_pc; an older partner drops the ids it doesn't know).
    SeasonResolveShown();
    std::string wire;
    const rm::season::Look& worn = g_season.shownLook;
    // A plain look goes too when this player posts to the boards (2026-12-21, the workshop's L): its "i=" names their
    // leaderboards id, the partner's record of an online run names it (the CO-OP board's pair).
    const bool posts = g_boards.loaded && !g_boards.unlocked && g_boards.who.enabled && rm::season::PlayerIdText(g_boards.who.id);
    if ((g_season.state && g_season.state->in_season) || !worn.finishes.empty() || !g_season.pcLook.Plain() || !g_season.crateLook.Plain() || posts)
        wire = rm::season::LookWire(worn, g_boards.who.id);
    online_sessions::SetLocalLook(wire);
    // The partner's, once each change; their tag and name stay for X's gift after the run.
    if (const std::string theirs = online_sessions::PartnerLook(); theirs != g_season.partnerWire) {
        g_season.partnerWire = theirs;
        std::string id;
        g_season.partner = SeasonLookOfWire(theirs, &id);
        // The record's partner; this player's own id when both seats are theirs (one leaderboards file on both PCs: the
        // Online leaderboards workshop, 2026-12-24, "count it": one row, the name once).
        g_season.partnerLookId = id;
        if (!id.empty() && id == g_boards.who.id) RM_LOGI("season: the partner's look has this player's own leaderboards id: both seats are theirs");
        rm::season::Look look;
        g_season.partnerLook = !theirs.empty() && rm::season::ParseLookWire(theirs, &look, nullptr) ? rm::season::Known(*g_season.catalogue, look)
                                                                                                   : rm::season::Look{};
        if (!g_season.partnerLook.finishes.empty()) {
            std::string list;
            for (const std::string& f : g_season.partnerLook.finishes) list += (list.empty() ? "" : ", ") + f;
            RM_LOGI("season: the partner wears gun finish(es) %s (painted here from this PC's own guns)", list.c_str());
        }
        if (!id.empty() && id != g_boards.who.id) {
            g_season.partnerPlayer = id;
            g_season.partnerName = sendlogs::DecodeName(online_sessions::PartnerName());
            if (g_season.partnerName.empty()) g_season.partnerName = "your partner";
        }
        RM_LOGI("season: the partner's look %s", g_season.partner ? theirs.c_str() : "plain");
    }
}

// ---- the menus ----------------------------------------------------------------------------------------------------------

// The SHOP's SEASON and WARDROBE rows and their card (season_menus.h), after the Credits' rows (`first`: their count).
seasonmenus::ShopParts SeasonShopParts() {
    seasonmenus::ShopInputs in;
    in.catalogue = g_season.catalogue ? &*g_season.catalogue : nullptr;
    in.state = g_season.state ? &*g_season.state : nullptr;
    in.status = g_season.status.empty() && g_season.stateCall != 0 ? std::string("ASKING THE SERVER") : g_season.status;
    in.fresh = g_season.fresh;
    in.now = SeasonNow();
    in.name = g_boards.loaded ? Plain(g_boards.who.name) : std::string();
    in.tried = g_season.tried;
    in.tryOn = g_season.tryOn;
    in.partnerName = g_season.partnerName;
    in.partnerPlayer = g_season.partnerPlayer;
    in.note = g_season.note;
    in.noteKey = g_season.noteKey;
    in.goal = g_season.goal;
    in.developer = SeasonDeveloper();
    if (in.developer) in.devFinishes = g_season.devFinishes;  // worn only in developer mode
    // The achievements' looks: the ones earned (developer mode: every one, the rest DEV), and what is worn of them.
    if (g && g->run && g->run->AchievementCatalogue() != nullptr) {
        const rm::achievements::Catalogue& cat = *g->run->AchievementCatalogue();
        std::set<std::string> had;
        for (const rm::looks::Owned& o : rm::looks::OwnedBy(cat, g->run->profile())) {
            had.insert(o.item);
            in.achLooks.push_back({o.item, o.from, false});
        }
        if (in.developer)
            for (const rm::season::Item& it : rm::looks::Items(cat))
                if (!had.count(it.id)) in.achLooks.push_back({it.id, it.about.substr(0, it.about.find(':')), true});
        in.pcWorn = AchievementLookWorn();
    }
    // The Credits crates' name looks (crates_state.inc): the ones drawn (every one in developer mode and the unlocked package), worn
    // where the achievements' are, never on the boards.
    if (g_crates.cat && g && g->run) {
        const rm::CratesRecord& rec = g->run->profile().crates;
        const bool all = CratesEverything();
        for (const rm::crates::Look& l : g_crates.cat->looks) {
            if (!all && rec.looks.count(l.item.id) == 0) continue;
            seasonmenus::ShopInputs::AchievementLook look{l.item.id, CrateLookFrom(l.item.id), false};
            look.crate = true;
            look.rarity = cratemenus::RarityArgb(l.rarity) & 0xFFFFFFu;
            in.achLooks.push_back(std::move(look));
        }
        in.pcWorn = rm::looks::Combined(in.pcWorn, CrateLookWorn());
    }
    in.newLooks = g_season.wardrobeFresh;
    return seasonmenus::SeasonShopItems(in, Plain);
}

// The card the overlay draws the SEASON rows with, by the whole screen's items (`first`: the rows before the season's).
std::shared_ptr<const nativemenu::SeasonShop> SeasonShopCard(const seasonmenus::ShopParts& parts, std::size_t first, std::size_t total) {
    if (!g_season.catalogue) return nullptr;
    auto card = std::make_shared<nativemenu::SeasonShop>();
    card->name = g_boards.loaded ? Plain(g_boards.who.name) : std::string();
    card->bounty = g_season.state ? g_season.state->balance : -1;
    card->line = g_season.state ? rm::season::SeasonLine(*g_season.state, SeasonNow()) : std::string();
    card->looks.assign(total, nullptr);
    card->prices.assign(total, -1);
    card->gifts.assign(total, false);
    card->rarity.assign(total, 0u);
    card->goals.assign(total, -1.0f);
    card->pins.assign(total, false);
    for (std::size_t i = 0; i < parts.items.size() && first + i < total; ++i) {
        if (i < parts.rarity.size()) card->rarity[first + i] = parts.rarity[i];
        if (i < parts.goals.size()) card->goals[first + i] = parts.goals[i];
        if (i < parts.pins.size()) card->pins[first + i] = parts.pins[i];
        if (!parts.looks[i].Plain()) {
            rm::season::Look look = parts.looks[i];
            if (g_season.state) look.tier = g_season.state->tier;
            card->looks[first + i] = std::make_shared<const namelook::Look>(namelook::Resolve(*g_season.catalogue, look));
        }
        card->prices[first + i] = parts.prices[i];
        card->gifts[first + i] = i < parts.gifts.size() && parts.gifts[i];
    }
    card->tryOn = g_season.tryOn;
    card->linked = g_season.state && g_season.state->linked;
    if (!g_season.partnerPlayer.empty()) card->give = "Give to " + g_season.partnerName;
    return card;
}

// A to-clipboard copy (MOD SETTINGS' SEASON TAG).
bool CopyToClipboard(const std::string& text) {
    if (!OpenClipboard(nullptr)) return false;
    EmptyClipboard();
    bool ok = false;
    if (HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, text.size() + 1)) {
        if (void* p = GlobalLock(mem)) {
            std::memcpy(p, text.c_str(), text.size() + 1);
            GlobalUnlock(mem);
            ok = SetClipboardData(CF_TEXT, mem) != nullptr;
        }
        if (!ok) GlobalFree(mem);
    }
    CloseClipboard();
    return ok;
}

// MOD SETTINGS' STEAM LINK screen's card.
std::shared_ptr<const nativemenu::SteamLinkCard> SteamLinkCardNow() {
    if (SteamLinkExpired()) {
        auto gone = std::make_shared<nativemenu::SteamLinkCard>();
        gone->state = "THE CODE RAN OUT";
        gone->line = "Codes last ten minutes. Press Y for a new one.";
        return gone;
    }
    auto card = std::make_shared<nativemenu::SteamLinkCard>();
    card->linked = g_season.state && g_season.state->linked;
    if (card->linked) {
        card->state = "LINKED";
        card->line = "Your season wallet is your Steam account's now. Sign in with the same Steam account on your Deck or another PC and link it there too: they share one BOUNTY and one wardrobe.";
        return card;
    }
    if (g_season.link) {
        card->url = g_season.link->url;
        card->code = g_season.link->code;
        card->qr = rm::season::QrModules(card->url, &card->qrSize);
        card->state = "WAITING FOR STEAM";
        card->line = "Scan the code with your phone (or press A to open it in this PC's browser), then sign in on Steam's own page. "
                     "Steam tells the server who you are: your password never reaches the mod. This screen sees it once it is done. The code lasts ten minutes (Y: a new one).";
    } else {
        card->state = g_season.linkStatus.empty() ? std::string("ASKING THE SERVER") : g_season.linkStatus;
        card->line = "The server makes a code for this install's link.";
    }
    return card;
}

// A new link code (the screen opening, or its Y).
void AskSteamLink(double now) {
    if (g_season.linkCall != 0 || !SeasonBlocked().empty() || now - g_season.linkAskedAt < 2.0) return;
    g_season.linkAskedAt = now;
    g_season.link.reset();
    g_season.linkStatus.clear();
    g_season.linkCall = boardnet::Post(rm::season::kSeasonPath, rm::season::LinkBody(g_boards.who));
}

// The SHOP's A on a SEASON or WARDROBE row: a SEASON tile is bought (it is the server's to say yes), a WARDROBE row worn or
// taken off. The outcome comes back on the row's help (g_season.note).
nativemenu::Decision SeasonDecide(const std::string& key, const std::string& itemId) {
    using nativemenu::Outcome;
    nativemenu::Decision d;
    d.focus = key;
    const rm::season::Item* item = g_season.catalogue ? g_season.catalogue->Find(itemId) : nullptr;
    const auto say = [&](std::string note) {
        g_season.note = std::move(note);
        g_season.noteKey = key;
        d.outcome = Outcome::Refresh;
    };
    // A Credits crate's name look (crates_state.inc): worn on this PC as an achievement's is, in its place in the slot; never on the
    // boards (they show the season's and the achievements').
    if (key.rfind(seasonmenus::kWearKey, 0) == 0 && g_crates.cat && rm::crates::IsLookId(itemId) && g && g->run) {
        const auto slot = g->run->WearCrateLook(*g_crates.cat, itemId, CratesEverything());
        if (!slot) {
            d.outcome = Outcome::Denied;
            return d;
        }
        const bool on = LookSlot(CrateLookWorn(), *slot) == itemId;
        if (on && !LookSlot(AchievementLookWorn(), *slot).empty()) g->run->ClearAchievementLook(*slot);
        AchievementLooksChanged();
        RM_LOGI("crates: %s %s", on ? "wears" : "takes off", itemId.c_str());
        say(on ? "WEARING IT: THE LOBBY, BROWSE HOSTS, YOUR PARTNER'S HUD AND THE RUN'S END SHOW IT." : "TAKEN OFF.");
        return d;
    }
    // An achievement's look (rm/achievement_looks.h): this PC wears it, no server call; it shows over a season item worn in
    // its slot (one look a slot where the player plays), which stays on the server for the boards and shows again once the
    // achievement's comes off. In and out of a season.
    if (key.rfind(seasonmenus::kWearKey, 0) == 0 && g && g->run && g->run->AchievementCatalogue() != nullptr &&
        rm::looks::IsLook(*g->run->AchievementCatalogue(), itemId)) {
        const auto slot = g->run->WearAchievementLook(itemId, AchievementLooksEverything());
        if (!slot) {
            d.outcome = Outcome::Denied;
            return d;
        }
        const bool on = LookSlot(AchievementLookWorn(), *slot) == itemId;
        if (on) g->run->ClearCrateLook(*slot);  // a crate's look in that slot comes off
        AchievementLooksChanged();
        say(on ? "WEARING IT: THE BOARDS, THE LOBBY, BROWSE HOSTS, YOUR PARTNER'S HUD AND THE RUN'S END SHOW IT." : "TAKEN OFF.");
        return d;
    }
    // A gun finish in the WARDROBE in developer mode: worn on this PC without the server (one a gun), when it isn't owned or is
    // worn so now. An owned one goes to the server, and a developer finish on its gun comes off.
    if (item != nullptr && item->kind == rm::season::Kind::Finish && key.rfind(seasonmenus::kWearKey, 0) == 0 && SeasonDeveloper()) {
        const bool owned = g_season.state && g_season.state->in_season && g_season.state->Owns(itemId);
        auto& dev = g_season.devFinishes;
        const bool devWorn = std::find(dev.begin(), dev.end(), itemId) != dev.end();
        const auto onGun = [&](const std::string& f) {
            const rm::season::Item* it = g_season.catalogue->Find(f);
            return it == nullptr || it->gun == item->gun;
        };
        if (!owned || devWorn) {
            dev.erase(std::remove_if(dev.begin(), dev.end(), onGun), dev.end());
            if (!devWorn) dev.push_back(itemId);
            // A crate finish on the gun comes off (one finish a gun).
            if (const rm::season::GunDef* gunDef = devWorn ? nullptr : g_season.catalogue->FindGun(item->gun)) TakeCrateDropOff(gunDef->item);
            WriteSeasonLines(g_season.devFile, dev);
            RM_LOGI("season: developer mode %s gun finish %s", devWorn ? "takes off" : "wears", itemId.c_str());
            say(devWorn ? "TAKEN OFF (DEVELOPER MODE). FROM THE NEXT ARENA." : "WEARING IT (DEVELOPER MODE). FROM THE NEXT ARENA.");
            return d;
        }
        if (std::any_of(dev.begin(), dev.end(), onGun)) {
            dev.erase(std::remove_if(dev.begin(), dev.end(), onGun), dev.end());
            WriteSeasonLines(g_season.devFile, dev);
        }
    }
    if (item == nullptr || !g_season.state || !g_season.state->in_season) {
        d.outcome = Outcome::Denied;
        return d;
    }
    if (const std::string why = SeasonBlocked(); !why.empty()) {
        say(why + ".");
        return d;
    }
    if (g_season.actionCall != 0) {
        say("WAIT FOR THE LAST ONE TO GO THROUGH.");
        return d;
    }
    if (key.rfind(seasonmenus::kItemKey, 0) == 0) {
        const rm::season::State& s = *g_season.state;
        const rm::season::ShopRow* row = nullptr;
        for (const rm::season::ShopRow& r : s.shop)
            if (r.item == itemId) row = &r;
        if (row != nullptr && !rm::season::OnSale(row->from, SeasonNow())) {
            say("ON SALE FROM " + rm::season::DayMonth(row->from) + ": THE SEASON'S NEXT DROP.");
            return d;
        }
        if (row == nullptr || s.Owns(itemId) || row->price > s.balance) {
            d.outcome = Outcome::Denied;
            return d;
        }
        if (!s.linked) {
            say("LINK YOUR STEAM ACCOUNT FIRST: MOD SETTINGS, STEAM LINK.");
            return d;
        }
        SeasonAction("buy", itemId, key, rm::season::BuyBody(g_boards.who, itemId));
        say("BUYING...");
        return d;
    }
    // WARDROBE: wear it, or take off the one worn (a gun finish: the one on its gun).
    const rm::season::Look& worn = g_season.state->look;
    if (item->kind == rm::season::Kind::Finish) {
        if (!g_season.state->Owns(itemId)) {
            d.outcome = Outcome::Denied;
            return d;
        }
        // A crate's finish on the gun covers the season's: this puts the season's on again (the crate's comes off).
        const rm::season::GunDef* gunDef = g_season.catalogue->FindGun(item->gun);
        const bool onAlready = rm::season::FinishOn(*g_season.catalogue, worn, item->gun) == itemId;
        if (gunDef != nullptr && TakeCrateDropOff(gunDef->item) && onAlready) {
            say("WEARING IT. FROM THE NEXT ARENA.");
            return d;
        }
        const std::string put = onAlready ? std::string() : itemId;
        SeasonAction("equip", put, key, rm::season::EquipFinishBody(g_boards.who, item->gun, put));
        say(put.empty() ? "TAKING IT OFF..." : "PUTTING IT ON... FROM THE NEXT ARENA.");
        return d;
    }
    const std::string& now = item->kind == rm::season::Kind::Plate   ? worn.plate
                             : item->kind == rm::season::Kind::Title ? worn.title
                             : item->kind == rm::season::Kind::Badge ? worn.badge
                                                                     : worn.colour;
    if (item->kind == rm::season::Kind::Album || item->kind == rm::season::Kind::Set || !g_season.state->Owns(itemId)) {
        d.outcome = Outcome::Denied;
        return d;
    }
    // Worn over by an achievement's or a crate's look in its slot: this puts the season's on again (that one comes off).
    const bool coveredByPc = !LookSlot(AchievementLookWorn(), item->kind).empty() || !LookSlot(CrateLookWorn(), item->kind).empty();
    const std::string put = now == itemId && !coveredByPc ? std::string() : itemId;
    if (!put.empty() && coveredByPc && g && g->run) {
        g->run->ClearAchievementLook(item->kind);
        g->run->ClearCrateLook(item->kind);
        AchievementLooksChanged();
    }
    if (put == now) {
        say("WEARING IT.");
        return d;
    }
    SeasonAction("equip", put, key, rm::season::EquipBody(g_boards.who, item->kind, put));
    say(put.empty() ? "TAKING IT OFF..." : "PUTTING IT ON...");
    return d;
}

// The SHOP's Y (try it on: the larger view with the boards' row and the partner's HUD; again: close) and X on a SEASON or
// FINISHES tile: outside the try-on it pins the tile as the goal (again: unpins it), inside it gives it to the last partner
// (pressed twice: qp-gift).
nativemenu::Decision SeasonPress(const std::string& button, const std::string& key, const std::string& itemId) {
    using nativemenu::Outcome;
    nativemenu::Decision d;
    d.focus = key;
    const rm::season::Item* item = g_season.catalogue ? g_season.catalogue->Find(itemId) : nullptr;
    if (item == nullptr || !g_season.state || !g_season.state->in_season) {
        d.outcome = Outcome::Denied;
        return d;
    }
    const bool shopRow = key.rfind(seasonmenus::kItemKey, 0) == 0;
    if (button == "Y") {
        if (g_season.tryOn) {
            g_season.tryOn = false;
            g_season.tried = {};
        } else {
            g_season.tryOn = true;
            g_season.tried = shopRow ? namelook::Wearing(*g_season.catalogue, {}, itemId) : rm::season::Look{};
        }
        d.outcome = Outcome::Refresh;
        return d;
    }
    if (button == "X" && shopRow && !g_season.tryOn) {
        const rm::season::State& s = *g_season.state;
        std::int64_t price = -1;
        for (const rm::season::ShopRow& r : s.shop)
            if (r.item == itemId) price = r.price;
        if (s.Owns(itemId) || price <= 0) {
            d.outcome = Outcome::Denied;
            return d;
        }
        const bool unpin = g_season.goal == itemId;
        g_season.goal = unpin ? std::string() : itemId;
        SaveSeasonGoal();
        RM_LOGI("season: goal %s", unpin ? "unpinned" : itemId.c_str());
        g_season.noteKey = key;
        g_season.note = unpin ? "GOAL UNPINNED." : "YOUR GOAL: ITS BAR FILLS AS YOUR RUNS PAY.";
        d.outcome = Outcome::Refresh;
        return d;
    }
    if (button != "X" || !shopRow || g_season.partnerPlayer.empty() || item->kind == rm::season::Kind::Set) {
        d.outcome = Outcome::Denied;
        return d;
    }
    d.outcome = Outcome::Refresh;
    g_season.noteKey = key;
    const rm::season::State& s = *g_season.state;
    std::int64_t price = -1;
    for (const rm::season::ShopRow& r : s.shop)
        if (r.item == itemId) price = r.price;
    bool soon = false;
    for (const rm::season::ShopRow& r : s.shop)
        if (r.item == itemId) soon = !rm::season::OnSale(r.from, SeasonNow());
    if (const std::string why = SeasonBlocked(); !why.empty()) {
        g_season.note = why + ".";
    } else if (soon) {
        g_season.note = "NOT ON SALE YET: IT CAN BE GIVEN FROM ITS DROP.";
    } else if (!s.linked) {
        g_season.note = "LINK YOUR STEAM ACCOUNT FIRST: MOD SETTINGS, STEAM LINK.";
    } else if (price < 0) {
        g_season.note = "NOT ON SALE.";
    } else if (price > s.balance) {
        g_season.note = "NOT ENOUGH BOUNTY.";
    } else if (s.gifts_left <= 0) {
        g_season.note = "NO GIFTS LEFT TODAY.";
    } else if (g_season.actionCall != 0) {
        g_season.note = "WAIT FOR THE LAST ONE TO GO THROUGH.";
    } else if (g_season.giftArmed != itemId || Now() - g_season.giftArmedAt >= 5.0) {
        g_season.giftArmed = itemId;
        g_season.giftArmedAt = Now();
        g_season.note = "PRESS X AGAIN TO GIVE IT TO " + namelook::Caps(Plain(g_season.partnerName)) + " FOR " + seasonmenus::BountyText(price) + ".";
    } else {
        g_season.giftArmed.clear();
        SeasonAction("gift", itemId, key, rm::season::GiftBody(g_boards.who, itemId, g_season.partnerPlayer));
        g_season.noteKey = key;
        g_season.note = "GIVING...";
    }
    return d;
}

// The albums the season's wallet owns (an album item: configs/music.json's id), for OwnedAlbums.
void AddSeasonAlbums(rm::StringSet& owned) {
    if (!g_season.catalogue || !g_season.state) return;
    for (const rm::season::Owned& o : g_season.state->owned) {
        const rm::season::Item* item = g_season.catalogue->Find(o.item);
        if (item != nullptr && item->kind == rm::season::Kind::Album && !item->album.empty()) owned.insert(item->album);
    }
}

// ---- LEADERBOARDS ---------------------------------------------------------------------------------------------------

// The player id of a board row's key ("lb/<tab>/<player>"; "run/<player>"; an online pair's "<host>+<partner>": the host's,
// whose look the row wears); "" none.
std::string SeasonPlayerOfKey(const std::string& key) {
    std::string who;
    if (key.rfind("run/", 0) == 0) {
        who = key.substr(4);
    } else if (key.rfind("lb/", 0) == 0) {
        const auto slash = key.find('/', 3);
        if (slash != std::string::npos) who = key.substr(slash + 1);
    }
    return who.substr(0, who.find('+'));
}

// The boards' rows wear their players' looks (flex-boards), and the season's two boards follow the others (qp-board).
void DressBoards(boardmenus::BoardScreenParts& parts) {
    if (!g_season.catalogue || !parts.table) return;
    for (std::size_t i = 0; i < parts.items.size() && i < parts.table->rows.size(); ++i) {
        nativemenu::BoardTable::Row& row = parts.table->rows[i];
        if (row.entry) row.look = SeasonLookOf(SeasonPlayerOfKey(parts.items[i].key));
    }
    if (!g_boards.loaded || g_boards.unlocked) return;
    std::array<seasonmenus::SeasonBoardInput, seasonmenus::kSeasonBoards> boards;
    for (std::size_t k = 0; k < boards.size(); ++k) {
        if (g_season.boardLoaded[k]) boards[k].rows = &g_season.boards[k];
        else boards[k].error = g_season.boardError[k];
        if (static_cast<int>(k) == seasonmenus::kSeasonAchievementsBoard && AchievementsBoardWaits()) {
            boards[k].rows = nullptr;  // an older server's answer (asked before the state said so): BOUNTY, not points
            boards[k].error = g_season.achAbsent ? std::string("the season server has no achievements yet")
                              : g_season.stateCall != 0 ? std::string()  // LOADING while it is asked
                                                         : g_season.status;
        }
    }
    seasonmenus::AddSeasonBoards(parts.items, *parts.table, static_cast<int>(g_boards.tabs.size()), boards,
                                 g_season.state ? &*g_season.state : nullptr, SeasonNow(), g_boards.who.id, Plain,
                                 [](const std::string& player) { return SeasonLookOf(player); });
}

// A season board's placeholder pressed: asked again. False: `tab` is not one of the season's.
bool SeasonBoardAgain(int tab) {
    const int k = tab - static_cast<int>(g_boards.tabs.size());
    if (k < 0 || k >= seasonmenus::kSeasonBoards || !g_season.catalogue) return false;
    const auto i = static_cast<std::size_t>(k);
    if (k == seasonmenus::kSeasonAchievementsBoard && AchievementsBoardWaits()) AskSeason(Now(), true);  // the state first
    if (g_season.boardCalls[i] == 0) {
        g_season.boardAt[i] = -1.0e9;
        AskSeasonBoards(Now());
    }
    return true;
}

// The run card: the player's look, their LIFETIME BOUNTY and their seasons (flex-profile, qp-history). The profile is asked
// for the runs near the one opened only (each one call).
void DressRunCards(boardmenus::RunCardParts& parts, const std::string& openPlayer) {
    if (!g_season.catalogue || !parts.runs) return;
    std::size_t open = 0;
    for (std::size_t i = 0; i < parts.items.size(); ++i)
        if (parts.items[i].key == "run/" + openPlayer) open = i;  // openPlayer: the row's key part (a pair's both)
    for (std::size_t i = 0; i < parts.items.size() && i < parts.runs->size(); ++i) {
        const std::string player = SeasonPlayerOfKey(parts.items[i].key);
        nativemenu::BoardRun& run = (*parts.runs)[i];
        run.look = SeasonLookOf(player);
        const bool closeBy = (i > open ? i - open : open - i) <= 2;
        const auto known = g_season.profiles.find(player);
        const rm::season::ProfileCard* p = known != g_season.profiles.end() ? &known->second : closeBy ? SeasonProfileOf(player) : nullptr;
        if (p == nullptr) continue;
        run.totals.push_back({"LIFETIME", seasonmenus::BountyText(p->lifetime)});
        const std::vector<std::string> marks = seasonmenus::SeasonMarks(*p);
        std::string seasons;
        for (const std::string& m : marks) seasons += (seasons.empty() ? "" : ", ") + m;
        if (!seasons.empty()) run.totals.push_back({"SEASONS", seasons});
        if (p->points > 0) run.totals.push_back({"ACHIEVEMENTS", rm::season::Amount(p->points) + " POINTS"});
    }
}
