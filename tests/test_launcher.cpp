// Rogue Launcher's rules (rm/launcher.h; the "A mod launcher" workshop, 2026-12-17): versions in order, a manifest read as a
// download, each switch combination getting its own files, the plan fetching only what changed and never removing a file
// that is not the last install's, a by-hand install's switches read back, and Steam's library files.
#include <catch_amalgamated.hpp>

#include <fstream>
#include <map>
#include <sstream>
#include <string>

#include <nlohmann/json.hpp>

#include "rm/launcher.h"
#include "rm/launcher_sign.h"
#include "test_support.h"

using namespace rm::launcher;

namespace {

const std::string kSha(64, 'a'), kShaB(64, 'b'), kShaC(64, 'c'), kShaD(64, 'd');

// 0.3.9d-TesterBuild-unlocked's adapter.json, byte for byte.
const std::string kAdapterTestUnlocked =
    "{\r\n  \"log_level\": \"info\",\r\n  \"developer_mode\": false,\r\n  \"everything_unlocked\": true,\r\n  \"test_build\": true,\r\n"
    "  \"overlay_key_vk\": 118,\r\n  \"timer_hold_seconds\": 90.0,\r\n  \"end_match_on_clear\": false,\r\n  \"dev\": {\r\n"
    "    \"probe_interval_ms\": 0,\r\n    \"probe_hits\": false,\r\n    \"mute_audio\": false\r\n  }\r\n}\r\n";

std::string Entry(const std::string& path, const std::string& sha, const std::string& extra = "") {
    return "{\"p\":\"" + path + "\",\"h\":\"" + sha + "\",\"s\":10" + extra + "}";
}

std::string ManifestJson(const std::string& files, const std::string& more = "") {
    return "{\"schema\":1,\"version\":\"0.3.9d\",\"channel\":\"tester\",\"dll\":\"" + kSha + "\",\"notes\":[\"one\",\"two\"],\"files\":[" +
           files + "]" + more + "}";
}

std::string ReadConfig(const std::string& name) {
    std::ifstream f(rm::test::ConfigDir() / name, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

}  // namespace

TEST_CASE("launcher: versions sort by number, then letter", "[launcher]") {
    CHECK(CompareVersions("0.3.9d", "0.3.9c") > 0);
    CHECK(CompareVersions("0.3.9", "0.3.9a") < 0);  // the letters come after the plain number
    CHECK(CompareVersions("0.3.10", "0.3.9z") > 0);
    CHECK(CompareVersions("0.4", "0.3.99") > 0);
    CHECK(CompareVersions("0.3.9", "0.3.9.0") == 0);
    CHECK(CompareVersions("0.3.9z", "0.3.9aa") < 0);
    CHECK(CompareVersions("0.3.9d-TesterBuild", "0.3.9d") == 0);
    CHECK(CompareVersions("v0.3.9d", "0.3.9d") == 0);
    CHECK(IsNewer("0.3.9e", "0.3.9d"));
    CHECK_FALSE(IsNewer("0.3.9d", "0.3.9d"));
    // Not a version: older than any.
    CHECK(CompareVersions("banana", "0.0.1") < 0);
    CHECK(CompareVersions("0.3.9D", "0.0.1") < 0);
    CHECK_FALSE(ParseVersion(""));
    CHECK_FALSE(ParseVersion("0..3"));
    CHECK_FALSE(ParseVersion("0.3.9d!"));
}

TEST_CASE("launcher: manifest paths stay in the mod's own places", "[launcher]") {
    CHECK(SafePath("dinput8.dll"));
    CHECK(SafePath("modinfo.ini"));
    CHECK(SafePath("plugins/RogueMercenaries.dll"));
    CHECK(SafePath("RogueMercenaries/configs/economy.json"));
    CHECK(SafePath("RogueMercenaries/mods/Weapons/AWP Costume/uWp20.arc"));
    CHECK_FALSE(SafePath(""));
    CHECK_FALSE(SafePath("re5dx9.exe"));                         // the game's own file
    CHECK_FALSE(SafePath("nativePC/arc/stage/s100.arc"));        // the game's own folders
    CHECK_FALSE(SafePath("RogueMercenaries/../re5dx9.exe"));
    CHECK_FALSE(SafePath("RogueMercenaries/./x"));
    CHECK_FALSE(SafePath("/RogueMercenaries/x"));
    CHECK_FALSE(SafePath("C:/Windows/x.dll"));
    CHECK_FALSE(SafePath("RogueMercenaries\\x"));
    CHECK_FALSE(SafePath("RogueMercenaries//x"));
    CHECK_FALSE(SafePath("RogueMercenaries/x/"));
    CHECK_FALSE(SafePath("RogueMercenaries/x."));               // Windows would write "x"
    CHECK_FALSE(SafePath("RogueMercenaries/CON.txt"));
    CHECK_FALSE(SafePath("RogueMercenaries/a:b"));
    CHECK_FALSE(SafePath("dinput8.dll/x"));
}

TEST_CASE("launcher: a manifest is read whole or not at all", "[launcher]") {
    std::string why;
    const auto m = ParseManifest(ManifestJson(Entry("dinput8.dll", kSha, ",\"z\":4,\"k\":85") + "," +
                                              Entry("plugins/RogueMercenaries.dll", kSha)),
                                 &why);
    REQUIRE(m);
    CHECK(m->version == "0.3.9d");
    CHECK(m->channel == "tester");
    CHECK(m->notes.size() == 2);
    CHECK_FALSE(m->fanMaps);
    REQUIRE(m->files.size() == 2);
    CHECK(m->files[0].packed == 4);
    CHECK(m->files[0].kinds == 85);
    CHECK(m->files[1].kinds == 0xFF);

    CHECK_FALSE(ParseManifest(ManifestJson(Entry("dinput8.dll", kSha) + "," + Entry("../evil.dll", kShaB)), &why));
    CHECK(why.find("unsafe") != std::string::npos);
    CHECK_FALSE(ParseManifest(ManifestJson(Entry("dinput8.dll", "abc")), &why));
    CHECK_FALSE(ParseManifest(ManifestJson(Entry("dinput8.dll", kSha) + "," + Entry("DINPUT8.dll", kShaB)), &why));
    // A path twice is fine in different combinations (modinfo.ini says "Unlocked" in the unlocked ones), not in the same one.
    CHECK(ParseManifest(ManifestJson(Entry("modinfo.ini", kSha, ",\"k\":85") + "," + Entry("modinfo.ini", kShaB, ",\"k\":170")), &why));
    CHECK_FALSE(ParseManifest(ManifestJson(Entry("modinfo.ini", kSha, ",\"k\":85") + "," + Entry("modinfo.ini", kShaB, ",\"k\":171")), &why));
    CHECK_FALSE(ParseManifest(ManifestJson(Entry("dinput8.dll", kSha, ",\"k\":0")), &why));
    CHECK_FALSE(ParseManifest(ManifestJson(Entry("dinput8.dll", kSha, ",\"k\":256")), &why));
    CHECK_FALSE(ParseManifest(ManifestJson(Entry("dinput8.dll", kSha, ",\"k\":\"n\"")), &why));
    CHECK_FALSE(ParseManifest(ManifestJson(""), &why));
    CHECK_FALSE(ParseManifest("{\"schema\":2,\"version\":\"0.3.9d\",\"channel\":\"tester\",\"files\":[" + Entry("dinput8.dll", kSha) + "]}", &why));
    CHECK(why.find("update the launcher") != std::string::npos);
    CHECK_FALSE(ParseManifest("{\"schema\":1,\"version\":\"0.3.9d\",\"channel\":\"beta\",\"files\":[" + Entry("dinput8.dll", kSha) + "]}", &why));
    CHECK_FALSE(ParseManifest("not json", &why));
    // A field of the wrong kind is refused, not thrown.
    CHECK_FALSE(ParseManifest("{\"schema\":1,\"version\":5,\"channel\":\"tester\",\"files\":[" + Entry("dinput8.dll", kSha) + "]}", &why));
    CHECK_FALSE(ParseManifest("{\"schema\":\"1\",\"version\":\"0.3.9d\",\"channel\":\"tester\",\"files\":[]}", &why));
    CHECK_FALSE(ParseManifest("{\"schema\":1,\"version\":\"0.3.9d\",\"channel\":\"tester\",\"files\":[{\"p\":\"dinput8.dll\",\"h\":\"" + std::string(kSha) +
                              "\",\"s\":\"big\"}]}", &why));
}

TEST_CASE("launcher: what a version installs with each switch", "[launcher]") {
    // Bits: 1 unlocked, 2 plugin, 4 fan maps. 0x33 = combinations 0, 1, 4, 5 (no plugin); 0xCC = 2, 3, 6, 7 (plugin);
    // 0x55 = 0, 2, 4, 6 (not unlocked); 0xAA = unlocked; 0x0F = fan maps off; 0xF0 = on.
    std::string why;
    const auto m = ParseManifest(
        ManifestJson(Entry("dinput8.dll", kSha, ",\"k\":51") + "," + Entry("plugins/RogueMercenaries.asi", kSha, ",\"k\":51") + "," +
                         Entry("plugins/RogueMercenaries.dll", kSha) + "," + Entry("RogueMercenaries/adapter.json", kShaB, ",\"k\":85") + "," +
                         Entry("RogueMercenaries/adapter.json", kShaC, ",\"k\":170") + "," +
                         Entry("RogueMercenaries/configs/fan_maps/a.jpg", kShaD, ",\"k\":240"),
                     ",\"fanmaps\":true"),
        &why);
    REQUIRE(m);
    CHECK(m->fanMaps);
    auto paths = [&](Switches s) {
        std::vector<std::string> out;
        for (const auto& f : FilesFor(*m, s)) out.push_back(f.path + (f.sha256 == kShaC ? "*" : ""));
        return out;
    };
    using V = std::vector<std::string>;
    CHECK(paths({}) == V{"dinput8.dll", "plugins/RogueMercenaries.asi", "plugins/RogueMercenaries.dll", "RogueMercenaries/adapter.json"});
    CHECK(paths({true, false, false}) == V{"dinput8.dll", "plugins/RogueMercenaries.asi", "plugins/RogueMercenaries.dll", "RogueMercenaries/adapter.json*"});
    CHECK(paths({false, true, false}) == V{"plugins/RogueMercenaries.dll", "RogueMercenaries/adapter.json"});
    CHECK(paths({true, true, true}) == V{"plugins/RogueMercenaries.dll", "RogueMercenaries/adapter.json*", "RogueMercenaries/configs/fan_maps/a.jpg"});
    CHECK(KindOf({true, true, true}) == 7);
}

TEST_CASE("launcher: a by-hand install's switches are read back", "[launcher]") {
    CHECK(AdapterFlag(kAdapterTestUnlocked, "everything_unlocked"));
    CHECK(AdapterFlag(kAdapterTestUnlocked, "test_build"));
    CHECK_FALSE(AdapterFlag(kAdapterTestUnlocked, "developer_mode"));
    CHECK_FALSE(AdapterFlag(kAdapterTestUnlocked, "map_editor"));
    CHECK_FALSE(AdapterFlag("{\n  \"test_build\": false\n}\n", "test_build"));

    const std::string economy = ReadConfig("economy.json");
    REQUIRE_FALSE(economy.empty());
    const auto on = FanMapsOn(economy);
    REQUIRE(on);
    // The packages hold the fan-made maps back with this one value: the parsed JSON says the same.
    CHECK(*on == nlohmann::json::parse(economy)["fan_maps"]["enabled"].get<bool>());
    std::string off = economy;
    const auto at = off.find("\"enabled\": true", off.find("\"fan_maps\": {"));
    REQUIRE(at != std::string::npos);
    off.replace(at, 15, "\"enabled\": false");
    CHECK(FanMapsOn(off) == std::optional<bool>(false));
    // Not there, or there twice: unknown.
    CHECK_FALSE(FanMapsOn("{\"x\": 1}"));
    CHECK_FALSE(FanMapsOn(economy + economy));
}

TEST_CASE("launcher: the plan fetches only what changed", "[launcher]") {
    FileEntry dll{"dinput8.dll", kSha, 9000000, 4000000, 0x33};
    FileEntry plug{"plugins/RogueMercenaries.dll", kSha, 9000000, 4000000};
    FileEntry song{"RogueMercenaries/music/a.sngw", kShaB, 5000000, 0};
    FileEntry cfg{"RogueMercenaries/configs/maps.json", kShaC, 1000, 300};
    FileEntry adapter{"RogueMercenaries/adapter.json", kShaD, 100, 0};
    std::map<std::string, std::string> disk = {{"RogueMercenaries/music/a.sngw", kShaB},
                                               {"RogueMercenaries/configs/maps.json", kShaD},
                                               {"RogueMercenaries/configs/old.json", kShaD},
                                               {"RogueMercenaries/mods/mine.arc", kShaD},
                                               {"RogueMercenaries/adapter.json", kSha}};
    auto local = [&](const std::string& p) -> std::optional<std::string> {
        const auto it = disk.find(p);
        if (it == disk.end()) return std::nullopt;
        return it->second;
    };
    const std::vector<Owned> owned = {{"RogueMercenaries/configs/old.json", kShaD}, {"RogueMercenaries/music/a.sngw", kShaB}};
    const auto plan = MakePlan({dll, plug, song, cfg, adapter}, local, owned, {});
    CHECK(plan.same.size() == 1);   // the song
    CHECK(plan.fetch.size() == 4);  // both DLL copies, the changed config and adapter.json
    CHECK(plan.fetchBytes == 4000000 + 300 + 100);  // the DLL's blob comes once
    REQUIRE(plan.remove.size() == 1);
    CHECK(plan.remove[0] == "RogueMercenaries/configs/old.json");  // the player's mods/mine.arc is not the install's

    // Already downloaded: copied from the cache, nothing to fetch.
    const auto cached = MakePlan({dll, plug, song, cfg}, local, owned, {kSha, kShaC});
    CHECK(cached.fetch.empty());
    CHECK(cached.fetchBytes == 0);
    CHECK(cached.copy.size() == 3);

    // Another mod's dinput8.dll put over ours since: the plugin layout does not remove it.
    disk["dinput8.dll"] = kShaC;
    const auto plugin = MakePlan({plug}, local, {{"dinput8.dll", kSha}}, {});
    CHECK(plugin.remove.empty());
    disk["dinput8.dll"] = kSha;
    const auto plugin2 = MakePlan({plug}, local, {{"dinput8.dll", kSha}}, {});
    REQUIRE(plugin2.remove.size() == 1);
    CHECK(plugin2.remove[0] == "dinput8.dll");
    // An unsafe path in the last install's record is never touched.
    disk["../re5dx9.exe"] = kSha;
    CHECK(MakePlan({plug}, local, {{"../re5dx9.exe", kSha}}, {}).remove.empty());
    // Everything in place: nothing to do.
    disk["plugins/RogueMercenaries.dll"] = kSha;
    CHECK(MakePlan({plug}, local, {}, {}).Nothing());
}

TEST_CASE("launcher: Steam's library files find the game", "[launcher]") {
    const std::string vdf =
        "\"libraryfolders\"\n{\n\t\"0\"\n\t{\n\t\t\"path\"\t\t\"C:\\\\Program Files (x86)\\\\Steam\"\n\t\t\"apps\"\n\t\t{\n\t\t\t\"228980\"\t\t\"1\"\n\t\t}\n\t}\n"
        "\t\"1\"\n\t{\n\t\t\"path\"\t\t\"G:\\\\SteamLibrary\"\n\t\t\"apps\"\n\t\t{\n\t\t\t\"21690\"\t\t\"15040000000\"\n\t\t}\n\t}\n}\n";
    const auto libs = SteamLibraries(vdf);
    REQUIRE(libs.size() == 2);
    CHECK(libs[0] == "C:\\Program Files (x86)\\Steam");
    CHECK(libs[1] == "G:\\SteamLibrary");
    CHECK(AcfInstallDir("\"AppState\"\n{\n\t\"appid\"\t\t\"21690\"\n\t\"installdir\"\t\t\"Resident Evil 5\"\n}\n") ==
          std::optional<std::string>("Resident Evil 5"));
    CHECK_FALSE(AcfInstallDir("\"AppState\"\n{\n}\n"));
    // The Deck: Linux paths as Wine shows them.
    CHECK(SteamLibraries("\"path\" \"/run/media/mmcblk0p1\"")[0] == "/run/media/mmcblk0p1");
    CHECK(WinePath("/run/media/mmcblk0p1") == "Z:\\run\\media\\mmcblk0p1");
    CHECK(WinePath("G:\\SteamLibrary") == "G:\\SteamLibrary");
}

TEST_CASE("launcher: the game's card names only a newer version of its own list", "[launcher]") {
    const std::string latest = R"({"public":"0.3.9b","tester":"0.3.9d","launcher":"1.0"})";
    // A public build hears of public versions only; a test build of both lists' newest.
    CHECK(NewerThan(latest, "0.3.9a", false) == "0.3.9b");
    CHECK(NewerThan(latest, "0.3.9b", false).empty());
    CHECK(NewerThan(latest, "0.3.9b", true) == "0.3.9d");
    CHECK(NewerThan(latest, "0.3.9c", true) == "0.3.9d");
    CHECK(NewerThan(latest, "0.3.9d", true).empty());
    CHECK(NewerThan(latest, "0.3.10", true).empty());  // a build newer than both: nothing
    // A public release newer than the tester list's newest is named to a tester too.
    CHECK(NewerThan(R"({"public":"0.4.0","tester":"0.3.9d"})", "0.3.9d", true) == "0.4.0");
    // Lists without a version yet, and answers that aren't the server's.
    CHECK(NewerThan(R"({"public":null,"tester":null,"launcher":null})", "0.3.9d", true).empty());
    CHECK(NewerThan(R"({"public":"latest"})", "0.3.9d", false).empty());
    CHECK(NewerThan(R"({"public":7})", "0.3.9d", false).empty());
    CHECK(NewerThan("<html>502 Bad Gateway</html>", "0.3.9d", false).empty());
    CHECK(NewerThan("", "0.3.9d", false).empty());
    // The card shows the version: only a plain one, never a server's own text after a '-'.
    CHECK(NewerThan(R"({"public":"0.4.0-get it at example.com"})", "0.3.9d", false).empty());
    CHECK(NewerThan(R"({"public":"0.4.0-Tester"})", "0.3.9d", false).empty());
    CHECK(NewerThan(R"({"public":"V0.4.0"})", "0.3.9d", false).empty());
}

TEST_CASE("launcher: signatures are Ed25519, the same as the publisher's", "[launcher]") {
    // A fixed test key (its private half bytes 0..31), signed by Python's cryptography: not Rogue Launcher's key.
    const std::string key = "03a107bff3ce10be1d70dd18e74bc09967e4d6309ba50d5f1ddc8664125531b8";
    const std::string exe = LauncherSigned("1.1", std::string(64, 'a'), 1600000);
    CHECK(exe == "RogueLauncher 1\n1.1\n" + std::string(64, 'a') + "\n1600000\n");
    const std::string exeSig = "42442c188133fe1e3570455402f2dc9cab54d72934f5add9ab8ebd60e5bb90d5e4a351b2a06ae551e20ddebe347f9449797c127de40512af8b00f87fcc61890e";
    CHECK(VerifySignature(exe, exeSig, key));
    const std::string manifest = R"({"schema":1,"version":"0.3.9e","channel":"tester","files":[]})";
    const std::string manifestSig = "de220fe789643db2e8af9adb4b304ef89938bc71e4c4d547720791a8dbe57619a1a1da7daca7362bd71ec4bc06f48ddb1c6a75d6b74c3b2e99178d400628370d";
    CHECK(VerifySignature(manifest, manifestSig, key));
    CHECK(VerifySignature("", "9ca53579530654d5c3df77089ef45eda613e2fedf670e96bedac4639504e5845ef4b95d5793077233dd16817b2532e9c5525872a73a4ad74b759369a9e05c102", key));
    // One byte changed anywhere, another key, or no signature at all: refused.
    CHECK_FALSE(VerifySignature(R"({"schema":1,"version":"0.3.9f","channel":"tester","files":[]})", manifestSig, key));
    CHECK_FALSE(VerifySignature(manifest + " ", manifestSig, key));
    std::string flipped = manifestSig;
    flipped[10] = flipped[10] == '0' ? '1' : '0';
    CHECK_FALSE(VerifySignature(manifest, flipped, key));
    CHECK_FALSE(VerifySignature(manifest, manifestSig));  // Rogue Launcher's own key did not sign it
    CHECK_FALSE(VerifySignature(manifest, "", key));
    CHECK_FALSE(VerifySignature(manifest, manifestSig.substr(2), key));
    CHECK_FALSE(VerifySignature(manifest, std::string(128, 'z'), key));
    CHECK_FALSE(VerifySignature(manifest, manifestSig, "00"));
    CHECK(PackSigned("nexus-196", "RogueMercenaries/mods/Weapons/RE4 VR", {{"uWp11.arc", std::string(64, 'b'), 42}}) ==
          "RoguePack 1\nnexus-196\nRogueMercenaries/mods/Weapons/RE4 VR\nuWp11.arc\n" + std::string(64, 'b') + "\n42\n");
}
