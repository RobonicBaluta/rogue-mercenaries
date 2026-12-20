#include <catch_amalgamated.hpp>
#include "../adapters/re5/src/online_identity.h"

#include <fstream>

#include "test_support.h"

TEST_CASE("Online catalog hashing uses SHA-256", "[online][online_catalog_hash]") {
    const std::vector<std::uint8_t> bytes{'a', 'b', 'c'};
    const std::array<std::uint8_t, 32> expected{
        0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea,
        0x41, 0x41, 0x40, 0xde, 0x5d, 0xae, 0x22, 0x23,
        0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17, 0x7a, 0x9c,
        0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad};
    const auto digest = rmre5::online::HashCatalog(bytes);
    REQUIRE(digest);
    CHECK(*digest == expected);
}

// M11b A4 (2026-11-28): the identity carries the adapter DLL's own bytes, so two test builds with one version string never match.
TEST_CASE("Online identity changes with the adapter's own file", "[online][online_identity]") {
    rm::test::TempDir dir("identity");
    std::ofstream(dir.path() / "economy.json") << "{}";
    std::ofstream(dir.path() / "build_a.dll", std::ios::binary) << "code A";
    std::ofstream(dir.path() / "build_b.dll", std::ios::binary) << "code B";
    const auto plain = rmre5::online::ComputeIdentity(dir.path(), "1", "1");
    const auto a = rmre5::online::ComputeIdentity(dir.path(), "1", "1", dir.path() / "build_a.dll");
    const auto again = rmre5::online::ComputeIdentity(dir.path(), "1", "1", dir.path() / "build_a.dll");
    const auto b = rmre5::online::ComputeIdentity(dir.path(), "1", "1", dir.path() / "build_b.dll");
    REQUIRE(plain.valid());
    REQUIRE(a.valid());
    REQUIRE(b.valid());
    CHECK(a.configSha256 == again.configSha256);
    CHECK(a.configSha256 != b.configSha256);
    CHECK(a.configSha256 != plain.configSha256);
    CHECK_FALSE(rmre5::online::ComputeIdentity(dir.path(), "1", "1", dir.path() / "missing.dll").valid());
}

// 2026-12-20: two testers on the same 0.3.9j saw each other's lobby greyed, OTHER FILES · CAN'T JOIN: one had Rogue Launcher's
// FAN MAPS switch on, which writes economy.json's fan_maps "enabled": true. Fan maps are offline only, so the identity reads
// that switch as on (rm::CanonicalRuleText), and line ends and a BOM do not count either; a real gameplay change still does.
TEST_CASE("Online identity: the fan maps switch and line ends are not other files", "[online][online_identity]") {
    rm::test::TempDir dir("identity_fans");
    const auto write = [&](const std::string& text) {
        std::ofstream(dir.path() / "economy.json", std::ios::binary) << text;
        std::ofstream(dir.path() / "build.dll", std::ios::binary) << "code";
        return rmre5::online::ComputeIdentity(dir.path(), "0.3.9j", "re5", dir.path() / "build.dll");
    };
    const std::string off = "{\n  \"fan_maps\": {\n    \"_comment\": \"x\",\n    \"enabled\": false,\n    \"floor_items\": {\"herbs\": 14}\n  }\n}\n";
    const std::string on = "{\n  \"fan_maps\": {\n    \"_comment\": \"x\",\n    \"enabled\": true,\n    \"floor_items\": {\"herbs\": 14}\n  }\n}\n";
    std::string crlf;
    for (const char c : off) {
        if (c == '\n') crlf += '\r';
        crlf += c;
    }
    const auto a = write(off);
    const auto b = write(on);
    const auto c = write(crlf);
    const auto d = write("\xEF\xBB\xBF" + off);
    const auto e = write("{\n  \"fan_maps\": {\n    \"_comment\": \"x\",\n    \"enabled\": false,\n    \"floor_items\": {\"herbs\": 15}\n  }\n}\n");
    REQUIRE(a.valid());
    REQUIRE(b.valid());
    REQUIRE(c.valid());
    REQUIRE(d.valid());
    REQUIRE(e.valid());
    CHECK(a.configSha256 == b.configSha256);  // FAN MAPS on and off play together
    CHECK(a.configSha256 == c.configSha256);  // CRLF and LF
    CHECK(a.configSha256 == d.configSha256);  // a BOM
    CHECK(a.configSha256 != e.configSha256);  // a number changed is other files
}

// The same adapter bytes installed as dinput8.dll or as Rogue Launcher's PLUGIN (plugins/RogueMercenaries.dll or .asi) play
// together; other bytes still do not.
TEST_CASE("Online identity: the adapter's file name is not other files", "[online][online_identity]") {
    rm::test::TempDir dir("identity_names");
    std::ofstream(dir.path() / "economy.json") << "{}";
    std::ofstream(dir.path() / "dinput8.dll", std::ios::binary) << "code";
    std::ofstream(dir.path() / "RogueMercenaries.asi", std::ios::binary) << "code";
    std::ofstream(dir.path() / "DINPUT8.dll2", std::ios::binary) << "other code";
    const auto a = rmre5::online::ComputeIdentity(dir.path(), "1", "1", dir.path() / "dinput8.dll");
    const auto b = rmre5::online::ComputeIdentity(dir.path(), "1", "1", dir.path() / "RogueMercenaries.asi");
    const auto c = rmre5::online::ComputeIdentity(dir.path(), "1", "1", dir.path() / "DINPUT8.dll2");
    REQUIRE(a.valid());
    REQUIRE(b.valid());
    REQUIRE(c.valid());
    CHECK(a.configSha256 == b.configSha256);
    CHECK(a.configSha256 != c.configSha256);
}
