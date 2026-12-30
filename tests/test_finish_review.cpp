#include <algorithm>
#include <fstream>
#include <sstream>
#include <set>

#include <catch_amalgamated.hpp>
#include "../adapters/re5/src/finish_review.h"
#include "../core/common/gun_print.h"
#include "test_support.h"

using namespace rm;
using namespace rm::crates;
using namespace rmre5;

namespace {
Catalogue ReviewCatalogue() {
    std::ifstream in(test::ConfigDir() / "crates.json");
    std::stringstream s;
    s << in.rdbuf();
    std::string error;
    auto cat = LoadCatalogue(s.str(), &error);
    INFO(error);
    REQUIRE(cat);
    return *cat;
}
}  // namespace

TEST_CASE("Field Crate prints: approval changes the pair count, not the Legendary total", "[crates]") {
    auto cat = ReviewCatalogue();
    auto field = *cat.FindCrate("field");
    const auto check = [&](int count, const std::string& odds) {
        const auto all = Contents(cat, field);
        std::set<std::pair<std::string,std::string>> pairs;
        for (const auto& e : all)
            if (e.rarity == Rarity::Legendary) CHECK(pairs.emplace(e.gun,e.finish).second);
        CHECK(static_cast<int>(pairs.size()) == count);
        CHECK(Chances(cat, field).back() == Catch::Approx(1));
        const auto lines = cratemenus::ContentLines(cat, field);
        REQUIRE_FALSE(lines.empty());
        CHECK(lines.front().find(odds) != std::string::npos);
    };
    check(2, "0.50%");
    field.finishes.insert(field.finishes.end(), {"specimen03","eclipse"});
    check(4, "0.25%");
    for (const auto& f : cat.finishes)
        if (f.paint.design && f.review.empty()) field.finishes.push_back(f.id);
    check(10, "0.10%");
    cat.odds = {0,0,0,0,1};
    Rng rng(98);
    std::set<std::string> seen;
    for (int i = 0; i < 250; ++i) {
        const auto d = DrawOne(cat, field, {}, rng);
        seen.insert(d.what.finish);
        if (d.what.finish == "specimen03") CHECK(d.pattern == 1);
    }
    CHECK(seen.size() == 9);
}

TEST_CASE("Field Crate samples: developer only, no serial, no duplicate gun, reversible on both PCs", "[crates]") {
    auto cat = ReviewCatalogue();
    for (auto& f : cat.finishes) if (f.paint.design) f.layers.fill(std::make_shared<gunfinish::Ink>());
    review::Samples samples;
    samples.Load(cat, false);
    CHECK(samples.choices.empty());
    samples.Load(cat, true);
    REQUIRE(samples.choices.size() == 15);
    std::vector<shopshelf::Good> goods;
    samples.Append(cat,goods);
    REQUIRE(goods.size() == 15);
    for (const auto& g : goods) {
        CHECK_FALSE(g.counted);
        CHECK(g.square.x.empty());
        CHECK(g.item.key.starts_with("sample/"));
        CHECK_FALSE(g.item.namedGun.empty());
    }
    const auto prior = Worn::Drop{"hydra","olive",44,0};
    Worn original;
    original.drops.push_back(prior);
    original.taunts[1] = "pose-jill";
    for (const auto& [key, d] : samples.choices) {
        CAPTURE(key);
        samples.Toggle(d);
        Worn local = original;
        samples.Apply(local);
        samples.Apply(local);
        Worn received;
        REQUIRE(ParseWornWire(WornWire(local), &received));
        const auto other = Known(cat,received);
        CHECK(other == local);
        REQUIRE(other.drops.size() == (d.gun == "hydra" ? 1u : 2u));
        CHECK(other.drops.back() == d);
        samples.Toggle(d);
        Worn restored = original;
        samples.Apply(restored);
        CHECK(restored == original);
    }
    Worn bad;
    bad.drops = {{"hydra","specimen03",2,0},{"m29","eclipse",1001,0},{"ak74","eclipse",1,1}};
    CHECK(Known(cat,bad).drops.empty());
    Profile profile;
    for (const auto& drop : bad.drops) {
        CrateDrop saved;
        saved.gun = drop.gun;
        saved.finish = drop.finish;
        saved.pattern = drop.pattern;
        saved.wear = drop.wear;
        saved.serial = static_cast<std::int64_t>(profile.crates.drops.size())+1;
        profile.crates.drops.push_back(saved);
        profile.crates.worn[drop.gun] = saved.serial;
    }
    CHECK(WornOf(cat,profile).drops.empty());
    profile.crates.drops.front().pattern = 1;
    CHECK(WornOf(cat,profile).drops.size() == 1);
    auto damaged = cat;
    for (auto& f : damaged.finishes) if (f.id == "eclipse") f.layers[1].reset();
    CHECK(review::Complete(damaged,damaged.crates.front()));
    damaged.crates.front().finishes.push_back("eclipse");
    CHECK_FALSE(review::Complete(damaged,damaged.crates.front()));
    cat.crates.front().finishes.push_back("eclipse");
    CHECK(review::Complete(cat,cat.crates.front()));
    samples.Load(cat,true);
    CHECK(samples.choices.size() == 3);
}

TEST_CASE("Field Crate artwork follows the workshop seed and protects the fixed iris", "[gun-finish][crates]") {
    const auto cat = ReviewCatalogue();
    const auto& hydra = *cat.FindFinish("specimen03");
    const auto& sky = *cat.FindFinish("eclipse");
    CHECK(DropPaint(hydra,1,1).seed == DropPaint(hydra,995,1).seed);
    CHECK(cratemenus::Grade(hydra,1,2) == "BATTERED FIXED");
    const gunfinish::Print centered(DropPaint(sky,660,0));
    CHECK(centered.x == Catch::Approx(-.35675065).margin(.00001));
    CHECK(centered.y == Catch::Approx(.23429626).margin(.00001));
    CHECK(gunfinish::Print(DropPaint(sky,110,1)).x == Catch::Approx(-.23861384).margin(.00001));
    CHECK(gunfinish::Print(DropPaint(sky,190,2)).x < -.69f);
    for (const auto& f : cat.finishes) {
        if (!f.paint.design || f.paint.Fixed()) continue;
        std::set<float> centers;
        for (int i=1; i<=1000; ++i) {
            const gunfinish::Print roll(DropPaint(f,i,0));
            centers.insert(roll.x);
            CHECK(roll.x == gunfinish::Print(DropPaint(f,i,2)).x);
        }
        CHECK(centers.size() >= 999);
        CHECK(*centers.rbegin() - *centers.begin() > 1.f);
    }
    auto p = DropPaint(hydra,1,2);
    gunfinish::Bytes bytes(720*300*4);
    for (std::size_t i=0; i<bytes.size(); i+=4) { bytes[i+2]=240; bytes[i+3]=255; }
    CHECK_FALSE(gunfinish::ReadInk(*p.design,720,301,bytes));
    p.ink = gunfinish::ReadInk(*p.design,720,300,bytes);
    REQUIRE(p.ink);
    const gunfinish::Print eye(p);
    const dxt::Rgba base{0,0,0,137};
    const auto iris = eye.Apply(p,{eye.x,eye.y,0,1},base,.5f,1);
    CHECK(iris.r == 240);
    CHECK(iris.a == 137);
    CHECK(eye.Apply(p,{eye.x+.25f,eye.y,0,1},base,.5f,1).r < 100);
    std::vector<dxt::Rgba> tile(102*102,base);
    gunfinish::PaintPicture(tile,102,102,p);
    CHECK(tile[42*102+59].r == 240);
    gunfinish::PrintMesh invalid;
    CHECK_FALSE(invalid.Read(gunfinish::Bytes(128,255)));
}
