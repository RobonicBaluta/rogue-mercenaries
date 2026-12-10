#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_inventory_codec.h"

using namespace rmre5::online_inventory;

namespace {
Binding Owner() { return {0, 1, 10, 20, 30}; }
Binding Peer() { return {1, 0, 20, 10, 30}; }
Inventory Sample() {
    Inventory inventory{};
    inventory[0] = {0x0100, 0, 0x01020304, 0x05060708, true};
    inventory[3] = {0x0201, 50, 0, 0, false};
    inventory[8] = {0x0305, 1, 0, 0, false};
    inventory[5] = {0x0402, 1, 0, 0, false};
    return inventory;
}
Message Snapshot() {
    return {0, 0, Type::Snapshot, 10, 20, 30, 1, Sample()};
}
}

TEST_CASE("Online inventory round trips exact cells and signed session identities", "[online][online_inventory]") {
    const Message original = Snapshot();
    Packet packet{};
    REQUIRE(Encode(original, packet));
    REQUIRE(packet.size() == 192);
    Message decoded;
    REQUIRE(Decode(packet.data(), packet.size(), decoded));
    CHECK(decoded.senderSlot == 0);
    CHECK(decoded.ownerSlot == 0);
    CHECK(decoded.senderChallenge == 10);
    CHECK(decoded.recipientChallenge == 20);
    CHECK(decoded.epoch == 30);
    CHECK(decoded.revision == 1);
    CHECK(decoded.type == Type::Snapshot);
    CHECK(decoded.inventory == Sample());
    CHECK(FromPeer(Peer(), decoded));
    CHECK_FALSE(FromPeer(Owner(), decoded));
}

TEST_CASE("Online inventory rejects malformed and noncanonical packets", "[online][online_inventory]") {
    Packet packet{};
    REQUIRE(Encode(Snapshot(), packet));
    Message out;
    CHECK_FALSE(Decode(nullptr, packet.size(), out));
    CHECK_FALSE(Decode(packet.data(), packet.size() - 1, out));
    SECTION("wrong kind") { packet[2] = 6; }
    SECTION("wrong magic") { packet[7] = '2'; }
    SECTION("header reserved byte") { packet[39] = 1; }
    // A cell's last three bytes are its repair note since N4 "repair" (2026-12-10): a kind and a value, nothing else.
    SECTION("cell note of an unknown kind") { packet[kHeaderSize + 13] = 3; }
    SECTION("cell note value with no kind") { packet[kHeaderSize + 14] = 1; }
    SECTION("unknown type") { packet[36] = 9; }
    SECTION("invalid sender") { packet[1] = 16; }
    SECTION("invalid owner") { packet[37] = 16; }
    SECTION("owner is not sender") { packet[37] = 1; }
    SECTION("missing challenge") { for (int i = 8; i < 16; ++i) packet[i] = 0; }
    SECTION("missing epoch") { for (int i = 24; i < 32; ++i) packet[i] = 0; }
    SECTION("zero revision") { for (int i = 32; i < 36; ++i) packet[i] = 0; }
    SECTION("unrecognized item category") { packet[kHeaderSize + 1] = 5; }
    SECTION("count exceeds bound") { packet[kHeaderSize + 2] = 0xFF; packet[kHeaderSize + 3] = 0xFF; }
    SECTION("invalid equipped flag") { packet[kHeaderSize + 12] = 2; }
    SECTION("empty cell has hidden content") { packet[kHeaderSize + kCellSize + 2] = 1; }
    SECTION("multiple equipped weapons") {
        packet[kHeaderSize + kCellSize] = 1;
        packet[kHeaderSize + kCellSize + 1] = 1;
        packet[kHeaderSize + kCellSize + 12] = 1;
    }
    SECTION("equipped nonweapon") { packet[kHeaderSize + 3 * kCellSize + 12] = 1; }
    SECTION("ack carries snapshot") { packet[36] = static_cast<std::uint8_t>(Type::Accepted); packet[1] = 1; }
    CHECK_FALSE(Decode(packet.data(), packet.size(), out));
}

// The start's repair (the Online: The Next Level workshop, N4 "repair", 2026-12-10): a guest's readback says what it set back
// (the bow's 35 arrows found where the host's copy has 1), so both logs keep the difference. Only a snapshot carries notes.
TEST_CASE("Online inventory snapshots carry repair notes and nothing else does", "[online][online_inventory]") {
    Message original = Snapshot();
    original.notes[3] = {CellNote::kCount, 35};
    original.notes[6] = {CellNote::kItem, 0x0106};
    Packet packet{};
    REQUIRE(Encode(original, packet));
    CHECK(packet[kHeaderSize + 3 * kCellSize + 13] == CellNote::kCount);
    Message decoded;
    REQUIRE(Decode(packet.data(), packet.size(), decoded));
    CHECK(decoded.notes == original.notes);
    CHECK(decoded.inventory == Sample());

    Sender sender(Owner());
    REQUIRE(sender.Begin(Sample(), original.notes));
    REQUIRE(sender.Pending());
    CHECK(sender.Pending()->notes == original.notes);

    Message command{1, 0, Type::Command, 20, 10, 30, 1, Sample()};
    REQUIRE(Valid(command));
    command.notes[0] = {CellNote::kCount, 1};
    CHECK_FALSE(Valid(command));
    CHECK_FALSE(Encode(command, packet));
    Message note{0, 0, Type::Snapshot, 10, 20, 30, 1, Sample()};
    note.notes[0] = {CellNote::kNone, 4};
    CHECK_FALSE(Valid(note));
}

TEST_CASE("Inventory receipt is committed once and retries get the same reply", "[online][online_inventory]") {
    Sender sender(Owner());
    Receiver receiver(Peer());
    REQUIRE(sender.Begin(Sample()));
    REQUIRE(sender.Pending());
    const auto snapshot = *sender.Pending();
    CHECK_FALSE(sender.Begin(Sample()));
    CHECK(receiver.Inspect(snapshot) == Decision::New);
    Message ack;
    CHECK_FALSE(receiver.Acknowledge(snapshot, ack));
    REQUIRE(receiver.Commit(snapshot));
    CHECK_FALSE(receiver.Commit(snapshot));
    CHECK(receiver.Inspect(snapshot) == Decision::Duplicate);
    REQUIRE(receiver.Acknowledge(snapshot, ack));
    CHECK(ack.type == Type::Accepted);
    Packet bytes{};
    REQUIRE(Encode(ack, bytes));
    Message decoded;
    REQUIRE(Decode(bytes.data(), bytes.size(), decoded));
    REQUIRE(sender.OnAck(decoded));
    CHECK(sender.Acknowledged() == 1);
    CHECK_FALSE(sender.OnAck(decoded));
    CHECK_FALSE(sender.Pending());
    auto changed = Sample();
    changed[3].count = 49;
    REQUIRE(sender.Begin(changed));
    CHECK(sender.Pending()->revision == 2);
    CHECK(receiver.Inspect(*sender.Pending()) == Decision::New);
    CHECK(receiver.Inspect(snapshot) == Decision::Duplicate);
    auto collision = snapshot;
    collision.inventory = changed;
    CHECK(receiver.Inspect(collision) == Decision::Reject);
    auto future = *sender.Pending();
    future.revision = 3;
    CHECK(receiver.Inspect(future) == Decision::Reject);
}

TEST_CASE("Inventory rejection is terminal and retransmission stable", "[online][online_inventory]") {
    Sender sender(Owner());
    Receiver receiver(Peer());
    REQUIRE(sender.Begin(Sample()));
    const auto snapshot = *sender.Pending();
    Message ack;
    REQUIRE(receiver.Reject(snapshot, ack));
    CHECK(receiver.Inspect(snapshot) == Decision::Refused);
    Message retried;
    REQUIRE(receiver.Acknowledge(snapshot, retried));
    CHECK(retried.type == Type::Rejected);
    CHECK_FALSE(receiver.Commit(snapshot));
    REQUIRE(sender.OnAck(retried));
    CHECK(sender.Rejected());
    CHECK(sender.Acknowledged() == 0);
    CHECK_FALSE(sender.Begin(Sample()));
    auto changed = snapshot;
    changed.inventory[3].count++;
    CHECK(receiver.Inspect(changed) == Decision::Reject);
}

// M11b A2 (2026-11-30): a refused command is used up, not the exchange's end: its copies get the same answer while it is
// the last one, the next command follows it (the guest that refused a reward goes on to the shop), and a late copy can
// never answer over a newer revision. A refused snapshot still ends the exchange (above).
TEST_CASE("A refused command is answered the same and the next command follows it", "[online][online_inventory]") {
    Sender host(Owner(), Type::Command, 0);
    Receiver guest(Peer(), Type::Command, 0);
    REQUIRE(host.Begin(Sample()));
    const auto start = *host.Pending();
    REQUIRE(guest.Commit(start));
    Message ack;
    REQUIRE(guest.Acknowledge(start, ack));
    REQUIRE(host.OnAck(ack));
    CHECK(host.Acknowledged() == 1);
    CHECK(host.Settled() == 1);
    // The reward's command, refused with nothing written.
    auto reward = Sample();
    reward[3].count = 49;
    REQUIRE(host.Begin(reward));
    const auto refused = *host.Pending();
    CHECK(refused.revision == 2);
    REQUIRE(guest.Reject(refused, ack));
    CHECK(ack.type == Type::Rejected);
    CHECK(guest.Inspect(refused) == Decision::Refused);
    Message again;
    REQUIRE(guest.Acknowledge(refused, again));
    CHECK(again.type == Type::Rejected);
    CHECK_FALSE(guest.Commit(refused));
    auto forged = refused;
    forged.inventory[3].count = 47;
    CHECK(guest.Inspect(forged) == Decision::Reject);
    REQUIRE(host.OnAck(again));
    CHECK(host.Rejected());
    CHECK(host.Acknowledged() == 1);
    CHECK(host.Settled() == 2);
    CHECK_FALSE(host.Pending());
    // A purchase follows it.
    auto shop = Sample();
    shop[3].count = 48;
    REQUIRE(host.Begin(shop));
    const auto bought = *host.Pending();
    CHECK(bought.revision == 3);
    CHECK(guest.Inspect(bought) == Decision::New);
    REQUIRE(guest.Commit(bought));
    REQUIRE(guest.Acknowledge(bought, ack));
    REQUIRE(host.OnAck(ack));
    CHECK_FALSE(host.Rejected());
    CHECK(host.Acknowledged() == 3);
    CHECK(host.Settled() == 3);
    // Late copies: the refused one and the first get no answer that could replace the newer one.
    CHECK(guest.Inspect(refused) == Decision::Reject);
    CHECK_FALSE(guest.Acknowledge(refused, again));
    CHECK(guest.Inspect(start) == Decision::Reject);
    CHECK(guest.Inspect(bought) == Decision::Duplicate);
    // Two refusals in a row: the second is the one answered, and the exchange still goes on.
    auto next = Sample();
    next[3].count = 46;
    REQUIRE(host.Begin(next));
    const auto second = *host.Pending();
    CHECK(second.revision == 4);
    REQUIRE(guest.Reject(second, ack));
    REQUIRE(host.OnAck(ack));
    CHECK(host.Rejected());
    CHECK(host.Acknowledged() == 3);
    CHECK(host.Settled() == 4);
    CHECK(guest.Inspect(second) == Decision::Refused);
    REQUIRE(host.Begin(Sample()));
    CHECK(host.Pending()->revision == 5);
    CHECK(guest.Inspect(*host.Pending()) == Decision::New);
}

TEST_CASE("Inventory handshake binding and revisions reject stale or forged replies", "[online][online_inventory]") {
    Sender sender(Owner());
    Receiver receiver(Peer());
    REQUIRE(sender.Begin(Sample()));
    const auto snapshot = *sender.Pending();
    auto wrong = snapshot;
    wrong.epoch++;
    CHECK(receiver.Inspect(wrong) == Decision::Reject);
    wrong = snapshot; wrong.senderChallenge++;
    CHECK(receiver.Inspect(wrong) == Decision::Reject);
    wrong = snapshot; wrong.recipientChallenge++;
    CHECK(receiver.Inspect(wrong) == Decision::Reject);
    wrong = snapshot; wrong.revision = 2;
    CHECK(receiver.Inspect(wrong) == Decision::Reject);
    REQUIRE(receiver.Commit(snapshot));
    Message ack;
    REQUIRE(receiver.Acknowledge(snapshot, ack));
    wrong = ack; wrong.epoch++;
    CHECK_FALSE(sender.OnAck(wrong));
    wrong = ack; wrong.revision++;
    CHECK_FALSE(sender.OnAck(wrong));
    wrong = ack; wrong.senderChallenge++;
    CHECK_FALSE(sender.OnAck(wrong));
    CHECK(sender.Pending());
    CHECK(sender.OnAck(ack));
}

TEST_CASE("Host loadout commands are applied once by the addressed guest", "[online][online_inventory]") {
    Sender host(Owner(), Type::Command, 0);
    Receiver guest(Peer(), Type::Command, 0);
    REQUIRE(host.Begin(Sample()));
    const auto command = *host.Pending();
    CHECK(command.senderSlot == 0);
    CHECK(command.ownerSlot == 1);
    CHECK(command.type == Type::Command);
    Packet bytes{};
    REQUIRE(Encode(command, bytes));
    Message incoming;
    REQUIRE(Decode(bytes.data(), bytes.size(), incoming));
    REQUIRE(guest.Inspect(incoming) == Decision::New);
    Message ack;
    CHECK_FALSE(guest.Acknowledge(incoming, ack));
    // Caller must apply locally and check the result before this commit.
    REQUIRE(guest.Commit(incoming));
    CHECK(guest.Inspect(incoming) == Decision::Duplicate);
    REQUIRE(guest.Acknowledge(incoming, ack));
    CHECK(ack.senderSlot == 1);
    CHECK(ack.ownerSlot == 1);
    CHECK(ack.commandAck);
    REQUIRE(Encode(ack, bytes));
    REQUIRE(Decode(bytes.data(), bytes.size(), incoming));
    REQUIRE(host.OnAck(incoming));
    CHECK(host.Acknowledged() == 1);
    CHECK_FALSE(host.OnAck(incoming));
}

TEST_CASE("Loadout command requires the bound current host and local owner", "[online][online_inventory]") {
    Sender host(Owner(), Type::Command, 0);
    REQUIRE(host.Begin(Sample()));
    const auto command = *host.Pending();
    Receiver guest(Peer(), Type::Command, 0);
    Receiver notHost(Peer(), Type::Command, 1);
    Receiver missingHost(Peer(), Type::Command);
    CHECK(guest.Inspect(command) == Decision::New);
    CHECK(notHost.Inspect(command) == Decision::Reject);
    CHECK(missingHost.Inspect(command) == Decision::Reject);
    Sender guestPretending(Peer(), Type::Command, 0);
    CHECK_FALSE(guestPretending.Begin(Sample()));
    auto wrong = command;
    wrong.ownerSlot = 2;
    CHECK(guest.Inspect(wrong) == Decision::Reject);
    wrong = command;
    wrong.senderChallenge++;
    CHECK(guest.Inspect(wrong) == Decision::Reject);
    wrong = command;
    wrong.epoch++;
    CHECK(guest.Inspect(wrong) == Decision::Reject);
    REQUIRE(guest.Commit(command));
    Message ack;
    REQUIRE(guest.Acknowledge(command, ack));
    wrong = ack;
    wrong.commandAck = false;
    CHECK_FALSE(host.OnAck(wrong));
    CHECK(host.Pending());
    CHECK(host.OnAck(ack));
}
