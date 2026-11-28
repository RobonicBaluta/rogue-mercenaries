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
