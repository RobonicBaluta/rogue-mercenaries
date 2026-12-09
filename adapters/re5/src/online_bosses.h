#pragma once

// Real bosses online (2026-12-09, the Online: What's Next workshop, q-bosses "first", N1 "own": "Arena 4, 8 or 12 loads the
// boss's own stage on both PCs, with its phases, adds and holds as in solo"). The pure part: which bosses an online run
// fights (the rest stay champion fights), the champion a boss arena falls back to, and the check that the guest's PC sees
// the boss: "A boss the guest's PC doesn't see moving within 15 s turns into that arena's champion fight, and both logs say
// so." No game or network calls here; the adapter's online arena runs them (online_stage_engine_combat.inc).
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace rmre5::online_bosses {

// Each boss arena of maps.json, in the ladder's order (arena 4's, 8's, 12's, the finale), and whether an online run fights
// it. What was checked for each is in research/online-coop.md "Real bosses online"; every boss class's slot 0x1BC is uEnemy's
// bare RET (no appearance to make), so the native announcement (event 6) carries any of them to the guest.
struct Boss {
    int stage = -1;
    const char* unit_class = "";
    const char* name = "";
    bool online = false;
    const char* why = "";  // online: what the host does for it as solo does; else why not yet
};
inline constexpr std::array<Boss, 8> kBosses{{
    {103, "uEm40", "Uroboros", true, "its brain released on the host as solo's (WakeUroboros), its grabs let go as solo's"},
    {304, "uEm43", "U-8", true, "its catch-kill turned into a plain attack on the host as solo's (TameBossKills)"},
    {108, "uEm44", "Popokarimu", true, "the game's own fight; no script of the mod's"},
    {308, "uEm41", "Uroboros Mkono", true, "the game's own fight from its trigger, its grabs let go as solo's"},
    {511, "uEm42", "Uroboros Aheri", false, "solo's fight is the mod's core and slime script (DriveAheri), which no online host runs yet"},
    {309, "uEm84", "Jill", false, "solo's fight is the mod's tuning (dodges, armour, fire: DriveBossTuning), which no online host runs yet"},
    {508, "uEm82", "Uroboros Wesker", false, "solo's fight is the mod's tuning (rage, specials) and drill holds, which no online host runs yet"},
    {506, "uEm81", "Wesker", false, "the finale: his phases call six classes and his Shrink falls, not online yet"},
}};

inline const Boss* Find(int stage) {
    for (const Boss& b : kBosses)
        if (b.stage == stage) return &b;
    return nullptr;
}
inline bool SupportedOnline(int stage) {
    const Boss* b = Find(stage);
    return b != nullptr && b->online;
}
// The stages an online run plans its boss arenas on (RunControllerOptions::boss_stages).
inline std::vector<int> SupportedStages() {
    std::vector<int> out;
    for (const Boss& b : kBosses)
        if (b.online) out.push_back(b.stage);
    return out;
}

// The champion fight a boss arena becomes (its stage's roster is the boss alone): the Big Man, a Town Majini kind (the
// announcement makes its look as the Majini's), with Town Majini adds, both loaded with every online boss stage.
inline constexpr std::string_view kFallbackChampion = "uEm13";
inline constexpr std::string_view kFallbackAdd = "uEm10";

// --- the guest's PC sees the boss ---------------------------------------------------------------------------------------
inline constexpr double kSightSeconds = 15.0;  // the user's 15 s
inline constexpr float kMovedCm = 50.0f;       // a boss this far from where it first stood has moved

// What the guest reports of the arena's boss (online_specials::Message::boss, at least once a second).
enum class Seen : std::uint8_t { None = 0, Standing = 1, Moving = 2 };
inline const char* SeenText(Seen s) {
    switch (s) {
        case Seen::None: return "no boss in its enemy list";
        case Seen::Standing: return "the boss standing still";
        case Seen::Moving: return "the boss moving";
    }
    return "?";
}

// The guest's watch: the boss's unit by its network id (the same on both machines), where it first stood and what it
// first did. It moves once it is kMovedCm from there or does something else; a boss seen moving stays seen.
class GuestWatch {
public:
    void Reset() { *this = {}; }
    // One look. `id` 0: no unit of the boss's class in the guest's enemy list now.
    Seen Observe(std::uint16_t id, const std::array<float, 3>& at, std::string_view action) {
        if (id == 0) return seen_;
        for (const float v : at)
            if (!std::isfinite(v)) return seen_;
        if (id != id_) {
            id_ = id;
            first_ = at;
            action_ = std::string(action);
            seen_ = Seen::Standing;
            return seen_;
        }
        if (seen_ == Seen::Moving) return seen_;
        const float dx = at[0] - first_[0], dy = at[1] - first_[1], dz = at[2] - first_[2];
        if (std::sqrt(dx * dx + dy * dy + dz * dz) >= kMovedCm || (!action.empty() && action != action_)) seen_ = Seen::Moving;
        return seen_;
    }
    std::uint16_t id() const { return id_; }
    Seen seen() const { return seen_; }

private:
    std::uint16_t id_ = 0;
    std::array<float, 3> first_{};
    std::string action_;
    Seen seen_ = Seen::None;
};

// The host's check from the boss's spawn: Seen once the guest reports that unit moving, FallBack when kSightSeconds pass
// without it. Its verdict stays.
enum class Verdict { Off, Waiting, Seen, FallBack };
class SightCheck {
public:
    void Start(double now, std::uint16_t id) {
        since_ = now;
        id_ = id;
        verdict_ = id ? Verdict::Waiting : Verdict::FallBack;
        last_ = Seen::None;
    }
    void Clear() { *this = {}; }
    Verdict Observe(double now, Seen seen, std::uint16_t id) {
        if (verdict_ != Verdict::Waiting) return verdict_;
        if (id == id_) last_ = seen;
        if (id == id_ && seen == Seen::Moving) verdict_ = Verdict::Seen;
        else if (!std::isfinite(now) || now - since_ >= kSightSeconds) verdict_ = Verdict::FallBack;
        return verdict_;
    }
    Verdict verdict() const { return verdict_; }
    Seen last() const { return last_; }  // the guest's last report for this boss
    double since() const { return since_; }
    std::uint16_t id() const { return id_; }

private:
    double since_ = 0.0;
    std::uint16_t id_ = 0;
    Verdict verdict_ = Verdict::Off;
    Seen last_ = Seen::None;
};

}  // namespace rmre5::online_bosses
