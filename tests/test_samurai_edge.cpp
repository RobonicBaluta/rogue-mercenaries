// The Samurai Edge's item picture, made when the game runs from the player's own M92F picture and the mod's parts
// (2026-11-29; nothing of the game is shipped): samurai_edge.h.
#include <catch_amalgamated.hpp>

#include <vector>

#include "../adapters/re5/src/samurai_edge.h"

namespace {
using rm::dxt::Rgba;
constexpr int N = rmre5::samurai::kSize;

Rgba& At(std::vector<Rgba>& p, int x, int y) { return p[static_cast<std::size_t>(y) * N + static_cast<std::size_t>(x)]; }
const Rgba& At(const std::vector<Rgba>& p, int x, int y) { return p[static_cast<std::size_t>(y) * N + static_cast<std::size_t>(x)]; }
// Where a point of the M92F's frame lands in the made picture.
int Out(float v) { return static_cast<int>(rmre5::samurai::kOffset + v * rmre5::samurai::kScale); }
}  // namespace

TEST_CASE("The Samurai Edge's picture is the player's M92F at 90 percent, its slide stainless, the mod's parts over it", "[items]") {
    // A stand-in M92F: a dark grey square, transparent around it.
    std::vector<Rgba> m92f(static_cast<std::size_t>(N) * N);
    for (int y = 10; y < 90; ++y) {
        for (int x = 10; x < 90; ++x) At(m92f, x, y) = {60, 60, 60, 255};
    }
    // The mod's parts: one red pixel in the top left corner, nothing else.
    std::vector<Rgba> parts(static_cast<std::size_t>(N) * N);
    At(parts, 5, 5) = {200, 20, 20, 255};

    const auto made = rmre5::samurai::Make(m92f, parts);
    REQUIRE(made.size() == static_cast<std::size_t>(N) * N);
    // The parts are on top.
    CHECK(At(made, 5, 5).r == 200);
    CHECK(At(made, 5, 5).a == 255);
    // The gun moved toward the bottom right: the bottom left corner and the top left stay empty.
    CHECK(At(made, 0, N - 1).a == 0);
    CHECK(At(made, 2, 2).a == 0);
    // Its body outside the slide keeps its colour.
    REQUIRE(!rmre5::samurai::InSlide(60.0f, 70.0f));
    const Rgba body = At(made, Out(60.0f), Out(70.0f));
    CHECK(body.a == 255);
    CHECK(body.r == 60);
    // The slide is stainless: much lighter, a touch blue.
    REQUIRE(rmre5::samurai::InSlide(50.0f, 25.0f));
    const Rgba slide = At(made, Out(50.0f), Out(25.0f));
    CHECK(slide.a == 255);
    CHECK(slide.r > 100);
    CHECK(slide.b > slide.r);
    // Pictures of another size make nothing.
    CHECK(rmre5::samurai::Make(std::vector<Rgba>(10), parts).empty());
    CHECK(rmre5::samurai::Make(m92f, std::vector<Rgba>(10)).empty());
}
