// M11b B4: every character and skin online, from what the game shows (online_character_pick.h).
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_character_pick.h"
#include "rm/unlock_all.h"
#include "test_support.h"

using namespace rm;
using rmre5::ClaimCharacter;
using rmre5::ClassShows;
using rmre5::PickOnlineCharacter;

TEST_CASE("A player class shows its own character, or a mod skin worn in its costume", "[online][characters]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const Content& c = *r.content;
    CHECK(ClassShows(c, "chris", "chris", "chris_bsaa"));
    CHECK(ClassShows(c, "jill", "jill", "jill_battle_suit"));
    CHECK(ClassShows(c, "wesker", "wesker", "wesker_stars"));
    CHECK(ClassShows(c, "chris", "leon", "leon_dsc"));      // Leon in Chris's BSAA slot
    CHECK(ClassShows(c, "sheva", "ada", "ada_agent"));      // Ada in Sheva's
    CHECK_FALSE(ClassShows(c, "sheva", "leon", "leon_dsc"));
    CHECK_FALSE(ClassShows(c, "chris", "jill", "jill_bsaa"));  // another character's own skin
    CHECK_FALSE(ClassShows(c, "barry", "ada", "ada_agent"));
}

TEST_CASE("Online, the menu's choice plays when the class shows it, else the costume's own skin", "[online][characters]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    Profile open;
    UnlockEverything(open, *r.content);
    test::Harness h(r.content, open);
    h.rc.SetInstalledModSkins({"leon_dsc"});
    const auto menu = h.rc.Characters();
    std::string why;

    auto pick = PickOnlineCharacter(*r.content, menu, "jill", "jill", "jill_battle_suit", 7, why);
    REQUIRE(pick);
    CHECK(pick->character == "jill");
    CHECK(pick->skin == "jill_battle_suit");

    pick = PickOnlineCharacter(*r.content, menu, "chris", "leon", "leon_dsc", 0, why);  // a mod character in Chris's class
    REQUIRE(pick);
    CHECK(pick->character == "leon");

    // The menu chose someone the class does not show: the costume slot's own skin.
    pick = PickOnlineCharacter(*r.content, menu, "wesker", "chris", "chris_bsaa", 9, why);
    REQUIRE(pick);
    CHECK(pick->character == "wesker");
    CHECK(pick->skin == "wesker_stars");
    pick = PickOnlineCharacter(*r.content, menu, "josh", "", "", -1, why);  // no slot read: the first skin
    REQUIRE(pick);
    CHECK(pick->skin == "josh_bsaa");

    CHECK_FALSE(PickOnlineCharacter(*r.content, menu, "", "chris", "chris_bsaa", 0, why));
    // A mod skin whose files are missing here.
    CHECK_FALSE(PickOnlineCharacter(*r.content, menu, "sheva", "sheva", "sheva_hound_wolf", 11, why));
    CHECK(why.find("needs its mod") != std::string::npos);
}

TEST_CASE("Online, a locked character or skin is not offered", "[online][characters]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    test::Harness h(r.content);  // a new profile: Wesker is locked
    const auto menu = h.rc.Characters();
    std::string why;
    CHECK_FALSE(PickOnlineCharacter(*r.content, menu, "wesker", "wesker", "wesker_midnight", 8, why));
    CHECK(why.find("locked") != std::string::npos);
    CHECK_FALSE(PickOnlineCharacter(*r.content, menu, "chris", "chris", "chris_safari", 1, why));  // its skin's challenge
    REQUIRE(PickOnlineCharacter(*r.content, menu, "chris", "chris", "chris_bsaa", 0, why));
}

TEST_CASE("A claimed character and skin start the seat's run; nothing else does", "[online][characters]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    for (const auto& [character, skin] : std::vector<std::pair<std::string, std::string>>{
             {"jill", "jill_battle_suit"}, {"wesker", "wesker_midnight"}, {"sheva", "sheva_hound_wolf"}, {"chris", "chris_safari"}}) {
        INFO(character << " " << skin);
        OnlineSeatContext claimed;
        ClaimCharacter(*r.content, character, skin, claimed);
        test::Harness h(r.content);
        REQUIRE(h.rc.SetOnlineSeatContext(0, claimed).ok());
        CHECK(h.rc.StartRun(character, 1, skin).ok());

        test::Harness bare(r.content);
        REQUIRE(bare.rc.SetOnlineSeatContext(0, OnlineSeatContext{}).ok());
        CHECK_FALSE(bare.rc.StartRun(character, 1, skin).ok());
    }
    // A claim for one skin is not one for another.
    OnlineSeatContext jill;
    ClaimCharacter(*r.content, "jill", "jill_bsaa", jill);
    test::Harness h(r.content);
    REQUIRE(h.rc.SetOnlineSeatContext(0, jill).ok());
    CHECK_FALSE(h.rc.StartRun("jill", 1, "jill_battle_suit").ok());
}

// The lobby knows only the other seat's costume slot (2026-12-05, the user: "he chose Chris Redfield and it showed as Leon on
// the menus"; the host played S.T.A.R.S. Barry, whose slot six Piers skins share).
TEST_CASE("The lobby names the costume's own character, not a mod skin worn in the same slot", "[online][characters]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const Content& c = *r.content;
    const auto pick = [&](std::int64_t costume) {
        const rmre5::OnlinePick p = rmre5::LobbyPickForCostume(c, costume);
        return p.character + "/" + p.skin;
    };
    CHECK(pick(0) == "chris/chris_bsaa");    // not leon/leon_dsc
    CHECK(pick(16) == "barry/barry_stars");  // not a Piers skin
    CHECK(pick(3) == "sheva/sheva_bsaa");    // not Ada or Claire
    CHECK(pick(6) == "jill/jill_bsaa");      // not Claire or Sherry
    CHECK(pick(99) == "/");                  // a slot nobody wears
}
