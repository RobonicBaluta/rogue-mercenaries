#pragma once

// Direct transport binding for online_startup::Bridge. Call only from the
// game thread after netprobe's handshake and arena exchange are established.
#include "net_probe.h"

namespace rmre5::online_startup {
struct NetProbePort {
    auto Arena() const { return netprobe::GetArenaExchangeStatus(); }
    auto Selection() const { return netprobe::GetSelectionExchangeStatus(); }
    auto Inventory() const { return netprobe::GetInventoryExchangeStatus(); }
    bool ArmSelection(std::uint64_t e) { return netprobe::ArmSelectionExchange(e); }
    bool BeginSelection(const online_selection::Selection& s) { return netprobe::BeginSelection(s); }
    auto PendingSelection() const { return netprobe::PendingPeerSelection(); }
    bool ResolveSelection(bool ok) { return netprobe::ResolvePeerSelection(ok); }
    bool SendSelection() { return netprobe::SendSelection(); }
    bool SendSelectionAck() { return netprobe::SendSelectionAcknowledgement(); }
    bool ArmInventory(std::uint64_t e) { return netprobe::ArmInventoryExchange(e); }
    bool BeginSnapshot(const online_inventory::Inventory& i, const online_inventory::CellNotes& notes = {}) {
        return netprobe::BeginInventorySnapshot(i, notes);
    }
    auto PendingSnapshot() const { return netprobe::PendingInventorySnapshot(); }
    bool ResolveSnapshot(std::uint32_t r, bool ok) { return netprobe::ResolveInventorySnapshot(r, ok); }
    bool SendSnapshot() { return netprobe::SendInventorySnapshot(); }
    bool SendSnapshotAck() { return netprobe::SendInventorySnapshotAcknowledgement(); }
    bool BeginCommand(const online_inventory::Inventory& i) { return netprobe::BeginInventoryCommand(i); }
    bool SendCommand() { return netprobe::SendInventoryCommand(); }
    auto PendingCommand() const { return netprobe::PendingInventoryCommand(); }
    bool ResolveCommand(std::uint32_t r, bool ok) { return netprobe::ResolveInventoryCommand(r, ok); }
    bool SendCommandAck() { return netprobe::SendInventoryAcknowledgement(); }
};
} // namespace rmre5::online_startup
