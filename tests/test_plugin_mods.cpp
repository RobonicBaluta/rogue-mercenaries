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

TEST_CASE("each line of the help fits the menu's help box", "[modfiles]") {
    std::vector<Facts> cases(7);
    cases[0].running = true, cases[0].moves = 66;
    cases[1].running = true;
    cases[2].foundNow = true;
    cases[3].foundAtStart = true, cases[3].startError = 3221225477ul;  // the largest an error can print
    cases[4].unpacking = true;
    cases[5].unpackProblem = std::string(44, 'x');  // EmStatus cuts the reason to 44
    cases[6].loaderOnly = true;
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
