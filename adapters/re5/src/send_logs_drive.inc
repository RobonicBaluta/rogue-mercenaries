// ---- Test builds: the TEST BUILD and TESTS rows, the first time's card, and the logs sent (included by mod.cpp) -----------
// The user's picks in the Online: What's Next workshop (2026-12-09):
//   T1 "beta": closed-beta packages turn on bosses and champion fights for the host's online runs; ONLINE CO-OP's TEST
//      BUILD row switches them off, and the guest gets the host's choice from the lobby. Public packages: off. (More enemy
//      types came with them too until 2026-12-09; now every host has them.)
//   T2 "upload": one press (SEND LOGS NOW) sends the bug report's ZIP to the mod's developer; LOGS SENT and a short code.
//   T3 "auto": every online session's logs and every crash's go without asking; a notice the first time, an off switch in
//      MOD SETTINGS (SEND LOGS).
//   T4 "card": ONLINE CO-OP's TESTS lists this version's online checks; each marked WORKED, DIDN'T or NOT TRIED, the marks
//      going with the next logs.
// None of it in a public package (Settings::TestBuild: adapter.json's "test_build", or developer_mode). The packing, the
// outbox and the network are send_logs_net.cpp's (a thread of their own); what is packed and how it is cut, send_logs.h; the
// checks and their marks, test_checks.h. Here: the game thread's side, and the rows the Rogue menus show for it (Model's
// Build, Decide and Press pass through TestBuildScreen, TestBuildDecide and TestBuildPress first).

struct SendLogsState {
    bool started = false;     // the first tick of a test build ran (its files read, the start's check queued)
    bool noticeSeen = false;  // the first time's card was shown: nothing automatic goes before it
    std::string blockedDay;   // a 429's UTC day: nothing more goes that day
    std::string lastCode;     // the last upload's code (SEND LOGS NOW's detail)
    std::string install;      // install_id.txt
    testchecks::Sheet sheet;  // configs/tests.json (no file: no checks)
    testchecks::Marks marks;  // test_marks.json
    sendlogs::SessionWatch watch;
    std::uint64_t lastLobby = 0;  // the session's Steam lobby as last read (it can read 0 while a map loads)
    bool menus = false;       // at the menus (no fight) last tick
    double menusSince = 0.0;
    bool wantFlush = false;   // the outbox goes at the next quiet moment in the menus
    bool failureShown = false;  // an automatic upload's failure said once a start (the button's always)
    std::uint64_t chipLobby = 0;  // the lobby whose host's TEST BUILD was logged
    onlinetry::Watch tries;       // an online try, the flow's start until it is off 10 s (online_try.h): its own upload
    onlinetry::Gate tryGate;      // which tries go, this start's (onlinetry::kMaxPerStart at most, no repeats)
    int triesSeen = 0;            // this start's
    std::uint32_t tryWritten = 0;  // the notes' revision last kept in the session file
};
SendLogsState g_sendLogs;

constexpr char kTestRowPrefix[] = "testbuild:";
constexpr char kTestRowOnline[] = "testbuild:online";     // ONLINE CO-OP: TEST BUILD < ON / OFF >
constexpr char kTestRowTests[] = "testbuild:tests";       // ONLINE CO-OP: TESTS
constexpr char kTestRowSendLogs[] = "testbuild:sendlogs"; // MOD SETTINGS: SEND LOGS < AUTO / OFF >
constexpr char kTestRowSendNow[] = "testbuild:sendnow";   // MOD SETTINGS and the RUN card: SEND LOGS NOW
constexpr char kTestRowGuide[] = "testbuild:guide";       // MOD SETTINGS: TEST GUIDE < ON / OFF > (T5 "ingame", test_guide.inc)
constexpr char kTestsCheckKey[] = "tests/";               // TESTS: a check's row ("tests/<id>")
constexpr char kTestsBackKey[] = "tests:back";

bool TestBuild() { return g->settings.TestBuild(); }
bool TestBuildRow(const nativemenu::Item& item) { return item.key.rfind(kTestRowPrefix, 0) == 0; }

std::filesystem::path SendLogsFile(const wchar_t* name) { return g->paths.dataDir / name; }

std::string ReadSmallFile(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return {};
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// A small file written whole (a temporary beside it, then renamed over it), as the leaderboards' identity is.
bool WriteSmallFile(const std::filesystem::path& p, const std::string& text) {
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    std::filesystem::path temp = p;
    temp += L".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << text;
        if (!out) return false;
    }
    std::filesystem::rename(temp, p, ec);
    if (ec) RM_LOGW("send logs: could not save %s (%s)", rm::PathText(p).c_str(), ec.message().c_str());
    return !ec;
}

void SaveSendLogsState() {
    const nlohmann::json json = {{"notice_seen", g_sendLogs.noticeSeen}, {"blocked_day", g_sendLogs.blockedDay}, {"last_code", g_sendLogs.lastCode}};
    WriteSmallFile(SendLogsFile(L"send_logs.json"), json.dump(2) + "\n");
}

void SaveTestMarks() { WriteSmallFile(SendLogsFile(L"test_marks.json"), testchecks::MarksJson(g_sendLogs.marks).dump(2) + "\n"); }

std::string UtcDay() { return sendlogs::IsoTime(static_cast<std::int64_t>(std::time(nullptr)), true); }

// The Windows user names to take out of the paths (the user's decision: "the Windows user name in paths becomes USER"): the
// profile folder's own, and the account's when it differs.
std::vector<std::string> WindowsUserNames() {
    std::vector<std::string> names;
    const auto env = [](const wchar_t* name) {
        wchar_t buffer[512];
        const DWORD n = GetEnvironmentVariableW(name, buffer, static_cast<DWORD>(std::size(buffer)));
        return n > 0 && n < std::size(buffer) ? rm::PathText(std::filesystem::path(std::wstring(buffer, n))) : std::string();
    };
    if (std::string user = sendlogs::UserFromProfile(env(L"USERPROFILE")); !user.empty()) names.push_back(std::move(user));
    if (std::string user = env(L"USERNAME"); !user.empty() && std::find(names.begin(), names.end(), user) == names.end())
        names.push_back(std::move(user));
    // The profile folder's 8.3 name too (C:\Users\JOHNSM~1\AppData\Local\Temp in some paths).
    wchar_t profile[512], shortPath[512];
    const DWORD n = GetEnvironmentVariableW(L"USERPROFILE", profile, static_cast<DWORD>(std::size(profile)));
    if (n > 0 && n < std::size(profile)) {
        const DWORD s = GetShortPathNameW(profile, shortPath, static_cast<DWORD>(std::size(shortPath)));
        if (s > 0 && s < std::size(shortPath)) {
            std::string user = sendlogs::UserFromProfile(rm::PathText(std::filesystem::path(std::wstring(shortPath, s))));
            if (!user.empty() && std::find(names.begin(), names.end(), user) == names.end()) names.push_back(std::move(user));
        }
    }
    return names;
}

// This DLL's own file (its hash goes in each upload's meta).
std::filesystem::path ThisDllPath() {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&ThisDllPath), &module))
        return g->paths.gameDir / L"dinput8.dll";
    wchar_t path[MAX_PATH * 2];
    const DWORD n = GetModuleFileNameW(module, path, static_cast<DWORD>(std::size(path)));
    return n > 0 && n < std::size(path) ? std::filesystem::path(std::wstring(path, n)) : g->paths.gameDir / L"dinput8.dll";
}

// install_id.txt: a random id made once (the user's decision: "a random UUID kept in its own file"), never the player's.
std::string LoadInstallId() {
    const auto file = SendLogsFile(L"install_id.txt");
    std::string id = ReadSmallFile(file);
    while (!id.empty() && (id.back() == '\n' || id.back() == '\r' || id.back() == ' ')) id.pop_back();
    if (sendlogs::ValidUuid(id)) return id;
    std::uint8_t random[16]{};
    if (!BCRYPT_SUCCESS(BCryptGenRandom(nullptr, random, static_cast<ULONG>(sizeof(random)), BCRYPT_USE_SYSTEM_PREFERRED_RNG))) {
        RM_LOGW("send logs: no random source for the install's id; the uploads go without one");
        return {};
    }
    id = sendlogs::Uuid(random);
    if (WriteSmallFile(file, id + "\n")) RM_LOGI("send logs: this install's id made (%.8s...)", id.c_str());
    return id;
}

// What every upload carries besides the files: who, which build, and when (the kind, role and session filled by the caller).
sendlogs::PackRequest PackRequestFor(const char* kind) {
    sendlogs::PackRequest r;
    r.meta.install = g_sendLogs.install;
    r.meta.steam = SteamName();
    r.meta.version = kModVersion;
    r.meta.kind = kind;
    r.logDir = g->paths.logDir;
    r.configDir = g->paths.configDir;
    // As MAKE A BUG REPORT packs them: the run's save and the menu settings (never leaderboard.json: send_logs.h Forbidden).
    r.extra = {g->paths.dataDir / std::string(rm::ProfileFileName(g->settings.everythingUnlocked)), g->paths.dataDir / L"menu_settings.json",
               SendLogsFile(L"test_marks.json")};
    r.users = WindowsUserNames();
    if (!g_boards.who.secret.empty()) r.secrets.push_back(g_boards.who.secret);  // overwritten in a crash dump, never sent
    r.summary = std::string("mod ") + kModVersion + " adapter " + kAdapterVersion + "\ncapabilities " + g->run->capabilities().ToString() +
                "\nonline more enemies " + (g->settings.onlineMoreEnemies ? "on" : "off") + ", bosses " +
                (g->settings.onlineBosses ? "on" : "off") + " (TEST BUILD row " + (g->settings.testBuildOnline ? "ON" : "OFF") + ")\n" +
                "online tries this start: " + std::to_string(g_sendLogs.triesSeen) + " (" + std::to_string(g_sendLogs.tryGate.sent()) +
                " sent by themselves)\n";
    if (g->onlineIdentity.valid()) r.summary += "online identity config_sha256=" + g->onlineIdentity.configSha256 + "\n";
    return r;
}

void FillSessionMeta(sendlogs::Meta& meta, const sendlogs::Session& s) {
    meta.role = s.host ? "host" : "guest";
    meta.partner = s.partner;
    meta.lobby = sendlogs::PairKey(s);  // the Steam lobby, else the first arena's epoch (both sides hold it)
    meta.arenas = static_cast<int>(s.arenas.size());
    meta.ended = s.ended;
}

bool SendLogsAtMenus() { return nativemenu::MenuAtInput() && !g->match.inMatch; }

// The first tick of a test build: its files, and the start's check (T3: a crash's logs, or a session the game closed on).
void StartSendLogs() {
    auto& s = g_sendLogs;
    s.started = true;
    onlinetry::Enable();  // the online flow's steps noted from here (online_try.h)
    {
        const nlohmann::json state = nlohmann::json::parse(ReadSmallFile(SendLogsFile(L"send_logs.json")), nullptr, false);
        if (state.is_object()) {
            s.noticeSeen = state.value("notice_seen", false);
            s.blockedDay = state.value("blocked_day", std::string());
            s.lastCode = state.value("last_code", std::string());
        }
    }
    s.install = LoadInstallId();
    {
        const auto file = g->paths.configDir / L"tests.json";
        const std::string text = ReadSmallFile(file);
        std::string why;
        s.sheet = text.empty() ? testchecks::Sheet{} : testchecks::ParseSheet(text, &why);
        if (text.empty()) RM_LOGI("tests: no configs/tests.json: NO TESTS IN THIS BUILD");
        else if (s.sheet.checks.empty()) RM_LOGW("tests: configs/tests.json has no checks (%s): NO TESTS IN THIS BUILD", why.empty() ? "an empty list" : why.c_str());
        else RM_LOGI("tests: %zu check(s) for version %s%s%s", s.sheet.checks.size(), s.sheet.version.c_str(), why.empty() ? "" : "; ",
                     why.c_str());
    }
    s.marks = testchecks::ParseMarks(ReadSmallFile(SendLogsFile(L"test_marks.json")));
    if (!s.sheet.checks.empty())
        RM_LOGI("tests: %d of %zu marked so far", testchecks::MarkedCount(s.sheet, s.marks), s.sheet.checks.size());
    sendlogs::Configure(SendLogsFile(L"send_logs_outbox"), ThisDllPath());
    RM_LOGI("test build: on (%s); TEST BUILD row %s, the host's online runs' bosses and champion fights %s; SEND LOGS %s%s",
            g->settings.testBuild ? "adapter.json test_build" : "developer_mode", g->settings.testBuildOnline ? "ON" : "OFF",
            g->settings.onlineBosses ? "on" : "off", g->settings.sendLogsAuto ? "AUTO" : "OFF",
            s.noticeSeen ? "" : " (after the first time's card)");
    // The session the game closed on, if any (its marker), and the previous start's log: one upload says what came of it.
    const auto marker = SendLogsFile(L"send_logs_session.json");
    std::optional<sendlogs::Session> closedOn;
    if (const std::string text = ReadSmallFile(marker); !text.empty()) {
        closedOn = sendlogs::SessionFromJson(nlohmann::json::parse(text, nullptr, false));
        std::error_code ec;
        std::filesystem::remove(marker, ec);
    }
    if (g->settings.sendLogsAuto) {
        sendlogs::PackRequest r = PackRequestFor(sendlogs::kCrash);  // the check decides: crash, previous or nothing
        r.startCheck = true;
        r.previousLog = g->paths.logDir / L"adapter.prev.log";
        r.session = closedOn;
        sendlogs::Pack(std::move(r));
        RM_LOGI("send logs: the start's check queued (the previous start's log%s)", closedOn ? ", and the session it closed on" : "");
    } else if (closedOn) {
        RM_LOGI("send logs: SEND LOGS is OFF: the session the game closed on is not sent");
    }
    s.wantFlush = true;  // what the outbox kept from before goes at the first quiet moment in the menus
}

void ToastSendLogs(const std::string& text, double seconds = 8.0) {
    g->toasts.Push(text, seconds);
    nativemenu::RequestRefresh();  // SEND LOGS NOW's code
}

void TakeSendLogsEvents() {
    auto& s = g_sendLogs;
    for (const sendlogs::Event& e : sendlogs::TakeEvents()) {
        const bool button = e.kind == sendlogs::kButton;
        const double mb = static_cast<double>(e.bytes) / (1024.0 * 1024.0);
        using What = sendlogs::Event::What;
        switch (e.what) {
            case What::Nothing:
                RM_LOGI("send logs: the start's check: nothing to send (%s)", e.why.c_str());
                break;
            case What::Packed:
                RM_LOGI("send logs: packed %s (%s, %.2f MB; %s)", e.entry.c_str(), e.kind.c_str(), mb, e.why.c_str());
                s.wantFlush = true;
                break;
            case What::PackFailed:
                RM_LOGW("send logs: packing failed (%s): %s", e.kind.empty() ? "?" : e.kind.c_str(), e.why.c_str());
                if (button || e.kind.empty()) ToastSendLogs("LOGS NOT PACKED: " + e.why + " \xC2\xB7 MAKE A BUG REPORT STILL WORKS");
                break;
            case What::Sent:
                RM_LOGI("send logs: sent %s (%s, %.2f MB in %.1f s): code %s%s", e.entry.c_str(), e.kind.c_str(), mb, e.seconds,
                        e.code.empty() ? "-" : e.code.c_str(), e.why.empty() ? "" : (" (" + e.why + ")").c_str());
                if (!e.code.empty()) {
                    s.lastCode = e.code;
                    SaveSendLogsState();
                }
                ToastSendLogs("LOGS SENT \xC2\xB7 CODE " + (e.code.empty() ? std::string("-") : e.code) + " \xC2\xB7 SAY IT ON DISCORD FOR AN ANSWER");
                break;
            case What::Dropped:
                RM_LOGW("send logs: %s (%s) dropped, not tried again: %s", e.entry.c_str(), e.kind.c_str(), e.why.c_str());
                ToastSendLogs("LOGS NOT SENT: " + e.why + " \xC2\xB7 NOT TRIED AGAIN");
                break;
            case What::NotToday:
                RM_LOGW("send logs: %s; nothing more goes today (UTC), the outbox keeps them", e.why.c_str());
                s.blockedDay = UtcDay();
                SaveSendLogsState();
                ToastSendLogs("LOGS NOT SENT: TODAY'S 20 UPLOADS ARE USED \xC2\xB7 THEY GO TOMORROW");
                break;
            case What::Failed:
                RM_LOGW("send logs: %s (%s, %.2f MB) not sent: %s; it tries again at the next start or menu visit", e.entry.c_str(),
                        e.kind.c_str(), mb, e.why.c_str());
                if (button || !s.failureShown) ToastSendLogs("LOGS NOT SENT: " + e.why + " \xC2\xB7 IT TRIES AGAIN AT THE NEXT START");
                s.failureShown = true;
                break;
            case What::Paused:
                RM_LOGI("send logs: %s paused (%s); it goes again from the menus", e.entry.c_str(), e.why.c_str());
                s.wantFlush = true;
                break;
            case What::Cleared:
                RM_LOGI("send logs: SEND LOGS OFF: %llu automatic upload(s) waiting deleted", static_cast<unsigned long long>(e.bytes));
                break;
        }
    }
}

// An online try (online_try.h, the user's ask of 2026-12-19): from the online flow's start until it has been off 10 s. Its
// steps go as an upload of their own ("session", 0 arenas, the steps in `ended` and summary.txt), unless a session in it sent
// them already; kept in the session file while it runs, in case the game closes on it (sent at the next start as "previous").
void DriveOnlineTry(double now, const sendlogs::SessionTick& t, const std::filesystem::path& marker) {
    auto& s = g_sendLogs;
    onlinetry::Tick tt;
    tt.now = now;
    tt.online = t.online;
    tt.session = s.watch.active();
    tt.noted = onlinetry::Waiting();
    tt.revision = onlinetry::Revision();
    const int mode = g->onlineMenuMode;
    tt.role = mode == 3 || mode == 4 ? "host" : mode >= 1 && mode <= 6 ? "guest" : t.host ? "host" : "";
    tt.lobby = t.lobby;
    tt.partner = t.partner;
    const auto step = s.tries.Observe(tt);
    const onlinetry::Try& tr = s.tries.current();
    if (step == onlinetry::Watch::Step::Started) {
        ++s.triesSeen;
        s.tryWritten = 0;
        RM_LOGI("send logs: an online try started (%s; try %d this start)", tr.role.empty() ? "role not known yet" : tr.role.c_str(), s.triesSeen);
    }
    if (step != onlinetry::Watch::Step::Ended) {
        // Kept while it runs and has steps (a session's own file stands while one is on).
        if (s.tries.active() && !tt.session && g->settings.sendLogsAuto && tt.revision != 0 && tt.revision != s.tryWritten) {
            s.tryWritten = tt.revision;
            sendlogs::Session kept;
            kept.host = tr.role == "host";
            kept.role = tr.role.empty() ? "none" : tr.role;
            kept.lobby = tr.lobby;
            kept.epoch = tr.epoch;
            kept.partner = tr.partner;
            kept.ended = onlinetry::EndedKept(onlinetry::Peek());
            WriteSmallFile(marker, sendlogs::SessionJson(kept).dump() + "\n");
        }
        return;
    }
    const onlinetry::Notes notes = onlinetry::Take();
    {
        std::error_code ec;
        std::filesystem::remove(marker, ec);
    }
    const std::string ended = onlinetry::Ended(notes);
    if (notes.empty()) {
        RM_LOGI("send logs: the online try ended with nothing noted%s; nothing sent", tr.afterSession ? " after the session that sent" : "");
        return;
    }
    if (!g->settings.sendLogsAuto) {
        RM_LOGI("send logs: the online try ended (%s); SEND LOGS is OFF, nothing sent", ended.c_str());
        return;
    }
    if (const std::string why = s.tryGate.Take(notes); !why.empty()) {
        RM_LOGI("send logs: the online try ended (%s); %s, nothing sent", ended.c_str(), why.c_str());
        return;
    }
    sendlogs::PackRequest r = PackRequestFor(sendlogs::kSession);
    r.meta.role = tr.role;
    r.meta.partner = tr.partner;
    r.meta.lobby = onlinetry::PairKey(tr);
    r.meta.arenas = 0;
    r.meta.ended = ended;
    r.summary += "online try, no arena (" + (tr.role.empty() ? std::string("role not known") : tr.role) +
                 (tr.afterSession ? "; the steps after a session that sent its own" : "") + "):\n" + notes.List();
    RM_LOGI("send logs: the online try ended (%s; %zu step(s), %s, partner %s, lobby %s): packing its logs (%d of %d this start)",
            ended.c_str(), notes.size(), tr.role.empty() ? "role not known" : tr.role.c_str(), tr.partner.empty() ? "not known" : "known",
            r.meta.lobby.empty() ? "not read" : r.meta.lobby.c_str(), s.tryGate.sent(), onlinetry::kMaxPerStart);
    sendlogs::Pack(std::move(r));
}

// The game thread, each tick (after the leaderboards'): the session watched, the outbox sent from the menus.
void DriveSendLogs(double now) {
    if (!TestBuild()) return;
    auto& s = g_sendLogs;
    if (!s.started) StartSendLogs();
    online_sessions::SetHostTestBuild(g->settings.testBuildOnline);  // the hosted lobby says so (the guest's card)
    const bool onlineMenus = g->onlineMenuMode >= 1 && g->onlineMenuMode <= 6;
    // Each player's Steam name in the lobby: DriveOnlineWear, every build (the lobby cards' titles, 2026-12-10).
    // The online session (T3: "every online session"): from its first match to the menus again.
    sendlogs::SessionTick t;
    t.inMatch = InRogueOnlineMatch();
    t.online = onlineMenus || t.inMatch;
    t.atMenus = SendLogsAtMenus();
    t.host = autopilot::OnlineEntryIsHost() || g->onlineWave.isHost;
    if (const std::uint64_t lobby = online_sessions::CurrentLobbyId(); lobby != 0) s.lastLobby = lobby;
    else if (!t.online) s.lastLobby = 0;
    t.lobby = s.lastLobby;
    // This match's own (a startup left from the session before keeps its old epoch until the new one binds).
    t.epoch = t.inMatch && g_onlineStageStartup && g_onlineStageStartup->generation == g->matchGeneration
                  ? g_onlineStageStartup->epoch : 0;
    t.partner = sendlogs::DecodeName(online_sessions::PartnerName());
    t.arena = g->onlineWave.arenaNumber;
    t.fighting = t.inMatch && g->onlineWave.displayPhase == 1;
    t.stopped = t.inMatch && g->onlineWave.displayPhase == 3 ? g->onlineWave.message : std::string();
    t.wipe = t.inMatch && g_onlineStageStartup && g_onlineStageStartup->confirmedWipe;
    t.finished = t.inMatch && g_onlineStageResults && g_onlineStageResults->finished();
    const auto marker = SendLogsFile(L"send_logs_session.json");
    switch (s.watch.Observe(t)) {
        case sendlogs::SessionWatch::Step::Started:
            RM_LOGI("send logs: an online session started (%s, lobby %s)", s.watch.session().host ? "host" : "guest",
                    s.watch.session().lobby ? std::to_string(s.watch.session().lobby).c_str() : "not read yet");
            [[fallthrough]];
        case sendlogs::SessionWatch::Step::Changed:
            // Kept in case the game closes before the menus (T3: sent at the next start as "previous").
            if (g->settings.sendLogsAuto) WriteSmallFile(marker, sendlogs::SessionJson(s.watch.session()).dump() + "\n");
            break;
        case sendlogs::SessionWatch::Step::Ended: {
            const sendlogs::Session& session = s.watch.session();
            std::error_code ec;
            std::filesystem::remove(marker, ec);
            if (!sendlogs::WorthSending(session)) {
                // Not its own upload: the try it was part of sends (online_try.h), this said among its steps.
                RM_LOGI("send logs: the online session ended (%s) with no arena played; the online try it was in sends", session.ended.c_str());
                onlinetry::Note("a match loaded, " + session.ended);
                s.tries.SessionUnsent(session.lobby, session.epoch);  // the two sides' tries paired as the session would be
            } else if (!g->settings.sendLogsAuto) {
                RM_LOGI("send logs: the online session ended (%s); SEND LOGS is OFF, nothing sent", session.ended.c_str());
            } else {
                sendlogs::PackRequest r = PackRequestFor(sendlogs::kSession);
                FillSessionMeta(r.meta, session);
                if (const onlinetry::Notes steps = onlinetry::Take(); !steps.empty())
                    r.summary += "online steps before and in it:\n" + steps.List();
                s.tries.SessionSent();  // the steps so far went with it; the try's upload has only what follows
                s.tryWritten = 0;
                RM_LOGI("send logs: the online session ended (%s; %zu arena(s), %s, partner %s, lobby %s): packing its logs", session.ended.c_str(),
                        session.arenas.size(), r.meta.role.c_str(), session.partner.empty() ? "not known" : "known", r.meta.lobby.c_str());
                sendlogs::Pack(std::move(r));
            }
            break;
        }
        case sendlogs::SessionWatch::Step::None: break;
    }
    DriveOnlineTry(now, t, marker);
    // Never during a fight (the user's decision): uploads go from the menus only, and one under way stops if a fight starts.
    sendlogs::SetMayUpload(t.atMenus);
    if (t.atMenus && !s.menus) {
        s.menusSince = now;
        s.wantFlush = true;  // a menu visit: what failed goes again
    }
    s.menus = t.atMenus;
    TakeSendLogsEvents();
    if (s.wantFlush && t.atMenus && now - s.menusSince >= 2.0 && sendlogs::Pending() == 0) {
        s.wantFlush = false;
        if (s.blockedDay == UtcDay()) return;  // a 429 today: tomorrow
        sendlogs::Upload(g->settings.sendLogsAuto && s.noticeSeen, testchecks::UploadTests(s.sheet, s.marks));
    }
}

// SEND LOGS NOW (T2, "one press"): packed now, sent from the menus (at once there; after the fight in a match).
void SendLogsNow(const char* from) {
    auto& s = g_sendLogs;
    if (!s.started) StartSendLogs();
    sendlogs::PackRequest r = PackRequestFor(sendlogs::kButton);
    if (s.watch.active()) {
        FillSessionMeta(r.meta, s.watch.session());
        r.meta.ended = "SEND LOGS NOW during the session";
    }
    if (s.tries.active()) {
        if (const onlinetry::Notes steps = onlinetry::Peek(); !steps.empty()) r.summary += "the online try so far:\n" + steps.List();
    }
    sendlogs::Pack(std::move(r));
    s.wantFlush = true;
    const bool menus = SendLogsAtMenus();
    const bool blocked = s.blockedDay == UtcDay();
    RM_LOGI("send logs: SEND LOGS NOW (%s): packing%s", from,
            blocked ? "; today's uploads are used, it goes tomorrow" : menus ? "" : "; it goes once back at the menus");
    g->toasts.Push(blocked ? "LOGS PACKED \xC2\xB7 TODAY'S 20 UPLOADS ARE USED: THEY GO TOMORROW"
                   : menus ? "SENDING YOUR LOGS..."
                           : "LOGS PACKED \xC2\xB7 THEY GO WHEN YOU ARE BACK AT THE MENUS",
                   5.0);
}

bool SendLogsNoticePending() { return TestBuild() && g_sendLogs.started && !g_sendLogs.noticeSeen; }

// ---- the rows and screens -------------------------------------------------------------------------------------------------
nativemenu::Item TestValueRow(std::string name, std::string help, const std::vector<std::string>& values, int now, std::string icon,
                              const char* key) {
    // As MOD SETTINGS' value rows (value_rows.h): "◀ AUTO ▶", left and right change it, A steps on.
    nativemenu::Item item{std::move(name), std::move(help), false, 0, std::move(icon)};
    item.value = values[static_cast<std::size_t>(std::clamp(now, 0, static_cast<int>(values.size()) - 1))];
    item.stepper = true;
    item.help += "\n" + valuerows::Choices(values);
    item.key = key;
    return item;
}

nativemenu::Item SendNowRow(bool inMatch) {
    nativemenu::Item item{"SEND LOGS NOW",
                          inMatch ? "Packs the logs, your settings and the run's save now; they go\nto the mod's developer once you are back at the menus."
                                  : "Sends the logs, your settings and the run's save to the\nmod's developer now. LOGS SENT says a code for Discord.",
                          false, 0, "radio"};
    item.key = kTestRowSendNow;
    if (!g_sendLogs.lastCode.empty()) item.detail = "CODE " + g_sendLogs.lastCode;
    return item;
}

// Where a screen's rows go: after the row labelled `after` (its first), else before the last (BACK).
std::size_t TestRowsAt(const nativemenu::Screen& screen, std::string_view after) {
    for (std::size_t i = 0; i < screen.items.size(); ++i) {
        if (screen.items[i].label.rfind(after, 0) == 0) return i + 1;
    }
    return screen.items.empty() ? 0 : screen.items.size() - 1;
}

nativemenu::Screen TestsScreen() {
    const auto& s = g_sendLogs;
    nativemenu::Screen screen;
    screen.header = "TESTS   " + (s.sheet.version.empty() ? std::string(kModVersion) : s.sheet.version);
    screen.owner = "ONLINE CO-OP";
    screen.motion = "tests";
    screen.chooseWord = "Worked";
    screen.xWord = "Didn't";
    screen.yWord = "Not tried";
    for (const testchecks::Check& c : s.sheet.checks) {
        const testchecks::Mark mark = testchecks::MarkOf(s.marks, s.sheet.version, c.id);
        nativemenu::Item row{c.label, c.text + (c.text.empty() ? "" : "\n") + "A: it worked. X: it didn't. Y: not tried.", false, 0,
                             mark == testchecks::Mark::Worked ? "star" : mark == testchecks::Mark::Didnt ? "skull" : "flag"};
        row.key = kTestsCheckKey + c.id;
        row.detail = testchecks::Word(mark);
        screen.items.push_back(std::move(row));
    }
    nativemenu::Item back{"BACK", "Your marks go with your next logs.", false, 0, ""};
    back.key = kTestsBackKey;
    screen.items.push_back(std::move(back));
    screen.empty_help = "No tests in this build.";
    return screen;
}

nativemenu::Screen TestBuildNoticeScreen() {
    auto& s = g_sendLogs;
    nativemenu::Screen screen;
    screen.confirm = true;  // the confirm card's look (U5), its one button A
    screen.motion = "test build notice";
    screen.header = testbuild::kNoticeHeader;
    nativemenu::Item ok{"OK", testbuild::kNotice, false, 0, ""};
    ok.key = "testbuild:notice";
    screen.items.push_back(std::move(ok));
    if (!s.noticeSeen) {
        s.noticeSeen = true;  // what is sent was said: the automatic uploads may go
        SaveSendLogsState();
        s.wantFlush = true;
        RM_LOGI("test build: the first time's notice shown (SEND LOGS %s)", g->settings.sendLogsAuto ? "AUTO" : "OFF");
    }
    return screen;
}

// Model::Build's: the test build's rows on ONLINE CO-OP, MOD SETTINGS and the RUN card, its own screens, Main's first time's
// card and the lobby's chip.
void TestBuildScreen(nativemenu::ScreenId id, nativemenu::Screen& screen) {
    using nativemenu::ScreenId;
    switch (id) {
        case ScreenId::Main:
            if (SendLogsNoticePending()) screen.openAbove = static_cast<int>(ScreenId::TestBuildNotice);  // before the leaderboards'
            return;
        case ScreenId::OnlineLobby: {
            // T1: the host's choice on both cards (a guest's from the host's lobby, whatever its own build).
            const bool host = autopilot::OnlineEntryIsHost();
            const bool on = host ? TestBuild() && g->settings.testBuildOnline : online_sessions::HostLobbyTestBuild();
            if (!on) return;
            screen.lobby.chips.push_back(testbuild::kLobbyChip);
            if (const std::uint64_t lobby = online_sessions::CurrentLobbyId(); !host && lobby != g_sendLogs.chipLobby) {
                g_sendLogs.chipLobby = lobby;
                RM_LOGI("test build: the host's lobby says TEST BUILD ON: bosses and champion fights");
            }
            return;
        }
        case ScreenId::TestBuildNotice: screen = TestBuildNoticeScreen(); return;
        case ScreenId::OnlineTests: screen = TestsScreen(); return;
        default: break;
    }
    if (!TestBuild()) return;
    if (id == ScreenId::ModSettings) {
        // After MAKE A BUG REPORT: the switch (T3) and the press (T2).
        const auto at = static_cast<std::ptrdiff_t>(TestRowsAt(screen, "MAKE A BUG REPORT"));
        std::vector<nativemenu::Item> rows;
        rows.push_back(TestValueRow("SEND LOGS",
                                    g->settings.sendLogsAuto ? "Test build: the logs of your online play and crashes go to\nthe mod's developer by themselves."
                                                             : "Only SEND LOGS NOW sends your logs.",
                                    {"AUTO", "OFF"}, g->settings.sendLogsAuto ? 0 : 1, "radio", kTestRowSendLogs));
        rows.push_back(SendNowRow(false));
        // The Online: The Next Level workshop, T5 "ingame": the guide's strip, which this row hides.
        rows.push_back(TestValueRow("TEST GUIDE",
                                    "Test build: a strip at the top of online arenas names the step to\nlook at. LB+Y: it worked. LB+X: it didn't.",
                                    {"ON", "OFF"}, g->settings.testGuide ? 0 : 1, "flag", kTestRowGuide));
        screen.items.insert(screen.items.begin() + at, std::make_move_iterator(rows.begin()), std::make_move_iterator(rows.end()));
    } else if (id == ScreenId::RunCard) {
        screen.items.insert(screen.items.begin() + static_cast<std::ptrdiff_t>(TestRowsAt(screen, "MAKE A BUG REPORT")), SendNowRow(g->match.inMatch));
    } else if (id == ScreenId::OnlineCoop) {
        // After RUN LENGTH (the host's choices): TEST BUILD (T1) and TESTS (T4).
        const auto at = static_cast<std::ptrdiff_t>(TestRowsAt(screen, "RUN LENGTH"));
        std::vector<nativemenu::Item> rows;
        rows.push_back(TestValueRow(testbuild::kRowLabel, testbuild::kRowHelp, {"ON", "OFF"}, g->settings.testBuildOnline ? 0 : 1, "skull",
                                    kTestRowOnline));
        const auto& s = g_sendLogs;
        nativemenu::Item tests{"TESTS", "This version's online checks: mark each WORKED, DIDN'T\nor NOT TRIED. The marks go with your next logs.",
                               s.sheet.checks.empty(), 0, "flag"};
        tests.key = kTestRowTests;
        if (s.sheet.checks.empty()) {
            tests.help = "No tests in this build.";
            tests.detail = "NO TESTS IN THIS BUILD";
        } else {
            tests.detail = std::to_string(testchecks::MarkedCount(s.sheet, s.marks)) + " OF " + std::to_string(s.sheet.checks.size()) + " MARKED";
        }
        rows.push_back(std::move(tests));
        screen.items.insert(screen.items.begin() + at, std::make_move_iterator(rows.begin()), std::make_move_iterator(rows.end()));
    }
}

bool TestBuildMenu(nativemenu::ScreenId id) {
    return id == nativemenu::ScreenId::ModSettings || id == nativemenu::ScreenId::RunCard || id == nativemenu::ScreenId::OnlineCoop;
}

// A row of the test build's, chosen (A, `step` 1) or stepped (left -1, right +1).
nativemenu::Decision TestRowDecide(nativemenu::ScreenId id, const std::string& key, int step) {
    nativemenu::Decision d;
    if (key == kTestRowSendLogs) {
        g->settings.sendLogsAuto = !g->settings.sendLogsAuto;  // two values: either way flips it
        if (!SaveMenuSettings(g->paths, g->settings)) RM_LOGW("menu settings: could not save the SEND LOGS switch");
        RM_LOGI("send logs: SEND LOGS %s (MOD SETTINGS)", g->settings.sendLogsAuto ? "AUTO" : "OFF");
        if (g->settings.sendLogsAuto) g_sendLogs.wantFlush = true;
        else sendlogs::DropAutomatic();  // what waits to go by itself is deleted; SEND LOGS NOW's stay
        d.outcome = nativemenu::Outcome::Refresh;
        d.focus = key;
    } else if (key == kTestRowGuide) {
        g->settings.testGuide = !g->settings.testGuide;  // two values: either way flips it
        if (!SaveMenuSettings(g->paths, g->settings)) RM_LOGW("menu settings: could not save the TEST GUIDE switch");
        RM_LOGI("test guide: TEST GUIDE %s (MOD SETTINGS)", g->settings.testGuide ? "ON" : "OFF");
        d.outcome = nativemenu::Outcome::Refresh;
        d.focus = key;
    } else if (key == kTestRowSendNow) {
        if (step != 1) return d;  // a press, not a value
        SendLogsNow(id == nativemenu::ScreenId::RunCard ? "the RUN card" : "MOD SETTINGS");
        d.outcome = nativemenu::Outcome::Refresh;
        d.focus = key;
    } else if (key == kTestRowOnline) {
        g->settings.testBuildOnline = !g->settings.testBuildOnline;
        g->settings.onlineBosses = testbuild::Bosses(g->settings.onlineBossesConfig, TestBuild(), g->settings.testBuildOnline);
        online_sessions::SetHostTestBuild(g->settings.testBuildOnline);
        if (!SaveMenuSettings(g->paths, g->settings)) RM_LOGW("menu settings: could not save the TEST BUILD row");
        RM_LOGI("test build: TEST BUILD %s (ONLINE CO-OP): the host's online runs' bosses and champion fights %s",
                g->settings.testBuildOnline ? "ON" : "OFF", g->settings.onlineBosses ? "on" : "off");
        d.outcome = nativemenu::Outcome::Refresh;
        d.focus = key;
    } else if (key == kTestRowTests) {
        if (step != 1) return d;
        if (g_sendLogs.sheet.checks.empty()) {
            d.outcome = nativemenu::Outcome::Denied;
            return d;
        }
        RM_LOGI("tests: TESTS opened (%d of %zu marked)", testchecks::MarkedCount(g_sendLogs.sheet, g_sendLogs.marks),
                g_sendLogs.sheet.checks.size());
        d.outcome = nativemenu::Outcome::Push;
        d.next = nativemenu::ScreenId::OnlineTests;
    }
    return d;
}

// TESTS: A worked, X didn't, Y not tried (the user's T4); BACK goes back.
nativemenu::Decision TestsMark(int index, const std::string& button) {
    nativemenu::Decision d;
    auto& s = g_sendLogs;
    if (index < 0 || index >= static_cast<int>(s.sheet.checks.size())) {
        if (button == "A") d.outcome = nativemenu::Outcome::Back;  // BACK
        return d;
    }
    const auto mark = testchecks::MarkForButton(button);
    if (!mark) return d;
    const testchecks::Check& c = s.sheet.checks[static_cast<std::size_t>(index)];
    if (testchecks::SetMark(s.marks, s.sheet.version, c.id, *mark)) {
        SaveTestMarks();
        RM_LOGI("tests: %s marked %s (%d of %zu marked)", c.id.c_str(), testchecks::Key(*mark), testchecks::MarkedCount(s.sheet, s.marks),
                s.sheet.checks.size());
    }
    d.outcome = nativemenu::Outcome::Refresh;
    d.focus = kTestsCheckKey + c.id;
    return d;
}

// Model::Decide's: true when the test build's own (`d` says what came of it); otherwise `index` is the row's as if the test
// build's rows were not there, for the screen's own Decide. `build` builds the screen as Model::Build has it, before them.
bool TestBuildDecide(nativemenu::ScreenId id, int& index, nativemenu::Decision& d, const std::function<nativemenu::Screen()>& build) {
    if (id == nativemenu::ScreenId::TestBuildNotice) {
        d.outcome = nativemenu::Outcome::Back;  // OK
        return true;
    }
    if (id == nativemenu::ScreenId::OnlineTests) {
        d = TestsMark(index, "A");
        return true;
    }
    if (!TestBuild() || !TestBuildMenu(id)) return false;
    const std::unique_ptr<nativemenu::Screen> built(new nativemenu::Screen(build()));
    TestBuildScreen(id, *built);
    if (index < 0 || index >= static_cast<int>(built->items.size())) return false;
    const nativemenu::Item& item = built->items[static_cast<std::size_t>(index)];
    if (TestBuildRow(item)) {
        d = item.locked ? nativemenu::Decision{nativemenu::Outcome::Denied, nativemenu::ScreenId::Main, {}} : TestRowDecide(id, item.key, 1);
        return true;
    }
    index -= static_cast<int>(std::count_if(built->items.begin(), built->items.begin() + index, TestBuildRow));
    return false;
}

// Model::Press's: as TestBuildDecide, for left and right on its value rows and X and Y on TESTS.
bool TestBuildPress(nativemenu::ScreenId id, const std::string& button, int& index, nativemenu::Decision& d,
                    const std::function<nativemenu::Screen()>& build) {
    if (id == nativemenu::ScreenId::TestBuildNotice) return button != "VIEW";
    if (id == nativemenu::ScreenId::OnlineTests) {
        if (button != "X" && button != "Y") return button != "VIEW";
        d = TestsMark(index, button);
        return true;
    }
    if (!TestBuild() || !TestBuildMenu(id) || (button != "LEFT" && button != "RIGHT" && button != "X" && button != "Y")) return false;
    const std::unique_ptr<nativemenu::Screen> built(new nativemenu::Screen(build()));
    TestBuildScreen(id, *built);
    if (index < 0 || index >= static_cast<int>(built->items.size())) return false;
    const nativemenu::Item& item = built->items[static_cast<std::size_t>(index)];
    if (TestBuildRow(item)) {
        if (item.stepper && (button == "LEFT" || button == "RIGHT")) d = TestRowDecide(id, item.key, button == "LEFT" ? -1 : 1);
        return true;
    }
    index -= static_cast<int>(std::count_if(built->items.begin(), built->items.begin() + index, TestBuildRow));
    return false;
}
