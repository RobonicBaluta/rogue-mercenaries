// A failed join that says why (adapters/re5/src/online_join_reason.h; desk online-2, the Online: The Next Things workshop's
// o-why): Steam's answers, two versions apart and which one updates, other files, no answer.
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_join_reason.h"

namespace jr = rmre5::joinreason;

TEST_CASE("a join Steam refused says why; one it let through says nothing", "[online][join-reason]") {
    CHECK(jr::EnterRefused(jr::kEntered).empty());
    CHECK(jr::EnterRefused(-1).empty());
    CHECK(jr::EnterRefused(jr::kFull) == "The lobby is full.");
    CHECK(jr::EnterRefused(jr::kDoesntExist) == "The lobby is gone: its host left or started.");
    CHECK(jr::EnterRefused(jr::kRatelimitExceeded).find("wait a minute") != std::string::npos);
    CHECK(jr::EnterRefused(jr::kBanned) == "Steam did not let you into that lobby.");
    CHECK(jr::EnterRefused(99) == "Steam could not enter the lobby (answer 99).");
    CHECK(jr::JoinFailed(jr::kFull) == "The join failed. The lobby is full.");
    CHECK(jr::JoinFailed(-1) == "The join failed: the host's game did not answer.");
}

TEST_CASE("two versions apart: the older one updates in Rogue Launcher", "[online][join-reason]") {
    CHECK(jr::VersionsApart("The host", "0.3.9g", "0.3.9b") == "The host has 0.3.9g, you have 0.3.9b: update in Rogue Launcher.");
    CHECK(jr::VersionsApart("Your partner", "0.3.9b", "0.3.9g") ==
          "Your partner has 0.3.9b, you have 0.3.9g: they update in Rogue Launcher.");
    CHECK(jr::VersionsApart("The host", "0.3.10", "0.3.9g").find(": update in Rogue Launcher.") != std::string::npos);
    CHECK(jr::VersionsApart("The host", "0.3.9g", "0.3.9g").empty());
    CHECK(jr::VersionsApart("The host", "", "0.3.9g").empty());
    CHECK(jr::FilesApart("The host").find("same version with other game files") != std::string::npos);
}

TEST_CASE("the same version with other files says so; a rejoin's lobby is the same build", "[online][join-reason]") {
    const std::string ours = "302E332E3968-302E332E3968-" + std::string(64, 'A');
    const std::string other = "302E332E3968-302E332E3968-" + std::string(64, 'B');
    CHECK(jr::PlainBuild(ours + "-0123456789ABCDEF") == ours);
    CHECK(jr::PlainBuild(ours) == ours);
    CHECK(jr::BuildsApart("The host", ours + "-0123456789ABCDEF", ours, true).empty());
    CHECK(jr::BuildsApart("The host", ours, ours, true).empty());
    CHECK(jr::BuildsApart("The host", other, ours, true) == jr::FilesApart("The host"));
    CHECK(jr::BuildsApart("The host", other, ours, false).empty());  // the version's own words say it
    CHECK(jr::BuildsApart("The host", "", ours, true).empty());
}
