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

#include "boss_holds.h"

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
// The rest of the bosses (2026-12-10, the order's NEXT): Jill joins the four, her tuning run by the host as solo's. Aheri and
// the two Weskers stay champion fights: each needs the guest's PC to do something of solo's that nothing here can check
// without two PCs playing it (the reasons below), so a Long run fights Mkono or Jill at 8 and a Marathon a champion at 12.
inline constexpr std::array<Boss, 8> kBosses{{
    {103, "uEm40", "Uroboros", true, "its brain released on the host as solo's (WakeUroboros), its grabs let go as solo's"},
    {304, "uEm43", "U-8", true, "its catch-kill turned into a plain attack on the host as solo's (TameBossKills)"},
    {108, "uEm44", "Popokarimu", true, "the game's own fight; no script of the mod's"},
    {308, "uEm41", "Uroboros Mkono", true, "the game's own fight from its trigger, its grabs let go as solo's"},
    {511, "uEm42", "Uroboros Aheri", false,
     "her fight is over parts each PC makes for itself (her four cores, slimes and tentacles: no network path checked), her "
     "ammo drops would fill the guest's grid from the host, and a one-shot death (hers begun with health left) crashed solo "
     "until it was counted and its story flags cleared, which the guest's PC does not do"},
    {309, "uEm84", "Jill", true,
     "her tuning on the host as solo's (DriveBossTuning: her tables, armour, kicks, sweeps, dodges and jumps down; her hit "
     "rules), her rescue refused on both PCs"},
    {508, "uEm82", "Uroboros Wesker", false,
     "his transformation and last fall are the story's (application flags that held solo's next stage until cleared), he "
     "fights on at zero health with his drill's kill, and his own hit check turns body shots away on the PC that fires them: "
     "none of it checked on the guest's PC"},
    {506, "uEm81", "Wesker", false,
     "the finale follows a beaten Uroboros Wesker at arena 12, who is not online; his phases call six classes (Uroboros Mkono "
     "a boss among his adds) and he fights on at zero health (his Shrink falls)"},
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

// --- the boss after its death (2026-12-10, the order's NEXT) -------------------------------------------------------------
// Online the arena ends when the host counts the boss's death, and the match goes on under the results and the shop. A boss
// that fights on at zero health would fight on there: Jill and Popokarimu after damage that was no hit, Uroboros Mkono with
// the story's 32767 (boss_holds.h kScriptedFalls). A death that starts the story's scene (the Uroboros' cEm40ActDead) sets
// the application's event flags, which held solo's next stage until they were cleared (2026-11-23). So the host does for its
// own unit what solo does (mod.cpp DriveBossFall, ClearDeadBossFlags): its fall if it has begun none, the fall again when it
// attacks, and the flags cleared while the match lasts; the guest's PC clears its own flags once its copy is dead. Only while
// the game lists the unit: one the game has let go is never acted on again.
enum class AfterDeath { Nothing, FellByItself, Fall, Refall };
class DeadBoss {
public:
    void Died(std::uintptr_t unit, int generation, double now) {
        *this = {};
        unit_ = unit;
        generation_ = generation;
        diedAt_ = now;
    }
    void Clear() { *this = {}; }
    std::uintptr_t unit() const { return unit_; }
    int generation() const { return generation_; }
    double diedAt() const { return diedAt_; }
    bool fell() const { return fell_; }
    int refalls() const { return refalls_; }
    // Whether its fall still wants a look at the unit (whether it is listed, its action).
    bool Watching() const { return unit_ != 0 && !over_; }
    // One look: `listed` whether the game still lists the unit, `fall` its class's scripted fall (nullptr: none, it dies by
    // itself), `current` its action now.
    AfterDeath Step(double now, const ScriptedFall* fall, std::string_view current, bool listed) {
        if (!Watching()) return AfterDeath::Nothing;
        if (!listed) {
            over_ = true;
            return AfterDeath::Nothing;
        }
        if (fell_) {
            // Fallen, it attacks no more: an attack gives way to its fall again (solo's RefallDue, an action named Atk, at most
            // kMaxRefalls times).
            if (fall == nullptr || refalls_ >= kMaxRefalls) {
                over_ = true;
                return AfterDeath::Nothing;
            }
            return RefallDue(current, refalls_) ? AfterDeath::Refall : AfterDeath::Nothing;
        }
        switch (BossFallStep(fall, now - diedAt_, current)) {
            case FallStep::Late:
                over_ = true;  // kBossFallSeconds without a fall that could be started: left as solo leaves it
                return AfterDeath::Nothing;
            case FallStep::Wait:
                return AfterDeath::Nothing;
            case FallStep::ItsOwn:
                fell_ = over_ = true;  // the Uroboros' death sequence, the U-8's own
                return AfterDeath::Nothing;
            case FallStep::Fell:
                fell_ = true;
                return AfterDeath::FellByItself;
            case FallStep::Start:
                return AfterDeath::Fall;
        }
        return AfterDeath::Nothing;
    }
    // The caller started what Step asked for (a refused start is asked for again at the next look).
    void Started(AfterDeath what) {
        if (what == AfterDeath::Fall) fell_ = true;
        else if (what == AfterDeath::Refall) ++refalls_;
    }
    // Its death's story flags are cleared now: from kDeadBossFlagsAfter after its death, while the match lasts.
    bool FlagsDue(double now, bool inMatch) const {
        return unit_ != 0 && ClearDeadBossFlagsDue(true, true, true, now - diedAt_, inMatch, false);
    }

private:
    std::uintptr_t unit_ = 0;
    int generation_ = -1;
    double diedAt_ = 0.0;
    bool fell_ = false, over_ = false;
    int refalls_ = 0;
};

}  // namespace rmre5::online_bosses
