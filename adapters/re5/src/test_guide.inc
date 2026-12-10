// ---- The test guide (included by mod.cpp after hud_modules.inc) ------------------------------------------------------------
// The user's picks in the Online: The Next Level workshop (2026-12-10):
//   T5 "ingame": in tester builds a thin strip at the top of an online arena names the step for this moment of the run
//      ("The Uroboros moves and attacks on both screens"), with LB+Y for WORKED and LB+X for DIDN'T (the user's LB+A would be
//      the knife's slash in RE5's RE4-style Type A controls: test_guide.h). Between arenas the shop lists the steps just
//      played in a TESTS tab, each marked in one press. TESTS keeps the whole list; MOD SETTINGS > TEST GUIDE hides the strip.
//   T6 "desk": the adapter writes `test proof: <key> pass|fail <detail>` where it sees each check's fact, on the host or the
//      guest; the desk reads the uploads for them. Most of them are read here, by watching the arena's state each tick, so
//      the online code itself stays as it was; the few facts only a local flow knows say so themselves (testproof::Prove: the
//      RUN card's MOVE ME check, the relay network's start, a stop's delivery, and the intermission's views below).
// Test builds only (Settings::TestBuild): a public package neither draws, owns a button nor writes a proof.

namespace tg = testguide;

struct TestGuideState {
    bool started = false;
    std::set<std::string> proved;  // each proof once per scope (TestGuideProve)
    // The arena watched: its match and number, its phase last tick, when its fight began.
    std::string arena;
    int phase = -1;
    bool fought = false;
    double fightAt = -1.0;
    double endAgreedAt = -1.0;
    std::uint16_t askJudged = 0;
    bool stuckWas = false, endToldWas = false;
    double nextEnemies = 0.0;
    int bossGen = -1;
    double bossAt = -1.0;
    std::uint32_t bossTop = 0, bossLow = 0;  // the guest's boss bar: its health first seen, and lowest
    std::string lastBoss;                    // the last boss arena's boss (the shop's words)
    // SAVE AND LEAVE agreed: the arena kept for CONTINUE ONLINE RUN, in which match and run.
    int leftGen = -1, leftArena = 0;
    std::uint64_t leftRun = 0;
    // The menus' facts as last seen.
    std::string code;
    std::uint64_t chip = 0;
    testchecks::Marks marks;
    int marksChanges = 0;
    bool sessionSeen = false;
    // The intermission's last view: a "?" stop on screen.
    bool atStop = false;
    tg::StopRecall stops;
    tg::Played played;
    // The strip: the check it names (its index in the sheet, -1 none), its words, whether its buttons are owned or wait for
    // another binding (Midnight Wesker's form moves), the pad last tick, and the mark just made (shown for 2 s).
    int strip = -1;
    std::string stripText;
    bool registered = false, yield = false, yieldTold = false;
    unsigned short pad = 0;
    std::string markedText;
    bool markedWorked = false;
    double markedUntil = 0.0;
};
TestGuideState g_tg;

// One proof line per key, verdict and scope (an arena, a lobby, a stop): the desk counts sessions, not lines.
void TestGuideProve(const char* key, bool pass, const std::string& detail, const std::string& scope) {
    if (g_tg.proved.size() > 4000) g_tg.proved.clear();
    if (!g_tg.proved.insert(std::string(key) + (pass ? "+" : "-") + scope).second) return;
    testproof::Prove(key, pass, detail);
}

// This machine's player and the partner, for a proof's detail ("Sheva bsaa, partner hunk").
std::string TestGuideWho() {
    const auto& st = SpecialsRun().state();
    std::string me = st.character.name.empty() ? std::string("?") : st.character.name;
    if (!st.skin_id.empty()) me += " " + st.skin_id;
    const std::string peer = g_onlineStageStartup && g_onlineStageStartup->bridge ? g_onlineStageStartup->bridge->PeerCharacter() : std::string();
    return me + ", partner " + (peer.empty() ? std::string("?") : peer);
}

// A mark made on the strip or in the shop: kept with the TESTS screen's (test_marks.json), said in the log, shown for 2 s.
void TestGuideMark(int index, testchecks::Mark mark, const char* from, double now) {
    auto& s = g_sendLogs;
    if (index < 0 || index >= static_cast<int>(s.sheet.checks.size())) return;
    const testchecks::Check& c = s.sheet.checks[static_cast<std::size_t>(index)];
    if (testchecks::SetMark(s.marks, s.sheet.version, c.id, mark)) SaveTestMarks();
    RM_LOGI("tests: %s marked %s from %s (%d of %zu marked)", c.id.c_str(), testchecks::Key(mark), from,
            testchecks::MarkedCount(s.sheet, s.marks), s.sheet.checks.size());
    g_tg.markedText = std::string(testchecks::Word(mark)) + ": " + tg::StepText(c, g_tg.lastBoss);
    g_tg.markedWorked = mark == testchecks::Mark::Worked;
    g_tg.markedUntil = now + 2.0;
}

// ---- The proofs ------------------------------------------------------------------------------------------------------------

// The menus' facts: the guest's lobby chip (online-work#1), LOGS SENT (online-work#3), the marks kept (online-work#4).
void TestGuideMenuProofs() {
    auto& t = g_tg;
    auto& s = g_sendLogs;
    if (s.chipLobby && s.chipLobby != t.chip) {
        t.chip = s.chipLobby;
        TestGuideProve("lobby_chip_guest", true,
                       Fmt("the guest's lobby card shows TEST BUILD - BOSSES - MORE ENEMIES (lobby %llu)", static_cast<unsigned long long>(s.chipLobby)),
                       "lobby" + std::to_string(s.chipLobby));
    }
    if (!s.lastCode.empty() && s.lastCode != t.code) {
        t.code = s.lastCode;
        TestGuideProve("logs_sent", true, "LOGS SENT, code " + s.lastCode, "code" + s.lastCode);
    }
    if (s.marks != t.marks) {
        t.marks = s.marks;
        if (++t.marksChanges <= 40) {
            // Read back at once: what TESTS, the strip or the shop marked is what the file now holds.
            const testchecks::Marks kept = testchecks::ParseMarks(ReadSmallFile(SendLogsFile(L"test_marks.json")));
            const int n = testchecks::MarkedCount(s.sheet, s.marks);
            TestGuideProve("marks_kept", kept == s.marks,
                           kept == s.marks ? Fmt("test_marks.json holds the %d mark(s) after a change", n)
                                           : Fmt("test_marks.json does not hold the marks just made (%d marked here)", n),
                           "change" + std::to_string(t.marksChanges));
        }
    }
}

// The boss arena's facts (online-bosses#1-6), on the host from its fight and on the guest from its watch.
void TestGuideBossProofs(double now, const rm::MapDef& map, const std::string& scope) {
    auto& t = g_tg;
    const auto& wave = g->onlineWave;
    const int n = wave.arenaNumber;
    const int stage = map.stage;
    const bool alt = stage == 304 || stage == 108;  // online-bosses#5: U-8 or Popokarimu
    const bool mkono = stage == 308;                // online-bosses#6: Uroboros Mkono, a Long run's arena 8
    const auto moves = [&](bool pass, const std::string& detail) {
        TestGuideProve("boss_moves_guest", pass, detail, scope);
        if (alt) TestGuideProve("alt_boss_moves_guest", pass, detail, scope);
        if (mkono) TestGuideProve("arena8_boss_moves_guest", pass, detail, scope);
    };
    if (wave.isHost) {
        const auto& b = g_onlineStageCombat.boss;
        const std::string name = b.name.empty() ? map.boss->name : b.name;
        if (!b.name.empty())
            TestGuideProve("boss_stage_both", true, Fmt("the host spawned the %s on its own stage %d (arena %d)", name.c_str(), stage, n), scope);
        if (b.fellBack) {
            const std::string why = Fmt("the %s became a champion fight on the host (the guest's PC did not see it move, or it could not spawn)", name.c_str());
            moves(false, why);
            TestGuideProve("boss_stays", false, why, scope);
        } else if (!b.name.empty() && b.sight.verdict() == online_bosses::Verdict::Seen) {
            moves(true, Fmt("the guest's PC saw the %s move (the host's check, arena %d)", name.c_str(), n));
            if (now - b.spawnedAt >= online_bosses::kSightSeconds)
                TestGuideProve("boss_stays", true, Fmt("%.0f s after its spawn the %s is still the boss (host)", now - b.spawnedAt, name.c_str()), scope);
        }
        if (b.beaten && g_onlineStageCombat.cleared)
            TestGuideProve("boss_beaten", true, Fmt("the %s beaten and arena %d cleared (host)", name.c_str(), n), scope);
        return;
    }
    const auto& w = g_onlineBossWatch;
    if (w.stage != stage || w.generation != g->matchGeneration) return;
    if (t.bossGen != g->matchGeneration) {
        t.bossGen = g->matchGeneration;
        t.bossAt = now;
        t.bossTop = t.bossLow = 0;
    }
    const std::string& name = map.boss->name;
    TestGuideProve("boss_stage_both", true, Fmt("the guest's PC is on the %s's own stage %d (arena %d)", name.c_str(), stage, n), scope);
    if (const auto hud = OnlineCombatHud(); hud && hud->champion && hud->champion->kind == netprobe::kRealBossKind && hud->champion->max > 0) {
        if (!t.bossTop) t.bossTop = t.bossLow = hud->champion->hp;
        t.bossLow = std::min(t.bossLow, hud->champion->hp);
    }
    if (w.fellBack) {
        const std::string why = Fmt("the host turned the %s into a champion fight (the guest's PC last saw %s)", name.c_str(),
                                    online_bosses::SeenText(w.watch.seen()));
        moves(false, why);
        TestGuideProve("boss_stays", false, why, scope);
        return;
    }
    if (w.watch.seen() == online_bosses::Seen::Moving)
        moves(true, Fmt("the guest's PC sees the %s moving (arena %d)", name.c_str(), n));
    if (w.real && now - t.bossAt >= online_bosses::kSightSeconds + 1.0)
        TestGuideProve("boss_stays", true, Fmt("%.0f s into arena %d the guest's boss bar is still the %s's", now - t.bossAt, n, name.c_str()), scope);
    if (w.real && wave.displayPhase == 2 && !g_orc.endAgreed)
        TestGuideProve("boss_beaten", true,
                       Fmt("the guest's arena %d cleared after the %s (its bar went from %u to %u on the guest's screen)", n, name.c_str(),
                           static_cast<unsigned>(t.bossTop), static_cast<unsigned>(t.bossLow)),
                       scope);
}

// The online arena's facts: arena 1 began (online-work#10), a stopped start named its side (#11), the boss arena's, other
// enemies on the guest's screen (#2), the RUN card's agreements (#6, #7), STUCK? on the guest's (#9) and CONTINUE's arena (#8).
void TestGuideArenaProofs(double now) {
    auto& t = g_tg;
    const auto& wave = g->onlineWave;
    if (!InRogueOnlineMatch()) {
        t.arena.clear();
        t.phase = -1;
        t.atStop = false;
        return;
    }
    t.sessionSeen = true;
    const bool host = wave.isHost;
    const char* side = host ? "host" : "guest";
    const int n = wave.arenaNumber;
    const std::string scope = std::to_string(g->matchGeneration) + ":" + std::to_string(n);
    if (scope != t.arena) {
        t.arena = scope;
        t.phase = -1;
        t.fought = false;
        t.fightAt = t.endAgreedAt = -1.0;
        t.askJudged = 0;
        t.stuckWas = t.endToldWas = false;
    }
    const rm::MapDef* boss = OnlineArenaOwnsMatch() ? OnlineBossMap() : nullptr;
    const int phase = wave.displayPhase;
    if (phase != t.phase) {
        t.phase = phase;
        if (phase == 1 && !t.fought) {
            t.fought = true;
            t.fightAt = now;
            t.atStop = false;
            t.played.NextArena();  // what the shop listed goes; a stop met after it stays for the next shop
        } else if (phase == 3 && wave.message != kOrcLeaveReason) {
            const std::string& msg = wave.message;
            if (!t.fought) {
                TestGuideProve("stop_named_side", tg::StopNamesSide(msg),
                               Fmt("arena %d's start stopped on the %s's PC: \"%s\"", n, side, msg.c_str()), scope);
                if (n == 1)
                    TestGuideProve("arena1_began", false, Fmt("arena 1 stopped before it began on the %s's PC: \"%s\" (%s)", side, msg.c_str(),
                                                              TestGuideWho().c_str()), scope);
            } else if (n == 1 && now - t.fightAt < 15.0) {
                TestGuideProve("arena1_began", false, Fmt("arena 1 stopped %.0f s in on the %s's PC: \"%s\" (%s)", now - t.fightAt, side,
                                                          msg.c_str(), TestGuideWho().c_str()), scope);
            }
            if (t.fought && boss)
                TestGuideProve("boss_beaten", false, Fmt("boss arena %d stopped on the %s's PC: \"%s\"", n, side, msg.c_str()), scope);
        }
    }
    // Arena 1 began, and its first 15 s passed without a stop (or it cleared sooner).
    if (n == 1 && t.fought && (phase == 2 || (phase == 1 && now - t.fightAt >= 15.0)))
        TestGuideProve("arena1_began", true, Fmt("arena 1 began on the %s's PC and ran its first 15 s (%s)", side, TestGuideWho().c_str()), scope);
    if (boss && boss->boss) {
        t.lastBoss = boss->boss->name;
        if (phase >= 1) TestGuideBossProofs(now, *boss, scope);
    }
    // Other enemies than the Town Majini on the guest's screen (not in a boss arena: its boss is one of its own).
    if (!host && !boss && phase == 1 && now >= t.nextEnemies) {
        t.nextEnemies = now + 2.0;
        std::set<std::string> others;
        for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
            if (e.hp <= 0) continue;
            const std::string cls = engine::ClassName(e.object);
            if (!cls.empty() && cls != "uEm10") others.insert(cls);
        }
        if (!others.empty()) {
            std::string list;
            for (const auto& c : others) list += (list.empty() ? "" : ", ") + c;
            TestGuideProve("more_enemies_guest", true, Fmt("the guest's PC shows %s besides the Town Majini (arena %d)", list.c_str(), n), scope);
        }
    }
    // END THIS ARENA agreed: both screens end the arena (the guest is told, the host cuts it).
    if (!host && g_orc.endTold && !t.endToldWas)
        TestGuideProve("end_arena_agreed", true, Fmt("the host ended arena %d as both agreed: ARENA ENDED on the guest's screen", n), scope);
    t.endToldWas = g_orc.endTold;
    if (host && g_orc.endAgreed) {
        if (phase == 2) {
            TestGuideProve("end_arena_agreed", true, Fmt("arena %d ended as both agreed: ARENA ENDED on the host's screen", n), scope);
        } else if (phase == 1) {
            if (t.endAgreedAt < 0.0) t.endAgreedAt = now;
            else if (now - t.endAgreedAt > 5.0)
                TestGuideProve("end_arena_agreed", false, Fmt("END THIS ARENA agreed, but arena %d still runs on the host 5 s later", n), scope);
        }
    }
    // END THIS ARENA refused (B) or not answered in time: the arena goes on.
    const orc::AskView& q = g_orc.seen;
    if (q.kind == orc::Kind::EndArena && (q.status == orc::Status::Refused || q.status == orc::Status::TimedOut) && q.serial &&
        q.serial != t.askJudged && phase == 1) {
        t.askJudged = q.serial;
        TestGuideProve("end_arena_declined", true,
                       Fmt("END THIS ARENA %s (asked by %s): arena %d goes on (%s)",
                           q.status == orc::Status::Refused ? "refused with B" : "not answered in time",
                           q.asker == OrcMySeat() ? "this player" : "the partner", n, side),
                       scope + ":" + std::to_string(q.serial));
    }
    // STUCK? on the guest's screen too (the host's watch raised it).
    if (!host && g_orc.stuckShowing && !t.stuckWas)
        TestGuideProve("stuck_card_both", true, Fmt("the STUCK? card shows on the guest's screen too (arena %d)", n),
                       scope + ":" + std::to_string(g_orc.stuckCard));
    t.stuckWas = g_orc.stuckShowing;
    // SAVE AND LEAVE agreed: the arena kept; CONTINUE ONLINE RUN must start that one.
    if (g_orcLeavingGeneration == g->matchGeneration && t.leftGen != g->matchGeneration) {
        t.leftGen = g->matchGeneration;
        t.leftArena = OrcKeptArena();
        t.leftRun = g_onlineStageStartup ? g_onlineStageStartup->firstEpoch : 0;
    }
    if (t.leftArena > 0 && g_onlineStageStartup && g_onlineStageStartup->generation == g->matchGeneration &&
        g->matchGeneration != t.leftGen && g_onlineStageStartup->continuedArena > 0) {
        const auto& st = *g_onlineStageStartup;
        if (!t.leftRun || st.firstEpoch == t.leftRun)
            TestGuideProve("continue_same_arena", st.continuedArena == t.leftArena,
                           Fmt("SAVE AND LEAVE kept arena %d; CONTINUE ONLINE RUN started arena %d (%s)", t.leftArena, st.continuedArena, side),
                           "left" + std::to_string(t.leftGen));
        t.leftArena = 0;
    }
}

// Each intermission view this machine shows (OnlineStageIntermission::ShowOwnerView, both machines): the "?" stops' facts
// (stops-online#1, 2, 3, 5) and the stop moment for the guide.
void TestGuideSawView(const online_intermission::View& view, bool host) {
    if (!TestBuild()) return;
    using online_intermission::Phase;
    auto& t = g_tg;
    const char* side = host ? "host" : "guest";
    const bool atStop = view.phase == Phase::Stop;
    t.atStop = atStop || (view.phase == Phase::Pick && view.stop.index > 0);
    if (t.atStop) t.played.See(tg::Moment::Stop);
    const std::string scope = std::to_string(view.epoch);
    if (view.phase == Phase::Route) {
        int stops = 0;
        for (std::size_t i = 0; i < view.count && i < view.rows.size(); ++i)
            stops += view.rows[i].catalogId == online_intermission::kStopRouteId ? 1 : 0;
        if (stops)
            TestGuideProve("stop_on_map", true, Fmt("the run map shows %d \"?\" stop(s) among %u routes (%s)", stops, static_cast<unsigned>(view.count), side),
                           scope);
    }
    const auto& s = view.stop;
    const std::string stopScope = scope + ":" + std::to_string(s.index);
    if (atStop && s.votes[0] && s.votes[1])
        TestGuideProve("stop_votes_seen", true,
                       Fmt("both votes seen on the %s's screen at stop %u: P1 choice %u, P2 choice %u", side, static_cast<unsigned>(s.index),
                           static_cast<unsigned>(s.votes[0]), static_cast<unsigned>(s.votes[1])),
                       stopScope);
    if (s.chosen && s.votes[0] && s.votes[1] && s.votes[0] != s.votes[1]) {
        const bool drawn = (s.flags & online_intermission::kStopDrawn) != 0;
        TestGuideProve("stop_draw_same", drawn,
                       drawn ? Fmt("split vote drawn at random: choice %u on the %s's screen", static_cast<unsigned>(s.chosen), side)
                             : Fmt("split vote (P1 %u, P2 %u) settled on choice %u without a draw (%s)", static_cast<unsigned>(s.votes[0]),
                                   static_cast<unsigned>(s.votes[1]), static_cast<unsigned>(s.chosen), side),
                       scope + ":" + std::to_string(s.serial));
    }
    const auto* startup = g_onlineStageStartup.get();
    const bool resumed = startup && startup->continuedArena > 0;
    const bool travelling = view.phase == Phase::Chosen;
    if (const auto v = t.stops.See(g->matchGeneration, startup ? startup->firstEpoch : 0, resumed, atStop, s.index, view.count, s.chosen != 0,
                                   travelling)) {
        TestGuideProve("stop_resumed", v->pass,
                       v->pass ? Fmt("the stop left at its vote came back the same: stop %d with %d choices (%s)", v->index, v->choices, side)
                               : Fmt("a different stop came back: stop %d with %d choices, it was stop %d with %d (%s)", v->index, v->choices,
                                     v->wasIndex, v->wasChoices, side),
                       "resume" + scope);
    }
}

// ---- The strip and the shop's rows -----------------------------------------------------------------------------------------

// The moments live now (test_guide.h Moment).
unsigned TestGuideLive(double now) {
    auto& t = g_tg;
    const auto& wave = g->onlineWave;
    unsigned live = 0;
    if (InRogueOnlineMatch() && OnlineArenaOwnsMatch() && wave.displayPhase == 1) {
        live |= tg::Bit(tg::Moment::Arena);
        if (OnlineBossMap()) live |= tg::Bit(tg::Moment::Boss);
        if (wave.arenaNumber == 1 && t.fightAt >= 0.0 && now - t.fightAt < 30.0) live |= tg::Bit(tg::Moment::Arena1);
        if (g->runCardOpen) live |= tg::Bit(tg::Moment::RunCard);
    }
    if (g_orc.stuckShowing) live |= tg::Bit(tg::Moment::Stuck);
    if (t.atStop && InRogueOnlineMatch()) live |= tg::Bit(tg::Moment::Stop);
    if (nativemenu::IsShowing(nativemenu::ScreenId::OnlineLobby)) live |= tg::Bit(tg::Moment::Lobby);
    if (t.sessionSeen && !g->match.inMatch && SendLogsAtMenus()) live |= tg::Bit(tg::Moment::Menus);
    return live;
}

void TestGuideStrip(double now, unsigned live) {
    auto& t = g_tg;
    auto& s = g_sendLogs;
    const bool want = g->settings.testGuide && (live & tg::Bit(tg::Moment::Arena)) && !g_orc.cardShowing && !g_orc.stuckShowing &&
                      !matchui::IsOpen() && !matchui::PauseMenuOpen();
    const int index = want ? tg::StripCheck(s.sheet, s.marks, live) : -1;
    if (index != t.strip) {
        t.strip = index;
        if (index >= 0) {
            const testchecks::Check& c = s.sheet.checks[static_cast<std::size_t>(index)];
            t.stripText = tg::StepText(c, t.lastBoss);
            RM_LOGI("test guide: the strip asks %s, \"%s\" (%s WORKED, %s DIDN'T)", c.id.c_str(), t.stripText.c_str(), tg::kWorkedKeys,
                    tg::kDidntKeys);
        }
    }
    // The press: LB held, then Y or X (the hook owns the combo while the strip shows, so the game sees neither).
    const unsigned short pad = RawXInputButtons();
    const unsigned short pressed = static_cast<unsigned short>(pad & ~t.pad);
    t.pad = pad;
    if (t.strip >= 0 && t.registered && !t.yield) {
        if (const auto mark = tg::StripPress(pad, pressed))
            TestGuideMark(t.strip, *mark, *mark == testchecks::Mark::Worked ? "the guide's strip (LB+Y)" : "the guide's strip (LB+X)", now);
    }
}

// The shop's TESTS tab: the steps needing eyes of the moments just played, with their marks; the marks made there.
void TestGuideShop(double now) {
    auto& t = g_tg;
    auto& s = g_sendLogs;
    std::vector<tg::ShopRow> rows;
    for (const int i : t.played.Checks(s.sheet)) {
        const testchecks::Check& c = s.sheet.checks[static_cast<std::size_t>(i)];
        rows.push_back({c.id, tg::StepText(c, t.lastBoss), c.text, testchecks::MarkOf(s.marks, s.sheet.version, c.id)});
    }
    if (g_testGuideShop.Offer(std::move(rows)) && OnlineShopShowing()) matchui::RequestRefresh();
    if (g_testGuideShop.TakeShown()) t.played.Shown();
    for (const auto& [id, mark] : g_testGuideShop.TakeChosen()) {
        for (std::size_t i = 0; i < s.sheet.checks.size(); ++i)
            if (s.sheet.checks[i].id == id) TestGuideMark(static_cast<int>(i), mark, "the shop's TESTS tab", now);
    }
}

// The game thread, each tick (after DriveSendLogs): proofs on, the facts watched, the strip and the shop's rows.
void DriveTestGuide(double now) {
    const bool on = TestBuild();
    testproof::SetOn(on);
    auto& t = g_tg;
    if (!on || !g_sendLogs.started) {
        t.strip = -1;
        return;
    }
    auto& s = g_sendLogs;
    if (!t.started) {
        t.started = true;
        t.code = s.lastCode;
        t.marks = s.marks;
        const int n = testchecks::MarkedCount(s.sheet, s.marks);
        const auto eyes = std::count_if(s.sheet.checks.begin(), s.sheet.checks.end(), [](const testchecks::Check& c) { return c.eyes; });
        const auto proofs = std::count_if(s.sheet.checks.begin(), s.sheet.checks.end(), [](const testchecks::Check& c) { return !c.proof.empty(); });
        RM_LOGI("test guide: %zu check(s), %d needing eyes, %d proved from the logs; the strip %s", s.sheet.checks.size(), static_cast<int>(eyes),
                static_cast<int>(proofs), g->settings.testGuide ? "ON" : "OFF (MOD SETTINGS > TEST GUIDE)");
        if (n > 0)
            TestGuideProve("marks_kept", true, Fmt("%d mark(s) for %s read back from test_marks.json at this start", n, s.sheet.version.c_str()),
                           "start");
    }
    TestGuideMenuProofs();
    TestGuideArenaProofs(now);
    const unsigned live = TestGuideLive(now);
    t.played.SeeAll(live);
    TestGuideStrip(now, live);
    TestGuideShop(now);
}

// DriveSpecial's bindings: the strip's two combos while it names a check (owned at once, no wait: a lone LB still readies
// the knife at once, and only "LB held, then Y or X" is the guide's). Another binding of the same combo (Midnight Wesker's
// form moves while he is transformed) goes first; the strip then says the marks wait.
void AddTestGuideInputs(std::vector<OwnedInput>& owned) {
    auto& t = g_tg;
    t.registered = false;
    if (t.strip < 0 || !TestBuild() || !g->settings.testGuide) return;
    std::vector<unsigned short> combos;
    for (const OwnedInput& o : owned) combos.push_back(o.xinput);
    const bool yield = tg::StripYields(combos);
    if (yield != t.yield && !t.yieldTold) {
        t.yieldTold = true;
        RM_LOGI("test guide: the strip's %s and %s wait while the form's moves own them", tg::kWorkedKeys, tg::kDidntKeys);
    }
    t.yield = yield;
    if (yield) return;
    owned.push_back(OwnedInput{-1, tg::kWorkedCombo, 0, 0});
    owned.push_back(OwnedInput{-1, tg::kDidntCombo, 0, 0});
    t.registered = true;
}

// The strip, at the top centre in the HUD's Kijuju Heat look: TEST, the step, its two buttons; a mark just made for 2 s.
void DrawTestGuide(double now) {
    auto& t = g_tg;
    if (!TestBuild() || !g->settings.testGuide) return;
    const bool marked = now < t.markedUntil;
    if (t.strip < 0 && !marked) return;
    if (matchui::IsOpen() || matchui::PauseMenuOpen() || overlay::IsFocused() || mapeditor::Open() || g_orc.cardShowing || g_orc.stuckShowing)
        return;
    HudCanvas c;
    if (!HudCanvasNow(c)) return;
    HudPen p;
    p.list = c.list;
    p.base = c.base;
    p.ox = c.ox;
    p.oy = c.oy;
    p.scale = c.text;
    p.body = c.body;
    p.value = c.value;
    p.display = c.display;
    bool pad = false;
    for (int u = 0; u < 4; ++u) pad = pad || XInputConnected(u);
    std::string step = marked ? t.markedText : t.stripText;
    if (step.size() > 72) step = step.substr(0, 69) + "...";
    const std::string keys = marked ? std::string()
                             : !pad ? std::string("MARK IT IN THE SHOP'S TESTS TAB")
                             : t.yield ? std::string("MARK IT ONCE THE FORM ENDS")
                                       : std::string(tg::kWorkedKeys) + " WORKED   " + tg::kDidntKeys + " DIDN'T";
    constexpr float kSize = 13.0f, kH = 24.0f;
    const float tagW = HudPen::W(p.value, kSize, "TEST"), stepW = HudPen::W(p.value, kSize, step.c_str());
    const float keysW = keys.empty() ? 0.0f : HudPen::W(p.value, kSize, keys.c_str());
    const float w = 12.0f + tagW + 12.0f + stepW + (keys.empty() ? 12.0f : 18.0f + keysW + 12.0f);
    p.x0 = (1280.0f - w * p.scale) * 0.5f;
    p.y0 = 6.0f;
    p.Slab(0.0f, 0.0f, w, kH, kHudSlab, 6.0f);
    p.Fill(6.0f, 0.0f, w, 2.0f, marked ? (t.markedWorked ? kHudGood : kHudWarn) : kHudAccent);
    p.Text(p.value, kSize, 12.0f, 5.0f, kHudGold, "TEST", 1.0f, false);
    p.Text(p.value, kSize, 12.0f + tagW + 12.0f, 5.0f, marked ? (t.markedWorked ? kHudGood : kHudWarn) : kHudWhite, step.c_str());
    if (!keys.empty()) p.Text(p.value, kSize, w - 12.0f - keysW, 5.0f, t.yield || !pad ? kHudDim : kHudAccent, keys.c_str(), 1.0f, false);
}
