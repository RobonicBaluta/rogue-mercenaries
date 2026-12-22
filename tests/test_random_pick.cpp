// RANDOM on CHARACTERS (rm/random_pick.h; desk random-character-and-skin, the user's answers on the Random Character and Skin
// workshop, 2026-12-22): who is in the draw (playable, not left out, never nobody), each character equally likely and never
// twice in a row, then an outfit; the reveal's reel; X's left-out list saved and refused for the last one; the run's RANDOM
// mark kept across a resume and on its summary; ROLL THE DICE and WHEEL OF FORTUNE.
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>

#include "rm/achievements.h"
#include "rm/profile.h"
#include "rm/random_pick.h"
#include "rm/run_resume.h"
#include "test_support.h"

using namespace rm;
using namespace rm::randompick;

namespace {

SkinAvailability Skin(const std::string& id, CharacterGate gate = CharacterGate::Selectable, std::int64_t slot = 0) {
    SkinAvailability s;
    s.id = id;
    s.name = id;
    s.gate = gate;
    s.costume_index = slot;
    return s;
}

CharacterAvailability Character(const std::string& id, std::vector<SkinAvailability> skins,
                                CharacterGate gate = CharacterGate::Selectable) {
    CharacterAvailability c;
    c.id = id;
    c.name = id;
    c.gate = gate;
    c.skins = std::move(skins);
    return c;
}

// Chris with three outfits (one locked), Sheva with one, Wesker locked, Leon's mod not installed, Sherry with two.
std::vector<CharacterAvailability> Roster() {
    return {
        Character("chris", {Skin("chris_bsaa", CharacterGate::Selectable, 0), Skin("chris_safari", CharacterGate::Selectable, 1),
                            Skin("chris_stars", CharacterGate::Locked, 2)}),
        Character("sheva", {Skin("sheva_bsaa", CharacterGate::Selectable, 3)}),
        Character("wesker", {Skin("wesker_midnight", CharacterGate::Locked, 4)}, CharacterGate::Locked),
        Character("leon", {Skin("leon_rpd", CharacterGate::NotInstalled, 0)}, CharacterGate::NotInstalled),
        Character("sherry", {Skin("sherry_asia", CharacterGate::Selectable, 5), Skin("sherry_school", CharacterGate::Selectable, 6)}),
    };
}

std::vector<std::string> Ids(const std::vector<Candidate>& pool) {
    std::vector<std::string> out;
    for (const Candidate& c : pool) out.push_back(c.character);
    return out;
}

constexpr const char* kRandomCatalogue = R"({
  "schema": 1,
  "points": {"bronze": 10, "silver": 25, "gold": 50, "platinum": 100},
  "tier_metals": ["bronze", "bronze", "silver", "gold", "platinum"],
  "tier_credits": [100, 250, 500, 1000, 2500],
  "tabs": [{"id": "career", "name": "CAREER"}, {"id": "feats", "name": "FEATS"}],
  "achievements": [
    {"id": "car-runs", "tab": "career", "name": "Contract Work", "icon": "trophy", "count": "runs", "tiers": [1, 10, 25, 50, 100], "text": "Complete {n} runs."},
    {"id": "feat-dice", "tab": "feats", "name": "Roll the Dice", "icon": "dice", "metal": "silver", "feat": "random_win", "text": "Complete a run as RANDOM's hidden pick."},
    {"id": "feat-wheel", "tab": "feats", "name": "Wheel of Fortune", "icon": "dice", "metal": "gold", "count": "random_wins", "target": 2, "text": "Complete runs as 2 different characters RANDOM drew."}
  ],
  "mastery": [],
  "mastery_title": "{short} Master"
})";

std::shared_ptr<const achievements::Catalogue> RandomCatalogue(const std::shared_ptr<const Content>& content) {
    std::vector<achievements::CharacterName> names;
    for (const CharacterDef& c : content->characters())
        if (c.enabled && !c.tester_only) names.push_back({c.id, c.name, c.short_name});
    std::string error;
    auto c = achievements::LoadCatalogue(kRandomCatalogue, names, &error);
    INFO(error);
    REQUIRE(c.has_value());
    return std::make_shared<const achievements::Catalogue>(std::move(*c));
}

bool Earned(const std::vector<achievements::Earned>& list, const std::string& id) {
    return std::any_of(list.begin(), list.end(), [&](const achievements::Earned& e) { return e.id == id; });
}

// A whole Short run of the fixture, won.
RunSummary WinRun(RunController& rc, const std::string& character) {
    rc.SetClockHour([] { return 12; });
    REQUIRE(rc.StartRun(character, 11).ok());
    for (int arena = 0; arena < 3; ++arena) {
        test::ClearArena(rc, arena * 100.0);
        REQUIRE(rc.ContinueToRewards().ok());
        if (arena < 2) {
            REQUIRE(rc.ChooseReward(0).ok());
            REQUIRE(rc.LeaveShop().ok());
            REQUIRE(rc.ChooseRoute(0).ok());
        }
    }
    REQUIRE(rc.phase() == Phase::RunComplete);
    const auto s = rc.EndRun();
    REQUIRE(s.ok());
    return *s;
}

}  // namespace

TEST_CASE("RANDOM's pool: playable characters with the outfits they own, minus those left out, never nobody", "[random]") {
    const auto roster = Roster();
    const auto pool = Pool(roster, {});
    CHECK(Ids(pool) == std::vector<std::string>{"chris", "sheva", "sherry"});  // locked Wesker, Leon's missing mod: not in it
    CHECK(pool[0].skins == std::vector<std::string>{"chris_bsaa", "chris_safari"});  // the locked outfit is not drawn
    CHECK(pool[0].index == 0);
    CHECK(pool[2].index == 4);

    // Mike's "except Sherry": X leaves her out.
    CHECK(Ids(Pool(roster, {"sherry"})) == std::vector<std::string>{"chris", "sheva"});
    // Everyone left out: the list is set aside, RANDOM still draws.
    CHECK(Ids(Pool(roster, {"chris", "sheva", "sherry"})) == std::vector<std::string>{"chris", "sheva", "sherry"});
    // A tester's character is never in it.
    CHECK(Ids(Pool(roster, {}, {}, {"sheva"})) == std::vector<std::string>{"chris", "sherry"});

    // The other player's costume slot is refused (split screen, online): an outfit goes, a character with none left goes.
    const auto blocked = [](const SkinAvailability& s) { return s.costume_index == 3 || s.costume_index == 0; };
    const auto rest = Pool(roster, {}, blocked);
    CHECK(Ids(rest) == std::vector<std::string>{"chris", "sherry"});
    CHECK(rest[0].skins == std::vector<std::string>{"chris_safari"});
}

TEST_CASE("RANDOM's draw: each character as likely, then an outfit; never the last one twice when another is there", "[random]") {
    const auto pool = Pool(Roster(), {"sheva"});  // Chris (two outfits) and Sherry (two)
    Rng rng(42);
    std::map<std::string, int> who;
    std::map<std::string, int> worn;
    for (int i = 0; i < 4000; ++i) {
        const auto d = DrawOne(pool, "", rng);
        REQUIRE(d.has_value());
        ++who[d->character];
        ++worn[d->skin];
        const auto& c = *std::find_if(pool.begin(), pool.end(), [&](const Candidate& x) { return x.character == d->character; });
        CHECK(d->index == c.index);
        CHECK(std::find(c.skins.begin(), c.skins.end(), d->skin) != c.skins.end());
    }
    CHECK(who["chris"] > 1800);
    CHECK(who["sherry"] > 1800);
    CHECK(worn["chris_bsaa"] > 800);
    CHECK(worn["chris_safari"] > 800);

    // Equally likely by character, not by outfit: Sheva's one outfit against Chris's two.
    const auto uneven = Pool(Roster(), {"sherry"});
    std::map<std::string, int> share;
    for (int i = 0; i < 4000; ++i) ++share[DrawOne(uneven, "", rng)->character];
    CHECK(share["sheva"] > 1800);
    CHECK(share["chris"] > 1800);

    // Not twice in a row.
    for (int i = 0; i < 500; ++i) CHECK(DrawOne(pool, "chris", rng)->character == "sherry");
    // Alone in the draw: the same one again.
    const auto alone = Pool(Roster(), {"sheva", "sherry"});
    CHECK(DrawOne(alone, "chris", rng)->character == "chris");
    // Nobody to draw: nothing.
    CHECK_FALSE(DrawOne({}, "", rng).has_value());
}

TEST_CASE("RANDOM's reel rolls the pool's faces and rests on the drawn one", "[random]") {
    const auto pool = Pool(Roster(), {});
    Rng rng(7);
    for (int i = 0; i < 50; ++i) {
        const Draw d = *DrawOne(pool, "", rng);
        const auto reel = Reel(pool, d, 14, rng);
        REQUIRE(reel.size() >= 14);
        CHECK(reel.back() == d.index);
        CHECK(reel[reel.size() - 2] != d.index);  // it does not stop on a face it just showed
        for (const std::size_t f : reel) CHECK((f == 0 || f == 1 || f == 4));
    }
    const auto alone = Pool(Roster(), {"sheva", "sherry"});
    const Draw d = *DrawOne(alone, "", rng);
    CHECK(Reel(alone, d, 14, rng) == std::vector<std::size_t>{0});
}

TEST_CASE("X leaves a character out of RANDOM's draw and puts it back, saved; never the last one", "[random]") {
    const auto roster = Roster();
    CHECK(MayLeaveOut(roster, {}, "sherry"));
    CHECK(MayLeaveOut(roster, {"sherry"}, "sheva"));
    CHECK_FALSE(MayLeaveOut(roster, {"sherry", "sheva"}, "chris"));
    CHECK(MayLeaveOut(roster, {"sherry", "sheva"}, "sheva"));  // already out

    test::Harness h;  // the fixture: alpha and beta playable, gamma locked, delta switched off
    CHECK(h.rc.SetRandomLeftOut("beta", true));
    CHECK(h.rc.profile().random_left_out == StringSet{"beta"});
    CHECK_FALSE(h.rc.SetRandomLeftOut("alpha", true));  // the last one in the draw
    CHECK(h.rc.profile().random_left_out == StringSet{"beta"});
    CHECK(h.rc.SetRandomLeftOut("gamma", true));  // locked, but it may stay out for when it opens
    CHECK_FALSE(h.rc.SetRandomLeftOut("nobody", true));
    CHECK(h.rc.SetRandomLeftOut("beta", false));
    CHECK(h.rc.profile().random_left_out == StringSet{"gamma"});
    CHECK(Skipped(*test::LoadFixture()) == StringSet{"delta"});
}

TEST_CASE("the profile keeps RANDOM's left-out list and its last draw; an older profile reads without them", "[random][persistence]") {
    Profile p;
    CHECK(SerializeProfile(p).find("\"random\"") == std::string::npos);  // nothing written until it is used
    p.random_left_out = {"sherry", "excella"};
    p.random_last = "chris";
    const auto back = ParseProfile(SerializeProfile(p));
    REQUIRE(back.ok());
    CHECK(back->profile.random_left_out == p.random_left_out);
    CHECK(back->profile.random_last == "chris");
    const auto plain = ParseProfile(SerializeProfile(Profile{}));
    REQUIRE(plain.ok());
    CHECK(plain->profile.random_left_out.empty());
    CHECK(plain->profile.random_last.empty());
}

TEST_CASE("a run started from RANDOM's draw carries its mark to its end and through a resume", "[random][run]") {
    test::Harness h;
    h.rc.SetNextRunRandom(1, "beta");
    REQUIRE(h.rc.StartRun("beta", 5).ok());
    CHECK(h.rc.RandomSeats() == 1);
    CHECK(h.rc.profile().random_last == "beta");
    // The resume point keeps it.
    RunState back;
    REQUIRE(ParseRunResume(SerializeRunResume(h.rc.state()), back).ok());
    CHECK(back.random_seats == 1);
    RunState plain;
    REQUIRE(ParseRunResume(SerializeRunResume(RunState{}), plain).ok());
    CHECK(plain.random_seats == 0);
    REQUIRE(h.rc.AbandonRun(1.0).ok());
    const auto s = h.rc.EndRun();
    REQUIRE(s.ok());
    CHECK(s->random_seats == 1);
    // The next start without a draw is the player's own pick.
    REQUIRE(h.rc.StartRun("alpha", 6).ok());
    CHECK(h.rc.RandomSeats() == 0);
    CHECK(h.rc.profile().random_last == "beta");
}

TEST_CASE("ROLL THE DICE for a won run as RANDOM's pick; WHEEL OF FORTUNE counts each drawn character won as once", "[random][achievements]") {
    achievements::RunFacts f;
    f.completed = true;
    f.random = true;
    CHECK(achievements::RunFeats(f).count("random_win") == 1);
    f.style = true;  // a style run played to its end is won too
    CHECK(achievements::RunFeats(f).count("random_win") == 1);
    f.completed = false;
    CHECK(achievements::RunFeats(f).count("random_win") == 0);
    CHECK(achievements::KnownFeat("random_win"));
    CHECK(achievements::KnownCounter("random_wins"));

    auto content = test::LoadFixture();
    test::Harness h(content);
    h.rc.SetAchievements(RandomCatalogue(content));
    // A run of the player's own pick earns neither.
    (void)WinRun(h.rc, "alpha");
    auto earned = h.rc.TakeAchievements();
    CHECK_FALSE(Earned(earned, "feat-dice"));
    CHECK(h.rc.profile().achievements.counters.count("random_wins") == 0);
    // Drawn: ROLL THE DICE, and the first drawn character counted.
    h.rc.SetNextRunRandom(1, "alpha");
    CHECK(WinRun(h.rc, "alpha").random_seats == 1);
    earned = h.rc.TakeAchievements();
    CHECK(Earned(earned, "feat-dice"));
    CHECK(h.rc.profile().achievements.counters.at("random_wins") == 1);
    // The same character again counts nothing more.
    h.rc.SetNextRunRandom(1, "alpha");
    (void)WinRun(h.rc, "alpha");
    CHECK(h.rc.profile().achievements.counters.at("random_wins") == 1);
    CHECK_FALSE(Earned(h.rc.TakeAchievements(), "feat-wheel"));
    // Another one: two of two.
    h.rc.SetNextRunRandom(1, "beta");
    (void)WinRun(h.rc, "beta");
    CHECK(h.rc.profile().achievements.counters.at("random_wins") == 2);
    CHECK(Earned(h.rc.TakeAchievements(), "feat-wheel"));
}
