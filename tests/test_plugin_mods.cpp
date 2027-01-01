// Enhanced Movement beside Rogue Mercenaries (adapters/re5/src/plugin_mods.h; the user, 2026-12-04: "how do I make it so
// people understand easily what to do and that it works so I don't ask them to do something that will not solve their
// issues"): MOD SETTINGS' line says it runs, or the one thing that would make it run, from what is there.
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/plugin_mods.h"

using namespace rmre5::pluginmods;

TEST_CASE("Enhanced Movement's folder is the one beside its plugins folder", "[modfiles]") {
    CHECK(CopyRoot(L"C:\\Game\\plugins\\RE5EnhancedMovement.dll") == L"C:\\Game");
    CHECK(CopyRoot(L"C:\\Game\\RogueMercenaries\\mods\\Enhanced Movement\\EM 3.5\\ENHANCED MOVEMENT\\Plugins\\RE5EnhancedMovement.dll") ==
          L"C:\\Game\\RogueMercenaries\\mods\\Enhanced Movement\\EM 3.5\\ENHANCED MOVEMENT");
    CHECK(CopyRoot(L"C:/Game/mods/x/RE5EnhancedMovement.dll") == L"C:/Game/mods/x");  // no plugins folder: its own
    CHECK(CopyRoot(L"RE5EnhancedMovement.dll").empty());
    CHECK(FileName(L"C:\\a\\b\\RE5EnhancedMovement.dll") == L"RE5EnhancedMovement.dll");
    CHECK(SameText(FileName(L"x/re5enhancedmovement.DLL"), kEmDll));
    CHECK(HasText(L"C:\\Game\\plugins\\EnchancedMovement.dll", L"movement"));  // a player's renamed loader
    CHECK_FALSE(HasText(L"C:\\Game\\plugins\\InputFix.dll", L"movement"));
    CHECK(kMotionTail == L"pawn\\pl\\");  // lowercase: the redirect's tail
}

TEST_CASE("nothing of Enhanced Movement: no line", "[modfiles]") {
    const Status s = Judge(Facts{});
    CHECK_FALSE(s.show);
    CHECK_FALSE(s.problem);
}

TEST_CASE("running with its moves: RUNNING, nothing to do", "[modfiles]") {
    Facts f;
    f.running = true;
    f.foundAtStart = true;
    f.foundNow = true;
    f.moves = 66;
    const Status s = Judge(f);
    CHECK(s.show);
    CHECK_FALSE(s.problem);
    CHECK(s.value == "RUNNING");
    CHECK(s.help.find("OPTIONS") != std::string::npos);
    // Run by its own loader from plugins\ (the mod a plugin of it): the start did not look, it runs all the same.
    f.foundAtStart = false;
    CHECK(Judge(f).value == "RUNNING");
}

TEST_CASE("running without its moves: the one fix is its whole download in its folder", "[modfiles]") {
    Facts f;
    f.running = true;
    f.foundAtStart = true;
    const Status s = Judge(f);
    CHECK(s.problem);
    CHECK(s.value == "MOVES MISSING");
    CHECK(s.help.find("mods\\Enhanced Movement") != std::string::npos);
}

TEST_CASE("unpacked or put there after the game started: restart, not anything else", "[modfiles]") {
    Facts f;
    f.foundNow = true;
    f.unpackProblem = "an older download";  // an earlier one failed; the one there now is what counts
    const Status s = Judge(f);
    CHECK(s.problem);
    CHECK(s.value == "RESTART THE GAME");
    CHECK(s.help.find("Restart") != std::string::npos);
}

TEST_CASE("there at the start but not running: its error and the log, no step that would not help", "[modfiles]") {
    Facts f;
    f.foundAtStart = true;
    f.foundNow = true;
    f.startError = 193;
    Status s = Judge(f);
    CHECK(s.value == "COULD NOT START");
    CHECK(s.help.find("(error 193)") != std::string::npos);
    CHECK(s.help.find("adapter.log") != std::string::npos);
    CHECK(s.help.find("mods\\") == std::string::npos);  // moving it would not help
    f.startError = 0;
    s = Judge(f);
    CHECK(s.value == "COULD NOT START");
    CHECK(s.help.find("(error") == std::string::npos);
}

TEST_CASE("its download unpacking, then failed: said as it is", "[modfiles]") {
    Facts f;
    f.unpacking = true;
    CHECK(Judge(f).value == "UNPACKING");
    f.unpacking = false;
    f.unpackProblem = "a damaged file";
    const Status s = Judge(f);
    CHECK(s.value == "NOT UNPACKED");
    CHECK(s.help.find("a damaged file") != std::string::npos);
    CHECK(s.help.find("Extract it into mods\\Enhanced Movement") != std::string::npos);
}

TEST_CASE("only its loader (or its .ini) about: put the whole download in its folder", "[modfiles]") {
    Facts f;
    f.loaderOnly = true;
    const Status s = Judge(f);
    CHECK(s.problem);
    CHECK(s.value == "NOT INSTALLED");
    CHECK(s.help.find("whole download into mods\\Enhanced Movement") != std::string::npos);
    // With a copy of the mod itself there, the loader alone is not the story.
    f.running = true;
    f.moves = 66;
    CHECK(Judge(f).value == "RUNNING");
}

TEST_CASE("its log says whether its hooks went in, from this start's part", "[modfiles]") {
    // The user's Deck, 2026-12-04 10:51 (EM 0.3.37's log as it was): checked, then left everything out.
    const std::string off = "=== RE5 Enhanced Movement v0.3.37.6.211.33 ===\nWaiting for unpacked game code; no hooks are installed yet.\n"
                            "Startup pending validation = 0x00000014\nRuntime ready after checks = 0x00000005\n"
                            "ERROR: hook install failed; rollback attempted.\n";
    CHECK(EmHookState(off) == EmHooks::Off);
    CHECK(EmHookState("Waiting for unpacked game code; no hooks are installed yet.\nHooks installed successfully. .131 uses native\n") ==
          EmHooks::Installed);
    CHECK(EmHookState("ERROR: compatible runtime did not become ready within 120 seconds; nothing patched.\n") == EmHooks::Off);
    CHECK(EmHookState("Waiting for unpacked game code; no hooks are installed yet.\nStartup pending validation = 0x00000089\n") ==
          EmHooks::Pending);
    CHECK(EmHookState("") == EmHooks::Unknown);
    // A file with an earlier start in it: only the last start counts.
    CHECK(EmHookState(off + "Waiting for unpacked game code; no hooks are installed yet.\nHooks installed successfully.\n") ==
          EmHooks::Installed);
    CHECK(EmHookState("Waiting for unpacked game code\nHooks installed successfully.\n" + off) == EmHooks::Off);
}

TEST_CASE("loaded but turned itself off: never RUNNING, and no step of the player's", "[modfiles]") {
    Facts f;
    f.running = true;
    f.foundAtStart = true;
    f.moves = 66;
    f.hooks = EmHooks::Off;
    const Status s = Judge(f);
    CHECK(s.show);
    CHECK(s.problem);
    CHECK(s.value == "TURNED ITSELF OFF");
    CHECK(s.help.find("RE5EnhancedMovement.log") != std::string::npos);
    CHECK(s.help.find("mods\\Enhanced Movement") == std::string::npos);  // moving its files would not help
    f.hooks = EmHooks::Installed;
    CHECK(Judge(f).value == "RUNNING");
    f.hooks = EmHooks::Unknown;  // no log, or a version that says it otherwise
    CHECK(Judge(f).value == "RUNNING");
}

TEST_CASE("a loaded EM with its archive ready is still starting until validation finishes", "[modfiles]") {
    const std::string log = "ASSET248: private ARC ready\nWaiting for unpacked game code; no hooks are installed yet.\n"
                            "Startup pending validation = 0x0000000C\n";
    Facts f;
    f.running = true;
    f.arc = EmArcState(log);
    f.limitsRead = true;
    f.hooks = EmHookState("Hooks installed successfully.\n" + log);
    CHECK_FALSE(EmFinished(f.hooks));
    CHECK(Judge(f).value == "STARTING");
    CHECK_FALSE(Judge(f).problem);
    f.hooks = EmHookState(log + "Hooks installed successfully.\n");
    CHECK(Judge(f).value == "LIMITED IN RUNS");
    f.hooks = EmHookState(log + "ERROR: compatible runtime did not become ready within 120 seconds; nothing patched.\n");
    CHECK(Judge(f).value == "TURNED ITSELF OFF");
}

TEST_CASE("4.0's moves come in one archive it opens itself: RUNNING, not MOVES MISSING", "[modfiles]") {
    CHECK(IsEmMoveArchive(L"RE5EM_Legs.arc"));  // 4.0's (2026-11-25)
    CHECK(IsEmMoveArchive(L"re5em_legs.ARC"));
    CHECK_FALSE(IsEmMoveArchive(L"RE5EM_Legs.arc.bak"));
    CHECK_FALSE(IsEmMoveArchive(L"RE5EM_.arc"));
    CHECK_FALSE(IsEmMoveArchive(L"uPl00.arc"));
    CHECK_FALSE(IsEmMoveArchive(L"rmEffects.arc"));

    // Its log's first line as written on the user's PC, 2026-12-10 23:05 (4.0 from mods\Enhanced Movement).
    const std::string ready = "ASSET248: private ARC ready; populated native/custom motion slots always win.\n"
                              "=== RE5 Enhanced Movement v0.3.37.6.211.103.13 | SHEVA IMPALE STOCK GRIP ===\n"
                              "Waiting for unpacked game code; no hooks are installed yet.\nHooks installed successfully.\n";
    const std::string missing = "ASSET248: private ARC missing; native animations retained.\n";
    const std::string invalid = "ASSET248: invalid private ARC; native animations retained.\n";
    CHECK(EmArcState(ready) == EmArc::Ready);
    CHECK(EmArcState(missing) == EmArc::Missing);
    CHECK(EmArcState(invalid) == EmArc::Missing);
    CHECK(EmArcState("=== RE5 Enhanced Movement v0.3.37.6.211.33 ===\nHooks installed successfully.\n") == EmArc::Unsaid);  // 3.5
    CHECK(EmArcState("") == EmArc::NoLog);
    CHECK(EmArcState(missing + ready) == EmArc::Ready);  // the last start's word
    CHECK(EmArcState(ready + invalid) == EmArc::Missing);
    CHECK(EmHookState(ready) == EmHooks::Installed);  // the archive line before the start does not hide the hooks' line

    // The user's PC: it runs, its log says the archive is ready, no loose .lmt files anywhere.
    Facts f;
    f.running = true;
    f.foundAtStart = true;
    f.foundNow = true;
    f.hooks = EmHooks::Installed;
    f.arc = EmArc::Ready;
    f.moveArchive = true;
    CHECK(Judge(f).value == "RUNNING");
    CHECK_FALSE(Judge(f).problem);
    f.moveArchive = false;  // its word alone is enough (it may find the archive where this mod does not look)
    CHECK(Judge(f).value == "RUNNING");
    f.arc = EmArc::NoLog;  // no log to ask: the archive beside it is the proof
    f.moveArchive = true;
    CHECK(Judge(f).value == "RUNNING");
    // A version before 4.0 (its log never names the archive) beside a 4.0 archive left over: that version never reads it.
    f.arc = EmArc::Unsaid;
    CHECK(Judge(f).value == "MOVES MISSING");
    f.moves = 66;  // with its own loose moves it runs as it always did
    CHECK(Judge(f).value == "RUNNING");
    f.moves = 0;
    // It says it runs without them: that is the truth, whatever lies beside it.
    f.arc = EmArc::Missing;
    CHECK(Judge(f).value == "MOVES MISSING");
    CHECK(Judge(f).problem);
    f.moves = 66;
    CHECK(Judge(f).value == "MOVES MISSING");
}

TEST_CASE("each line of the help fits the menu's help box", "[modfiles]") {
    std::vector<Facts> cases(8);
    cases[0].running = true, cases[0].moves = 66;
    cases[1].running = true;
    cases[2].foundNow = true;
    cases[3].foundAtStart = true, cases[3].startError = 3221225477ul;  // the largest an error can print
    cases[4].unpacking = true;
    cases[5].unpackProblem = std::string(44, 'x');  // EmStatus cuts the reason to 44
    cases[6].loaderOnly = true;
    cases[7].running = true, cases[7].moves = 66, cases[7].hooks = EmHooks::Off;
    for (const Facts& f : cases) {
        const Status s = Judge(f);
        INFO(s.value << ": " << s.help);
        std::size_t start = 0;
        while (start <= s.help.size()) {
            std::size_t end = s.help.find('\n', start);
            if (end == std::string::npos) end = s.help.size();
            CHECK(end - start <= 48);  // as wide as MUSIC's and LEADERBOARDS' help
            start = end + 1;
        }
        CHECK(("ENHANCED MOVEMENT   " + s.value).size() <= 40);
    }
}
