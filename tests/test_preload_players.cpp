// Every local player's borrowed moves load with the stages (adapters/re5/src/preload_players.h). Mr.Worlds' split-screen run,
// 2026-12-12 (Discord #bug-reports 1581397430753042532): player 1 Ada, player 2 Battle Suit Jill; her Twin Fury logged
// "special: no boss move for dual_smg (uEm84 not loaded)" and played no animation: the loads asked for player 1's build only.
// "It doesn't seem to happen when both players select the same character."
#include <catch_amalgamated.hpp>

#include <set>
#include <string>
#include <vector>

#include "../adapters/re5/src/preload_players.h"
#include "rm/content.h"
#include "test_support.h"

using namespace rm;
using rmre5::preloads::Player;

namespace {

// The specials whose moves are a boss's (the adapter's BossSteps, less the character skills' chains).
bool Borrows(const std::string& kind) {
    static const std::set<std::string> kinds = {"dual_smg", "smg_spin", "smg_slide", "smg_stream", "dash", "lunge", "burst", "arm_sweep"};
    return kinds.count(kind) != 0;
}

std::vector<std::string> Archives(const std::vector<Player>& players) {
    std::vector<std::string> out;
    for (const char* a : rmre5::preloads::EachOnce(players, [](const Player& p) { return rmre5::preloads::BossArchiveOf(p, Borrows); })) {
        out.emplace_back(a);
    }
    return out;
}

struct Shipped {
    std::shared_ptr<const Content> content;
    Shipped() {
        const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
        REQUIRE(r.ok());
        content = r.content;
    }
    const SkinDef& Skin(const std::string& character, const std::string& skin) const {
        const CharacterDef* c = content->FindCharacter(character);
        REQUIRE(c != nullptr);
        const SkinDef* s = FindSkin(*c, skin);
        REQUIRE(s != nullptr);
        return *s;
    }
    // A run's seat as the run holds it: the character with the skin's build.
    PlayerSeat Seat(const std::string& character, const std::string& skin) const {
        PlayerSeat seat;
        seat.character_id = character;
        seat.skin_id = skin;
        seat.character = *content->FindCharacter(character);
        seat.character.build = Skin(character, skin).build;
        return seat;
    }
};

// A two-seat run with `active` active: its fields hold that seat's, RunState::seats the other's (the active one's entry empty).
RunState TwoSeats(const PlayerSeat& one, const PlayerSeat& two, int active) {
    RunState s;
    s.active = true;
    s.seats.resize(2);
    const PlayerSeat& live = active == 0 ? one : two;
    s.character_id = live.character_id;
    s.skin_id = live.skin_id;
    s.character = live.character;
    s.seats[active == 0 ? 1u : 0u] = active == 0 ? two : one;
    s.active_seat = active;
    return s;
}

}  // namespace

TEST_CASE("the reporter's run: Ada and Battle Suit Jill, her Twin Fury borrows the boss Jill's moves", "[run]") {
    const Shipped shipped;
    REQUIRE(shipped.Skin("jill", "jill_battle_suit").build.special.kind == "smg_spin");
    const PlayerSeat ada = shipped.Seat("ada", "ada_assignment");
    const PlayerSeat jill = shipped.Seat("jill", "jill_battle_suit");
    for (const int active : {0, 1}) {
        INFO("active seat " << active);
        const RunState s = TwoSeats(ada, jill, active);
        const std::vector<Player> players = rmre5::preloads::RunSeats(s, 2);
        REQUIRE(players.size() == 2);
        CHECK(players[0].character == "ada");
        CHECK(players[1].character == "jill");
        CHECK(players[1].skin == "jill_battle_suit");
        CHECK(players[1].in_run);
        // Player 2's boss loads whichever seat is active (only player 1's did: no uEm84).
        CHECK(Archives(players) == std::vector<std::string>{"uEm84"});
    }
}

TEST_CASE("the loads: one archive for two players who need it, both bosses for two who need different ones", "[run]") {
    const Shipped shipped;
    const PlayerSeat jill = shipped.Seat("jill", "jill_battle_suit");
    const PlayerSeat wesker = shipped.Seat("wesker", "wesker_midnight");
    // Both Battle Suit Jill (the reporter's case that worked): uEm84 once.
    CHECK(Archives(rmre5::preloads::RunSeats(TwoSeats(jill, jill, 0), 2)) == std::vector<std::string>{"uEm84"});
    // Midnight Wesker and Battle Suit Jill: the boss Wesker's and the boss Jill's.
    CHECK(Archives(rmre5::preloads::RunSeats(TwoSeats(wesker, jill, 1), 2)) == std::vector<std::string>{"uEm80", "uEm84"});
    // A skin without a borrowed special brings nothing (the other outfits of the same characters).
    const PlayerSeat plainJill = shipped.Seat("jill", "jill_bsaa");
    const PlayerSeat stars = shipped.Seat("wesker", "wesker_stars");
    CHECK(Archives(rmre5::preloads::RunSeats(TwoSeats(plainJill, stars, 0), 2)).empty());
}

TEST_CASE("the loads: a solo run is its one seat", "[run]") {
    const Shipped shipped;
    const PlayerSeat jill = shipped.Seat("jill", "jill_battle_suit");
    RunState s;
    s.active = true;
    s.character_id = jill.character_id;
    s.skin_id = jill.skin_id;
    s.character = jill.character;
    const std::vector<Player> players = rmre5::preloads::RunSeats(s, 1);
    REQUIRE(players.size() == 1);
    CHECK(Archives(players) == std::vector<std::string>{"uEm84"});
}

TEST_CASE("the loads before the run: both players' picks, and a pick's trait", "[run]") {
    const Shipped shipped;
    const SkinDef& ada = shipped.Skin("ada", "ada_assignment");
    const SkinDef& jill = shipped.Skin("jill", "jill_battle_suit");
    // Split screen's player 2 joins the run after its first stage loaded: their pick asks for it.
    const std::vector<Player> picks = {{"ada", ada.id, &ada.build, nullptr, false}, {"jill", jill.id, &jill.build, nullptr, false}};
    CHECK(Archives(picks) == std::vector<std::string>{"uEm84"});
    // A trait's special counts before the run (Krauser's Mutated Arm), not in it (the run's build has it then).
    SkinBuild trait;
    trait.special.kind = "arm_sweep";
    SkinBuild none;
    CHECK(Archives({{"krauser", "krauser_face_paint", &none, &trait, false}}) == std::vector<std::string>{"uEm80"});
    CHECK(Archives({{"krauser", "krauser_face_paint", &none, &trait, true}}).empty());
}

TEST_CASE("the loads: a borrowed move on the third or fourth button alone loads its boss (Twin Fury's four, 2026-12-14)", "[run]") {
    for (const int slot : {2, 3}) {
        INFO("slot " << slot);
        SkinBuild build;
        (slot == 2 ? build.special_3 : build.special_4).kind = slot == 2 ? "smg_slide" : "smg_stream";
        REQUIRE(build.Special(slot).Any());
        CHECK(Archives({{"jill", "jill_battle_suit", &build, nullptr, true}}) == std::vector<std::string>{"uEm84"});
    }
    SkinBuild none;
    CHECK(Archives({{"jill", "jill_battle_suit", &none, nullptr, true}}).empty());
}

TEST_CASE("the loads: player 2's Midnight Wesker may turn (Uroboros Wesker's archives)", "[run]") {
    SkinBuild virus;
    CharmDef charm;
    charm.id = "virus";
    charm.transform.skin = "wesker_midnight";
    charm.transform.special.kind = "transform";
    virus.charms.push_back(charm);
    SkinBuild plain;
    const Player turning{"wesker", "wesker_midnight", &virus, nullptr, true};
    CHECK(rmre5::preloads::Turns(turning));
    // The charm turns its own skin only.
    CHECK_FALSE(rmre5::preloads::Turns(Player{"wesker", "wesker_stars", &virus, nullptr, true}));
    // Before the run, the character's starting perk may bring it.
    CHECK(rmre5::preloads::Turns(Player{"wesker", "wesker_midnight", &plain, &virus, false}));
    CHECK_FALSE(rmre5::preloads::Turns(Player{"wesker", "wesker_midnight", &plain, &virus, true}));
}
