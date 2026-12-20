#pragma once

// The paired startup transport the online start's tests share (test_online_stage_startup.cpp, test_online_start_repair.cpp):
// two Bridge transports joined in memory through the real selection and inventory codecs (the start's repair, N4
// "repair", 2026-12-10, runs every character and skin through it). `budget`: the first arena's co-op budget the arena
// snapshot advertises (40, the shipped one: 20 x 2.0 since 2026-12-20, the Fewer Enemies Online workshop).
#include <cstdint>
#include <optional>

#include "../adapters/re5/src/net_probe.h"
#include "../adapters/re5/src/online_inventory_codec.h"
#include "../adapters/re5/src/online_selection_codec.h"

namespace rmre5::test {

// A paired test transport that uses the real selection/inventory codecs and
// replay-aware sender/receiver state. Delivery happens immediately; packets
// sent before the peer arms its exchange are dropped, as on the live path.
struct PairedStartupPort {
    bool host;
    PairedStartupPort* peer = nullptr;
    online_inventory::Binding binding;
    netprobe::ArenaExchangeStatus arena;
    std::optional<online_selection::Sender> selectionSender;
    std::optional<online_selection::Receiver> selectionReceiver;
    std::optional<online_selection::Message> selectionPending, selectionAck;
    std::optional<online_inventory::Sender> commandSender, snapshotSender;
    std::optional<online_inventory::Receiver> commandReceiver, snapshotReceiver;
    std::optional<online_inventory::Message> commandPending, commandAck, snapshotPending, snapshotAck;
    bool inventoryArmed = false;
    bool dropFirstSnapshotAck = false;
    int droppedSnapshotAcks = 0;

    explicit PairedStartupPort(bool isHost, std::uint32_t budget = 40) : host(isHost),
        binding{static_cast<std::uint8_t>(isHost ? 0 : 1), static_cast<std::uint8_t>(isHost ? 1 : 0),
                static_cast<std::uint64_t>(isHost ? 101 : 202), static_cast<std::uint64_t>(isHost ? 202 : 101), 55} {
        arena.armed = arena.localReady = arena.peerReady = arena.hasSnapshot = true;
        arena.localIsHost = host;
        arena.localSlot = binding.localSlot;
        arena.peerSlot = binding.peerSlot;
        arena.snapshot = {55, 1, budget, budget, netprobe::ArenaPhase::Preparing};
    }
    auto Arena() const { return arena; }
    netprobe::SelectionExchangeStatus Selection() const {
        netprobe::SelectionExchangeStatus s;
        s.armed = selectionSender.has_value(); s.epoch = s.armed ? binding.epoch : 0;
        if (selectionSender) {
            s.ownPending = selectionSender->Pending() != nullptr;
            s.ownAccepted = selectionSender->Accepted(); s.ownRejected = selectionSender->Rejected();
        }
        s.peerPending = selectionPending.has_value();
        if (selectionAck) {
            s.peerAccepted = selectionAck->type == online_selection::Type::Accepted;
            s.peerRejected = selectionAck->type == online_selection::Type::Rejected;
        }
        return s;
    }
    netprobe::InventoryExchangeStatus Inventory() const {
        netprobe::InventoryExchangeStatus s;
        s.armed = inventoryArmed; s.localIsHost = host; s.epoch = inventoryArmed ? binding.epoch : 0;
        if (commandSender) {
            s.commandPending = commandSender->Pending() != nullptr;
            s.acknowledged = commandSender->Acknowledged(); s.rejected = commandSender->Rejected();
            s.settled = commandSender->Settled();
        } else if (commandAck) {
            s.acknowledged = commandAck->type == online_inventory::Type::Accepted ? commandAck->revision : 0;
            s.rejected = commandAck->type == online_inventory::Type::Rejected;
            s.settled = commandAck->revision;
        } else s.commandPending = commandPending.has_value();
        if (snapshotSender) {
            s.snapshotPending = snapshotSender->Pending() != nullptr;
            s.snapshotAcknowledged = snapshotSender->Acknowledged(); s.snapshotRejected = snapshotSender->Rejected();
        } else if (snapshotAck) {
            s.snapshotAcknowledged = snapshotAck->type == online_inventory::Type::Accepted ? snapshotAck->revision : 0;
            s.snapshotRejected = snapshotAck->type == online_inventory::Type::Rejected;
        } else s.snapshotPending = snapshotPending.has_value();
        return s;
    }
    bool ArmSelection(std::uint64_t e) {
        if (e != binding.epoch || selectionSender) return false;
        selectionSender.emplace(binding); selectionReceiver.emplace(binding); return true;
    }
    bool BeginSelection(const online_selection::Selection& s) { return selectionSender && selectionSender->Begin(s); }
    auto PendingSelection() const { return selectionPending; }
    bool ResolveSelection(bool ok) {
        if (!selectionPending || !selectionReceiver) return false;
        online_selection::Message ack;
        if (!selectionReceiver->Commit(*selectionPending, ok) || !selectionReceiver->Acknowledge(*selectionPending, ack)) return false;
        selectionPending.reset(); selectionAck = ack; return true;
    }
    bool SendSelection() { return selectionSender && selectionSender->Pending() && Send(*selectionSender->Pending()); }
    bool SendSelectionAck() { return selectionAck && Send(*selectionAck); }
    bool Send(const online_selection::Message& message) {
        online_selection::Packet packet{}; online_selection::Message decoded;
        if (!peer || !online_selection::Encode(message, packet) || !online_selection::Decode(packet.data(), packet.size(), decoded)) return false;
        if (!peer->selectionReceiver) return true;
        if (decoded.type != online_selection::Type::Selection) {
            if (peer->selectionSender) peer->selectionSender->OnAck(decoded);
            return true;
        }
        const auto decision = peer->selectionReceiver->Inspect(decoded);
        if (decision == online_selection::Decision::New && !peer->selectionPending) peer->selectionPending = decoded;
        else if (decision == online_selection::Decision::Duplicate || decision == online_selection::Decision::Refused) {
            online_selection::Message ack;
            if (peer->selectionReceiver->Acknowledge(decoded, ack)) peer->selectionAck = ack;
        }
        return true;
    }
    bool ArmInventory(std::uint64_t e) {
        if (e != binding.epoch || inventoryArmed) return false;
        inventoryArmed = true;
        if (host) { commandSender.emplace(binding, online_inventory::Type::Command, 0); snapshotReceiver.emplace(binding); }
        else { snapshotSender.emplace(binding); commandReceiver.emplace(binding, online_inventory::Type::Command, 0); }
        return true;
    }
    bool BeginSnapshot(const online_inventory::Inventory& grid, const online_inventory::CellNotes& notes = {}) {
        return snapshotSender && snapshotSender->Begin(grid, notes);
    }
    bool BeginCommand(const online_inventory::Inventory& grid) { return commandSender && commandSender->Begin(grid); }
    auto PendingSnapshot() const { return snapshotPending; }
    auto PendingCommand() const { return commandPending; }
    bool ResolveSnapshot(std::uint32_t revision, bool ok) {
        if (!snapshotPending || snapshotPending->revision != revision || !snapshotReceiver) return false;
        online_inventory::Message ack;
        const bool done = ok ? snapshotReceiver->Commit(*snapshotPending) && snapshotReceiver->Acknowledge(*snapshotPending, ack)
                             : snapshotReceiver->Reject(*snapshotPending, ack);
        if (done) { snapshotPending.reset(); snapshotAck = ack; }
        return done;
    }
    bool ResolveCommand(std::uint32_t revision, bool ok) {
        if (!commandPending || commandPending->revision != revision || !commandReceiver) return false;
        online_inventory::Message ack;
        const bool done = ok ? commandReceiver->Commit(*commandPending) && commandReceiver->Acknowledge(*commandPending, ack)
                             : commandReceiver->Reject(*commandPending, ack);
        if (done) { commandPending.reset(); commandAck = ack; }
        return done;
    }
    bool SendSnapshot() { return snapshotSender && snapshotSender->Pending() && Send(*snapshotSender->Pending()); }
    bool SendCommand() { return commandSender && commandSender->Pending() && Send(*commandSender->Pending()); }
    bool SendSnapshotAck() {
        if (!snapshotAck) return false;
        if (dropFirstSnapshotAck && snapshotAck->revision == 1) {
            dropFirstSnapshotAck = false; ++droppedSnapshotAcks; return true;
        }
        return Send(*snapshotAck);
    }
    bool SendCommandAck() { return commandAck && Send(*commandAck); }
    bool Send(const online_inventory::Message& message) {
        online_inventory::Packet packet{}; online_inventory::Message decoded;
        if (!peer || !online_inventory::Encode(message, packet) || !online_inventory::Decode(packet.data(), packet.size(), decoded)) return false;
        if (!peer->inventoryArmed) return true;
        if (decoded.type == online_inventory::Type::Accepted || decoded.type == online_inventory::Type::Rejected) {
            auto& sender = decoded.commandAck ? peer->commandSender : peer->snapshotSender;
            if (sender) sender->OnAck(decoded);
            return true;
        }
        auto& receiver = decoded.type == online_inventory::Type::Snapshot ? peer->snapshotReceiver : peer->commandReceiver;
        auto& pending = decoded.type == online_inventory::Type::Snapshot ? peer->snapshotPending : peer->commandPending;
        auto& ack = decoded.type == online_inventory::Type::Snapshot ? peer->snapshotAck : peer->commandAck;
        if (!receiver) return true;
        const auto decision = receiver->Inspect(decoded);
        if (decision == online_inventory::Decision::New && !pending) pending = decoded;
        else if (decision == online_inventory::Decision::Duplicate || decision == online_inventory::Decision::Refused) {
            online_inventory::Message response;
            if (receiver->Acknowledge(decoded, response)) ack = response;
        }
        return true;
    }
};

}  // namespace rmre5::test
