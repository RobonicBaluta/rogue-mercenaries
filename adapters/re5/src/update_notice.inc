// "A new version is out" (roadmap a-mod-launcher; the user's answer on the "A mod launcher" workshop, 2026-12-17: a card in
// the game, "update: card"). Included by mod.cpp after send_logs_drive.inc.
//
// The first time a start reaches the menus, the game asks Rogue Launcher's server for its newest versions (update_check.h).
// A version newer than this build (the public list's; a test build's the tester list's too, rm::launcher::NewerThan) opens
// a card above the Rogue menu the next time that menu opens: once per version (update_notice.json in the data folder keeps
// the last one shown). Local to each PC: an online partner sees nothing of it.

struct UpdateNoticeState {
    bool loaded = false;  // update_notice.json read
    bool asked = false;   // the server asked this start
    std::string newer;    // the version the server named, newer than this build ("": none, or not known yet)
    std::string shown;    // the last version whose card was shown
};
UpdateNoticeState g_update;

bool UpdateNoticePending() { return !g_update.newer.empty() && g_update.newer != g_update.shown; }

void DriveUpdateNotice() {
    auto& u = g_update;
    if (!u.loaded) {
        u.loaded = true;
        const nlohmann::json state = nlohmann::json::parse(ReadSmallFile(SendLogsFile(L"update_notice.json")), nullptr, false);
        if (state.is_object()) u.shown = state.value("shown", std::string());
    }
    if (!u.asked) {
        if (!SendLogsAtMenus()) return;  // never at the game's start: the menus first
        u.asked = true;
        updatecheck::Start();
        return;
    }
    if (std::optional<std::string> answer = updatecheck::Take()) {
        u.newer = rm::launcher::NewerThan(*answer, kModVersion, TestBuild());
        const std::string what = answer->empty() ? "no answer" : u.newer.empty() ? "this is the newest" : "newer: " + u.newer;
        RM_LOGI("update check: %s (this build %s%s)", what.c_str(), kModVersion, TestBuild() ? ", a test build" : "");
    }
}

nativemenu::Screen UpdateNoticeCard() {
    auto& u = g_update;
    nativemenu::Screen screen;
    screen.confirm = true;  // the confirm card's look, its one button A
    screen.motion = "update notice";
    screen.header = "A NEW VERSION IS OUT";
    nativemenu::Item ok{"OK",
                        "Rogue Mercenaries " + u.newer + " is out (this is " + kModVersion + ").\n"
                        "Rogue Launcher updates it in one press,\nor get it from " + (TestBuild() ? "#beta-builds on Discord." : "Nexus Mods."),
                        false, 0, ""};
    ok.key = "update:notice";
    screen.items.push_back(std::move(ok));
    if (UpdateNoticePending()) {
        u.shown = u.newer;  // once per version
        WriteSmallFile(SendLogsFile(L"update_notice.json"), nlohmann::json{{"shown", u.shown}}.dump(2) + "\n");
        RM_LOGI("update check: the card for %s shown", u.shown.c_str());
    }
    return screen;
}

// Model::Build's, after the test build's: the card above the Rogue menu when nothing else opens there, and the card itself.
void UpdateNoticeScreen(nativemenu::ScreenId id, nativemenu::Screen& screen) {
    if (id == nativemenu::ScreenId::Main && screen.openAbove < 0 && UpdateNoticePending())
        screen.openAbove = static_cast<int>(nativemenu::ScreenId::UpdateNotice);
    else if (id == nativemenu::ScreenId::UpdateNotice)
        screen = UpdateNoticeCard();
}

// Model::Decide's and Press's for the card: A (OK) closes it; every other button but View stays on it.
bool UpdateNoticeDecide(nativemenu::ScreenId id, nativemenu::Decision& d) {
    if (id != nativemenu::ScreenId::UpdateNotice) return false;
    d.outcome = nativemenu::Outcome::Back;
    return true;
}
bool UpdateNoticePress(nativemenu::ScreenId id, const std::string& button) { return id == nativemenu::ScreenId::UpdateNotice && button != "VIEW"; }
