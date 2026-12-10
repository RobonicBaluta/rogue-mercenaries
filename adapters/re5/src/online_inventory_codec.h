#pragma once

// Exact local-player inventory snapshots and host-issued starting-loadout commands
// for a future online run. Only the owner applies its own command. Receiving a
// message never authorizes a remote memory write. All decoded item IDs, counts and upgrade levels must also
// be validated against local content and the game's inventory before use.
// Challenges bind cooperating peers to the current session, not cryptographic
// authentication. This codec has no transport or game-side effects.
#include <array>
#include <cstddef>
#include <cstdint>

namespace rmre5::online_inventory {

constexpr std::size_t kCells = 9;
constexpr std::size_t kHeaderSize = 48;
constexpr std::size_t kCellSize = 16;
constexpr std::size_t kPacketSize = kHeaderSize + kCells * kCellSize;
constexpr std::uint16_t kMaxCount = 9999;
using Packet = std::array<std::uint8_t, kPacketSize>;

// The weapon item group also contains grenades and the proximity bomb.
inline constexpr bool ShopConsumable(std::int64_t id) {
    return id > 0 && id <= UINT16_MAX && ((id >> 8) == 2 || (id >> 8) == 3 ||
           id == 0x0106 || id == 0x0107 || id == 0x0108 || id == 0x010A);
}

struct Cell {
    std::uint16_t item = 0;  // category/index, zero only for an empty cell
    std::uint16_t count = 0; // an equipped gun may have zero rounds
    std::uint32_t levels0 = 0;
    std::uint32_t levels1 = 0;
    bool equipped = false;
    bool operator==(const Cell&) const = default;
};
using Inventory = std::array<Cell, kCells>;

// What an owner found in a cell of its bag before it set the cell back to the agreed copy (the Online: The Next Level
// workshop, N4 "repair", 2026-12-10: "Both logs keep the difference"): the count of the agreed item there, or the item
// found instead (0: nothing). Only a snapshot carries notes, in each cell's last three bytes.
struct CellNote {
    static constexpr std::uint8_t kNone = 0, kCount = 1, kItem = 2;
    std::uint8_t kind = kNone;
    std::uint16_t value = 0;
    bool operator==(const CellNote&) const = default;
};
using CellNotes = std::array<CellNote, kCells>;

enum class Type : std::uint8_t { Snapshot = 1, Accepted = 2, Rejected = 3, Command = 4 };
struct Message {
    std::uint8_t senderSlot = 0xFF;
    std::uint8_t ownerSlot = 0xFF;
    Type type = Type::Snapshot;
    std::uint64_t senderChallenge = 0;
    std::uint64_t recipientChallenge = 0;
    std::uint64_t epoch = 0;
    std::uint32_t revision = 0;  // one monotonic revision per owner and epoch
    Inventory inventory{};       // payload on Snapshot or Command
    bool commandAck = false;     // acceptance/rejection of Command, not Snapshot
    CellNotes notes{};           // a snapshot's repair notes (CellNote); none elsewhere
};

inline bool Empty(const Cell& c) {
    return c.item == 0 && c.count == 0 && c.levels0 == 0 && c.levels1 == 0 && !c.equipped;
}
inline bool Valid(const Message& m) {
    if (m.senderSlot >= 16 || m.ownerSlot >= 16 || !m.senderChallenge || !m.recipientChallenge ||
        !m.epoch || !m.revision) return false;
    if (m.type != Type::Snapshot && m.type != Type::Command && m.type != Type::Accepted && m.type != Type::Rejected) return false;
    const bool payload = m.type == Type::Snapshot || m.type == Type::Command;
    if (payload && m.commandAck) return false;
    const bool senderIsOwner = m.type == Type::Snapshot || (!payload && m.commandAck);
    if (senderIsOwner != (m.senderSlot == m.ownerSlot)) return false;
    for (const CellNote& note : m.notes) {
        if (note.kind > CellNote::kItem || (note.kind == CellNote::kNone && note.value) ||
            (note.kind != CellNote::kNone && m.type != Type::Snapshot)) return false;
    }
    int equipped = 0;
    for (const Cell& c : m.inventory) {
        if (!payload || !c.item) {
            if (!Empty(c)) return false;
            continue;
        }
        const auto category = c.item >> 8;
        if (category < 1 || category > 4 || c.count > kMaxCount) return false; // category 4 includes charms
        if (c.equipped && (++equipped > 1 || category != 1)) return false;
    }
    return true;
}
inline void Write16(std::uint8_t* p, std::uint16_t v) {
    for (int i = 0; i < 2; ++i) p[i] = static_cast<std::uint8_t>(v >> (8 * i));
}
inline void Write32(std::uint8_t* p, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) p[i] = static_cast<std::uint8_t>(v >> (8 * i));
}
inline void Write64(std::uint8_t* p, std::uint64_t v) {
    for (int i = 0; i < 8; ++i) p[i] = static_cast<std::uint8_t>(v >> (8 * i));
}
inline std::uint16_t Read16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>(p[0] | (static_cast<std::uint16_t>(p[1]) << 8));
}
inline std::uint32_t Read32(const std::uint8_t* p) {
    std::uint32_t v = 0;
    for (int i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(p[i]) << (8 * i);
    return v;
}
inline std::uint64_t Read64(const std::uint8_t* p) {
    std::uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= static_cast<std::uint64_t>(p[i]) << (8 * i);
    return v;
}
inline bool Encode(const Message& m, Packet& p) {
    if (!Valid(m)) return false;
    p.fill(0);
    p[0] = 15; p[1] = m.senderSlot; p[2] = 5;
    p[4] = 'R'; p[5] = 'M'; p[6] = 'I'; p[7] = '1';
    Write64(p.data() + 8, m.senderChallenge);
    Write64(p.data() + 16, m.recipientChallenge);
    Write64(p.data() + 24, m.epoch);
    Write32(p.data() + 32, m.revision);
    p[36] = static_cast<std::uint8_t>(m.type);
    p[37] = m.ownerSlot;
    p[38] = m.commandAck ? 1 : 0;
    for (std::size_t i = 0; i < kCells; ++i) {
        auto* q = p.data() + kHeaderSize + i * kCellSize;
        Write16(q, m.inventory[i].item);
        Write16(q + 2, m.inventory[i].count);
        Write32(q + 4, m.inventory[i].levels0);
        Write32(q + 8, m.inventory[i].levels1);
        q[12] = m.inventory[i].equipped ? 1 : 0;
        q[13] = m.notes[i].kind;
        Write16(q + 14, m.notes[i].value);
    }
    return true;
}
inline bool Decode(const std::uint8_t* p, std::size_t size, Message& out) {
    if (!p || size != kPacketSize || p[0] != 15 || p[2] != 5 || p[3] ||
        p[4] != 'R' || p[5] != 'M' || p[6] != 'I' || p[7] != '1') return false;
    if (p[38] > 1) return false;
    for (std::size_t i = 39; i < kHeaderSize; ++i) if (p[i]) return false;
    Message m;
    m.senderSlot = p[1];
    m.senderChallenge = Read64(p + 8);
    m.recipientChallenge = Read64(p + 16);
    m.epoch = Read64(p + 24);
    m.revision = Read32(p + 32);
    m.type = static_cast<Type>(p[36]);
    m.ownerSlot = p[37];
    m.commandAck = p[38] != 0;
    for (std::size_t i = 0; i < kCells; ++i) {
        const auto* q = p + kHeaderSize + i * kCellSize;
        if (q[12] > 1) return false;
        m.inventory[i] = {Read16(q), Read16(q + 2), Read32(q + 4), Read32(q + 8), q[12] != 0};
        m.notes[i] = {q[13], Read16(q + 14)};  // Valid refuses a note anywhere but on a snapshot
    }
    if (!Valid(m)) return false;
    out = m;
    return true;
}

struct Binding {
    std::uint8_t localSlot = 0xFF;
    std::uint8_t peerSlot = 0xFF;
    std::uint64_t localChallenge = 0;
    std::uint64_t peerChallenge = 0;
    std::uint64_t epoch = 0;
};
inline bool Valid(const Binding& b) {
    return b.localSlot < 16 && b.peerSlot < 16 && b.localSlot != b.peerSlot &&
           b.localChallenge && b.peerChallenge && b.epoch;
}
inline bool FromPeer(const Binding& b, const Message& m) {
    return Valid(b) && Valid(m) && m.senderSlot == b.peerSlot && m.epoch == b.epoch &&
           m.senderChallenge == b.peerChallenge && m.recipientChallenge == b.localChallenge &&
           ((m.type == Type::Snapshot || (m.type != Type::Command && m.commandAck))
                ? m.ownerSlot == b.peerSlot : m.ownerSlot == b.localSlot);
}

enum class Decision { New, Duplicate, Refused, Reject };

// A receiver must validate its local policy and successfully store the snapshot
// before Commit. Duplicate retransmissions are acknowledged but never reapplied.
class Receiver {
public:
    explicit Receiver(Binding binding, Type expected = Type::Snapshot, std::uint8_t hostSlot = 0xFF)
        : binding_(binding), expected_(expected), hostSlot_(hostSlot) {}
    Decision Inspect(const Message& m) const {
        if ((expected_ != Type::Snapshot && expected_ != Type::Command) ||
            (expected_ == Type::Command && (hostSlot_ != binding_.peerSlot || hostSlot_ == binding_.localSlot)) ||
            !FromPeer(binding_, m) || m.type != expected_) return Decision::Reject;
        if (refusedRevision_ != 0 && expected_ != Type::Command)
            return m.revision == refusedRevision_ && m.inventory == refused_ ? Decision::Refused : Decision::Reject;
        // M11b A2 (2026-11-30): a refused command is used up: its copies get the same answer while it is the last one,
        // and the next command follows it (a guest that refused a reward with nothing written goes on to the shop).
        if (refusedRevision_ != 0 && m.revision == refusedRevision_)
            return refusedRevision_ == revision_ && m.inventory == refused_ ? Decision::Refused : Decision::Reject;
        if (m.revision == revision_) return revision_ && m.inventory == last_ ? Decision::Duplicate : Decision::Reject;
        if (revision_ == UINT32_MAX || m.revision != revision_ + 1) return Decision::Reject;
        return Decision::New;
    }
    bool Commit(const Message& m) {
        if (Inspect(m) != Decision::New) return false;
        revision_ = m.revision;
        last_ = m.inventory;
        return true;
    }
    // Repeated snapshots receive the same answer even if the first reply was lost.
    bool Acknowledge(const Message& m, Message& ack) const {
        const auto result = Inspect(m);
        if (result != Decision::Duplicate && result != Decision::Refused) return false;
        ack = {binding_.localSlot, m.ownerSlot, result == Decision::Duplicate ? Type::Accepted : Type::Rejected,
               binding_.localChallenge, binding_.peerChallenge, binding_.epoch, m.revision, {}, expected_ == Type::Command};
        return true;
    }
    // If local content/policy refuses a new snapshot, tell the sender without
    // committing it; retries receive the same rejection. The exchange stops.
    // A refused command (M11b A2) does not stop it: the next revision follows.
    bool Reject(const Message& m, Message& ack) {
        if (Inspect(m) != Decision::New) return false;
        refusedRevision_ = m.revision;
        refused_ = m.inventory;
        if (expected_ == Type::Command) revision_ = m.revision;
        ack = {binding_.localSlot, m.ownerSlot, Type::Rejected,
               binding_.localChallenge, binding_.peerChallenge, binding_.epoch, m.revision, {}, expected_ == Type::Command};
        return true;
    }
private:
    Binding binding_;
    Type expected_ = Type::Snapshot;
    std::uint8_t hostSlot_ = 0xFF;
    std::uint32_t revision_ = 0;
    Inventory last_{};
    std::uint32_t refusedRevision_ = 0;
    Inventory refused_{};
};

// The sender holds one immutable in-flight snapshot so retries preserve the
// payload/revision. A rejected snapshot is terminal until the exchange is reset;
// a rejected command (M11b A2, 2026-11-30) is not: the next one follows it.
class Sender {
public:
    explicit Sender(Binding binding, Type payloadType = Type::Snapshot, std::uint8_t hostSlot = 0xFF)
        : binding_(binding), payloadType_(payloadType), hostSlot_(hostSlot) {}
    bool Begin(const Inventory& inventory, const CellNotes& notes = {}) {
        if (!Valid(binding_) || (payloadType_ != Type::Snapshot && payloadType_ != Type::Command) ||
            (payloadType_ == Type::Command && (hostSlot_ != binding_.localSlot || hostSlot_ == binding_.peerSlot)) ||
            pending_ || rejected_ || settled_ == UINT32_MAX) return false;
        Message candidate{binding_.localSlot, payloadType_ == Type::Command ? binding_.peerSlot : binding_.localSlot, payloadType_,
                          binding_.localChallenge, binding_.peerChallenge, binding_.epoch, settled_ + 1, inventory, false, notes};
        if (!Valid(candidate)) return false;
        pendingMessage_ = candidate;
        pending_ = true;
        return true;
    }
    const Message* Pending() const { return pending_ ? &pendingMessage_ : nullptr; }
    bool OnAck(const Message& m) {
        if (!pending_ || !FromPeer(binding_, m) || (m.type != Type::Accepted && m.type != Type::Rejected) ||
            m.commandAck != (payloadType_ == Type::Command) ||
            m.revision != pendingMessage_.revision) return false;
        pending_ = false;
        settled_ = m.revision;
        if (m.type == Type::Rejected) {
            refused_ = m.revision;
            if (payloadType_ != Type::Command) rejected_ = true;
        } else {
            acknowledged_ = m.revision;
        }
        return true;
    }
    // A refused snapshot (the end), or the last command answered was refused (the next may follow it).
    bool Rejected() const { return rejected_ || (refused_ != 0 && refused_ == settled_); }
    std::uint32_t Acknowledged() const { return acknowledged_; }
    // The last revision answered, accepted or refused: the next one follows it.
    std::uint32_t Settled() const { return settled_; }
private:
    Binding binding_;
    Type payloadType_ = Type::Snapshot;
    std::uint8_t hostSlot_ = 0xFF;
    Message pendingMessage_{};
    std::uint32_t acknowledged_ = 0;
    std::uint32_t settled_ = 0;
    std::uint32_t refused_ = 0;
    bool pending_ = false;
    bool rejected_ = false;
};

}  // namespace rmre5::online_inventory
