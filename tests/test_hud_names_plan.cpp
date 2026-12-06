// Two players on one base character, each with its own name under its ring (hud_names_plan.h; the user, 2026-12-06: "we
// appeared as Chris on eachothers screen and the UI said Chris"; the workshop "Two Players, One Name": own picture per
// player).
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/hud_names_plan.h"

using rmre5::hudnames::kBases;
using rmre5::hudnames::Plan;
using rmre5::hudnames::PlanNames;
using rmre5::hudnames::PlanUnit;
using rmre5::hudnames::SpareRule;

namespace {

constexpr int kChris = 0, kSheva = 1, kJill = 2, kExcella = 5, kBarry = 6;
constexpr std::size_t kChrisBase = 0, kShevaBase = 1, kJillBase = 2, kBarryBase = 4;

// As configs/hud_names: Chris's and Sheva's spares are each other's boxes, Barry's is Excella's (Rebecca's close under it),
// Jill's and Wesker's free room.
std::array<SpareRule, kBases> Spares() {
    std::array<SpareRule, kBases> s;
    s[0] = {true, {kSheva}};
    s[1] = {true, {kChris}};
    s[2] = {true, {}};
    s[3] = {true, {}};
    s[4] = {true, {kExcella, 7}};
    return s;
}

}  // namespace

TEST_CASE("Solo and different bases: each name in its base's own box, no spare", "[hud_names]") {
    const Plan solo = PlanNames({{kChris, "leon"}, {kSheva, ""}}, Spares());
    CHECK(solo.main[kChrisBase] == "leon");
    CHECK(solo.main[kShevaBase].empty());
    CHECK(solo.spare[kChrisBase].empty());
    CHECK(solo.useSpare == std::vector<bool>{false, false});

    const Plan piers = PlanNames({{kBarry, "piers"}, {kSheva, ""}}, Spares());
    CHECK(piers.main[kBarryBase] == "piers");  // his ring says PIERS, not BARRY
    CHECK(piers.useSpare == std::vector<bool>{false, false});
}

TEST_CASE("Chris with Leon: Chris keeps the game's name, Leon's goes in the spare spot", "[hud_names]") {
    for (const bool leonFirst : {false, true}) {
        INFO("Leon listed first: " << leonFirst);
        const std::vector<PlanUnit> units = leonFirst ? std::vector<PlanUnit>{{kChris, "leon"}, {kChris, ""}}
                                                      : std::vector<PlanUnit>{{kChris, ""}, {kChris, "leon"}};
        const Plan p = PlanNames(units, Spares());
        CHECK(p.main[kChrisBase].empty());  // the game's own picture is only in its own box
        CHECK(p.spare[kChrisBase] == "leon");
        CHECK(p.useSpare == (leonFirst ? std::vector<bool>{true, false} : std::vector<bool>{false, true}));
    }
}

TEST_CASE("Two mod characters on one base: the first listed keeps the box, the other the spare", "[hud_names]") {
    const Plan p = PlanNames({{kChris, "leon"}, {kChris, "hunk"}}, Spares());
    CHECK(p.main[kChrisBase] == "leon");
    CHECK(p.spare[kChrisBase] == "hunk");
    CHECK(p.useSpare == std::vector<bool>{false, true});

    const Plan jill = PlanNames({{kJill, "sherry"}, {kJill, "claire"}}, Spares());
    CHECK(jill.main[kJillBase] == "sherry");
    CHECK(jill.spare[kJillBase] == "claire");

    const Plan barry = PlanNames({{kBarry, ""}, {kBarry, "piers"}}, Spares());
    CHECK(barry.main[kBarryBase].empty());
    CHECK(barry.spare[kBarryBase] == "piers");
    CHECK(barry.useSpare == std::vector<bool>{false, true});
}

TEST_CASE("Two players in the same outfit both read the same name", "[hud_names]") {
    const Plan p = PlanNames({{kChris, "leon"}, {kChris, "leon"}}, Spares());
    CHECK(p.main[kChrisBase] == "leon");
    CHECK(p.spare[kChrisBase].empty());
    CHECK(p.useSpare == std::vector<bool>{false, false});
}

TEST_CASE("A spare whose box someone stands on stays the game's: both read one name", "[hud_names]") {
    // Barry's spare is Excella's box: with Excella on the field, Barry and Piers read the game's BARRY.
    const Plan p = PlanNames({{kBarry, ""}, {kBarry, "piers"}, {kExcella, ""}}, Spares());
    CHECK(p.main[kBarryBase].empty());
    CHECK(p.spare[kBarryBase].empty());
    CHECK(p.useSpare == std::vector<bool>{false, false, false});
    // A computer Sheva counts as standing on Sheva's box.
    const Plan c = PlanNames({{kChris, ""}, {kChris, "leon"}, {kSheva, ""}}, Spares());
    CHECK(c.spare[kChrisBase].empty());
    // No spare in the configuration: as before.
    std::array<SpareRule, kBases> none{};
    const Plan n = PlanNames({{kChris, "ada"}, {kChris, "leon"}}, none);
    CHECK(n.main[kChrisBase].empty());
    CHECK(n.spare[kChrisBase].empty());
}

TEST_CASE("Units of no known character name nothing", "[hud_names]") {
    const Plan p = PlanNames({{-1, "leon"}, {kChris, ""}}, Spares());
    CHECK(p.main[kChrisBase].empty());
    CHECK(p.useSpare == std::vector<bool>{false, false});
}
