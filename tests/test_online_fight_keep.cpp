// CONTINUE after a drop mid-fight online (card E, 2026-12-22, "CONTINUE after a drop mid-fight with health and ammo"): the part a
// fight is kept in, how it is marked, the host's save told to play the arena again, and when the next look is due.
#include <catch_amalgamated.hpp>

#include <nlohmann/json.hpp>

#include "../adapters/re5/src/online_fight_keep.h"

using namespace rmre5;

TEST_CASE("Online fight keep: only the arena's own save from before it takes the fight", "[online][online_fight_keep]") {
    const std::string arena3 = R"({"stage":1,"arena":3,"hp":900,"cells":[]})";
    CHECK(fightkeep::PartOf(arena3, 3, 1));
    CHECK_FALSE(fightkeep::PartOf(arena3, 4, 1));  // the next arena's fight: its own save first
    CHECK_FALSE(fightkeep::PartOf(arena3, 3, 5));  // another map (an arena that would not start gave way to another)
    CHECK_FALSE(fightkeep::PartOf(R"({"stage":1,"arena":3,"won":true})", 3, 1));  // its win: the fight is over
    CHECK_FALSE(fightkeep::PartOf("", 3, 1));
    CHECK_FALSE(fightkeep::PartOf("not json", 3, 1));
    CHECK_FALSE(fightkeep::PartOf(R"({"stage":1,"arena":0})", 0, 1));
    CHECK_FALSE(fightkeep::PartOf(R"({"stage":"1","arena":"3"})", 3, 1));
    // A part kept during the fight goes on taking it.
    CHECK(fightkeep::PartOf(fightkeep::Marked(arena3), 3, 1));
}

TEST_CASE("Online fight keep: a part kept during its fight is marked, and only that one", "[online][online_fight_keep]") {
    const std::string arena3 = R"({"stage":1,"arena":3,"hp":900,"cells":[]})";
    CHECK_FALSE(fightkeep::Fight(arena3));
    const std::string fight = fightkeep::Marked(arena3);
    REQUIRE_FALSE(fight.empty());
    CHECK(fightkeep::Fight(fight));
    const auto j = nlohmann::json::parse(fight);
    CHECK(j["hp"] == 900);  // the part as it was made: its health and bag
    CHECK(j["arena"] == 3);
    CHECK(j["stage"] == 1);
    CHECK(fightkeep::Marked(R"({"arena":3,"won":true})").empty());
    CHECK(fightkeep::Marked("").empty());
    CHECK_FALSE(fightkeep::Fight(R"({"arena":3,"won":true,"fight":true})"));
    CHECK_FALSE(fightkeep::Fight(R"({"arena":0,"fight":true})"));
    CHECK_FALSE(fightkeep::Fight(R"({"arena":3,"fight":1})"));
    CHECK_FALSE(fightkeep::Fight(""));
}

TEST_CASE("Online fight keep: the host's save plays its arena again only from a fight's part", "[online][online_fight_keep]") {
    const std::string save = R"({"run_id":"r","character":"chris","run":"{}","session":"{}"})";
    const std::string fight = fightkeep::Marked(R"({"stage":1,"arena":3})");
    const auto redo = nlohmann::json::parse(fightkeep::RedoResume(save, fight));
    CHECK(redo["redo"] == 3);
    CHECK(redo["run_id"] == "r");
    CHECK(redo["run"] == "{}");
    CHECK(redo["session"] == "{}");
    CHECK(fightkeep::RedoResume(save, R"({"stage":1,"arena":3})") == save);  // its save before it: as it is
    const std::string won = R"({"run_id":"r","run":"{}","cleared":2,"budget":30})";
    CHECK(fightkeep::RedoResume(won, fight) == won);  // a won arena's save never
    CHECK(fightkeep::RedoResume("", fight).empty());
}

TEST_CASE("Online fight keep: the first look 6 s into the fight, then every 3 s; the next arena starts over",
          "[online][online_fight_keep]") {
    fightkeep::Cadence c;
    CHECK_FALSE(c.Due(7, 100.0));
    CHECK_FALSE(c.Due(7, 105.9));
    CHECK(c.Due(7, 106.0));
    CHECK_FALSE(c.Due(7, 108.5));
    CHECK(c.Due(7, 109.0));
    c.saves = 2;
    c.failedSaid = true;
    c.Soon();  // SAVE AND LEAVE agreed: at once
    CHECK(c.Due(7, 109.1));
    CHECK(c.saves == 2);
    CHECK_FALSE(c.Due(8, 110.0));  // the next arena: its own first 6 s
    CHECK(c.saves == 0);
    CHECK_FALSE(c.failedSaid);
    CHECK_FALSE(c.Due(8, 115.9));
    CHECK(c.Due(8, 116.0));
    // Agreed within the first 6 s: the start's items still reach the bag first.
    fightkeep::Cadence d;
    CHECK_FALSE(d.Due(9, 1.0));
    d.Soon();
    CHECK_FALSE(d.Due(9, 3.0));
    CHECK(d.Due(9, 7.0));
}
