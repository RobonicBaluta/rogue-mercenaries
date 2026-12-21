#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_reward_codec.h"

using namespace rmre5::online_reward;

namespace {
Binding HostBinding() { return {0, 1, 10, 20, 30}; }
Binding GuestBinding() { return {1, 0, 20, 10, 30}; }
std::array<Offer, kMaxChoices> Choices() {
    return {{{"perk", "fast_reload", "Fast Reload", "Reload faster.", "Common"},
             {"item", "handgun_ammo", "Handgun Ammo x30", "Inventory item", ""},
             {"supplies", "supplies", "+50 supplies", "", ""}}};
}


}

TEST_CASE("Online reward offer and guest choice are bound and exactly once", "[online][online_reward]") {
    Host host(HostBinding(), 0);
    Guest guest(GuestBinding(), 0);
    REQUIRE(host.Begin(55, Choices(), 3));
    REQUIRE(host.PendingOffer());
    Packet bytes{};
    REQUIRE(Encode(*host.PendingOffer(), bytes));
    REQUIRE(bytes.size() == 1016);  // 832 until one offer's gun traits (2026-12-20)
    Message offered;
    REQUIRE(Decode(bytes.data(), bytes.size(), offered));
    CHECK(offered.offers == Choices());
    CHECK(guest.Observe(offered) == Decision::New);
    CHECK(guest.Observe(offered) == Decision::Duplicate);
    CHECK_FALSE(guest.Choose(3, 20));
    REQUIRE(guest.Choose(1, 99));
    CHECK_FALSE(guest.Choose(0, 100));
    REQUIRE(guest.PendingChoice());
    REQUIRE(Encode(*guest.PendingChoice(), bytes));
    Message choice;
    REQUIRE(Decode(bytes.data(), bytes.size(), choice));
    REQUIRE(host.Inspect(choice) == Decision::New);
    Message ack;
    CHECK_FALSE(host.Acknowledge(choice, ack));
    // Caller applies the actual reward only once before Commit.
    REQUIRE(host.Commit(choice, true));
    CHECK_FALSE(host.Commit(choice, true));
    CHECK(host.Inspect(choice) == Decision::Duplicate);
    REQUIRE(host.Acknowledge(choice, ack));
    REQUIRE(Encode(ack, bytes));
    Message reply;
    REQUIRE(Decode(bytes.data(), bytes.size(), reply));
    REQUIRE(guest.OnResponse(reply));
    CHECK(guest.Accepted());
    CHECK_FALSE(guest.OnResponse(reply));
    auto changed = choice;
    changed.intentId++;
    CHECK(host.Inspect(changed) == Decision::Reject);
    changed = choice;
    changed.choice = 2;
    CHECK(host.Inspect(changed) == Decision::Reject);
}

TEST_CASE("Online reward rejection is repeatable and stale input cannot grant", "[online][online_reward]") {
    Host host(HostBinding(), 0);
    Guest guest(GuestBinding(), 0);
    REQUIRE(host.Begin(55, Choices(), 3));
    const auto offer = *host.PendingOffer();
    auto wrong = offer;
    wrong.senderChallenge++;
    CHECK(guest.Observe(wrong) == Decision::Reject);
    wrong = offer; wrong.epoch++;
    CHECK(guest.Observe(wrong) == Decision::Reject);
    CHECK(guest.Observe(offer) == Decision::New);
    wrong = offer; wrong.offers[0].title += "x";
    CHECK(guest.Observe(wrong) == Decision::Reject);
    REQUIRE(guest.Choose(0, 99));
    const auto choice = *guest.PendingChoice();
    wrong = choice; wrong.offerId++;
    CHECK(host.Inspect(wrong) == Decision::Reject);
    wrong = choice; wrong.senderChallenge++;
    CHECK(host.Inspect(wrong) == Decision::Reject);
    REQUIRE(host.Commit(choice, false));
    CHECK(host.Inspect(choice) == Decision::Refused);
    Message ack;
    REQUIRE(host.Acknowledge(choice, ack));
    CHECK(ack.type == Type::Rejected);
    wrong = ack; wrong.intentId++;
    CHECK_FALSE(guest.OnResponse(wrong));
    REQUIRE(guest.OnResponse(ack));
    CHECK(guest.Rejected());
    CHECK_FALSE(guest.Choose(1, 100));
    REQUIRE(host.Acknowledge(choice, ack));
}

TEST_CASE("A reroll is acknowledged by the replacement offer, even when the first reply is lost", "[online][online_reward]") {
    Host host(HostBinding(), 0);
    Guest guest(GuestBinding(), 0);
    REQUIRE(host.Begin(UINT64_MAX, Choices(), 3, 1));
    const Message first = *host.PendingOffer();
    Packet bytes{};
    Message offered;
    REQUIRE(Encode(first, bytes));
    REQUIRE(Decode(bytes.data(), bytes.size(), offered));
    CHECK(offered.rerollTokens == 1);
    REQUIRE(guest.Observe(offered) == Decision::New);
    auto forged = first;
    forged.offerId = 1;
    forged.rerollTokens = 0;
    CHECK(guest.Observe(forged) == Decision::Reject);
    REQUIRE(guest.Choose(kReroll, 21));
    const Message roll = *guest.PendingChoice();
    REQUIRE(host.Inspect(roll) == Decision::New);
    CHECK_FALSE(host.Commit(roll, true));
    REQUIRE_FALSE(host.Begin(1, Choices(), 3, 1, &roll));
    REQUIRE(host.Begin(1, Choices(), 3, 0, &roll));
    REQUIRE(host.Inspect(*guest.PendingChoice()) == Decision::Reject); // resend before the replacement arrives
    REQUIRE_FALSE(host.Begin(1, Choices(), 3, 0, &roll));
    const Message second = *host.PendingOffer();
    REQUIRE(guest.Observe(second) == Decision::New);
    CHECK_FALSE(guest.PendingChoice());
    CHECK_FALSE(guest.Accepted());
    CHECK_FALSE(guest.Choose(kReroll, 22));
    CHECK(guest.Observe(first) == Decision::Reject);
    CHECK(guest.Observe(second) == Decision::Duplicate);
    REQUIRE(guest.Choose(1, 23));
    const auto pick = *guest.PendingChoice();
    REQUIRE(host.Commit(pick, true));
    Message ack;
    REQUIRE(host.Acknowledge(pick, ack));
    REQUIRE(guest.OnResponse(ack));
    CHECK(guest.Accepted());
}

TEST_CASE("Online reward codec rejects malformed and oversized offer data", "[online][online_reward]") {
    Host host(HostBinding(), 0);
    REQUIRE(host.Begin(55, Choices(), 3));
    Packet packet{};
    REQUIRE(Encode(*host.PendingOffer(), packet));
    Message decoded;
    CHECK_FALSE(Decode(nullptr, packet.size(), decoded));
    CHECK_FALSE(Decode(packet.data(), packet.size() - 1, decoded));
    SECTION("wrong subtype") { packet[2] = 5; }
    SECTION("bad magic") { packet[7] = '2'; }
    SECTION("nonzero reserved") { packet[60] = 1; }
    SECTION("unknown message") { packet[49] = 9; }
    SECTION("five offers") { packet[50] = 5; }
    SECTION("four offers on three rows") { packet[50] = 4; }  // the four-row layout reads other bytes: refused
    SECTION("zero offer identity") { for (int i = 32; i < 40; ++i) packet[i] = 0; }
    SECTION("missing string terminator") { for (int i = 0; i < 16; ++i) packet[kHeaderSize + i] = 'x'; }
    SECTION("invisible control char") { packet[kHeaderSize] = 1; }
    SECTION("offer claims selection") { packet[51] = 0; }
    SECTION("noncanonical padding") { packet[kHeaderSize + 5] = 1; }
    CHECK_FALSE(Decode(packet.data(), packet.size(), decoded));
}

// Shade in the Ruins' Pray online (2026-12-20, the Online: Next Moves workshop: "the online reward screen gets a fourth row"):
// four choices in the same 1016 bytes, their titles and details cut to the four-row layout (Fit); three keep theirs.
TEST_CASE("Online rewards: four choices cross the wire in the same packet, the reroll the fifth index", "[online][online_reward]") {
    const std::string longDetail(120, 'd');  // a perk's long description: fits three rows, not four
    std::array<Offer, kMaxChoices> four{{{"perk", "fast_reload", "Fast Reload", longDetail, "Common"},
                                         {"item", "handgun_ammo", "Handgun Ammo x30", "Inventory item", ""},
                                         {"supplies", "supplies", "+50 supplies", "", ""},
                                         {"named", "longshot", "The Longshot (Legendary)", "Pierces up to 6 enemies.", "Legendary"}}};
    Host unfit(HostBinding(), 0);
    CHECK_FALSE(unfit.Begin(55, four, 4));  // a detail longer than the four-row field is refused, never cut on the wire
    Host three(HostBinding(), 0);
    std::array<Offer, kMaxChoices> threeOnly = four;
    threeOnly[3] = {};
    REQUIRE(three.Begin(56, threeOnly, 3));  // three rows keep the long detail
    Packet bytes{};
    REQUIRE(Encode(*three.PendingOffer(), bytes));
    Message decodedThree;
    REQUIRE(Decode(bytes.data(), bytes.size(), decodedThree));
    CHECK(decodedThree.offers[0].detail == longDetail);
    for (auto& o : four) o = Fit(o, 4);
    CHECK(four[0].detail.size() < LayoutFor(4).detail);
    CHECK(four[0].detail.ends_with("..."));
    CHECK(four[1] == Offer{"item", "handgun_ammo", "Handgun Ammo x30", "Inventory item", ""});  // short ones stay as they are
    Host host(HostBinding(), 0);
    Guest guest(GuestBinding(), 0);
    CHECK_FALSE(host.Begin(57, four, 5));
    REQUIRE(host.Begin(57, four, 4, 1));
    REQUIRE(Encode(*host.PendingOffer(), bytes));
    CHECK(bytes.size() == 1016);  // the packet keeps its size (it goes in parts: test_online_wire_limit.cpp)
    Message offered;
    REQUIRE(Decode(bytes.data(), bytes.size(), offered));
    CHECK(offered.count == 4);
    CHECK(offered.offers == four);
    REQUIRE(guest.Observe(offered) == Decision::New);
    CHECK(kReroll == 4);
    REQUIRE(guest.Choose(3, 40));  // the fourth row
    REQUIRE(Encode(*guest.PendingChoice(), bytes));
    Message choice;
    REQUIRE(Decode(bytes.data(), bytes.size(), choice));
    CHECK(choice.choice == 3);
    REQUIRE(host.Inspect(choice) == Decision::New);
    REQUIRE(host.Commit(choice, true));
    Message ack;
    REQUIRE(host.Acknowledge(choice, ack));
    REQUIRE(Encode(ack, bytes));
    Message reply;
    REQUIRE(Decode(bytes.data(), bytes.size(), reply));
    REQUIRE(guest.OnResponse(reply));
    CHECK(guest.Accepted());
    // A reroll of four: the fifth index; no sixth.
    Host again(HostBinding(), 0);
    Guest other(GuestBinding(), 0);
    REQUIRE(again.Begin(70, four, 4, 1));
    REQUIRE(other.Observe(*again.PendingOffer()) == Decision::New);
    CHECK_FALSE(other.Choose(5, 41));
    REQUIRE(other.Choose(kReroll, 42));
    REQUIRE(Encode(*other.PendingChoice(), bytes));
    REQUIRE(Decode(bytes.data(), bytes.size(), choice));
    CHECK(choice.choice == 4);
    CHECK(again.Inspect(choice) == Decision::New);
}

TEST_CASE("Online rewards only accept offers from the bound host", "[online][online_reward]") {
    Host impostor(GuestBinding(), 0);
    CHECK_FALSE(impostor.Begin(55, Choices(), 3));
    Host host(HostBinding(), 0);
    REQUIRE(host.Begin(55, Choices(), 3));
    Guest guest(GuestBinding(), 1);
    CHECK(guest.Observe(*host.PendingOffer()) == Decision::Reject);
}

TEST_CASE("Online results readiness is session bound and repeatable", "[online][online_reward]") {
    ResultsHost host(HostBinding(), 0, 55);
    ResultsGuest guest(GuestBinding(), 0);
    REQUIRE(guest.Begin(55, 99));
    CHECK_FALSE(guest.Begin(55, 100));
    const Message ready = *guest.Pending();
    CHECK(host.Inspect(ready) == Decision::New);
    Message ack;
    CHECK_FALSE(host.Acknowledge(ready, ack));
    REQUIRE(host.Commit(ready));
    CHECK_FALSE(host.Commit(ready));
    REQUIRE(host.Acknowledge(ready, ack));
    Packet packet{};
    REQUIRE(Encode(ack, packet));
    Message decoded;
    REQUIRE(Decode(packet.data(), packet.size(), decoded));
    auto wrong = decoded;
    wrong.intentId++;
    CHECK_FALSE(guest.OnAck(wrong));
    REQUIRE(guest.OnAck(decoded));
    CHECK(guest.Confirmed());
    CHECK_FALSE(guest.OnAck(decoded));
    auto stale = ready;
    stale.epoch++;
    CHECK(host.Inspect(stale) == Decision::Reject);
    stale = ready; stale.intentId++;
    CHECK(host.Inspect(stale) == Decision::Reject);
    REQUIRE(host.Acknowledge(ready, ack));
}
