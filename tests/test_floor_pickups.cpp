// What a map may leave lying on its floor and in its crates in a run (desk things-i-ve-noticed, the user, 2026-12-16: "there
// should be no weapons on maps"; the page's "cap" for the fan-made maps: 12 grenades and flashes, 14 herbs and the
// hourglasses, spread over the map, no ammo, no sprays). adapters/re5/src/floor_pickups.h.
#include <algorithm>
#include <cmath>
#include <vector>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/floor_pickups.h"

using namespace rmre5::floorpickups;

namespace {

Pickup At(std::uint32_t id, float x, float z) { return {id, {x, 0.0f, z}}; }

// A graveyard as the maker left it: 58 grenades in four heaps, 44 herbs along a road, sprays, guns, ammo, 4 hourglasses.
std::vector<Pickup> Graveyard() {
    std::vector<Pickup> all;
    const std::uint32_t grenades[] = {0x0106, 0x0108, 0x010A, 0x0107};
    for (int i = 0; i < 58; ++i) {
        const int heap = i % 4;
        all.push_back(At(grenades[i % 3], heap < 2 ? -9000.0f + 30.0f * i : 9000.0f + 30.0f * i, heap % 2 == 0 ? -9000.0f : 9000.0f));
    }
    for (int i = 0; i < 44; ++i) all.push_back(At(i % 4 == 0 ? 0x0302 : 0x0301, -8800.0f + 400.0f * i, 0.0f));
    for (int i = 0; i < 8; ++i) all.push_back(At(0x0304, 100.0f * i, 50.0f));
    for (const std::uint32_t gun : {0x0113, 0x010C, 0x010D, 0x0139, 0x011B}) all.push_back(At(gun, 0.0f, 700.0f));
    for (const std::uint32_t ammo : {0x0202, 0x0206, 0x020E}) all.push_back(At(ammo, 0.0f, 900.0f));
    for (int i = 0; i < 4; ++i) all.push_back(At(0x0608, 2000.0f * i, 2000.0f));
    all.push_back(At(0xFFFF, 0.0f, 0.0f));
    return all;
}

int Left(const std::vector<Pickup>& all, const Plan& plan, Kind kind) {
    int n = 0;
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (all[i].id != 0xFFFF && KindOf(all[i].id) == kind && !plan.Out(static_cast<int>(i))) ++n;
    }
    return n;
}

}  // namespace

TEST_CASE("floor pickups: what is a gun", "[floor_pickups]") {
    // The Ship Deck's own three rocket launchers and its grenade launcher, the fan maps' MP5s, AKs, rifles; a knife too.
    for (const std::uint32_t gun : {0x010D, 0x0139, 0x0113, 0x010C, 0x0103, 0x0104, 0x010B, 0x011B, 0x0119, 0x0102, 0x0101, 0x0125}) {
        INFO(gun);
        CHECK(KindOf(gun) == Kind::Gun);
    }
    for (const std::uint32_t thrown : {0x0106, 0x0107, 0x0108, 0x010A}) CHECK(KindOf(thrown) == Kind::Grenade);
    for (const std::uint32_t herb : {0x0301, 0x0302, 0x0305, 0x0309, 0x0136, 0x013C, 0x013E}) CHECK(KindOf(herb) == Kind::Herb);
    CHECK(KindOf(0x0304) == Kind::Spray);
    CHECK(KindOf(0x0201) == Kind::Ammo);
    CHECK(KindOf(0x0608) == Kind::Other);
}

TEST_CASE("floor pickups: no map of a run has a gun on it, and the game's own keep the rest", "[floor_pickups]") {
    const std::vector<Pickup> all = Graveyard();
    const Plan plan = PlanOf(all, {true, -1, -1});
    CHECK(plan.guns == 5);
    CHECK(Left(all, plan, Kind::Gun) == 0);
    CHECK(Left(all, plan, Kind::Grenade) == 58);
    CHECK(Left(all, plan, Kind::Herb) == 44);
    CHECK(Left(all, plan, Kind::Spray) == 8);
    CHECK(Left(all, plan, Kind::Ammo) == 3);
    CHECK(Left(all, plan, Kind::Other) == 4);
    // No run: the game's own Mercenaries as it was.
    CHECK_FALSE(Rule{}.Any());
    const Plan none = PlanOf(all, {});
    CHECK(std::count(none.out.begin(), none.out.end(), true) == 0);
}

TEST_CASE("floor pickups: a fan-made map keeps so many, spread over it", "[floor_pickups]") {
    const std::vector<Pickup> all = Graveyard();
    const Plan plan = PlanOf(all, {true, 12, 14});
    CHECK(Left(all, plan, Kind::Grenade) == 12);
    CHECK(Left(all, plan, Kind::Herb) == 14);
    CHECK(Left(all, plan, Kind::Gun) == 0);
    CHECK(Left(all, plan, Kind::Ammo) == 0);
    CHECK(Left(all, plan, Kind::Spray) == 0);
    CHECK(Left(all, plan, Kind::Other) == 4);  // its hourglasses
    CHECK(plan.grenades == 58);
    CHECK(plan.grenadesKept == 12);
    CHECK(plan.herbsKept == 14);
    // Every heap keeps some, and no herb of the road is far from one that stayed.
    int heaps[2][2] = {};
    for (int i = 0; i < 58; ++i) {
        if (!plan.Out(i)) ++heaps[all[static_cast<std::size_t>(i)].pos[0] > 0.0f][all[static_cast<std::size_t>(i)].pos[2] > 0.0f];
    }
    for (const auto& row : heaps) {
        for (const int n : row) CHECK(n >= 2);
    }
    for (int i = 58; i < 102; ++i) {
        float nearest = 1e9f;
        for (int k = 58; k < 102; ++k) {
            if (!plan.Out(k)) nearest = std::min(nearest, std::fabs(all[static_cast<std::size_t>(k)].pos[0] - all[static_cast<std::size_t>(i)].pos[0]));
        }
        INFO(i);
        CHECK(nearest <= 1200.0f);
    }
    // The same picks each time it is asked, for every item of the load.
    CHECK(PlanOf(all, {true, 12, 14}) == plan);
}

TEST_CASE("floor pickups: a map with fewer keeps them all, crates without a place count too", "[floor_pickups]") {
    const std::vector<Pickup> few = {At(0x0106, 1.0f, 1.0f), At(0x0301, 2.0f, 2.0f), At(0x0301, 3.0f, 3.0f)};
    const Plan plan = PlanOf(few, {true, 12, 14});
    CHECK(std::count(plan.out.begin(), plan.out.end(), true) == 0);
    CHECK_FALSE(plan.Out(-1));
    CHECK_FALSE(plan.Out(3));  // a record the plan does not know stays
    // Crates' contents: a place of 0, 0, 0 each. Twenty of them keep twelve, and the two lying elsewhere are among those.
    std::vector<Pickup> crates(20, At(0x0108, 0.0f, 0.0f));
    crates.push_back(At(0x0106, 5000.0f, 0.0f));
    crates.push_back(At(0x0106, -5000.0f, 0.0f));
    const Plan boxed = PlanOf(crates, {true, 12, 14});
    CHECK(Left(crates, boxed, Kind::Grenade) == 12);
    CHECK_FALSE(boxed.Out(20));
    CHECK_FALSE(boxed.Out(21));
    const Plan no = PlanOf(crates, {true, 0, 0});
    CHECK(Left(crates, no, Kind::Grenade) == 0);
    CHECK(PlanOf({}, {true, 12, 14}).out.empty());
}
