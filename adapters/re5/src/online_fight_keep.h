// CONTINUE after a drop mid-fight (card E, 2026-12-22, the "Online: the same run as solo" workshop's E: "CONTINUE after a drop
// mid-fight with health and ammo"): during an online arena each PC keeps its own player's health and bag in its part of the
// saved run (rm::RunController::RecordOnlineFight), as solo's fight is kept (mod.cpp SaveFightAsItGoes). CONTINUE ONLINE RUN
// then plays that arena again from its start with them, and no Untouched bonus: the host's save of the run (made before the
// arena) stays, and its session is told to play the arena again (RedoResume, online_run::HostSession::Resume's `redo`).
#pragma once

#include <cstdint>
#include <string>

#include <nlohmann/json.hpp>

namespace rmre5::fightkeep {

inline constexpr double kFirstAfter = 6.0;  // seconds into the fight before the first look (the start's items reach the bag first)
inline constexpr double kEvery = 3.0;       // looked at again (solo's kFightSaveSeconds)

namespace detail {
inline int Int(const nlohmann::json& j, const char* key) {
    return j.contains(key) && j[key].is_number_integer() ? j[key].get<int>() : -1;
}
inline bool Flag(const nlohmann::json& j, const char* key) { return j.contains(key) && j[key].is_boolean() && j[key].get<bool>(); }
}  // namespace detail

// Whether `own` (this PC's part of the saved run) is the save of `arena` on `stage` from before it (not its win): the part a
// fight of that arena is kept in.
inline bool PartOf(const std::string& own, int arena, int stage) {
    const nlohmann::json j = nlohmann::json::parse(own, nullptr, false);
    return arena > 0 && j.is_object() && !detail::Flag(j, "won") && detail::Int(j, "arena") == arena && detail::Int(j, "stage") == stage;
}

// A part as a save makes it (OnlineContinuationPart's JSON) marked as kept during its fight; empty when it cannot be read.
inline std::string Marked(const std::string& part) {
    nlohmann::json j = nlohmann::json::parse(part, nullptr, false);
    if (!j.is_object() || detail::Flag(j, "won")) return {};
    j["fight"] = true;
    return j.dump();
}

// Whether a part was kept during its arena's fight.
inline bool Fight(const std::string& own) {
    const nlohmann::json j = nlohmann::json::parse(own, nullptr, false);
    return j.is_object() && detail::Flag(j, "fight") && !detail::Flag(j, "won") && detail::Int(j, "arena") > 0;
}

// The host's save of the run to go on from (`resume`, HostSession::SaveResume's JSON) when its part going on is `own`: with the
// arena to play again from its fight (`redo`) when that part was kept during it; else as it is (a won arena's save never).
inline std::string RedoResume(const std::string& resume, const std::string& own) {
    if (!Fight(own)) return resume;
    nlohmann::json j = nlohmann::json::parse(resume, nullptr, false);
    if (!j.is_object() || j.contains("cleared")) return resume;
    j["redo"] = detail::Int(nlohmann::json::parse(own, nullptr, false), "arena");
    return j.dump();
}

// When the next look is due: kFirstAfter into an arena's fight (`epoch`), then every kEvery.
struct Cadence {
    std::uint64_t epoch = 0;
    double startedAt = 0.0;
    double checkedAt = -1.0e9;
    int saves = 0;          // this arena's
    bool failedSaid = false;

    bool Due(std::uint64_t arena, double now) {
        if (epoch != arena) {
            epoch = arena;
            startedAt = now;
            checkedAt = -1.0e9;
            saves = 0;
            failedSaid = false;
        }
        if (now - startedAt < kFirstAfter || now - checkedAt < kEvery) return false;
        checkedAt = now;
        return true;
    }
    // The next look at once (SAVE AND LEAVE agreed: the fight as it is when both leave).
    void Soon() { checkedAt = -1.0e9; }
};

}  // namespace rmre5::fightkeep
