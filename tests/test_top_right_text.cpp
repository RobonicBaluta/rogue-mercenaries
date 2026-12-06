// MOD SETTINGS > TOP RIGHT TEXT (top_right_text.h, 2026-12-06): the "Rogue Mercenaries - Play menu or F7" line ALWAYS, on
// the MENUS ONLY or HIDDEN; MENUS ONLY from the start (the workshop "Top Right Text").
#include <catch_amalgamated.hpp>

#include <string>

#include "../adapters/re5/src/settings.h"
#include "../adapters/re5/src/top_right_text.h"

using namespace rmre5;

TEST_CASE("Top right text starts as MENUS ONLY, for new installs and older menu_settings.json files alike", "[top-right-text]") {
    CHECK(toprighttext::kDefault == toprighttext::kMenusOnly);
    CHECK(Settings{}.topRightText == toprighttext::kMenusOnly);
    // A 0.3.6c file has no "top_right_text": LoadSettings reads "" and keeps the default.
    CHECK(toprighttext::FromKey("", Settings{}.topRightText) == toprighttext::kMenusOnly);
}

TEST_CASE("MENUS ONLY shows the line in the menus and hides it while a character is in the world", "[top-right-text]") {
    CHECK(toprighttext::Shows(toprighttext::kMenusOnly, false));
    CHECK_FALSE(toprighttext::Shows(toprighttext::kMenusOnly, true));
    CHECK(toprighttext::Shows(toprighttext::kAlways, false));
    CHECK(toprighttext::Shows(toprighttext::kAlways, true));
    CHECK_FALSE(toprighttext::Shows(toprighttext::kHidden, false));
    CHECK_FALSE(toprighttext::Shows(toprighttext::kHidden, true));
}

TEST_CASE("Pressing the row goes ALWAYS, MENUS ONLY, HIDDEN and round again", "[top-right-text]") {
    CHECK(std::string(toprighttext::Value(toprighttext::kAlways)) == "ALWAYS");
    CHECK(std::string(toprighttext::Value(toprighttext::kMenusOnly)) == "MENUS ONLY");
    CHECK(std::string(toprighttext::Value(toprighttext::kHidden)) == "HIDDEN");
    CHECK(toprighttext::Next(toprighttext::kAlways) == toprighttext::kMenusOnly);
    CHECK(toprighttext::Next(toprighttext::kMenusOnly) == toprighttext::kHidden);
    CHECK(toprighttext::Next(toprighttext::kHidden) == toprighttext::kAlways);
}

TEST_CASE("menu_settings.json keeps the top right text as a word and reads it back", "[top-right-text]") {
    for (const int mode : {toprighttext::kAlways, toprighttext::kMenusOnly, toprighttext::kHidden}) {
        CHECK(toprighttext::FromKey(toprighttext::Key(mode), toprighttext::kDefault) == mode);
    }
    CHECK(std::string(toprighttext::Key(toprighttext::kHidden)) == "hidden");
    CHECK(toprighttext::FromKey("HIDDEN", toprighttext::kAlways) == toprighttext::kAlways);  // not a word it writes
    // A number out of range (a hand-edited file) is the default.
    CHECK(toprighttext::Clamp(7) == toprighttext::kMenusOnly);
    CHECK(std::string(toprighttext::Value(-1)) == "MENUS ONLY");
}

TEST_CASE("The row's help names the everything-unlocked package only on it", "[top-right-text]") {
    for (const int mode : {toprighttext::kAlways, toprighttext::kMenusOnly, toprighttext::kHidden}) {
        CHECK(toprighttext::Help(mode, true).find("everything-unlocked package") != std::string::npos);
        CHECK(toprighttext::Help(mode, false).find("unlocked") == std::string::npos);
    }
    CHECK(toprighttext::Help(toprighttext::kHidden, false).find("F7 and the Play menu still open the mod") != std::string::npos);
}
