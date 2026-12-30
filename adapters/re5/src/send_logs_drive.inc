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

// An online try's or session's upload held until its card is answered (online_ask.h: I1's WHAT HAPPENED? in test builds,
// P1's HELP THE ONLINE WORK? in public ones; run_questions.h: YOUR ONLINE RUN after a test build's run). The card opens above
// the Rogue menu by itself (nativemenu::OpenAbove); its Build marks it shown, its Decide the answer; the game thread's tick
// settles it (DriveHeldUpload).
struct HeldUpload {
    enum class Card { None, What, Help, Run };
    Card card = Card::None;
    std::optional<sendlogs::PackRequest> request;  // none: YOUR ONLINE RUN with no logs waiting (SEND LOGS OFF, or gone before)
    onlinetry::Notes notes;  // a try's steps (WHAT HAPPENED?'s answer goes into its `ended`); empty: a session's upload
    double since = 0.0;
    bool asked = false;      // OpenAbove was called (YOUR ONLINE RUN waits while the run goes on by itself: a rejoin)
    double shownAt = -1.0;   // the tick that first saw it shown
    bool seen = false;       // a tick saw it on screen
    std::atomic<bool> shown{false};  // the card was built (the menu's thread)
    std::atomic<int> answer{-3};     // its row once chosen (the menu's thread); -3 none yet
    std::uint64_t shownTick = 0;     // GetTickCount64 when it was built: A is taken only kAnswerAfterMs later
};
inline constexpr std::uint64_t kAnswerAfterMs = 750;  // a card that opened by itself takes no A pressed for what was below it
inline constexpr int kHeldNoAnswer = -3;
inline constexpr int kHeldNotShown = -2;  // settled without the card: not asked
inline constexpr int kHeldSkipped = -1;   // B, or the menu left with the card up

struct SendLogsState {
    bool started = false;     // the first tick ran (its files read; a test build's start's check queued)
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
    std::string whatDay;   // the UTC day WHAT HAPPENED? last showed (I1: at most once a day)
    std::string helpDay;   // the UTC day HELP THE ONLINE WORK? last showed (P1: a day's first online try)
    HeldUpload held;
    // YOUR ONLINE RUN (run_questions.h): what this PC's player met in the session (test_guide.inc feeds it); `metStays`: its
    // questions went unasked (the run went on), so they are asked after the next session, whatever comes of that one; the
    // questions on the screen; and whether the try now ending had them waiting (then no WHAT HAPPENED? too).
    runquestions::Met met;
    bool metStays = false;
    runquestions::Questions questions;
    bool tryHadRunCard = false;
    std::string tryFrom;      // the log's local time when this try started (a public build's upload: its lines from here)
    std::string sessionFrom;  // the same for the session
};
SendLogsState g_sendLogs;

constexpr char kTestRowPrefix[] = "testbuild:";
constexpr char kTestRowOnline[] = "testbuild:online";     // ONLINE CO-OP: TEST BUILD < ON / OFF >
constexpr char kTestRowTests[] = "testbuild:tests";       // ONLINE CO-OP: TESTS
constexpr char kTestRowStartAt[] = "testbuild:startat";   // ONLINE CO-OP: START AT < ARENA 1 / ARENA 4 UROBOROS / ... > (B1)
constexpr char kTestRowSendLogs[] = "testbuild:sendlogs"; // MOD SETTINGS: SEND LOGS < AUTO / OFF >
constexpr char kTestRowSendNow[] = "testbuild:sendnow";   // MOD SETTINGS and the RUN card: SEND LOGS NOW
constexpr char kTestRowGuide[] = "testbuild:guide";       // MOD SETTINGS: TEST GUIDE < ON / OFF > (T5 "ingame", test_guide.inc)
constexpr char kTestRowOnlineLogs[] = "testbuild:onlinelogs";  // MOD SETTINGS: ONLINE LOGS < ASK / ALWAYS / OFF > (P1, public builds)
constexpr char kTestsCheckKey[] = "tests/";               // TESTS: a check's row ("tests/<id>")
constexpr char kTestsBackKey[] = "tests:back";

bool TestBuild() { return g->settings.TestBuild(); }
// P1 "ask" (online_ask.h): a public build's MOD SETTINGS > ONLINE LOGS.
onlineask::Consent OnlineLogsConsent() { return onlineask::ConsentOf(g->settings.onlineLogs); }
// The online session's or try's file, kept while it runs so a game closed on it sends it at the next start: test builds on
// SEND LOGS AUTO (a public build sends nothing it wasn't asked for, never at a start).
bool KeepSessionFile() { return TestBuild() && g->settings.sendLogsAuto; }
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
    const nlohmann::json json = {{"notice_seen", g_sendLogs.noticeSeen}, {"blocked_day", g_sendLogs.blockedDay}, {"last_code", g_sendLogs.lastCode},
                                 {"what_day", g_sendLogs.whatDay}, {"help_day", g_sendLogs.helpDay}};
    WriteSmallFile(SendLogsFile(L"send_logs.json"), json.dump(2) + "\n");
}

void SaveTestMarks() { WriteSmallFile(SendLogsFile(L"test_marks.json"), testchecks::MarksJson(g_sendLogs.marks).dump(2) + "\n"); }

std::string UtcDay() { return sendlogs::IsoTime(static_cast<std::int64_t>(std::time(nullptr)), true); }

// The log's own clock (log.cpp: the local time), as its lines start: "YYYY-MM-DD HH:MM:SS".
std::string LogTimeNow() {
    SYSTEMTIME t{};
    GetLocalTime(&t);
    char text[32];
    std::snprintf(text, sizeof(text), "%04u-%02u-%02u %02u:%02u:%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    return text;
}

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
    r.meta.version = TestBuild() ? std::string(kModVersion) : onlineask::PublicVersion(kModVersion);
    r.meta.kind = kind;
    r.logDir = g->paths.logDir;
    r.configDir = g->paths.configDir;
    // As MAKE A BUG REPORT packs them: the run's save and the menu settings (never leaderboard.json: send_logs.h Forbidden).
    // A public build's (P1): what its card says, the logs, the settings and the Steam name; no save.
    if (TestBuild())
        r.extra = {g->paths.dataDir / std::string(rm::ProfileFileName(g->settings.everythingUnlocked)), g->paths.dataDir / L"menu_settings.json",
                   SendLogsFile(L"test_marks.json")};
    else
        r.extra = {g->paths.dataDir / L"menu_settings.json"};
    r.users = WindowsUserNames();
    if (!g_boards.who.secret.empty()) r.secrets.push_back(g_boards.who.secret);  // overwritten in a crash dump, never sent
    r.summary = std::string("mod ") + kModVersion + " adapter " + kAdapterVersion + "\ncapabilities " + g->run->capabilities().ToString() +
                "\nonline more enemies " + (g->settings.onlineMoreEnemies ? "on" : "off") + ", bosses " +
                (g->settings.onlineBosses ? "on" : "off") + " (TEST BUILD row " + (g->settings.testBuildOnline ? "ON" : "OFF") + ")\n" +
                "online tries this start: " + std::to_string(g_sendLogs.triesSeen) + " (" + std::to_string(g_sendLogs.tryGate.sent()) +
                " sent by themselves)\n";
    if (g->onlineIdentity.valid()) r.summary += "online identity config_sha256=" + g->onlineIdentity.configSha256 + "\n";
    if (!TestBuild()) r.summary += std::string("a public build (MOD SETTINGS > ONLINE LOGS ") + onlineask::Label(OnlineLogsConsent()) + ")\n";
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
            s.whatDay = state.value("what_day", std::string());
            s.helpDay = state.value("help_day", std::string());
        }
    }
    s.install = LoadInstallId();
    if (!TestBuild()) {
        // P1: a public build sends only online tries and sessions, each with a yes; nothing at a start (no crash's logs, no
        // session the game closed on: its file, from a test build before, goes unsent).
        // Its own outbox: what a test build left in send_logs_outbox (a crash, SEND LOGS NOW) never goes from a public build.
        sendlogs::Configure(SendLogsFile(L"send_logs_outbox_public"), ThisDllPath());
        std::error_code ec;
        std::filesystem::remove(SendLogsFile(L"send_logs_session.json"), ec);
        RM_LOGI("online logs: a public build: its online tries and sessions watched (MOD SETTINGS > ONLINE LOGS %s)",
                onlineask::Label(OnlineLogsConsent()));
        s.wantFlush = true;  // what a yes packed before goes at the first quiet moment in the menus
        return;
    }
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

// ---- the questions after an online try or run (online_ask.h, I1 and P1; run_questions.h) ------------------------------------
nativemenu::ScreenId HeldCardScreen(HeldUpload::Card c) {
    return c == HeldUpload::Card::What ? nativemenu::ScreenId::OnlineTryAsk
           : c == HeldUpload::Card::Run ? nativemenu::ScreenId::OnlineRunAsk
                                        : nativemenu::ScreenId::OnlineLogsAsk;
}
const char* HeldCardName(HeldUpload::Card c) {
    return c == HeldUpload::Card::What ? "WHAT HAPPENED?" : c == HeldUpload::Card::Run ? runquestions::kHeader : "HELP THE ONLINE WORK?";
}

// YOUR ONLINE RUN's logs go now, with the answers so far (its marks were kept as they were made). The session file was theirs
// while they waited (DriveOnlineTry leaves it alone), so it goes too: a game closed next must not send them again.
void PackRunLogs(const std::string& how) {
    auto& s = g_sendLogs;
    const std::string line = runquestions::Line(s.questions, s.sheet, s.marks);
    if (!s.held.request) {
        RM_LOGI("run questions: %s: %s: no logs wait for them (the answers go with the next ones)", how.c_str(), line.c_str());
        return;
    }
    sendlogs::PackRequest r = std::move(*s.held.request);
    s.held.request.reset();
    std::error_code ec;
    std::filesystem::remove(SendLogsFile(L"send_logs_session.json"), ec);
    if (!g->settings.sendLogsAuto) {
        RM_LOGI("run questions: %s: %s: SEND LOGS is OFF now, nothing sent", how.c_str(), line.c_str());
        return;
    }
    r.summary += std::string(runquestions::kHeader) + " " + how + ": " + line + "\n";
    RM_LOGI("run questions: %s: %s: packing the session's logs", how.c_str(), line.c_str());
    sendlogs::Pack(std::move(r));
}

// The held upload settled: `answer` the card's row, kHeldSkipped (B), kHeldNotShown (never on screen). WHAT HAPPENED?'s
// always goes (its answer in `ended`, or none), and YOUR ONLINE RUN's; HELP THE ONLINE WORK?'s only with a yes, and its
// answer is kept.
void SettleHeldUpload(int answer, const char* by = nullptr) {
    auto& s = g_sendLogs;
    auto& h = s.held;
    const HeldUpload::Card card = h.card;
    if (card == HeldUpload::Card::None) return;
    nativemenu::CancelOpenAbove(HeldCardScreen(card));
    const std::string how = by != nullptr ? std::string(by) : answer >= 0 ? "answered" : answer == kHeldSkipped ? "skipped (B)" : "not shown: the Rogue menu didn't open";
    if (card == HeldUpload::Card::Run) {
        if (answer == kHeldNotShown) s.metStays = true;  // never asked: after the next session
        PackRunLogs(how);
    }
    std::optional<sendlogs::PackRequest> request = std::move(h.request);
    const onlinetry::Notes notes = std::move(h.notes);
    h.card = HeldUpload::Card::None;
    h.request.reset();
    h.notes = {};
    h.shown = false;
    h.asked = false;
    h.answer = kHeldNoAnswer;
    // A test build's held try kept its session file (a game closed on it sends it at the next start): gone now it is packed,
    // unless a newer try or session has written its own there.
    if (card == HeldUpload::Card::What && !s.watch.active() && !s.tries.active()) {
        std::error_code ec;
        std::filesystem::remove(SendLogsFile(L"send_logs_session.json"), ec);
    }
    if (!request) return;
    sendlogs::PackRequest r = std::move(*request);
    if (card == HeldUpload::Card::What) {
        if (TestBuild() && !g->settings.sendLogsAuto) {
            RM_LOGI("send logs: WHAT HAPPENED? %s; SEND LOGS is OFF now, nothing sent", how.c_str());
            return;
        }
        const bool known = answer >= 0 && answer < static_cast<int>(onlineask::kWhat.size());
        if (!notes.empty()) r.meta.ended = onlineask::EndedSaid(known ? answer : answer == kHeldSkipped ? kHeldSkipped : kHeldNotShown, notes);
        r.summary += std::string("WHAT HAPPENED? ") + (known ? onlineask::kWhat[static_cast<std::size_t>(answer)].said : how.c_str()) + "\n";
        RM_LOGI("send logs: WHAT HAPPENED? %s%s%s: packing the try's logs (%s)", how.c_str(), known ? ": " : "",
                known ? onlineask::kWhat[static_cast<std::size_t>(answer)].said : "", r.meta.ended.c_str());
        sendlogs::Pack(std::move(r));
        return;
    }
    const onlineask::HelpAnswer a = onlineask::AnswerHelp(answer);
    if (answer == 1 || answer == 3) {  // ALWAYS and NEVER are kept; SEND THIS ONE and NOT NOW leave ONLINE LOGS as it is
        g->settings.onlineLogs = onlineask::Key(a.consent);
        if (!SaveMenuSettings(g->paths, g->settings)) RM_LOGW("menu settings: could not save ONLINE LOGS");
    }
    RM_LOGI("online logs: HELP THE ONLINE WORK? %s%s%s; ONLINE LOGS %s; %s", how.c_str(), answer >= 0 ? ": " : "",
            answer >= 0 && answer < static_cast<int>(onlineask::kHelp.size()) ? onlineask::kHelp[static_cast<std::size_t>(answer)].label : "",
            onlineask::Label(onlineask::ConsentOf(g->settings.onlineLogs)), a.send ? "packing its logs" : "nothing sent");
    if (!a.send) return;
    r.summary += std::string("HELP THE ONLINE WORK? ") + onlineask::kHelp[static_cast<std::size_t>(answer)].label + "\n";
    sendlogs::Pack(std::move(r));
}

// Held for its card: one at a time (one already held is settled as never shown). A test build's held try keeps its session
// file meanwhile (`kept`), so a game closed before the card sends it at the next start, as before. No upload (`r`): the card
// alone.
void HoldUpload(double now, HeldUpload::Card card, std::optional<sendlogs::PackRequest> r, onlinetry::Notes notes,
                const std::optional<sendlogs::Session>& kept = std::nullopt) {
    auto& h = g_sendLogs.held;
    if (h.card != HeldUpload::Card::None) SettleHeldUpload(kHeldNotShown);
    if (kept && KeepSessionFile()) WriteSmallFile(SendLogsFile(L"send_logs_session.json"), sendlogs::SessionJson(*kept).dump() + "\n");
    h.card = card;
    h.request = std::move(r);
    h.notes = std::move(notes);
    h.since = now;
    h.asked = card != HeldUpload::Card::Run || !OnlineRunGoesOn();
    h.shownAt = -1.0;
    h.seen = false;
    h.shown = false;
    h.answer = kHeldNoAnswer;
    h.shownTick = 0;
    if (h.asked) nativemenu::OpenAbove(HeldCardScreen(card));
    RM_LOGI("send logs: %s %s (%s)", h.request ? "the upload held for" : "nothing to send, but", HeldCardName(card),
            h.asked ? "it opens above the Rogue menu's main screen or ONLINE CO-OP" : "it waits: the stopped run goes on by itself");
}

// A session over: YOUR ONLINE RUN asks about what was met and is not answered yet, with `r`, the session's logs, waiting for
// the answers (none: SEND LOGS is OFF, or this session had no arena and the one before it left its questions). Nothing to ask:
// the logs go at once.
void AskAfterRun(double now, std::optional<sendlogs::PackRequest> r, const sendlogs::Session& session) {
    auto& s = g_sendLogs;
    s.metStays = false;
    s.questions = runquestions::Ask(s.sheet, s.marks, s.met.met(), s.met.boss());
    runquestions::GroupQuestions(s.questions,s.sheet,s.marks,s.met);
    if (s.questions.empty()) {
        if (r) sendlogs::Pack(std::move(*r));
        return;
    }
    RM_LOGI("run questions: %s", runquestions::Line(s.questions, s.sheet, s.marks).c_str());
    const auto kept = r ? std::optional<sendlogs::Session>(session) : std::nullopt;
    HoldUpload(now, HeldUpload::Card::Run, std::move(r), {}, kept);
}

// Each tick: an answer settles it; the card left without one (B, the menu closed) is skipped; never shown in kHeldFor,
// settled without it.
void DriveHeldUpload(double now) {
    auto& h = g_sendLogs.held;
    if (h.card == HeldUpload::Card::None) return;
    if (const int answer = h.answer.load(); answer != kHeldNoAnswer) {
        SettleHeldUpload(answer);
        return;
    }
    // YOUR ONLINE RUN opens once the run is over: a stopped one goes on by itself first (online_rejoin.inc), and a card above
    // ONLINE CO-OP would keep it from doing so.
    if (!h.asked && !OnlineRunGoesOn()) {
        h.asked = true;
        nativemenu::OpenAbove(HeldCardScreen(h.card));
        RM_LOGI("run questions: the stopped run is over: %s opens", HeldCardName(h.card));
    }
    const bool showing = nativemenu::IsShowing(HeldCardScreen(h.card));
    if (showing) h.seen = true;
    if (h.shown && h.shownAt < 0.0) h.shownAt = now;
    if (h.shown && !showing && (h.seen || now - h.shownAt > 3.0)) {
        SettleHeldUpload(kHeldSkipped);
        return;
    }
    // "The run's logs wait for your answers, 10 minutes at most": they go then, and the questions stay, on the screen or still
    // to open (what is marked later goes with the next logs).
    if (h.card == HeldUpload::Card::Run) {
        if (h.request && now - h.since >= runquestions::kWaitMost) PackRunLogs("10 minutes without the answers");
        return;
    }
    if (onlineask::GiveUp(h.since, h.shown, now)) SettleHeldUpload(kHeldNotShown);
}

// What a public build does with an online try's or session's upload (P1): sent with ONLINE LOGS ALWAYS, held for the card
// on the day's first with ASK, else nothing. `what` names it in the log.
void PublicOnlineUpload(double now, sendlogs::PackRequest r, onlinetry::Notes notes, const char* what, const std::string& from) {
    auto& s = g_sendLogs;
    // This try's or session's own lines of the log, nothing else (online_ask.h: "Sends this try's logs").
    r.onlineOnly = true;
    r.logFrom = from;
    r.logTo = LogTimeNow();
    // A card already waits (a session's, then the steps after it as a try): this one goes with it, its lines and steps added.
    if (auto& h = s.held; h.card == HeldUpload::Card::Help && !h.shown && h.request) {
        sendlogs::PackRequest& held = *h.request;
        const std::string earliest = held.logFrom.empty() || (!from.empty() && from < held.logFrom) ? from : held.logFrom;
        if (r.meta.arenas > held.meta.arenas) {
            // A session that played arenas: it becomes the upload; the one before it said in its summary.
            r.summary += "before it: " + held.meta.ended + "\n";
            r.logFrom = earliest;
            held = std::move(r);
        } else {
            held.logTo = r.logTo;
            held.logFrom = earliest;
            held.summary += std::string("then ") + what + " (" + r.meta.ended + ")" + (notes.empty() ? "\n" : ":\n" + notes.List());
        }
        RM_LOGI("online logs: %s ended (%s); it goes with the upload HELP THE ONLINE WORK? waits for", what, h.request->meta.ended.c_str());
        return;
    }
    const onlineask::Public p = onlineask::PublicEnd(OnlineLogsConsent(), s.helpDay == UtcDay());
    if (p == onlineask::Public::Nothing) {
        RM_LOGI("online logs: %s ended (%s); ONLINE LOGS %s%s, nothing sent", what, r.meta.ended.c_str(), onlineask::Label(OnlineLogsConsent()),
                OnlineLogsConsent() == onlineask::Consent::Ask ? " (asked today already)" : "");
        return;
    }
    if (p == onlineask::Public::Ask) {
        HoldUpload(now, HeldUpload::Card::Help, std::move(r), std::move(notes));
        return;
    }
    RM_LOGI("online logs: %s ended (%s); ONLINE LOGS ALWAYS: packing its logs", what, r.meta.ended.c_str());
    sendlogs::Pack(std::move(r));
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
    // A session's logs wait for YOUR ONLINE RUN: the file is theirs until they go (PackRunLogs), through this try's steps or a
    // later one's (a rejoin).
    const bool runAsks = s.held.card == HeldUpload::Card::Run;
    const bool sessionsFile = runAsks && s.held.request.has_value();
    if (step == onlinetry::Watch::Step::Started) s.tryHadRunCard = false;
    s.tryHadRunCard = s.tryHadRunCard || runAsks;
    if (step == onlinetry::Watch::Step::Started) {
        ++s.triesSeen;
        s.tryWritten = 0;
        s.tryFrom = LogTimeNow();
        RM_LOGI("send logs: an online try started (%s; try %d this start)", tr.role.empty() ? "role not known yet" : tr.role.c_str(), s.triesSeen);
    }
    if (step != onlinetry::Watch::Step::Ended) {
        // Kept while it runs and has steps (a session's own file stands while one is on).
        if (s.tries.active() && !tt.session && !sessionsFile && KeepSessionFile() && tt.revision != 0 && tt.revision != s.tryWritten) {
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
    if (!sessionsFile) {
        std::error_code ec;
        std::filesystem::remove(marker, ec);
    }
    const std::string ended = onlinetry::Ended(notes);
    if (notes.empty()) {
        RM_LOGI("send logs: the online try ended with nothing noted%s; nothing sent", tr.afterSession ? " after the session that sent" : "");
        return;
    }
    if (TestBuild() && !g->settings.sendLogsAuto) {
        RM_LOGI("send logs: the online try ended (%s); SEND LOGS is OFF, nothing sent", ended.c_str());
        return;
    }
    const bool helpWaits = s.held.card == HeldUpload::Card::Help && !s.held.shown;
    if (!TestBuild() && !helpWaits && onlineask::PublicEnd(OnlineLogsConsent(), s.helpDay == UtcDay()) == onlineask::Public::Nothing) {
        RM_LOGI("online logs: the online try ended (%s); ONLINE LOGS %s%s, nothing sent", ended.c_str(), onlineask::Label(OnlineLogsConsent()),
                OnlineLogsConsent() == onlineask::Consent::Ask ? " (asked today already)" : "");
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
    RM_LOGI("send logs: the online try ended (%s; %zu step(s), %s, partner %s, lobby %s): its logs %d of %d this start",
            ended.c_str(), notes.size(), tr.role.empty() ? "role not known" : tr.role.c_str(), tr.partner.empty() ? "not known" : "known",
            r.meta.lobby.empty() ? "not read" : r.meta.lobby.c_str(), s.tryGate.sent(), onlinetry::kMaxPerStart);
    if (!TestBuild()) {
        PublicOnlineUpload(now, std::move(r), notes, "the online try", s.tryFrom);
        return;
    }
    // I1: back at the menus after a try that reached no arena (not the steps after a session that sent), once a day; never
    // with YOUR ONLINE RUN (a run that could not be gone on with): one screen after one try.
    if (!tr.afterSession && !s.tryHadRunCard && onlineask::WhatDue(s.whatDay, UtcDay())) {
        sendlogs::Session kept;
        kept.host = tr.role == "host";
        kept.role = tr.role.empty() ? "none" : tr.role;
        kept.lobby = tr.lobby;
        kept.epoch = tr.epoch;
        kept.partner = tr.partner;
        kept.ended = onlinetry::EndedKept(notes);
        HoldUpload(now, HeldUpload::Card::What, std::move(r), notes, kept);
        return;
    }
    sendlogs::Pack(std::move(r));
}

// The game thread, each tick (after the leaderboards'): the session watched, the outbox sent from the menus.
void DriveSendLogs(double now) {
    auto& s = g_sendLogs;
    // A public build (P1 "ask"): its online play watched unless ONLINE LOGS was OFF at the start; nothing else of this.
    if (!TestBuild() && !s.started && OnlineLogsConsent() == onlineask::Consent::Off) return;
    if (!s.started) StartSendLogs();
    if (TestBuild()) online_sessions::SetHostTestBuild(g->settings.testBuildOnline);  // the hosted lobby says so (the guest's card)
    const bool onlineMenus = g->onlineMenuMode >= 1 && g->onlineMenuMode <= 6;
    // Each player's Steam name in the lobby: DriveOnlineWear, every build (the lobby cards' titles, 2026-12-10).
    // The online session (T3: "every online session"): from its first match to the menus again.
    sendlogs::SessionTick t;
    t.inMatch = InRogueOnlineMatch();
    t.online = onlineMenus || t.inMatch;
    t.atMenus = SendLogsAtMenus();
    t.host = OnlineLobbyRole() == 0 || g->onlineWave.isHost;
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
            s.sessionFrom = LogTimeNow();
            // The run went on (a rejoin) or another began before YOUR ONLINE RUN was shown: the logs go now, and what was met
            // is asked about after this session (metStays, until AskAfterRun).
            if (s.held.card == HeldUpload::Card::Run) SettleHeldUpload(s.held.shown ? kHeldSkipped : kHeldNotShown, "another session began");
            if (!s.metStays) s.met = {};
            s.questions.clear();
            RM_LOGI("send logs: an online session started (%s, lobby %s)", s.watch.session().host ? "host" : "guest",
                    s.watch.session().lobby ? std::to_string(s.watch.session().lobby).c_str() : "not read yet");
            [[fallthrough]];
        case sendlogs::SessionWatch::Step::Changed:
            // Kept in case the game closes before the menus (T3: sent at the next start as "previous").
            if (KeepSessionFile()) WriteSmallFile(marker, sendlogs::SessionJson(s.watch.session()).dump() + "\n");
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
                if (TestBuild() && s.metStays) AskAfterRun(now, std::nullopt, session);  // the run before it was never asked about
            } else if (TestBuild() && !g->settings.sendLogsAuto) {
                RM_LOGI("send logs: the online session ended (%s); SEND LOGS is OFF, nothing sent", session.ended.c_str());
                AskAfterRun(now, std::nullopt, session);  // the marks are kept for the next logs all the same
            } else if (!TestBuild()) {
                // P1: as a try's, sent with a yes (the steps before it in its summary).
                sendlogs::PackRequest r = PackRequestFor(sendlogs::kSession);
                FillSessionMeta(r.meta, session);
                if (const onlinetry::Notes steps = onlinetry::Take(); !steps.empty())
                    r.summary += "online steps before and in it:\n" + steps.List();
                s.tries.SessionSent();
                s.tryWritten = 0;
                PublicOnlineUpload(now, std::move(r), {}, "the online session", s.tryFrom.empty() ? s.sessionFrom : s.tryFrom);
            } else {
                sendlogs::PackRequest r = PackRequestFor(sendlogs::kSession);
                FillSessionMeta(r.meta, session);
                if (const onlinetry::Notes steps = onlinetry::Take(); !steps.empty())
                    r.summary += "online steps before and in it:\n" + steps.List();
                s.tries.SessionSent();  // the steps so far went with it; the try's upload has only what follows
                s.tryWritten = 0;
                RM_LOGI("send logs: the online session ended (%s; %zu arena(s), %s, partner %s, lobby %s): packing its logs", session.ended.c_str(),
                        session.arenas.size(), r.meta.role.c_str(), session.partner.empty() ? "not known" : "known", r.meta.lobby.c_str());
                AskAfterRun(now, std::move(r), session);
            }
            break;
        }
        case sendlogs::SessionWatch::Step::None: break;
    }
    DriveOnlineTry(now, t, marker);
    DriveHeldUpload(now);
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
        // A public build's outbox holds only what a yes packed (P1).
        sendlogs::Upload(TestBuild() ? g->settings.sendLogsAuto && s.noticeSeen : true, testchecks::UploadTests(s.sheet, s.marks));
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

// MOD SETTINGS is in tabs (settings_tabs.h): the test build's rows are in HELP's.
void InHelpTab(nativemenu::Screen& screen) {
    for (nativemenu::Item& item : screen.items) {
        if (TestBuildRow(item)) item.category = settingstabs::kHelpTab;
    }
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
        const testchecks::Standing standing = testchecks::StandingOf(s.marks, s.sheet, c);
        const testchecks::Mark mark = standing.mark;
        nativemenu::Item row{c.label, c.text + (c.text.empty() ? "" : "\n") + "A: it worked. X: it didn't. Y: not tried.", false, 0,
                             mark == testchecks::Mark::Worked ? "star" : mark == testchecks::Mark::Didnt ? "skull" : "flag"};
        row.key = kTestsCheckKey + c.id;
        row.detail = testchecks::Word(mark);
        if (mark != testchecks::Mark::NotTried && standing.version != s.sheet.version) row.detail += " IN " + standing.version;  // it still stands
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

// The question after an online try (online_ask.h): WHAT HAPPENED? (I1, test builds) or HELP THE ONLINE WORK? (P1, public
// builds), a list as the DISCORD LOBBIES card is; A answers, B skips (DriveHeldUpload sees it gone). Built: it counts as asked
// today.
nativemenu::Screen OnlineAskScreen(bool what) {
    auto& s = g_sendLogs;
    nativemenu::Screen screen;
    screen.motion = what ? "online try ask" : "online logs ask";
    screen.header = what ? onlineask::kWhatHeader : onlineask::kHelpHeader;
    const auto& choices = what ? onlineask::kWhat : onlineask::kHelp;
    for (std::size_t i = 0; i < choices.size(); ++i) {
        const onlineask::Choice& c = choices[i];
        nativemenu::Item row{c.label, what ? std::string(c.help) + "\n" + onlineask::kWhatNote : std::string(onlineask::kHelpWhat) + "\n" + c.help,
                             false, 0, ""};
        row.key = std::string(what ? "onlineask:what/" : "onlineask:help/") + std::to_string(i);
        screen.items.push_back(std::move(row));
    }
    auto& h = s.held;
    const HeldUpload::Card card = what ? HeldUpload::Card::What : HeldUpload::Card::Help;
    if (!what) screen.focus = "onlineask:help/2";  // NOT NOW under the cursor: a yes is never an A pressed by chance
    if (h.card == card && !h.shown.exchange(true)) {
        h.shownTick = GetTickCount64();
        (what ? s.whatDay : s.helpDay) = UtcDay();
        SaveSendLogsState();
        RM_LOGI("%s: the card %s shown", what ? "send logs" : "online logs", HeldCardName(card));
    }
    return screen;
}

// YOUR ONLINE RUN (run_questions.h): this run's questions with their marks. Built: the held logs wait for its answers.
nativemenu::Screen RunQuestionsScreen() {
    auto& s = g_sendLogs;
    auto& h = s.held;
    if (h.card == HeldUpload::Card::Run && !h.shown.exchange(true))
        RM_LOGI("run questions: %s shown (%zu question(s))", runquestions::kHeader, s.questions.size());
    return runquestions::Build(s.questions, s.sheet, s.marks);
}

// A, X or Y on it: the marks kept at once (test_marks.json), as TESTS keeps its own; closing it lets the logs go
// (DriveHeldUpload, as B does).
nativemenu::Decision RunQuestionsPress(int index, const std::string& button) {
    auto& s = g_sendLogs;
    nativemenu::Decision d;
    const runquestions::Pressed p = runquestions::Press(s.questions, s.sheet, s.marks, button, index);
    if (!p.made.empty()) {
        SaveTestMarks();
        for (const auto& [id, mark] : p.made)
            RM_LOGI("tests: %s marked %s on %s (%d of %zu marked)", id.c_str(), testchecks::Key(mark), runquestions::kHeader,
                    testchecks::MarkedCount(s.sheet, s.marks), s.sheet.checks.size());
    }
    if (p.close) {
        if (s.held.card == HeldUpload::Card::Run) s.held.answer = index;
        d.outcome = nativemenu::Outcome::Back;
    } else if (p.refresh) {
        d.outcome = nativemenu::Outcome::Refresh;
        d.focus = p.focus;
    }
    return d;
}

// START AT (the Online: Next Moves workshop's B1, 2026-12-11: "Test builds' ONLINE CO-OP gets a START AT row under TEST
// BUILD: arena 1 (a normal run), 4, 8 or 12. The run opens at that boss with a loadout for its place (guns at its level, Naira
// for one shop) and posts nothing"; o-bosses: "B1 is how we test them"; the guns fully upgraded and refined, with a rocket
// launcher each, since 2026-12-21). The row's values: a normal run, then each boss the
// host's online runs fight at its own arena (online_start_at::Choices: ARENA 8 is Mkono, Aheri or Jill); none but arena 1
// while the host's bosses are off (TEST BUILD OFF).
std::vector<online_start_at::Choice> StartAtChoices() {
    if (!g->content) return {online_start_at::Choice{}};
    // Nemesis (desk nemesis-as-a-boss) with his mod here: the host's run can open at him.
    const bool nemesis = g->run->installed_enemy_mods().count(g->content->economy().nemesis.mod) != 0;
    return online_start_at::Choices(g->content->economy(), OnlineBossStages(), nemesis);
}
online_start_at::Choice StartAtNow() {
    return {g->onlineStartAt, g->onlineStartAt > 1 ? g->onlineStartAtBoss : -1, g->onlineStartAt > 1 && g->onlineStartAtNightmare};
}
std::string StartAtLabel(const online_start_at::Choice& c) {
    const rm::MapDef* map = c.arena > 1 && g->content ? g->content->FindMapByStage(c.stage) : nullptr;
    const std::string name = map && map->boss ? map->boss->name : std::string();
    // A Nightmare's (NIGHTMARE online, 2026-12-23): "ARENA 8   NIGHTMARE JILL".
    return online_start_at::Label(c, c.nightmare && !name.empty() ? rm::nightmare::Name(g->content->economy().nightmare, name) : name);
}
// The row's choice made (`why` for the log): the HOST ARENA follows it (the boss's own stage, both machines load it; arena 1
// puts back the HOST ARENA from before) and the host's lobby publishes the arena for the guest (online_sessions).
void ChooseStartAt(const online_start_at::Choice& c, const char* why) {
    const auto before = StartAtNow();
    if (c == before) return;
    if (c.arena > 1) {
        const int was = autopilot::OnlineHostStage();
        autopilot::SetLobbyHostStage(c.stage);  // the lobby's strip too (the Online view, 2026-12-24)
        if (autopilot::OnlineHostStage() != c.stage) {
            // The HOST ARENA cannot change now (an online entry under way): START AT stays as it was.
            RM_LOGW("start at: START AT %s refused (%s): the HOST ARENA cannot change now (it stays %s)", StartAtLabel(c).c_str(), why,
                    online_maps::Name(autopilot::OnlineHostStage()));
            return;
        }
        if (before.arena <= 1) g->onlineStartAtWas = was;
    } else {
        if (g->onlineStartAtWas >= 0) autopilot::SetLobbyHostStage(g->onlineStartAtWas);
        g->onlineStartAtWas = -1;
    }
    g->onlineStartAt = c.arena > 1 ? c.arena : 1;
    g->onlineStartAtBoss = c.arena > 1 ? c.stage : -1;
    g->onlineStartAtNightmare = c.arena > 1 && c.nightmare;
    online_sessions::SetHostStartAt(g->onlineStartAt, g->onlineStartAtNightmare);
    RM_LOGI("start at: START AT %s (%s); the HOST ARENA is %s (stage %d)", StartAtLabel(StartAtNow()).c_str(), why,
            online_maps::Name(autopilot::OnlineHostStage()), autopilot::OnlineHostStage());
}

// START AT in the host's lobby strip (the Online view, 2026-12-24: it moved there from ONLINE CO-OP): its tile while TEST BUILD
// is on, its step as the row's was, and its words ("ARENA 8   NIGHTMARE JILL").
nativemenu::Decision TestRowDecide(nativemenu::ScreenId id, const std::string& key, int step);  // below
bool StartAtTileShown() { return TestBuild() && g->settings.testBuildOnline; }
nativemenu::Decision StepStartAt(int step) { return TestRowDecide(nativemenu::ScreenId::OnlineCoop, kTestRowStartAt, step); }
std::string StartAtTileText() { return StartAtLabel(StartAtNow()); }
// Its list (Moving in the lobby, 2026-12-24: A on a tile opens its choices): each choice's words in StartAtChoices' order and
// the one now; none while there is nothing to choose (the host's bosses off, DAILY FOR TWO's arena 1), as the step's refusal.
std::vector<std::string> StartAtTileChoices(int& now) {
    now = 0;
    const auto choices = StartAtChoices();
    if (choices.size() <= 1 || g_onlineDaily.on) return {};
    const auto at = StartAtNow();
    std::vector<std::string> out;
    for (std::size_t i = 0; i < choices.size(); ++i) {
        if (choices[i] == at) now = static_cast<int>(i);
        out.push_back(StartAtLabel(choices[i]));
    }
    return out;
}
// The list's choice `index` (StartAtChoices' ordinal) taken.
nativemenu::Decision SetStartAt(int index) {
    nativemenu::Decision d;
    d.outcome = nativemenu::Outcome::Denied;
    const auto choices = StartAtChoices();
    if (choices.size() <= 1 || g_onlineDaily.on || index < 0 || index >= static_cast<int>(choices.size())) return d;
    if (choices[static_cast<std::size_t>(index)] == StartAtNow()) {
        d.outcome = nativemenu::Outcome::Stay;
        return d;
    }
    ChooseStartAt(choices[static_cast<std::size_t>(index)], "the lobby's list");
    // Refused (the HOST ARENA cannot change now): it stays as it was, and the list closes with the refusal's sound.
    d.outcome = StartAtNow() == choices[static_cast<std::size_t>(index)] ? nativemenu::Outcome::Refresh : nativemenu::Outcome::Denied;
    return d;
}

// START AT follows the HOST ARENA it set (2026-12-20, the second read): one changed some other way (a rejoin's saved run)
// ends it, so the lobby never tells the guest of a boss start the host would not make. Every tick, cheap.
void KeepStartAtWithHostArena() {
    if (g->onlineStartAt <= 1 || autopilot::OnlineHostStage() == g->onlineStartAtBoss) return;
    RM_LOGI("start at: the HOST ARENA is %s (stage %d), not START AT's boss stage %d: START AT back to ARENA 1",
            online_maps::Name(autopilot::OnlineHostStage()), autopilot::OnlineHostStage(), g->onlineStartAtBoss);
    g->onlineStartAt = 1;
    g->onlineStartAtBoss = -1;
    g->onlineStartAtWas = -1;
    g->onlineStartAtNightmare = false;
    online_sessions::SetHostStartAt(1);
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
            // B1: a START AT run says so on both cards, in place of MORE ENEMIES.
            const int startAt = host ? (g->onlineStartAt > 1 ? g->onlineStartAt : 1) : online_sessions::HostLobbyStartAt();
            const bool nightmare = host ? startAt > 1 && g->onlineStartAtNightmare : online_sessions::HostLobbyStartAtNightmare();
            screen.lobby.chips.push_back(startAt > 1 ? online_start_at::LobbyChip(startAt, nightmare) : std::string(testbuild::kLobbyChip));
            if (const std::uint64_t lobby = online_sessions::CurrentLobbyId(); !host && lobby != g_sendLogs.chipLobby) {
                g_sendLogs.chipLobby = lobby;
                RM_LOGI("test build: the host's lobby says TEST BUILD ON: bosses and champion fights");
            }
            return;
        }
        case ScreenId::TestBuildNotice: screen = TestBuildNoticeScreen(); return;
        case ScreenId::OnlineTests: screen = TestsScreen(); return;
        case ScreenId::OnlineTryAsk: screen = OnlineAskScreen(true); return;
        case ScreenId::OnlineLogsAsk: screen = OnlineAskScreen(false); return;
        case ScreenId::OnlineRunAsk: screen = RunQuestionsScreen(); return;
        default: break;
    }
    if (!TestBuild()) {
        // P1 "ask": a public build's switch, after MAKE A BUG REPORT.
        if (id != ScreenId::ModSettings) return;
        const onlineask::Consent c = OnlineLogsConsent();
        const int now = c == onlineask::Consent::Always ? 1 : c == onlineask::Consent::Off ? 2 : 0;
        // HELP's tab, as the report's (settings_tabs.h).
        screen.items.insert(screen.items.begin() + static_cast<std::ptrdiff_t>(TestRowsAt(screen, "MAKE A BUG REPORT")),
                            TestValueRow("ONLINE LOGS",
                                         c == onlineask::Consent::Always ? "Your online tries' and sessions' logs go to the mod's developer\nby themselves, to fix online play. Never solo play's."
                                         : c == onlineask::Consent::Off ? "Your logs never go anywhere by themselves.\nMAKE A BUG REPORT still packs them for Discord."
                                                                        : "After the day's first online try, a card asks whether its\nlogs may go to the mod's developer, to fix online play.",
                                         {"ASK", "ALWAYS", "OFF"}, now, "radio", kTestRowOnlineLogs));
        InHelpTab(screen);
        return;
    }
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
        InHelpTab(screen);
    } else if (id == ScreenId::RunCard) {
        screen.items.insert(screen.items.begin() + static_cast<std::ptrdiff_t>(TestRowsAt(screen, "MAKE A BUG REPORT")), SendNowRow(g->match.inMatch));
    } else if (id == ScreenId::OnlineCoop) {
        // After the doors (A FRIEND'S INVITE), before BACK: TEST BUILD (T1) and TESTS (T4). START AT is the lobby's strip's
        // since the Online view (2026-12-24).
        const auto at = static_cast<std::ptrdiff_t>(TestRowsAt(screen, "A FRIEND'S INVITE"));
        std::vector<nativemenu::Item> rows;
        rows.push_back(TestValueRow(testbuild::kRowLabel, testbuild::kRowHelp, {"ON", "OFF"}, g->settings.testBuildOnline ? 0 : 1, "skull",
                                    kTestRowOnline));
        if (StartAtChoices().size() <= 1 && g->onlineStartAt > 1) ChooseStartAt({}, "the host's bosses are off");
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
    if (key == kTestRowOnlineLogs) {
        constexpr onlineask::Consent kOrder[] = {onlineask::Consent::Ask, onlineask::Consent::Always, onlineask::Consent::Off};
        const onlineask::Consent c = OnlineLogsConsent();
        const int now = c == onlineask::Consent::Always ? 1 : c == onlineask::Consent::Off ? 2 : 0;
        const onlineask::Consent next = kOrder[valuerows::Step(now, step, 3)];
        g->settings.onlineLogs = onlineask::Key(next);
        if (!SaveMenuSettings(g->paths, g->settings)) RM_LOGW("menu settings: could not save the ONLINE LOGS switch");
        RM_LOGI("online logs: ONLINE LOGS %s (MOD SETTINGS)", onlineask::Label(next));
        if (next == onlineask::Consent::Off && g_sendLogs.started) sendlogs::DropAutomatic();  // what a yes packed and waits is deleted
        if (next == onlineask::Consent::Always) g_sendLogs.wantFlush = true;
        // A card waiting to ask: the switch answers it (OFF: nothing goes; ALWAYS: it goes), ASK leaves it to ask.
        if (g_sendLogs.held.card == HeldUpload::Card::Help && next != onlineask::Consent::Ask)
            SettleHeldUpload(next == onlineask::Consent::Off ? 3 : 1, "settled by MOD SETTINGS > ONLINE LOGS");
        d.outcome = nativemenu::Outcome::Refresh;
        d.focus = key;
    } else if (key == kTestRowSendLogs) {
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
        if (!g->settings.onlineBosses && g->onlineStartAt > 1) ChooseStartAt({}, "TEST BUILD OFF");
        if (!SaveMenuSettings(g->paths, g->settings)) RM_LOGW("menu settings: could not save the TEST BUILD row");
        RM_LOGI("test build: TEST BUILD %s (ONLINE CO-OP): the host's online runs' bosses and champion fights %s",
                g->settings.testBuildOnline ? "ON" : "OFF", g->settings.onlineBosses ? "on" : "off");
        d.outcome = nativemenu::Outcome::Refresh;
        d.focus = key;
    } else if (key == kTestRowStartAt) {
        const auto choices = StartAtChoices();
        if (choices.size() <= 1 || g_onlineDaily.on) {  // DAILY FOR TWO opens at arena 1
            d.outcome = nativemenu::Outcome::Denied;
            return d;
        }
        ChooseStartAt(online_start_at::Step(choices, StartAtNow(), step), "ONLINE CO-OP");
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
    if (testchecks::SetStanding(s.marks, s.sheet, c, *mark)) {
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
    if (id == nativemenu::ScreenId::OnlineRunAsk) {
        d = RunQuestionsPress(index, "A");
        return true;
    }
    if (id == nativemenu::ScreenId::OnlineTryAsk || id == nativemenu::ScreenId::OnlineLogsAsk) {
        // The answer: the game thread's tick settles the held upload with it (DriveHeldUpload).
        auto& h = g_sendLogs.held;
        const HeldUpload::Card card = id == nativemenu::ScreenId::OnlineTryAsk ? HeldUpload::Card::What : HeldUpload::Card::Help;
        if (h.card == card && h.shownTick != 0 && GetTickCount64() - h.shownTick < kAnswerAfterMs) {
            d.outcome = nativemenu::Outcome::Stay;  // the card just opened by itself: that A was meant for the screen below
            return true;
        }
        if (h.card == card && index >= 0 && index < 4) h.answer = index;
        else RM_LOGI("send logs: %s answered (row %d) with nothing held", HeldCardName(card), index);
        d.outcome = nativemenu::Outcome::Back;
        return true;
    }
    if (!TestBuildMenu(id) || (!TestBuild() && id != nativemenu::ScreenId::ModSettings)) return false;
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
    if (id == nativemenu::ScreenId::OnlineTryAsk || id == nativemenu::ScreenId::OnlineLogsAsk) return true;  // View too: MUSIC over it would skip it
    if (id == nativemenu::ScreenId::OnlineRunAsk) {
        if (button == "X" || button == "Y") d = RunQuestionsPress(index, button);
        return true;  // View too, as above
    }
    if (id == nativemenu::ScreenId::OnlineTests) {
        if (button != "X" && button != "Y") return button != "VIEW";
        d = TestsMark(index, button);
        return true;
    }
    if (!TestBuildMenu(id) || (!TestBuild() && id != nativemenu::ScreenId::ModSettings) ||
        (button != "LEFT" && button != "RIGHT" && button != "X" && button != "Y"))
        return false;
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
