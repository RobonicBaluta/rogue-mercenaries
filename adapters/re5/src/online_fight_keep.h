// CONTINUE after a drop mid-fight (card E, 2026-12-22, the "Online: the same run as solo" workshop's E: "CONTINUE after a drop
// mid-fight with health and ammo"): during an online arena each PC keeps its own player's health and bag beside its part of the
// saved run (rm::OnlineRunCheckpoint::fight, RunController::RecordOnlineFight), as solo's fight is kept (mod.cpp
// SaveFightAsItGoes). CONTINUE ONLINE RUN then plays that arena again from its start with them, and no Untouched bonus, when the
// host goes on from its own fight: the host's save of the run (made before the arena) stays, its session is told to play the
// arena again (RedoResume, online_run::HostSession::Resume's `redo`), and its lobby tells the guest, who goes on with its own
// fight then (and with its part from before the arena otherwise: the two PCs always agree).
#pragma once

#include <cstdint>
#include <string>

#include <nlohmann/json.hpp>

namespace rmre5::fightkeep {

inline constexpr double kFirstAfter = 6.0;       // seconds into the fight before the first look (the start's items reach the bag)
inline constexpr double kGiftFirstAfter = 12.0;  // ... at an arena with the soldier's gift (the guest's comes in the heartbeat)
inline constexpr double kEvery = 3.0;            // looked at again (solo's kFightSaveSeconds)
// The host's first look comes this much after the guest's: a host with a fight kept and a guest with none (a drop between the
// two) would play the arena again from the host's fight and the guest's bag from before it; the other way round both start it
// from before it (GoesOnFrom).
inline constexpr double kHostLater = 2.0;

// When a PC first looks at its fight.
inline double FirstLook(bool host, bool gift) { return (gift ? kGiftFirstAfter : kFirstAfter) + (host ? kHostLater : 0.0); }

namespace detail {
inline int Int(const nlohmann::json& j, const char* key) {
    return j.contains(key) && j[key].is_number_integer() ? j[key].get<int>() : -1;
}
inline bool Flag(const nlohmann::json& j, const char* key) { return j.contains(key) && j[key].is_boolean() && j[key].get<bool>(); }
}  // namespace detail

// Whether `own` (this PC's part of the saved run) is the save of `arena` on `stage` from before it (not its win): the part a
// fight of that arena is kept with.
inline bool PartOf(const std::string& own, int arena, int stage) {
    const nlohmann::json j = nlohmann::json::parse(own, nullptr, false);
    return arena > 0 && j.is_object() && !detail::Flag(j, "won") && detail::Int(j, "arena") == arena && detail::Int(j, "stage") == stage;
}

// This PC's state of a fight (a part as a save makes it, OnlineContinuationPart's JSON: its health and bag) marked as the
// fight's; empty when it cannot be read or is a win's.
inline std::string Marked(const std::string& part) {
    nlohmann::json j = nlohmann::json::parse(part, nullptr, false);
    if (!j.is_object() || detail::Flag(j, "won")) return {};
    j["fight"] = true;
    return j.dump();
}

// Whether `fight` (OnlineRunCheckpoint::fight) is the fight of the arena the part `own` goes on at: the same arena and map, a
// part from before the arena.
inline bool FightFor(const std::string& fight, const std::string& own) {
    if (fight.empty()) return false;
    const nlohmann::json f = nlohmann::json::parse(fight, nullptr, false);
    const nlohmann::json o = nlohmann::json::parse(own, nullptr, false);
    if (!f.is_object() || !o.is_object() || !detail::Flag(f, "fight") || detail::Flag(f, "won")) return false;
    const int arena = detail::Int(f, "arena");
    return arena > 0 && PartOf(own, arena, detail::Int(f, "stage"));
}

// The fight this PC goes on from with its part `own` (empty: the part as it was saved): its own fight of that arena, the host's
// whenever it has one (`hostGoesOnFromFight` true: the host decides), the guest's only when its host's lobby says the host goes on
// from its own: the arena is then played again the same way on both PCs, and what its start gives (the soldier's gift) is never
// in a bag twice nor missing from both.
inline std::string GoesOnFrom(bool hostGoesOnFromFight, const std::string& fight, const std::string& own) {
    return hostGoesOnFromFight && FightFor(fight, own) ? fight : std::string();
}

// The host's save of the run to go on from (`resume`, HostSession::SaveResume's JSON) when its part going on is `own` and its
// fight kept is `fight`: with the arena to play again from that fight (`redo`) when it is that part's; else as it is (a won
// arena's save never).
inline std::string RedoResume(const std::string& resume, const std::string& own, const std::string& fight) {
    if (!FightFor(fight, own)) return resume;
    nlohmann::json j = nlohmann::json::parse(resume, nullptr, false);
    if (!j.is_object() || j.contains("cleared")) return resume;
    j["redo"] = detail::Int(nlohmann::json::parse(own, nullptr, false), "arena");
    return j.dump();
}

// When the next look is due: `first` seconds into an arena's fight (`epoch`), then every kEvery.
struct Cadence {
    std::uint64_t epoch = 0;
    double startedAt = 0.0;
    double checkedAt = -1.0e9;
    int saves = 0;  // this arena's
    bool failedSaid = false;

    bool Due(std::uint64_t arena, double now, double first = kFirstAfter) {
        if (epoch != arena) {
            epoch = arena;
            startedAt = now;
            checkedAt = -1.0e9;
            saves = 0;
            failedSaid = false;
        }
        if (now - startedAt < first || now - checkedAt < kEvery) return false;
        checkedAt = now;
        return true;
    }
    // The next look at once (SAVE AND LEAVE agreed: the fight as it is when both leave).
    void Soon() { checkedAt = -1.0e9; }
};

}  // namespace rmre5::fightkeep
