// Rogue Launcher's MODS tabs (desk costume-mods-inside; the user, 2026-12-25: "add them directly on the launcher to get from
// nexus, but not from us"): the list of downloads the installed version's configs make, the check a caught download must
// pass before it goes into the mods folder, how a file in Downloads is told apart, and Nexus's newer files.
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "rm/mod_downloads.h"

namespace M = rm::moddl;

namespace {

std::string ReadConfig(const char* name) {
    std::ifstream in(std::filesystem::path(RM_SOURCE_DIR) / "configs" / name, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

// Two characters, a pack of two costumes whose files share a name (as Piers's six do), an enemy, Project Bingo.
const char* kCharacters = R"J({"characters": [
  {"id": "chris", "name": "Chris Redfield", "short_name": "Chris", "skins": [
    {"id": "chris_a", "name": "Western", "mod": {"name": "Chris Western", "author": "A Knight", "url": "https://www.nexusmods.com/residentevil5goldedition/mods/148",
     "files": [{"name": "uPl00ChrisCos1.arc", "sizes": [100, 101]}], "portrait": {"file": "chris_a.png"}, "drop_folder": "Chris - Western"}}]},
  {"id": "piers", "name": "Piers Nivans", "short_name": "Piers", "skins": [
    {"id": "piers_a", "name": "Asia", "mod": {"name": "Piers Nivans Pack", "author": "Maker", "url": "https://forum.example/thread/1",
     "files": [{"name": "uPl06BarryNormal.arc", "size": 200}], "drop_folder": "Piers - Pack"}},
    {"id": "piers_b", "name": "Retro", "mod": {"name": "Piers Nivans Pack", "author": "Maker", "url": "https://forum.example/thread/1",
     "files": [{"name": "uPl06BarryNormal.arc", "size": 300}], "drop_folder": "Piers - Pack"}},
    {"id": "piers_c", "name": "Plain"}]}]})J";
const char* kEconomy = R"J({"enemy_mods": [
  {"id": "regen", "name": "Regenerator", "mod": {"name": "Regenerator (DE)", "author": "Nutelcio", "url": "https://www.nexusmods.com/residentevil5goldedition/mods/1018", "drop_folder": "Regenerator"}},
  {"id": "nofolder", "name": "Other", "mod": {"name": "Other", "url": "https://www.nexusmods.com/residentevil5goldedition/mods/1"}}],
  "project_bingo": {"mod": {"name": "Project Bingo (RE4 Enemies)", "author": "Cixon64", "url": "https://www.nexusmods.com/residentevil5goldedition/mods/1326", "drop_folder": "Project Bingo", "plugin": "re4_enemies.dll"}}})J";
const char* kDownloads = R"J({"nexus_game_id": 2760, "downloads": [
  {"kind": "skin", "folder": "Chris - Western", "nexus": {"mod": 148, "file": 271, "known": [269, 270, 271]}, "file": "Chris Western 1.1.2", "archive": "Chris Western-148.rar", "size": 1000},
  {"kind": "skin", "folder": "Piers - Pack", "forum": {"get": "https://www.mediafire.com/file/x/Pack.rar/file", "host": "MediaFire"}, "file": "Piers Nivans Pack", "archive": "Piers Nivans Pack.rar"},
  {"kind": "skin", "folder": "Nobody's", "nexus": {"mod": 5, "file": 6, "known": [6]}},
  {"kind": "enemy", "folder": "Regenerator", "nexus": {"mod": 1018, "file": 2395, "known": [2395]}, "file": "REGENERATOR 1", "kb": 54583},
  {"kind": "bingo", "folder": "Project Bingo", "nexus": {"mod": 1326, "file": 3265, "known": [3265]}, "size": 5000},
  {"kind": "movement", "folder": "Enhanced Movement", "name": "Enhanced Movement", "author": "Nutelcio", "url": "https://www.nexusmods.com/residentevil5goldedition/mods/1142",
   "nexus": {"mod": 1142, "file": 3111, "known": [3111]}, "size": 3000}]})J";

}  // namespace

TEST_CASE("mod downloads: the configs make one download per drop folder, in their order", "[launcher]") {
    const M::List l = M::Read(kCharacters, kEconomy, kDownloads);
    REQUIRE(l.error.empty());
    REQUIRE(l.items.size() == 5);  // Chris's, Piers's pack, the Regenerator, Project Bingo, Enhanced Movement
    const M::Download& chris = l.items[0];
    CHECK(chris.Id() == "skin:Chris - Western");
    CHECK(chris.rel == "RogueMercenaries/mods/Skins/Chris - Western");
    CHECK(chris.get == "https://www.nexusmods.com/residentevil5goldedition/mods/148?tab=files&file_id=271");
    CHECK(chris.host == "Nexus Mods");
    CHECK(chris.Bytes() == 1000);
    REQUIRE(chris.looks.size() == 1);
    CHECK(chris.looks[0].who == "Chris");
    CHECK(chris.looks[0].portrait == "chris_a.png");
    const M::Download& piers = l.items[1];
    CHECK(piers.looks.size() == 2);  // a skin with no mod is the game's own
    CHECK(piers.get == "https://www.mediafire.com/file/x/Pack.rar/file");
    CHECK(piers.host == "MediaFire");
    CHECK(piers.Bytes() == 200);  // no size known: its costumes' files, one of each name
    CHECK(l.items[2].kind == M::Kind::Enemy);
    CHECK(l.items[2].rel == "RogueMercenaries/mods/Enemies/Regenerator");
    CHECK(l.items[2].Bytes() == 54583ull * 1024);
    CHECK(l.items[3].kind == M::Kind::Bingo);
    CHECK(l.items[3].dll == "re4_enemies.dll");
    CHECK(l.items[4].kind == M::Kind::Movement);
    CHECK(l.items[4].rel == "RogueMercenaries/mods/Enhanced Movement");
    CHECK(l.items[4].title == "Enhanced Movement");
    CHECK(l.items[4].dll == "RE5EnhancedMovement.dll");
    CHECK(l.Find("skin:chris - western") == 0);
    CHECK(l.Find("Project Bingo") == 3);
    CHECK(l.Find("nothing") == -1);
    CHECK_FALSE(M::Read("not json", kEconomy, kDownloads).error.empty());
    CHECK_FALSE(M::Read(kCharacters, kEconomy, "{}").error.empty());
}

TEST_CASE("mod downloads: a caught download is checked by its files' names and sizes", "[launcher]") {
    const M::List l = M::Read(kCharacters, kEconomy, kDownloads);
    REQUIRE(l.items.size() == 5);
    const M::Download& chris = l.items[0];
    CHECK(M::Check(chris, {{"Chris Western/nativePC/uPl00ChrisCos1.arc", 101}}).ok);
    CHECK(M::Check(chris, {{"x\\UPL00CHRISCOS1.ARC", 100}}).ok);  // any folder, any case
    const M::Verdict old = M::Check(chris, {{"uPl00ChrisCos1.arc", 99}});
    CHECK_FALSE(old.ok);
    CHECK(old.why.find("another version's") != std::string::npos);
    CHECK(old.why.find("Chris Western 1.1.2") != std::string::npos);
    const M::Verdict none = M::Check(chris, {{"readme.txt", 5}});
    CHECK_FALSE(none.ok);
    CHECK(none.why.find("uPl00ChrisCos1.arc is not in it") == 0);
    // A pack: every costume's own file, each by its size.
    const M::Download& piers = l.items[1];
    CHECK(M::Check(piers, {{"Asia/uPl06BarryNormal.arc", 200}, {"Retro/uPl06BarryNormal.arc", 300}}).ok);
    CHECK_FALSE(M::Check(piers, {{"Asia/uPl06BarryNormal.arc", 200}}).ok);
    CHECK(M::CheckLook(piers, piers.looks[0], {{"Asia/uPl06BarryNormal.arc", 200}}).ok);
    CHECK_FALSE(M::CheckLook(piers, piers.looks[1], {{"Asia/uPl06BarryNormal.arc", 200}}).ok);
    // An enemy: any .arc; a plugin: its DLL.
    CHECK(M::Check(l.items[2], {{"REGENERATOR/nativePC/uEm13.ARC", 1}}).ok);
    CHECK_FALSE(M::Check(l.items[2], {{"readme.txt", 1}}).ok);
    CHECK(M::Check(l.items[3], {{"RE4 Enemies V3/plugins/RE4_Enemies.dll", 1}}).ok);
    const M::Verdict noDll = M::Check(l.items[4], {{"dinput8.dll", 1}});
    CHECK_FALSE(noDll.ok);
    CHECK(noDll.why.find("RE5EnhancedMovement.dll is not in it") == 0);
}

TEST_CASE("mod downloads: a file in Downloads is known by its size, else its name", "[launcher]") {
    const M::List l = M::Read(kCharacters, kEconomy, kDownloads);
    CHECK(M::ByArchive(l, "anything.zip", 1000) == 0);
    CHECK(M::ByArchive(l, "Piers Nivans Pack.rar", 777) == 1);
    CHECK(M::ByArchive(l, "piers nivans pack.RAR", 0) == 1);
    CHECK(M::ByArchive(l, "Chris Western-148 (1).rar", 999) == -1);
    CHECK(M::IsArchiveName("A.7Z"));
    CHECK(M::IsArchiveName("b.rar"));
    CHECK_FALSE(M::IsArchiveName("b.rar.crdownload"));
    CHECK(M::IsPartialName("b.rar.crdownload"));
    CHECK(M::IsPartialName("b.rar.part"));
    CHECK_FALSE(M::IsPartialName("b.rar"));
}

TEST_CASE("mod downloads: Nexus's newer files are its MAIN or UPDATE files the list has not seen", "[launcher]") {
    const M::List l = M::Read(kCharacters, kEconomy, kDownloads);
    const std::string q = M::NexusQuery(l);
    CHECK(q.find("m148: modFiles(modId: 148, gameId: 2760) { fileId category }") != std::string::npos);
    CHECK(q.find("m1142:") != std::string::npos);
    CHECK(q.find("forum") == std::string::npos);
    const std::string reply = R"({"data": {"m148": [{"fileId": 271, "category": "MAIN"}, {"fileId": 300, "category": "ARCHIVED"}],
        "m1018": [{"fileId": 2395, "category": "OLD_VERSION"}, {"fileId": 2500, "category": "MAIN"}],
        "m1142": [{"fileId": 3111, "category": "MAIN"}, {"fileId": 3200, "category": "UPDATE"}]}})";
    CHECK(M::NexusNewer(l, reply) == std::set<int>{1018, 1142});
    CHECK(M::NexusNewer(l, "not json").empty());
    CHECK(M::NexusNewer(l, R"({"errors": [{"message": "rate"}]})").empty());
    CHECK(M::NexusFileUrl("https://www.nexusmods.com/residentevil5goldedition/mods/24?tab=description", 41) ==
          "https://www.nexusmods.com/residentevil5goldedition/mods/24?tab=files&file_id=41");
    CHECK(M::SizeText(10384094) == "10 MB");
    CHECK(M::SizeText(719337978) == "686 MB");
    CHECK(M::SizeText(2200ull * 1024 * 1024) == "2.1 GB");
    CHECK(M::SizeText(0) == "?");
}

// The test build for Nexus: a personal key's owner, a download's link from Nexus's REST API, and the plain file name the
// download is saved as (never a path).
TEST_CASE("mod downloads: with a personal Nexus key, a download's link and the name it is saved as", "[launcher]") {
    const M::List l = M::Read(kCharacters, kEconomy, kDownloads);
    const M::NexusAccount who = M::NexusUser(R"({"user_id": 7, "key": "x", "name": "Grindin", "is_premium": true, "is_supporter": true})");
    CHECK(who.ok);
    CHECK(who.name == "Grindin");
    CHECK(who.premium);
    const M::NexusAccount plain = M::NexusUser(R"({"user_id": 8, "name": "Free", "is_premium": false})");
    CHECK(plain.ok);
    CHECK_FALSE(plain.premium);
    CHECK_FALSE(M::NexusUser(R"({"message": "Please provide a valid API Key"})").ok);
    CHECK_FALSE(M::NexusUser("not json").ok);
    CHECK(M::NexusLinkCall(l, l.items[0]) == "https://api.nexusmods.com/v1/games/residentevil5goldedition/mods/148/files/271/download_link.json");
    CHECK(M::NexusLinkCall(l, l.items[1]).empty());  // a forum post's
    const std::string links = R"([{"name": "Nexus Global Content Delivery Network", "short_name": "Nexus CDN",
        "URI": "https://cf-files.nexusmods.com/cdn/2760/1018/REGENERATOR%201-1018-1-0-1700000000.zip?md5=abc&expires=1&user_id=7"}])";
    const std::string link = M::NexusLink(links);
    CHECK(link.rfind("https://cf-files.nexusmods.com/cdn/2760/1018/", 0) == 0);
    CHECK(M::NexusLink(R"([{"URI": "http://plain.example/a.zip"}])").empty());
    CHECK(M::NexusLink(R"({"message": "premium only"})").empty());
    CHECK(M::LinkFileName(link, "") == "REGENERATOR 1-1018-1-0-1700000000.zip");
    CHECK(M::LinkFileName(link, "Chris Western-148.rar") == "Chris Western-148.rar");
    CHECK(M::LinkFileName("https://x.example/a/Sherry%20over%20Jill%20%5BX%20%2B%20Multi%5D.rar", "") == "Sherry over Jill [X + Multi].rar");
    CHECK(M::LinkFileName("https://x.example/a/..%2F..%2Fdinput8.zip", "").empty());
    CHECK(M::LinkFileName("https://x.example/a/readme.txt", "").empty());
    CHECK(M::LinkFileName("https://x.example/", "").empty());
    CHECK(M::LinkFileName("", "..\\evil.zip").empty());
}

// The shipped list: every drop folder of characters.json and economy.json has its line in downloads.json, each Nexus line
// points at a file its page had, and a costume's tile has its picture.
TEST_CASE("mod downloads: the shipped configs give every costume, enemy and plugin a download", "[launcher]") {
    const std::string characters = ReadConfig("characters.json"), economy = ReadConfig("economy.json"), downloads = ReadConfig("downloads.json");
    const M::List l = M::Read(characters, economy, downloads);
    REQUIRE(l.error.empty());
    int skins = 0, looks = 0, enemies = 0, bingo = 0, movement = 0;
    for (const auto& d : l.items) {
        INFO(d.Id());
        CHECK_FALSE(d.file.empty());  // its line in downloads.json
        CHECK_FALSE(d.title.empty());
        CHECK_FALSE(d.author.empty());
        CHECK(d.page.rfind("https://", 0) == 0);
        CHECK(d.get.rfind("https://", 0) == 0);
        if (d.Nexus()) {
            CHECK(d.get.find("?tab=files&file_id=" + std::to_string(d.nexusFile)) != std::string::npos);
            CHECK(std::find(d.known.begin(), d.known.end(), d.nexusFile) != d.known.end());
            CHECK((d.size > 0 || d.kb > 0));
        } else {
            CHECK((d.host == "MediaFire" || d.host == "Google Drive"));
            CHECK_FALSE(d.archive.empty());
        }
        if (d.kind == M::Kind::Skin) {
            ++skins;
            for (const auto& look : d.looks) {
                ++looks;
                CHECK_FALSE(look.needs.empty());
                CHECK(std::filesystem::exists(std::filesystem::path(RM_SOURCE_DIR) / "configs" / "portraits" / look.portrait));
            }
        }
        if (d.kind == M::Kind::Enemy) ++enemies;
        if (d.kind == M::Kind::Bingo) ++bingo;
        if (d.kind == M::Kind::Movement) ++movement;
    }
    CHECK(skins == 23);
    CHECK(looks == 32);
    CHECK(enemies == 10);
    CHECK(bingo == 1);
    CHECK(movement == 2);
    // No line of downloads.json is left without its config (a renamed drop folder would be).
    std::size_t lines = 0;
    for (std::size_t at = downloads.find("\"kind\""); at != std::string::npos; at = downloads.find("\"kind\"", at + 1)) ++lines;
    CHECK(lines == l.items.size());
    // Two downloads are never told apart by one size.
    std::set<std::uint64_t> sizes;
    for (const auto& d : l.items)
        if (d.size) CHECK(sizes.insert(d.size).second);
}

TEST_CASE("mod downloads: the EM FPS Fix is its own Movement download, never Enhanced Movement itself", "[launcher]") {
    const auto list = M::Read(ReadConfig("characters.json"), ReadConfig("economy.json"), ReadConfig("downloads.json"));
    const int base = list.Find("movement:Enhanced Movement"), fix = list.Find("movement:EM FPS Fix");
    REQUIRE(base >= 0);
    REQUIRE(fix > base);
    const auto& em = list.items[base];
    const auto& fps = list.items[fix];
    CHECK(fps.kind == M::Kind::Movement);
    CHECK(fps.needsEm);
    CHECK_FALSE(em.needsEm);
    CHECK(fps.sha256 == "02057b4c0db57f2191666970aa2880f70b8adc0ff935efd8719bf46ef9904b16");
    CHECK(fps.rel == "RogueMercenaries/mods/EM FPS Fix");
    CHECK(fps.author == "Crystal-Shadow");
    CHECK(fps.get == "https://www.nexusmods.com/residentevil5goldedition/mods/1391?tab=files&file_id=3392");
    CHECK(M::ByArchive(list, "renamed.zip", 26856) == fix);
    CHECK(M::ByArchive(list, "EM 4.0.zip", 3140298) == base);
    const std::vector<M::FileSeen> plugin{{"RE5EnhancedMovement_FpsFix.dll", 48128}, {"README.md", 3945}};
    const std::vector<M::FileSeen> movement{{"plugins/RE5EnhancedMovement.dll", 1}};
    CHECK(M::Check(fps, plugin).ok);
    CHECK_FALSE(M::Check(em, plugin).ok);
    CHECK(M::Check(em, movement).ok);
    CHECK_FALSE(M::Check(fps, movement).ok);
    CHECK(M::NexusNewer(list, R"({"data":{"m1391":[{"fileId":3392,"category":"MAIN"}]}})").empty());
    CHECK(M::NexusNewer(list, R"({"data":{"m1391":[{"fileId":3393,"category":"UPDATE"}]}})") == std::set<int>{1391});
}
