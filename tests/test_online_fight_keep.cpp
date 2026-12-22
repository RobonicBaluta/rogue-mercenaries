// CONTINUE after a drop mid-fight online (card E, 2026-12-22, "CONTINUE after a drop mid-fight with health and ammo"): the part a
// fight is kept with, whether a fight is the arena a part goes on at, the host's save told to play the arena again, and when the
// next look is due.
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
}

TEST_CASE("Online fight keep: a fight is marked, and goes with its own arena's part only", "[online][online_fight_keep]") {
    const std::string arena3 = R"({"stage":1,"arena":3,"hp":1000,"cells":[]})";
    const std::string fight = fightkeep::Marked(R"({"stage":1,"arena":3,"hp":420,"cells":[]})");
    REQUIRE_FALSE(fight.empty());
    const auto j = nlohmann::json::parse(fight);
    CHECK(j["fight"] == true);
    CHECK(j["hp"] == 420);  // the part as it was made: its health and bag
    CHECK(fightkeep::Marked(R"({"arena":3,"won":true})").empty());
    CHECK(fightkeep::Marked("").empty());
    CHECK(fightkeep::FightFor(fight, arena3));
    CHECK_FALSE(fightkeep::FightFor("", arena3));
    CHECK_FALSE(fightkeep::FightFor(arena3, arena3));  // a part, not a fight
    CHECK_FALSE(fightkeep::FightFor(fight, R"({"stage":1,"arena":4})"));  // the next arena's part
    CHECK_FALSE(fightkeep::FightFor(fight, R"({"stage":2,"arena":3})"));  // another map's
    CHECK_FALSE(fightkeep::FightFor(fight, R"({"stage":1,"arena":3,"won":true})"));  // the arena's win
    CHECK_FALSE(fightkeep::FightFor(R"({"stage":1,"arena":3,"fight":true,"won":true})", arena3));
    CHECK_FALSE(fightkeep::FightFor(R"({"stage":1,"arena":3,"fight":1})", arena3));
    CHECK_FALSE(fightkeep::FightFor("not json", arena3));
}

TEST_CASE("Online fight keep: the host's save plays its arena again only from that arena's fight", "[online][online_fight_keep]") {
    const std::string save = R"({"run_id":"r","character":"chris","run":"{}","session":"{}"})";
    const std::string own = R"({"stage":1,"arena":3})";
    const std::string fight = fightkeep::Marked(R"({"stage":1,"arena":3,"hp":420})");
    const auto redo = nlohmann::json::parse(fightkeep::RedoResume(save, own, fight));
    CHECK(redo["redo"] == 3);
    CHECK(redo["run_id"] == "r");
    CHECK(redo["run"] == "{}");
    CHECK(redo["session"] == "{}");
    CHECK(fightkeep::RedoResume(save, own, "") == save);  // no fight kept: as it is
    CHECK(fightkeep::RedoResume(save, R"({"stage":1,"arena":4})", fight) == save);  // another arena's fight
    const std::string won = R"({"run_id":"r","run":"{}","cleared":2,"budget":30})";
    CHECK(fightkeep::RedoResume(won, own, fight) == won);  // a won arena's save never
    CHECK(fightkeep::RedoResume("", own, fight).empty());
}

TEST_CASE("Online fight keep: the first look 6 s into the fight (12 s with the soldier's gift), then every 3 s; the next arena "
          "starts over", "[online][online_fight_keep]") {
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
    // An arena with the soldier's gift waits for it longer.
    fightkeep::Cadence e;
    CHECK_FALSE(e.Due(10, 0.0, fightkeep::kGiftFirstAfter));
    CHECK_FALSE(e.Due(10, 11.9, fightkeep::kGiftFirstAfter));
    CHECK(e.Due(10, 12.0, fightkeep::kGiftFirstAfter));
}

TEST_CASE("Online fight keep: the guest goes on from its fight only when the host goes on from its own", "[online][online_fight_keep]") {
    const std::string own = R"({"stage":1,"arena":3,"hp":1000})";
    const std::string fight = fightkeep::Marked(R"({"stage":1,"arena":3,"hp":420})");
    // The host: its own fight of that arena, whenever it has one.
    CHECK(fightkeep::GoesOnFrom(true, fight, own) == fight);
    CHECK(fightkeep::GoesOnFrom(true, "", own).empty());
    CHECK(fightkeep::GoesOnFrom(true, fight, R"({"stage":1,"arena":4})").empty());
    // The guest: its fight only with the host's word; without it, its part from before the arena (the session gives the arena's
    // start again then, so nothing is in its bag twice).
    CHECK(fightkeep::GoesOnFrom(false, fight, own).empty());
    CHECK(fightkeep::GoesOnFrom(true, fight, own) == fight);
}

TEST_CASE("Online fight keep: the host looks 2 s after the guest; a drop at the clear goes on from the fight on both PCs",
          "[online][online_fight_keep]") {
    CHECK(fightkeep::FirstLook(false, false) == 6.0);
    CHECK(fightkeep::FirstLook(true, false) == 8.0);
    CHECK(fightkeep::FirstLook(false, true) == 12.0);
    CHECK(fightkeep::FirstLook(true, true) == 14.0);
    // The guest saved arena 3's win, the host's save is still before it: the guest goes on with its part before the newest,
    // and its fight of arena 3 is that part's, as the host's is its own.
    const std::string before = R"({"stage":1,"arena":3,"hp":1000})", won = R"({"stage":1,"arena":3,"won":true})";
    const std::string fight = fightkeep::Marked(R"({"stage":1,"arena":3,"hp":420})");
    CHECK(fightkeep::GoesOnFrom(true, fight, before) == fight);
    CHECK(fightkeep::GoesOnFrom(true, fight, won).empty());  // its win goes on at the reward: nothing to fight
    // A fight of an arena gone by never goes with a later part.
    CHECK(fightkeep::GoesOnFrom(true, fight, R"({"stage":1,"arena":4})").empty());
    CHECK(fightkeep::GoesOnFrom(true, fight, R"({"stage":2,"arena":3})").empty());
}
