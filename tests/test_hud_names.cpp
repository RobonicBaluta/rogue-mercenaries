// Every mod character's own name in the game's HUD and menus (configs/hud_names; the user, 2026-11-30: "Krauser is named
// sheva and hunk chris in game menu and all that, we did it for ada and leon, make it for all the others").
#include <catch_amalgamated.hpp>

#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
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
            // Jill"). The Reunion four's names are in cp26, which no character here may wear yet without its pictures.
            const bool cp03 = slot->second == "chris" || slot->second == "sheva";
            const bool cp05 = slot->second == "jill" || slot->second == "wesker";
            // Piers over Barry (the Piers Nivans Pack, 2026-12-02, the user's pick of model): his ring says BARRY until cp26's
            // pictures are made; the only one let through.
            if (id == "piers" && slot->second == "barry") continue;
            REQUIRE((cp03 || cp05));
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
    CHECK(checked >= 7);  // Leon, Ada, HUNK, Claire, Krauser, Piers (his name only), Sherry
    // The item sheet's boxes are known by their own fingerprint.
    CHECK_FALSE(names.at("item_fingerprints").empty());
}
