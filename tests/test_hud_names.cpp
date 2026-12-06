// Every mod character's own name in the game's HUD and menus (configs/hud_names; the user, 2026-11-30: "Krauser is named
// sheva and hunk chris in game menu and all that, we did it for ada and leon, make it for all the others").
#include <catch_amalgamated.hpp>

#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

TEST_CASE("Every character on another one's costumes has its own name on the HUD and in the menus", "[characters]") {
    const std::filesystem::path configs = std::filesystem::path(RM_SOURCE_DIR) / "configs";
    std::ifstream charactersFile(configs / "characters.json");
    std::ifstream namesFile(configs / "hud_names" / "hud_names.json");
    REQUIRE(charactersFile);
    REQUIRE(namesFile);
    const nlohmann::json characters = nlohmann::json::parse(charactersFile);
    const nlohmann::json names = nlohmann::json::parse(namesFile);
    // The game's own characters, and whose costume each costume index is.
    const std::set<std::string> game = {"chris", "sheva", "jill", "wesker", "josh", "excella", "barry", "rebecca"};
    std::map<int, std::string> base;
    for (const auto& c : characters.at("characters")) {
        if (!game.count(c.at("id").get<std::string>())) continue;
        for (const auto& s : c.at("skins")) base.emplace(s.at("costume_index").get<int>(), c.at("id").get<std::string>());
    }
    int checked = 0;
    for (const auto& c : characters.at("characters")) {
        const std::string id = c.at("id").get<std::string>();
        if (game.count(id) || id == "tester") continue;
        INFO(id);
        // Its name as text: the inventory's tabs, a cockpit label, ORGANIZE's grid (Chris's, Sheva's, Jill's, Wesker's).
        CHECK(names.at("labels").contains(id));
        for (const auto& s : c.at("skins")) {
            const auto slot = base.find(s.at("costume_index").get<int>());
            REQUIRE(slot != base.end());
            INFO(s.at("id").get<std::string>() << " over " << slot->second << "'s slot");
            // ... and as the picture over the game's on the weapon rings: Chris's and Sheva's in cp03 (each language's, both
            // scripts), Jill's and Wesker's in cp05 (one for every language, Latin; 2026-11-30, the user: "sherry appears as
            // Jill"), Barry's in cp26 (one for every language, Latin; Piers's, 2026-12-06: his ring said BARRY). Excella's,
            // Josh's and Rebecca's have no pictures here: no character may wear them yet.
            const bool cp03 = slot->second == "chris" || slot->second == "sheva";
            const bool cp05 = slot->second == "jill" || slot->second == "wesker";
            const bool cp26 = slot->second == "barry";
            REQUIRE((cp03 || cp05 || cp26));
            REQUIRE(names.at("names").contains(id));
            REQUIRE(names.at("boxes").contains(slot->second));
            const std::vector<const char*> scripts = cp03 ? std::vector<const char*>{"latin", "rus"} : std::vector<const char*>{"latin"};
            for (const char* script : scripts) {
                INFO(script);
                REQUIRE(names.at("names").at(id).contains(script));
                const std::string file = names.at("names").at(id).at(script).value(slot->second, std::string());
                CHECK_FALSE(file.empty());
                CHECK(std::filesystem::exists(configs / "hud_names" / file));
            }
        }
        ++checked;
    }
    CHECK(checked >= 7);  // Leon, Ada, HUNK, Claire, Krauser, Piers, Sherry
    // The item sheet's and the Reunion names' boxes are known by their own fingerprints.
    CHECK_FALSE(names.at("item_fingerprints").empty());
    CHECK_FALSE(names.at("reunion_fingerprints").empty());
}

TEST_CASE("Each base's spare spot fits the tiles that fill it", "[characters]") {
    // Two players on one base character (2026-12-06, the user: "own picture per player"): the second name goes in the base's
    // spare spot, filled with the tiles of a box its size (hud_names.cpp loads none that is not).
    std::ifstream namesFile(std::filesystem::path(RM_SOURCE_DIR) / "configs" / "hud_names" / "hud_names.json");
    REQUIRE(namesFile);
    const nlohmann::json names = nlohmann::json::parse(namesFile);
    const auto size = [](const nlohmann::json& b) {
        return std::pair<int, int>{b.at(2).get<int>() - b.at(0).get<int>(), b.at(3).get<int>() - b.at(1).get<int>()};
    };
    for (const char* base : {"chris", "sheva", "jill", "wesker", "barry"}) {
        INFO(base);
        REQUIRE(names.at("boxes").contains(base));
        REQUIRE(names.at("rects").contains(base));
        REQUIRE(names.at("spares").contains(base));
        const auto& spare = names.at("spares").at(base);
        const std::string tiles = spare.at("tiles").get<std::string>();
        REQUIRE(names.at("boxes").contains(tiles));
        CHECK(size(spare.at("box")) == size(names.at("boxes").at(tiles)));
        for (const auto& v : spare.at("box")) CHECK(v.get<int>() % 4 == 0);  // whole DXT blocks
        // The game's rect, moved: it stays inside the spare box (a row of slack, as the game's).
        const auto& rect = spare.at("rect");
        const auto& box = spare.at("box");
        CHECK(rect.at(0).get<int>() >= box.at(0).get<int>());
        CHECK(rect.at(2).get<int>() <= box.at(2).get<int>());
        CHECK(rect.at(1).get<int>() >= box.at(1).get<int>());
        CHECK(rect.at(3).get<int>() <= box.at(3).get<int>());
    }
}
