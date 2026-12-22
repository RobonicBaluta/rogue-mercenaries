// The Rogue menu's SHOP, STATISTICS and CREDITS (the user, 2026-12-02: "I need to separate statistics, credits where we
// will put modders who let us use their content and then shop where you can spend your credits"): meta_menus.h's rows on
// the shipped content, and the shop panel's Credits.
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../adapters/re5/src/intermission_view.h"
#include "../adapters/re5/src/meta_menus.h"
#include "rm/content.h"
#include "rm/economy.h"
#include "test_support.h"

using namespace rmre5;

namespace {

std::shared_ptr<const rm::Content> Shipped() {
    const rm::ContentLoadResult r = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(r.ok());
    return r.content;
}

const nativemenu::Item* ByKey(const std::vector<nativemenu::Item>& items, const std::string& key) {
    for (const auto& item : items) {
        if (item.key == key) return &item;
    }
    return nullptr;
}

bool Has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

}  // namespace

TEST_CASE("Credits are written whole, their thousands grouped, the word after them", "[economy]") {
    CHECK(rm::CreditsText(0) == "0 credits");
    CHECK(rm::CreditsText(1) == "1 credit");
    CHECK(rm::CreditsText(150) == "150 credits");
    CHECK(rm::CreditsText(1080) == "1,080 credits");
    CHECK(rm::CreditsText(1234567) == "1,234,567 credits");
}

TEST_CASE("The SHOP sells every gun and perk Credits buy, a tab each kind, the owned ones not again", "[shop]") {
    const auto content = Shipped();
    rm::Profile profile;
    profile.credits = rm::Ledger(400);
    profile.unlocked_weapons.insert("m93r");
    profile.unlocked_perks.insert("chris_pocket_grenades");
    const auto items = metamenus::ShopItems(*content, profile);

    // Every gun and perk with a price, and nothing else, each once.
    std::map<std::string, int> wanted;
    for (const auto& w : content->weapons()) {
        if (w.enabled && w.unlock_cost_credits > 0) ++wanted["GUNS"];
    }
    for (const auto& p : content->perks()) {
        if (p.enabled && p.unlock_cost_credits > 0) ++wanted[metamenus::PerkTab(p.category)];
    }
    std::map<std::string, int> got;
    std::set<std::string> keys;
    for (const auto& item : items) {
        ++got[item.category];
        CHECK(keys.insert(item.key).second);
    }
    CHECK(got == wanted);
    CHECK(wanted["GUNS"] > 0);
    CHECK(wanted["STYLE"] + wanted["SUPPLY"] + wanted["SUPPORT"] > 0);

    // The tabs in order: the guns, then the perks by slot.
    const std::vector<std::string> order = {"GUNS", "STYLE", "SUPPLY", "SUPPORT"};
    std::size_t at = 0;
    for (const auto& item : items) {
        while (at < order.size() && order[at] != item.category) ++at;
        REQUIRE(at < order.size());
    }

    // Owned: no price, OWNED, not for sale.
    const auto* m93r = ByKey(items, "weapon/m93r");
    REQUIRE(m93r != nullptr);
    CHECK(m93r->price == -1);
    CHECK(m93r->detail == "OWNED");
    CHECK(m93r->locked);
    CHECK(Has(m93r->help, "Yours"));
    CHECK(m93r->gameItem != 0);  // the game's own picture

    // Affordable: its price in Credits, for sale.
    const auto* rod = ByKey(items, "weapon/stun_rod");
    REQUIRE(rod != nullptr);
    CHECK(rod->price == 100);
    CHECK(rod->detail == "100 CREDITS");
    CHECK_FALSE(rod->locked);

    // Too dear: locked, and the help says by how much.
    const auto* gatling = ByKey(items, "weapon/gatling");
    REQUIRE(gatling != nullptr);
    CHECK(gatling->locked);
    CHECK(Has(gatling->help, "Short by 200 credits."));

    // A perk: its slot and whom it is for, its icon; an owned one sends you to PERKS.
    const auto* grenades = ByKey(items, "perk/chris_pocket_grenades");
    REQUIRE(grenades != nullptr);
    CHECK(grenades->category == "STYLE");
    CHECK(Has(grenades->help, "A Style perk for Chris Redfield."));
    CHECK(Has(grenades->help, "pick it on PERKS"));
    CHECK_FALSE(grenades->icon.empty());
    const auto* flash = ByKey(items, "perk/sheva_flash_tactics");
    REQUIRE(flash != nullptr);
    CHECK(flash->price == 120);
    CHECK_FALSE(flash->locked);
}

TEST_CASE("STATISTICS lists the records, the bests once played, and the last run", "[menu]") {
    const auto content = Shipped();
    rm::Profile fresh;
    auto rows = metamenus::StatisticsItems(*content, fresh, std::nullopt);
    std::vector<std::string> keys;
    for (const auto& r : rows) keys.push_back(r.key);
    CHECK(keys == std::vector<std::string>{"earned", "runs", "best", "kills", "ratings", "bosses"});
    CHECK(ByKey(rows, "bosses")->help == "No boss beaten yet.");

    rm::Profile p;
    p.credits = rm::Ledger(250);
    p.stats.runs_started = 5;
    p.stats.runs_completed = 3;
    p.stats.runs_failed = 2;
    p.stats.best_arena = 8;
    p.stats.total_kills = 1234;
    p.stats.credits_earned = 4321;
    p.stats.s_rank_arenas = 6;
    p.stats.no_damage_arenas = 1;
    p.stats.runs_completed_as["chris"] = 2;
    p.stats.runs_completed_as["sheva"] = 1;
    p.stats.bosses_beaten.insert("boss:uEm40");
    p.stats.bosses_beaten.insert("short:easy");
    rm::DailyRecord day;
    day.date = "2026-11-30";
    day.character_id = "sheva";
    day.skin_id = "sheva_bsaa";
    day.score = 58630;
    day.arenas_cleared = 6;
    day.arena_count = 8;
    day.finished = true;
    p.daily = {day};
    p.daily_best = day;
    rm::StyleRecord style;
    style.character_id = "chris";
    style.skin_id = "chris_bsaa";
    style.points = 12000;
    style.marks = 4;
    style.stages_cleared = 6;
    style.stage_count = 6;
    p.style_runs = 3;
    p.style_best = style;
    rows = metamenus::StatisticsItems(*content, p, true);

    keys.clear();
    for (const auto& r : rows) keys.push_back(r.key);
    CHECK(keys == std::vector<std::string>{"earned", "runs", "best", "kills", "ratings", "bosses", "favourite", "daily", "style", "last_run"});
    CHECK(ByKey(rows, "earned")->label == "4,321 CREDITS EARNED");
    CHECK(Has(ByKey(rows, "earned")->help, "You have 250 credits to spend in the SHOP."));
    CHECK(ByKey(rows, "runs")->label == "3 RUNS COMPLETED");
    CHECK(ByKey(rows, "runs")->help == "5 runs started, 2 runs ended early.");
    CHECK(ByKey(rows, "best")->label == "BEST RUN   8 ARENAS");
    CHECK(ByKey(rows, "kills")->label == "1,234 KILLS");
    CHECK(ByKey(rows, "ratings")->help == "1 arena cleared without taking damage.");
    CHECK(ByKey(rows, "bosses")->label == "1 BOSS BEATEN");  // the ladder's entries are not bosses
    const rm::CharacterDef* chris = content->FindCharacter("chris");
    REQUIRE(chris != nullptr);
    CHECK(ByKey(rows, "favourite")->label == "MOST RUNS   " + metamenus::Caps(chris->name));
    CHECK(ByKey(rows, "daily")->label == "BEST DAILY   58,630 POINTS");
    CHECK(Has(ByKey(rows, "daily")->help, "6 of 8 arenas"));
    CHECK(ByKey(rows, "style")->label == "BEST STYLE RUN   12,000 POINTS");
    CHECK(Has(ByKey(rows, "style")->help, "Rank " + rm::score::MarkLetter(4)));
    CHECK(Has(ByKey(rows, "style")->help, "3 style runs played."));
    CHECK(ByKey(rows, "last_run")->label == "LAST RUN   COMPLETE");
    CHECK(metamenus::StatisticsItems(*content, p, false).back().label == "LAST RUN   OVER");

    // Each row is a tile: its section, its big number and the caption under it (the Smaller Improvements quick pick,
    // 2026-12-09: "Runs, kills, bosses and characters, each in a section with big numbers").
    std::vector<std::string> sections;
    for (const auto& r : rows) sections.push_back(r.tileSection);
    CHECK(sections == std::vector<std::string>{"RUNS", "RUNS", "RUNS", "KILLS", "KILLS", "BOSSES", "CHARACTERS", "RECORDS", "RECORDS", "LAST RUN"});
    CHECK(ByKey(rows, "earned")->tileNumber == "4,321");
    CHECK(ByKey(rows, "earned")->tileCaption == "CREDITS EARNED");
    CHECK(ByKey(rows, "runs")->tileNumber == "3");
    CHECK(ByKey(rows, "best")->tileCaption == "ARENAS IN THE BEST RUN");
    CHECK(ByKey(rows, "kills")->tileNumber == "1,234");
    CHECK(ByKey(rows, "ratings")->tileCaption == "S RATINGS");
    CHECK(ByKey(rows, "bosses")->tileNumber == "1");
    CHECK(ByKey(rows, "bosses")->tileCaption == "BOSS BEATEN");
    CHECK(ByKey(rows, "favourite")->tileNumber == "2");
    CHECK(ByKey(rows, "favourite")->tileCaption == "RUNS AS " + metamenus::Caps(chris->name));
    CHECK(ByKey(rows, "daily")->tileNumber == "58,630");
    CHECK(ByKey(rows, "style")->tileNumber == "12,000");
    CHECK(ByKey(rows, "last_run")->tileNumber == "COMPLETE");
    for (const auto& r : metamenus::StatisticsItems(*content, fresh, std::nullopt)) {
        CHECK_FALSE(r.tileSection.empty());
        CHECK(r.tileNumber == "0");
    }
}

TEST_CASE("CREDITS lists the makers, those who gave their permission, every supported mod once, then the thanks", "[menu]") {
    const auto content = Shipped();
    const std::string nexus = "https://www.nexusmods.com/residentevil5goldedition/mods/196";
    const auto file = metamenus::ParseCredits(R"({
        "made_by": [{"name": "Someone", "what": "The mode, its features and balance"}],
        "with_permission": [{"name": "kreed", "what": "RE4 VR Weapon Pack", "url": ")" + nexus + R"("},
                            {"name": "Elsewhere", "what": "A pack", "url": "https://evil.example/page"}],
        "thanks": [{"name": "Tsuda Kageyu", "what": "MinHook", "kind": "library", "url": "https://github.com/TsudaKageyu/minhook"},
                   {"name": 7, "what": "Broken name"}, "not an object"]
    })");
    REQUIRE(file.madeBy.size() == 1);
    REQUIRE(file.withPermission.size() == 2);
    REQUIRE(file.thanks.size() == 2);  // a number for a name is no name; a string is no line
    const auto items = metamenus::CreditsItems(*content, file);
    REQUIRE(items.size() >= 4);

    CHECK(items[0].label == "SOMEONE");
    CHECK(items[0].detail == "MADE BY");
    CHECK(items[1].label == "KREED");
    CHECK(items[1].detail == "THEIR WORK INSIDE");
    CHECK(metamenus::PageOf(items[1].key) == nexus);
    CHECK(Has(items[1].help, "with their permission"));
    CHECK(Has(items[1].help, "Press to open its page."));
    // A page no one should be sent to opens nothing.
    CHECK(items[2].label == "ELSEWHERE");
    CHECK(metamenus::PageOf(items[2].key).empty());
    CHECK_FALSE(Has(items[2].help, "Press to open"));

    // Every supported mod once, its page to open; the pack that gave its permission listed among them too.
    std::set<std::string> costume, weapon;
    for (const auto& c : content->characters()) {
        for (const auto& s : c.skins) {
            if (s.mod) costume.insert(s.mod->url);
        }
    }
    for (const auto& n : content->named_weapons()) {
        if (n.mod && !n.custom) weapon.insert(n.mod->url);
    }
    std::set<std::string> costumeRows, weaponRows;
    for (const auto& item : items) {
        if (item.detail == "COSTUME MOD") CHECK(costumeRows.insert(metamenus::PageOf(item.key)).second);
        if (item.detail == "WEAPON MOD") CHECK(weaponRows.insert(metamenus::PageOf(item.key)).second);
    }
    CHECK(costumeRows == costume);
    CHECK(weaponRows == weapon);
    CHECK(weaponRows.count(nexus) == 1);
    const auto claire = std::find_if(items.begin(), items.end(), [](const auto& i) { return Has(i.help, "Ultimate II"); });
    REQUIRE(claire != items.end());
    CHECK(claire->detail == "COSTUME MOD");
    CHECK(Has(claire->help, "Ultimate, Ultimate II") == false);  // two skins of one character read "Ultimate and Ultimate II"
    CHECK(Has(claire->help, "Ultimate and Ultimate II"));

    // The thanks last: what, its kind, by whom.
    const auto& minhook = items[items.size() - 2];
    CHECK(minhook.label == "MINHOOK");
    CHECK(minhook.detail == "LIBRARY");
    CHECK(Has(minhook.help, "by Tsuda Kageyu"));
    CHECK(metamenus::PageOf(minhook.key) == "https://github.com/TsudaKageyu/minhook");

    // A broken file lists the supported mods all the same.
    const auto bare = metamenus::CreditsItems(*content, metamenus::ParseCredits("{ not json"));
    // And the fan maps, a row a page (economy.json fan_maps), then Project Bingo (project_bingo).
    std::set<std::string> maps;
    for (const auto& m : content->economy().fan_maps.known) maps.insert(m.url);
    CHECK(maps.size() == 7);
    CHECK(bare.size() == costume.size() + weapon.size() + maps.size() + 1);
    const auto terror = std::find_if(items.begin(), items.end(), [](const auto& i) { return Has(i.help, "HauntedRhino"); });
    REQUIRE(terror != items.end());
    CHECK(terror->detail == "FAN MAP");
    CHECK(Has(terror->help, "Night Terror Town and Night Terror Wetland"));
}

TEST_CASE("The shipped credits.json reads: its maker, who gave permission, the libraries, the fonts and the game", "[menu]") {
    const auto file = metamenus::ParseCredits(rm::test::ReadText(rm::test::ConfigDir() / "credits.json"));
    REQUIRE(file.madeBy.size() == 4);
    CHECK(file.madeBy[0].name == "OsoLibertoso");  // the user's MADE BY name (their to-do page, 2026-12-02)
    // The user, 2026-12-07: "you have portraits made by MrPatriot (credit him for the portraits from now on)".
    CHECK(file.madeBy[1].name == "MrPatriot");
    CHECK(file.madeBy[1].kind == "portraits");
    // The Rogue soundtracks' composer (the Custom Soundtracks workshop, 2026-12-07: composer "Chelas"); the mod drops a
    // "music" line from CREDITS while the package has no album.
    CHECK(file.madeBy[2].name == "Stanley Cooper");  // the user, 2026-12-12: "change the credits name from Chelas to Stanley Cooper"
    CHECK(file.madeBy[2].kind == "music");
    // The Random Character and Skin workshop (2026-12-22): RANDOM came from Men10doh_Mike's suggestion, with its picture.
    CHECK(file.madeBy[3].name == "Men10doh_Mike");
    CHECK(file.madeBy[3].kind == "icon");
    const auto rows = metamenus::CreditsItems(*Shipped(), file);
    REQUIRE(rows.size() >= 2);
    CHECK(rows[0].detail == "MADE BY");
    CHECK(rows[1].label == "MRPATRIOT");  // right after the maker
    CHECK(rows[1].detail == "PORTRAITS");
    CHECK(Has(rows[1].help, "portraits"));
    // The user, 2026-12-02: "we got the blessing from Cond3mned and verdugo7 Gun Pack's Cond3mned24 and Super Weapon Pack
    // And Sounds's Angeltitilxyz".
    // Then, 2026-12-04: "we got the blessing from Nutelcio and Knabsi"; "we only ship the weapon mods ... he meant only
    // gun" (Knabsi's M1911, not his Krauser costume).
    // Then, 2026-12-13 (the desk's ask-gun-makers, after the drafts went out): "sent them, the weapon pack makers are in":
    // kreed (196), doguin23 (1206), Sumintomoto (320) and 772's co-makers verdugo7 and Izacky. 772's three makers sit
    // together; a line each, as the menu shows a maker a row.
    const std::string page = "https://www.nexusmods.com/residentevil5goldedition/mods/";
    const std::vector<std::pair<std::string, std::string>> yes = {
        {"Cond3mned24", "772"}, {"verdugo7", "772"}, {"Izacky", "772"}, {"Angeltitilxyz", "572"}, {"Nutelcio", "770"},
        {"Knabsi", "109"},      {"kreed", "196"},    {"doguin23", "1206"}, {"Sumintomoto", "320"},
    };
    REQUIRE(file.withPermission.size() == yes.size());
    for (std::size_t i = 0; i < yes.size(); ++i) {
        INFO(yes[i].first);
        CHECK(file.withPermission[i].name == yes[i].first);
        CHECK(file.withPermission[i].url == page + yes[i].second);
        CHECK_FALSE(file.withPermission[i].what.empty());  // the pack, in the row's help
    }
    for (const auto& l : file.withPermission) CHECK(metamenus::AllowedCreditsPage(l.url));  // a press opens each
    // Gun packs only (the user, 2026-12-04: "we only ship the weapon mods ... I don't want to include models yet"): each line
    // is a page the named guns come from (weapons.json), or Nutelcio's Custom Weapons Pack (770, no named gun yet), and
    // never a costume's page (Knabsi's Krauser among them).
    const auto content = Shipped();  // held: a range over Shipped()->characters() would outlive the content
    std::set<std::string> costumePages, gunPages = {page + "770"};
    for (const auto& c : content->characters()) {
        for (const auto& s : c.skins) {
            if (s.mod) costumePages.insert(s.mod->url);
        }
    }
    for (const auto& n : content->named_weapons()) {
        if (n.mod && !n.custom) gunPages.insert(n.mod->url);
    }
    CHECK(costumePages.count(page + "112") == 1);
    for (const auto& l : file.withPermission) {
        INFO(l.name);
        CHECK(costumePages.count(l.url) == 0);
        CHECK(gunPages.count(l.url) == 1);
    }
    // The CREDITS screen: the makers, then the nine, THEIR WORK INSIDE, in the file's order.
    REQUIRE(rows.size() >= file.madeBy.size() + yes.size());
    for (std::size_t i = 0; i < yes.size(); ++i) {
        const auto& row = rows[file.madeBy.size() + i];
        INFO(yes[i].first);
        CHECK(row.label == metamenus::Caps(yes[i].first));
        CHECK(row.detail == "THEIR WORK INSIDE");
        CHECK(metamenus::PageOf(row.key) == page + yes[i].second);
    }
    // Project Bingo, the player's own download (2026-12-15, desk project-bingo-re4-enemies): its three makers and its page.
    const auto bingo = std::find_if(rows.begin(), rows.end(), [](const auto& r) { return r.detail == "ENEMY MOD"; });
    REQUIRE(bingo != rows.end());
    for (const char* who : {"Cixon64", "Toukii", "iZacky", "Bella Sisters", "El Gigante"}) CHECK(Has(bingo->help, who));
    CHECK(metamenus::PageOf(bingo->key) == page + "1326");
    std::set<std::string> what;
    for (const auto& l : file.thanks) what.insert(l.what);
    CHECK(what.count("MinHook") == 1);
    CHECK(what.count("Dear ImGui") == 1);
    CHECK(what.count("Resident Evil 5") == 1);
    CHECK(what.count("Anton") == 1);
    // RE4's Merchant in the SHOP's VOICES (desk merchant-x-announcer-voice, 2026-12-20): his voice is Capcom's; Kokoro makes the rest.
    CHECK(std::any_of(file.thanks.begin(), file.thanks.end(), [](const auto& l) { return l.name == "Capcom" && l.what.rfind("Resident Evil 4", 0) == 0; }));
    CHECK(std::any_of(file.thanks.begin(), file.thanks.end(), [](const auto& l) { return l.what.rfind("Kokoro", 0) == 0; }));
    for (const auto& l : file.thanks) {
        if (!l.url.empty()) CHECK(metamenus::AllowedCreditsPage(l.url));
    }
}

TEST_CASE("CREDITS opens only a mod's page or a library's on GitHub", "[menu]") {
    CHECK(metamenus::AllowedCreditsPage("https://www.nexusmods.com/residentevil5goldedition/mods/24"));
    CHECK(metamenus::AllowedCreditsPage("https://github.com/ocornut/imgui"));
    CHECK_FALSE(metamenus::AllowedCreditsPage("https://github.com/"));
    CHECK_FALSE(metamenus::AllowedCreditsPage("http://github.com/ocornut/imgui"));
    CHECK_FALSE(metamenus::AllowedCreditsPage("https://github.com.evil.example/x"));
    CHECK_FALSE(metamenus::AllowedCreditsPage("https://evil.example/"));
}

TEST_CASE("The menu's SHOP shows Credits where the shops between arenas show Naira", "[menu]") {
    nativemenu::Screen screen;
    screen.panel = nativemenu::Panel::Shop;
    screen.money = 1080;
    screen.items.push_back(nativemenu::Item{"STUN ROD", "", false, 0, "bolt"});
    int offset = 0;
    CHECK_FALSE(matchui::MenuView(screen, 0, offset, false, 0).credits);
    screen.credits = true;
    const auto view = matchui::MenuView(screen, 0, offset, false, 0);
    CHECK(view.credits);
    CHECK(view.money == 1080);
}

// The Rogue soundtracks (the user, 2026-12-07: albums bought in the SHOP with Credits, a taste with Y; their songs on the
// MUSIC screen's Y since 2026-12-08): the album rows and an album's songs.
TEST_CASE("The SHOP's MUSIC tab sells albums; an owned album's songs play", "[menu]") {
    const auto catalog = rm::music::ParseCatalog(nlohmann::json::parse(R"({"albums": [
      {"id": "test", "title": "Test Album", "composer": "Chelas", "cover": "cover.png", "color": "#C9A227", "price": 150,
       "tracks": [{"id": "burst", "title": "Granade Burst Tech"}, {"id": "area-1", "title": "Area 1"}]}]})"));
    rm::StringSet owned;
    auto rows = metamenus::AlbumShopItems(catalog, owned, 100);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].key == "album/test");
    CHECK(rows[0].category == "MUSIC");
    CHECK(rows[0].label == "TEST ALBUM");
    CHECK(rows[0].icon == "music/test/cover");  // the cover, through icons' "music/" names
    CHECK(rows[0].color == 0xFFC9A227u);
    CHECK(rows[0].price == 150);
    CHECK(rows[0].locked);  // 100 Credits: short
    CHECK(rows[0].help.find("by Chelas") != std::string::npos);
    CHECK(rows[0].help.find("Granade Burst Tech and Area 1") != std::string::npos);
    CHECK(rows[0].help.find("Short by") != std::string::npos);
    rows = metamenus::AlbumShopItems(catalog, owned, 500, "album:test/area-1");
    CHECK_FALSE(rows[0].locked);
    CHECK(rows[0].help.find("Now playing: Area 1") != std::string::npos);
    CHECK(metamenus::JukeboxItems(catalog, owned, "").empty());

    owned.insert("test");
    rows = metamenus::AlbumShopItems(catalog, owned, 500);
    CHECK(rows[0].detail == "OWNED");
    CHECK(rows[0].price == -1);
    CHECK(rows[0].locked);
    CHECK(rows[0].help.find("MUSIC screen") != std::string::npos);
    const auto songs = metamenus::JukeboxItems(catalog, owned, "album:test/burst");
    REQUIRE(songs.size() == 2);
    CHECK(songs[0].key == "track/test/burst");
    CHECK(songs[0].detail == "PLAYING");
    CHECK(songs[1].label == "AREA 1");
    CHECK(songs[1].detail == "TEST ALBUM");
    CHECK(metamenus::JukeboxItems(catalog, owned, "", metamenus::Same, "test").size() == 2);
    CHECK(metamenus::JukeboxItems(catalog, owned, "", metamenus::Same, "other").empty());  // one album's songs
}

// The MUSIC screen (the user's Music Menu answers, 2026-12-08): the game's two tiles, then every album; on, off or locked
// with its price; the last one on says so; each song with where it plays.
TEST_CASE("The MUSIC screen: covers switched on and off, locked ones with their price", "[menu]") {
    const auto catalog = rm::music::ParseCatalog(nlohmann::json::parse(R"({"albums": [
      {"id": "a", "title": "Album A", "composer": "Chelas", "cover": "a.png", "color": "#C9A227", "price": 150,
       "tracks": [{"id": "fight", "title": "Fight", "plays": ["battle"]}, {"id": "lobby", "title": "Lobby", "plays": ["menu", "shop"]},
                  {"id": "chris", "title": "Chris", "plays": ["character:chris"]}]},
      {"id": "b", "title": "Album B", "composer": "Other", "price": 300, "tracks": [{"id": "one", "title": "One"}]}]})"));
    rm::StringSet owned{"a"};
    const rm::music::Selection on{rm::music::kBattleTile, "a"};
    const auto names = [](const std::string& id) { return id == "chris" ? std::string("Chris Redfield") : id; };
    const auto parts = metamenus::MusicScreen(catalog, owned, on, 200, "album:a/lobby", metamenus::Same, names);
    REQUIRE(parts.items.size() == 5);
    REQUIRE(parts.shelf.tiles.size() == 5);
    CHECK(parts.items[0].key == "music/@mercenaries");
    CHECK(parts.items[1].key == "music/@battle");
    CHECK(parts.items[2].key == "music/@reunion");
    CHECK(parts.items[3].key == "music/a");
    CHECK(parts.items[4].key == "music/b");
    using State = nativemenu::MusicShelf::State;
    CHECK(parts.shelf.tiles[0].state == State::Off);
    CHECK(parts.shelf.tiles[0].game);
    CHECK(parts.shelf.tiles[1].state == State::On);
    // MERCENARIES REUNION (the Reunion Music answers, 2026-12-22): the game's third tile, free, its three tracks each in its place.
    const auto& reunion = parts.shelf.tiles[2];
    CHECK(reunion.title == "MERCENARIES REUNION");
    CHECK(reunion.game);
    CHECK(reunion.state == State::Off);
    REQUIRE(reunion.songs.size() == 3);
    CHECK(reunion.songs[0].places == std::vector<std::string>{"BATTLE", "BOSS"});
    CHECK(reunion.songs[1].title == "COLORS -REUNION MIX-");
    CHECK(reunion.songs[1].places == std::vector<std::string>{"MENU"});
    CHECK(reunion.songs[2].title == "DREAMY LOOPS -REUNION MIX-");
    CHECK(reunion.songs[2].places == std::vector<std::string>{"SHOP"});
    CHECK(parts.shelf.tiles[3].state == State::On);
    CHECK_FALSE(parts.shelf.tiles[3].last);
    CHECK(parts.shelf.tiles[3].tasting);
    CHECK(parts.shelf.tiles[3].cover == "music/a/a");
    CHECK(parts.shelf.tiles[4].state == State::Locked);
    CHECK(parts.items[4].locked);
    CHECK(parts.shelf.tiles[4].price == "300 CREDITS");
    CHECK_FALSE(parts.shelf.tiles[4].afford);  // 200 Credits
    CHECK(parts.shelf.tiles[4].line.find("Short by") != std::string::npos);
    CHECK(parts.shelf.count == "2 OF 4 ON");  // the game's three and the album owned

    // Where each song plays: its places, and a character's runs by name; the taste's song marked.
    const auto& songs = parts.shelf.tiles[3].songs;
    REQUIRE(songs.size() == 3);
    CHECK(songs[0].places == std::vector<std::string>{"BATTLE"});
    CHECK(songs[1].places == std::vector<std::string>{"MENU", "SHOP"});
    CHECK(songs[1].playing);
    CHECK(songs[2].places == std::vector<std::string>{"CHRIS REDFIELD"});
    // A locked album's songs say where they would play once bought: a song marked for nothing fills its album's places.
    const auto& locked = parts.shelf.tiles[4].songs;
    REQUIRE(locked.size() == 1);
    CHECK(std::find(locked[0].places.begin(), locked[0].places.end(), "BATTLE") != locked[0].places.end());

    // One on: it says it is the last.
    const auto alone = metamenus::MusicScreen(catalog, owned, rm::music::Selection{"a"}, 500);
    CHECK(alone.shelf.tiles[3].last);
    CHECK(alone.shelf.tiles[4].afford);
    CHECK(alone.shelf.count == "1 OF 4 ON");

    // Without the Gold edition's Reunion files the tile is not there.
    auto without = catalog;
    without.reunion = false;
    const auto plain = metamenus::MusicScreen(without, owned, on, 200);
    REQUIRE(plain.shelf.tiles.size() == 4);
    CHECK(plain.items[2].key == "music/a");
    CHECK(plain.shelf.count == "2 OF 3 ON");
}

TEST_CASE("B leaves the MUSIC screen and an album's songs, also over the SHOP between arenas", "[menu]") {
    // A tester, 2026-12-09: "Stuck at the Music section in the shop [after an arena]": the shop's screens ask the model
    // what B does (match_ui.cpp), and MUSIC answered nothing.
    using nativemenu::ScreenId;
    CHECK(metamenus::MusicBack(ScreenId::Music, -1));
    CHECK(metamenus::MusicBack(ScreenId::Jukebox, -1));  // the songs: back to MUSIC
    // A on a cover or a song is still the screen's own (on or off, buy, play).
    CHECK_FALSE(metamenus::MusicBack(ScreenId::Music, 0));
    CHECK_FALSE(metamenus::MusicBack(ScreenId::Jukebox, 2));
    // The other screens keep their own answer to B.
    CHECK_FALSE(metamenus::MusicBack(ScreenId::MatchShop, -1));
    CHECK_FALSE(metamenus::MusicBack(ScreenId::MatchRewards, -1));
}
