// The arena HUD as modules (hud_layout.h, 2026-11-29): the layout the page "HUD Builder" saves, over refined A's defaults.
#include <catch_amalgamated.hpp>

#include <cmath>
#include <fstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "../adapters/re5/src/arena_tags.h"
#include "../adapters/re5/src/hud_layout.h"
#include "../adapters/re5/src/own_hud.h"
#include "../adapters/re5/src/pickup_hud.h"
#include "../adapters/re5/src/skill_keys.h"
#include "test_support.h"

using namespace rmre5;
using nlohmann::json;

TEST_CASE("The HUD's defaults are refined A: the strip and score top left, the rank top right, the rings bottom left", "[hud]") {
    const hudlayout::Layout l = hudlayout::Defaults();
    CHECK(l.strip.anchor == hudlayout::Anchor::TopLeft);
    CHECK(l.strip.x == 40.0f);
    CHECK(l.strip.y == 30.0f);
    CHECK(l.score.y == 72.0f);
    CHECK(l.rank.anchor == hudlayout::Anchor::TopRight);
    CHECK_FALSE(l.rank.always);
    CHECK(l.rank.seconds == Catch::Approx(2.6f));
    CHECK(l.boss.anchor == hudlayout::Anchor::TopCenter);
    CHECK(l.virus.anchor == hudlayout::Anchor::BottomLeft);
    CHECK(l.specials.anchor == hudlayout::Anchor::BottomLeft);
    CHECK(l.weapon.anchor == hudlayout::Anchor::BottomRight);
    CHECK(l.messages.count == 3);
    CHECK_FALSE(l.gameline.on);  // the strip has the arena
    for (const hudlayout::Module* m : {static_cast<const hudlayout::Module*>(&l.strip), static_cast<const hudlayout::Module*>(&l.score),
                                       static_cast<const hudlayout::Module*>(&l.rank), static_cast<const hudlayout::Module*>(&l.weapon)}) {
        CHECK(m->on);
        CHECK(m->scale == 1.0f);
        CHECK(m->opacity == 1.0f);
    }
}

TEST_CASE("A saved layout changes only what it names; a wrong value keeps the default and says why", "[hud]") {
    json doc;
    doc["modules"]["rank"] = {{"anchor", "bottom_center"}, {"x", -20}, {"y", 90}, {"always", true}, {"scale", 1.4}};
    doc["modules"]["details"] = {{"on", false}};
    doc["modules"]["strip"] = {{"keys", false}, {"anchor", "middle"}, {"scale", 9}, {"x", "left"}};
    doc["modules"]["minimap"] = {{"on", true}};
    std::vector<std::string> errors;
    const hudlayout::Layout l = hudlayout::Parse(doc, &errors);
    CHECK(l.rank.anchor == hudlayout::Anchor::BottomCenter);
    CHECK(l.rank.x == -20.0f);
    CHECK(l.rank.always);
    CHECK(l.rank.scale == Catch::Approx(1.4f));
    CHECK(l.rank.ring);  // not named: refined A's
    CHECK_FALSE(l.details.on);
    CHECK_FALSE(l.strip.keys);
    CHECK(l.strip.anchor == hudlayout::Anchor::TopLeft);  // "middle" is no anchor
    CHECK(l.strip.scale == 1.0f);                         // 9 is too big
    CHECK(l.strip.x == 40.0f);                            // not a number
    CHECK(l.score.y == 72.0f);                            // left out
    CHECK(errors.size() == 4);                            // the anchor, the scale, the x and the unknown module
    errors.clear();
    hudlayout::Parse(json::array(), &errors);
    CHECK(errors.size() == 1);
}

TEST_CASE("A module sits from its anchor: x and y measured from that corner or the centre line", "[hud]") {
    hudlayout::Module m;
    m.x = 40;
    m.y = 30;
    const float w = 200, h = 50;
    m.anchor = hudlayout::Anchor::TopLeft;
    CHECK(hudlayout::Place(m, w, h).x == 40.0f);
    CHECK(hudlayout::Place(m, w, h).y == 30.0f);
    m.anchor = hudlayout::Anchor::TopRight;
    CHECK(hudlayout::Place(m, w, h).x == 1280.0f - 40.0f - 200.0f);
    m.anchor = hudlayout::Anchor::BottomRight;
    CHECK(hudlayout::Place(m, w, h).y == 720.0f - 30.0f - 50.0f);
    m.anchor = hudlayout::Anchor::BottomCenter;
    CHECK(hudlayout::Place(m, w, h).x == 640.0f + 40.0f - 100.0f);
    m.anchor = hudlayout::Anchor::TopCenter;
    m.x = 0;
    CHECK(hudlayout::Place(m, w, h).x == 540.0f);
    // Something shown for a while: whole for its time, then gone over 0.6 s; nothing before it happened.
    CHECK(hudlayout::FadeAfter(10.0, 9.0, 2.6f) == 0.0f);
    CHECK(hudlayout::FadeAfter(10.0, 12.0, 2.6f) == 1.0f);
    CHECK(hudlayout::FadeAfter(10.0, 12.9, 2.6f) == Catch::Approx(0.5f).margin(0.01));
    CHECK(hudlayout::FadeAfter(10.0, 13.3, 2.6f) == 0.0f);
}

TEST_CASE("The shipped HUD layout reads without a wrong value", "[hud]") {
    std::ifstream in(rm::test::ConfigDir() / "hud.json");
    REQUIRE(in);
    json doc;
    in >> doc;
    std::vector<std::string> errors;
    hudlayout::Parse(doc, &errors);
    for (const auto& e : errors) UNSCOPED_INFO(e);
    CHECK(errors.empty());
}

TEST_CASE("A pickup clears the whole item picture before the player takes it", "[hud][pickup]") {
    using pickuphud::Above;
    using pickuphud::Side;
    std::ifstream in(rm::test::ConfigDir() / "hud.json");
    REQUIRE(in);
    const auto l = hudlayout::Parse(json::parse(in));
    // Run 0183, Josh BSAA at 1280x720. The old first ring actually contains the game's item centre.
    const float large = arenatags::TextScale(1);
    const auto old = hudlayout::Place(l.specials, skillkeys::BlockWidth(2) * large, 130.0f * large);
    CHECK(std::hypot(old.x + 50 * large - 128, old.y + 38 * large - 583) < 38 * large);
    constexpr float frameTop = 583.0f - 102.0f;
    for (int size = 0; size < ownhud::kSizes; ++size) {
        CAPTURE(size);
        const float sc = l.specials.scale * arenatags::TextScale(size);
        const auto rings = Above(l.specials, Side::Left);
        for (int count : {2, 3, 4}) {
            for (float cell : {76.0f, 92.0f, 114.0f, 130.0f}) {
                CAPTURE(count, cell);
                const skillkeys::Block block{skillkeys::BlockWidth(count) * sc, cell * sc, skillkeys::BlockHeight(count, cell) * sc};
                const auto at = hudlayout::Place(rings, block.width, block.height);
                CHECK(at.y + block.height + 5.0f * sc < frameTop);  // include the glow with labels off
                auto meter = Above(l.virus, Side::Left, l.specials);
                meter.y += skillkeys::LiftOver(l.virus, l.virus.width * l.virus.scale * sc, l.specials, block);
                const float h = 26 * l.virus.scale * sc;
                const float top = hudlayout::Place(meter, 0, h).y;
                CHECK(top >= 0);
                CHECK(top + h <= at.y);
            }
        }
        // Sheva's item is on the right. Health, perks and partner move together after HUD SIZE.
        const float ts = ownhud::SizeScale(size);
        const auto health = hudlayout::OwnScaled(l.health, ts);
        const float lift = Above(health, Side::Right).y - health.y;
        CHECK(hudlayout::kHeight - health.y - lift < frameTop);
        for (const auto& m : {hudlayout::OwnScaled(l.partnerHealth, ts), hudlayout::OwnScaled(l.perks, ts)}) {
            CHECK(Above(m, Side::Right, health).y - m.y == Catch::Approx(lift));
        }
        CHECK(Above(health, Side::Left).y == health.y);
        CHECK(Above(l.specials, Side::Right).y == l.specials.y);
    }
}

TEST_CASE("Pickup clearance expires and respects the saved corner", "[hud][pickup]") {
    using pickuphud::Above;
    using pickuphud::Side;
    CHECK_FALSE(pickuphud::Recent(0, 10));
    CHECK(pickuphud::Recent(100, 100));
    CHECK(pickuphud::Recent(0xfffffff0u, 32));
    CHECK_FALSE(pickuphud::Recent(100, 250));
    auto m = hudlayout::Defaults().specials;
    CHECK(Above(m, Side::Left).y > m.y);
    CHECK(Above(m, Side::None).y == 48.0f);
    m.y = 320;
    CHECK(Above(m, Side::Left).y == m.y);
    m.y = 42;
    m.anchor = hudlayout::Anchor::TopLeft;
    CHECK(Above(m, Side::Left).y == m.y);
}

TEST_CASE("The mod's own fight HUD is modules: on, quiet, in the game's corner, moved or switched off by the layout", "[hud]") {
    const hudlayout::Layout d = hudlayout::Defaults();
    CHECK(d.quiet);
    CHECK(d.health.on);
    CHECK((d.health.gun && d.health.ammo && d.health.number));
    CHECK(d.health.anchor == hudlayout::Anchor::BottomRight);
    CHECK(d.partnerHealth.y > d.health.y);  // your partner's above yours
    CHECK(d.counter.anchor == hudlayout::Anchor::TopCenter);
    std::vector<std::string> errors;
    const auto l = hudlayout::Parse(json::parse(R"({"quiet": false, "modules": {"health": {"on": false, "x": 60, "gun": false},
        "partner_health": {"anchor": "bottom_left"}, "counter": {"on": false}, "perks": {"scale": 1.2}}})"), &errors);
    CHECK(errors.empty());
    CHECK_FALSE(l.quiet);
    CHECK_FALSE(l.health.on);
    CHECK_FALSE(l.health.gun);
    CHECK(l.health.ammo);  // not named
    CHECK(l.health.x == 60.0f);
    CHECK(l.partnerHealth.anchor == hudlayout::Anchor::BottomLeft);
    CHECK_FALSE(l.counter.on);
    CHECK(l.perks.scale == Catch::Approx(1.2f));
    // The shipped file has them as the code does.
    std::ifstream in(rm::test::ConfigDir() / "hud.json");
    json doc;
    in >> doc;
    const hudlayout::Layout shipped = hudlayout::Parse(doc);
    for (const auto& [a, b] : std::initializer_list<std::pair<const hudlayout::Module*, const hudlayout::Module*>>{
             {&shipped.health, &d.health}, {&shipped.partnerHealth, &d.partnerHealth}, {&shipped.counter, &d.counter}, {&shipped.perks, &d.perks}}) {
        CHECK(a->on);
        CHECK(a->anchor == b->anchor);
        CHECK(a->x == b->x);
        CHECK(a->y == b->y);
        CHECK(a->scale == b->scale);
    }
}

TEST_CASE("The now-playing card (the Rogue soundtracks) is a module: bottom centre for 4 s, moved or hidden by the layout", "[hud]") {
    const hudlayout::Layout d = hudlayout::Defaults();
    CHECK(d.nowplaying.on);
    CHECK(d.nowplaying.anchor == hudlayout::Anchor::BottomCenter);
    CHECK(d.nowplaying.seconds == 4.0f);
    std::vector<std::string> errors;
    const auto l = hudlayout::Parse(nlohmann::json::parse(R"({"modules": {"nowplaying": {"on": false, "anchor": "top_left", "seconds": 6}}})"), &errors);
    CHECK(errors.empty());
    CHECK_FALSE(l.nowplaying.on);
    CHECK(l.nowplaying.anchor == hudlayout::Anchor::TopLeft);
    CHECK(l.nowplaying.seconds == 6.0f);
}

TEST_CASE("The curse card (the Curse HUD Notification workshop) is a module: the contract card's place, 10 s, moved or hidden", "[hud]") {
    const auto d = hudlayout::Defaults();
    CHECK(d.curse.on);
    CHECK(d.curse.anchor == d.contract.anchor);
    CHECK(d.curse.x == d.contract.x);
    CHECK(d.curse.y == d.contract.y);
    CHECK(d.curse.seconds == 10.0f);
    std::vector<std::string> errors;
    const auto l = hudlayout::Parse(nlohmann::json::parse(R"({"modules": {"curse": {"on": false, "x": 60, "width": 280, "seconds": 6}}})"), &errors);
    CHECK(errors.empty());
    CHECK_FALSE(l.curse.on);
    CHECK(l.curse.x == 60.0f);
    CHECK(l.curse.width == 280.0f);
    CHECK(l.curse.seconds == 6.0f);
    // A card shown for under 2 s or past 30 s is left out, with its reason.
    const auto off = hudlayout::Parse(nlohmann::json::parse(R"({"modules": {"curse": {"seconds": 1}}})"), &errors);
    CHECK(off.curse.seconds == 10.0f);
    CHECK(errors.size() == 1);
}

TEST_CASE("The contract card (a stop's contract, bug report 2026-12-11) is a module: the arena's column, moved or hidden by the layout", "[hud]") {
    const hudlayout::Layout d = hudlayout::Defaults();
    CHECK(d.contract.on);
    CHECK(d.contract.anchor == hudlayout::Anchor::TopLeft);
    CHECK(d.contract.y > d.details.y);  // under the arena's numbers
    std::vector<std::string> errors;
    const auto l = hudlayout::Parse(nlohmann::json::parse(R"({"modules": {"contract": {"on": false, "anchor": "top_right", "width": 300}}})"), &errors);
    CHECK(errors.empty());
    CHECK_FALSE(l.contract.on);
    CHECK(l.contract.anchor == hudlayout::Anchor::TopRight);
    CHECK(l.contract.width == 300.0f);
}

TEST_CASE("A module on its way in comes from the edge it is anchored to (the Refine the HUD workshop: parts slide in)", "[hud][finish]") {
    hudlayout::Module m;
    m.x = 40;
    m.y = 30;
    m.anchor = hudlayout::Anchor::BottomRight;
    const float w = 200, h = 50;
    const float x = hudlayout::Place(m, w, h).x;
    CHECK(hudlayout::Place(hudlayout::Slid(m, 1.0f), w, h).x == Catch::Approx(x + 28.0f));  // from the right
    CHECK(hudlayout::Place(hudlayout::Slid(m, 0.0f), w, h).x == Catch::Approx(x));
    CHECK(hudlayout::Place(hudlayout::Slid(m, 2.0f), w, h).x == Catch::Approx(x + 28.0f));  // never further than its distance
    m.anchor = hudlayout::Anchor::TopLeft;
    CHECK(hudlayout::Place(hudlayout::Slid(m, 0.5f), w, h).x == Catch::Approx(40.0f - 14.0f));  // from the left
    m.anchor = hudlayout::Anchor::TopCenter;
    CHECK(hudlayout::Place(hudlayout::Slid(m, 1.0f, 20.0f), w, h).y == Catch::Approx(30.0f - 20.0f));  // from above
    CHECK(hudlayout::Place(hudlayout::Slid(m, 1.0f, 20.0f), w, h).x == Catch::Approx(hudlayout::Place(m, w, h).x));
    m.anchor = hudlayout::Anchor::BottomCenter;
    CHECK(hudlayout::Place(hudlayout::Slid(m, 1.0f), w, h).y == Catch::Approx(hudlayout::Place(m, w, h).y + 28.0f));  // from below
    // A module's own fields go along (Slid keeps its kind).
    hudlayout::Health health;
    health.gun = false;
    CHECK_FALSE(hudlayout::Slid(health, 1.0f).gun);
}
