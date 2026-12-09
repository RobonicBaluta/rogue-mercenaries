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

// 2026-12-06, the user after a two-machine session: "I took hunk Mr Death and the other player was Leon Darkside Chronicles
// and we appeared as Chris on eachothers screen and the UI said Chris". Each player's pick now crosses in the Steam lobby.
TEST_CASE("A published pick reads back, and anything else is nothing", "[online][characters]") {
    using rmre5::ParseWear;
    using rmre5::WearText;
    CHECK(WearText("hunk", "hunk_death") == "hunk/hunk_death");
    CHECK(WearText("", "hunk_death").empty());
    CHECK(WearText("hunk", "").empty());
    const auto pick = ParseWear("leon/leon_dsc");
    REQUIRE(pick);
    CHECK(pick->character == "leon");
    CHECK(pick->skin == "leon_dsc");
    CHECK_FALSE(ParseWear(""));
    CHECK_FALSE(ParseWear("leon"));
    CHECK_FALSE(ParseWear("/leon_dsc"));
    CHECK_FALSE(ParseWear("leon/"));
    CHECK_FALSE(ParseWear("Leon/leon_dsc"));      // ids are lower case
    CHECK_FALSE(ParseWear("leon/leon dsc"));
    CHECK_FALSE(ParseWear("leon/leon_dsc/x"));
    CHECK_FALSE(ParseWear("leon/../x"));
    CHECK_FALSE(ParseWear(std::string(49, 'a') + "/x"));
}

TEST_CASE("The partner is named by their published pick when it is worn in their seat's costume slot", "[online][characters]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const Content& c = *r.content;
    const auto partner = [&](std::string_view wear, std::int64_t costume) {
        const rmre5::OnlinePick p = rmre5::PartnerPick(c, wear, costume);
        return p.character + "/" + p.skin;
    };
    CHECK(rmre5::SkinCostume(c, "hunk_death") == 14);
    CHECK(rmre5::SkinCostume(c, "leon_dsc") == 0);
    CHECK(partner("hunk/hunk_death", 14) == "hunk/hunk_death");  // HUNK Mr. Death in Chris's slot 14
    CHECK(partner("leon/leon_dsc", 0) == "leon/leon_dsc");        // Leon in Chris's 0
    CHECK(partner("leon/leon_dsc", -1) == "leon/leon_dsc");       // the slot not known (the arena loading)
    CHECK(partner("", 0) == "chris/chris_bsaa");                  // nothing published: the slot's own
    CHECK(partner("leon/leon_dsc", 14) == "chris/chris_warrior"); // a pick not worn in their slot (one of them is late)
    CHECK(partner("leon/hunk_death", 14) == "chris/chris_warrior"); // a skin of another character
    CHECK(partner("nobody/nothing", 3) == "sheva/sheva_bsaa");
    CHECK(partner("", -1) == "/");
}

TEST_CASE("This machine loads the partner's mod skin unless a local player wears that costume slot", "[online][characters]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const Content& c = *r.content;
    using rmre5::PartnerSkinLoads;
    // The session that showed both as Chris: HUNK Mr. Death (slot 14) here, Leon (slot 0) there.
    CHECK(PartnerSkinLoads(c, {"leon", "leon_dsc"}, {"hunk_death"}));
    CHECK(PartnerSkinLoads(c, {"hunk", "hunk_death"}, {"leon_dsc"}));
    CHECK_FALSE(PartnerSkinLoads(c, {"chris", "chris_bsaa"}, {"hunk_death"}));   // the game's own costume: no files
    CHECK_FALSE(PartnerSkinLoads(c, {"leon", "leon_dsc"}, {"chris_bsaa"}));       // slot 0 is this player's Chris
    CHECK_FALSE(PartnerSkinLoads(c, {"hunk", "hunk_re2r"}, {"leon_jacket"}));     // both in Chris's slot 2
    CHECK_FALSE(PartnerSkinLoads(c, {"leon", "leon_dsc"}, {"hunk_death", "leon_dsc"}));  // already worn here
    CHECK_FALSE(PartnerSkinLoads(c, {"leon", "nothing"}, {}));
}

TEST_CASE("The partner's HUNK RE2R published in the lobby is named before the arena loads", "[online][characters]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const Content& c = *r.content;
    // 2026-12-09: nothing was published, so the host named its guest by costume slot 2 alone and loaded Chris S.T.A.R.S.
    CHECK(rmre5::SkinCostume(c, "hunk_re2r") == 2);
    const rmre5::OnlinePick unpublished = rmre5::PartnerPick(c, "", 2);
    CHECK(unpublished.skin == "chris_stars");
    CHECK_FALSE(rmre5::PartnerSkinLoads(c, unpublished, {"wesker_midnight"}));
    // Published, it is named and its files load on the host (Wesker Midnight wears slot 8 there, not 2).
    const rmre5::OnlinePick published = rmre5::PartnerPick(c, "hunk/hunk_re2r", 2);
    CHECK(published.character == "hunk");
    CHECK(published.skin == "hunk_re2r");
    CHECK(rmre5::PartnerSkinLoads(c, published, {"wesker_midnight"}));
}

TEST_CASE("A partner's mod skin known after their arena loaded is told once that match", "[online][characters]") {
    rmre5::LateLook look;
    // The 2026-12-09 host: arena 1's match began at 23:21:46 without HUNK RE2R; the selection named him at 23:21:50.
    CHECK_FALSE(look.Observe(7, true, false, 0.0));
    CHECK_FALSE(look.Observe(7, true, false, 2.0));
    CHECK(look.Observe(7, true, true, 4.0));
    CHECK_FALSE(look.Observe(7, true, true, 5.0));  // once
    // Arena 2's match loaded with his files already worn: nothing to tell.
    CHECK_FALSE(look.Observe(8, true, true, 300.0));
    CHECK_FALSE(look.Observe(8, true, true, 304.0));
    // Out of a match nothing is looked at.
    CHECK_FALSE(look.Observe(9, false, false, 600.0));
    CHECK_FALSE(look.Observe(9, false, true, 601.0));
}

TEST_CASE("A partner's skin worn late in a match is the next arena's, set during this one's results", "[online][characters]") {
    rmre5::LateLook look;
    CHECK_FALSE(look.Observe(3, true, false, 100.0));
    CHECK_FALSE(look.Observe(3, true, true, 100.0 + rmre5::LateLook::kWindowSeconds + 1.0));
    // A new match that began without it and gets it early is told.
    CHECK_FALSE(look.Observe(4, true, false, 400.0));
    CHECK(look.Observe(4, true, true, 410.0));
}
