// The Credits crates on the profile (rm/crates.h; desk card shop, 2026-12-27): RunController's side, each change saved and put
// back as it was when the save fails.
#include "rm/run_controller.h"

#include "rm/crates.h"

namespace rm {

namespace {

// A change to the profile, saved; the profile as it was when the save fails.
template <class F>
auto SavedChange(Profile& profile, const char* reason, F&& change, const std::function<Status(std::string_view)>& save) -> decltype(change()) {
    Profile before = profile;
    auto out = change();
    if (!out.ok()) {
        profile = std::move(before);
        return out;
    }
    if (const Status saved = save(reason); !saved.ok()) {
        profile = std::move(before);
        return Status::Error(ErrorCode::PersistenceFailed, std::string(reason) + " rolled back: " + saved.message);
    }
    return out;
}

}  // namespace

Result<crates::Opened> RunController::OpenCrate(const crates::Catalogue& cat, std::string_view crate, int count, std::uint64_t seed,
                                                std::string_view today, std::string_view now_iso, bool for_show) {
    if (run_.active) return Status::Error(ErrorCode::RunInProgress, "crates open between runs");
    if (for_show) return crates::Open(cat, profile_, crate, count, seed, today, now_iso, true);
    Result<crates::Opened> out = SavedChange(
        profile_, "crate", [&] { return crates::Open(cat, profile_, crate, count, seed, today, now_iso, false); },
        [this](std::string_view why) { return SaveProfile(why); });
    if (out.ok()) AwardAchievements();  // a taunt drawn counts toward owning them all
    return out;
}

Result<std::int64_t> RunController::ScrapCrateDrop(const crates::Catalogue& cat, std::int64_t serial) {
    if (run_.active) return Status::Error(ErrorCode::RunInProgress, "drops are scrapped between runs");
    return SavedChange(
        profile_, "crate_scrap", [&] { return crates::Scrap(cat, profile_, serial); }, [this](std::string_view why) { return SaveProfile(why); });
}

Result<bool> RunController::WearCrateDrop(const crates::Catalogue& cat, std::int64_t serial) {
    return SavedChange(
        profile_, "crate_wear", [&] { return crates::WearDrop(cat, profile_, serial); }, [this](std::string_view why) { return SaveProfile(why); });
}

void RunController::TakeOffCrateGun(std::string_view gun) {
    if (crates::TakeOffGun(profile_, gun)) (void)SaveProfile("crate_wear");
}

std::optional<season::Kind> RunController::WearCrateLook(const crates::Catalogue& cat, std::string_view item, bool everything) {
    const auto slot = crates::WearLook(cat, profile_, item, everything);
    if (slot) (void)SaveProfile("crate_wear");
    return slot;
}

void RunController::ClearCrateLook(season::Kind slot) {
    std::string& worn = crates::LookSlot(profile_, slot);
    if (worn.empty()) return;
    worn.clear();
    (void)SaveProfile("crate_wear");
}

Result<std::int64_t> RunController::BuyPose(const crates::Catalogue& cat, std::string_view pose) {
    if (run_.active) return Status::Error(ErrorCode::RunInProgress, "poses are bought between runs");
    Result<std::int64_t> out = SavedChange(
        profile_, "pose", [&] { return crates::BuyPose(cat, profile_, pose); }, [this](std::string_view why) { return SaveProfile(why); });
    if (out.ok()) AwardAchievements();
    return out;
}

Status RunController::SetTauntSlot(const crates::Catalogue& cat, int slot, std::string_view taunt, bool everything) {
    return SavedChange(
        profile_, "taunt_set", [&] { return crates::SetTauntSlot(cat, profile_, slot, taunt, everything); },
        [this](std::string_view why) { return SaveProfile(why); });
}

bool RunController::ClearTauntSlot(int slot) {
    if (!crates::ClearTauntSlot(profile_, slot)) return false;
    (void)SaveProfile("taunt_set");
    return true;
}

Status RunController::SetClearPose(const crates::Catalogue& cat, std::string_view pose, bool everything) {
    return SavedChange(
        profile_, "clear_pose", [&] { return crates::SetClearPose(cat, profile_, pose, everything); },
        [this](std::string_view why) { return SaveProfile(why); });
}

void RunController::MarkCratesSeen(const std::vector<std::string>& keys) {
    if (crates::MarkSeen(profile_, keys)) (void)SaveProfile("crates_seen");
}

}  // namespace rm
