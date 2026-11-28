#pragma once

// Process-lifetime at-most-once journal for owner-side inventory commands.
// A new session must use a fresh epoch; do not evict an entry to make room.
#include <array>
#include <cstddef>
#include <cstdint>
#include "online_inventory_codec.h"

namespace rmre5::online_inventory {

enum class JournalStatus { Missing, InFlight, Applied, Failed, Full };
class Journal {
public:
    static constexpr std::size_t kCapacity = 64;
    JournalStatus Find(std::uint64_t epoch, std::uint32_t revision) const {
        for (std::size_t i = 0; i < used_; ++i)
            if (entries_[i].epoch == epoch && entries_[i].revision == revision) return entries_[i].status;
        return JournalStatus::Missing;
    }
    bool Matches(std::uint64_t epoch, std::uint32_t revision, const Inventory& target) const {
        for (std::size_t i = 0; i < used_; ++i)
            if (entries_[i].epoch == epoch && entries_[i].revision == revision) return entries_[i].target == target;
        return false;
    }
    bool Begin(std::uint64_t epoch, std::uint32_t revision, const Inventory& target) {
        if (!epoch || !revision || used_ == kCapacity || Find(epoch, revision) != JournalStatus::Missing) return false;
        entries_[used_++] = {epoch, revision, JournalStatus::InFlight, target};
        return true;
    }
    bool Finish(std::uint64_t epoch, std::uint32_t revision, bool success) {
        for (std::size_t i = 0; i < used_; ++i) {
            auto& e = entries_[i];
            if (e.epoch == epoch && e.revision == revision && e.status == JournalStatus::InFlight) {
                e.status = success ? JournalStatus::Applied : JournalStatus::Failed;
                return true;
            }
        }
        return false;
    }
    bool Full() const { return used_ == kCapacity; }
private:
    struct Entry { std::uint64_t epoch = 0; std::uint32_t revision = 0; JournalStatus status = JournalStatus::Missing; Inventory target{}; };
    std::array<Entry, kCapacity> entries_{};
    std::size_t used_ = 0;
};
}  // namespace rmre5::online_inventory
